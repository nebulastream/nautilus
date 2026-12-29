
#pragma once

#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/JITCompiler.hpp"
#include "nautilus/ModuleExplanation.hpp"
#include "nautilus/ModuleState.hpp"
#include "nautilus/common/ExplicitExit.hpp"
#include "nautilus/config.hpp"
#include "nautilus/core.hpp"
#include "nautilus/options.hpp"
#include <any>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#endif

namespace nautilus::engine {

/**
 * @brief A stable, lightweight function handle returned by CompiledModule::getFunction().
 *
 * ModuleFunction is callable via operator() and caches its underlying implementation
 * (compiled or interpreted). When the owning CompiledModule's executable is swapped
 * via setExecutable(), all outstanding ModuleFunction handles automatically pick up
 * the new implementation on their next call — no re-fetching required.
 *
 * Thread-safety: operator() is safe to call concurrently with setExecutable(), and a
 * single handle may be shared by many threads. The hot path (cached version matches)
 * is lock-free: two atomic loads. Re-resolution takes a shared lock, setExecutable
 * takes an exclusive lock.
 *
 * Lifetime: a handle keeps every executable it has resolved against alive until the
 * handle (and, for a copy, that copy) is destroyed, not just while a call is running.
 * Swapping in a new executable therefore does not free the old one's JIT'd code
 * while any handle that has called into it still exists. Retention is bounded by
 * the number of distinct executables the handle has seen: swapping the same
 * executables back and forth adds nothing.
 *
 * @tparam Signature Raw function signature, e.g. int32_t(int32_t, int32_t)
 */
namespace details {
/// The NIR type word of the C++ type @p T at a native boundary (13 §4.5.1); defined below.
template <typename T>
uint32_t signatureWordOf();

/// The return type an interpreted function is stored and looked up under. A `val<enum>` counts as the `val` of its
/// underlying type, which is what registerFunction names it by; every other type is itself.
template <typename R>
struct InterpretedReturn {
	using type = R;
};

template <typename E>
    requires std::is_enum_v<E>
struct InterpretedReturn<val<E>> {
	using type = val<std::underlying_type_t<E>>;
};

template <typename R>
using interpreted_return_t = typename InterpretedReturn<R>::type;

/// @p func as the std::function that ModuleFunction looks up.
template <typename R, typename... Args>
std::function<interpreted_return_t<R>(Args...)> interpretedFunction(std::function<R(Args...)> func) {
	if constexpr (std::is_same_v<R, interpreted_return_t<R>>) {
		return func;
	} else {
		return [func = std::move(func)](Args... args) -> interpreted_return_t<R> {
			return static_cast<interpreted_return_t<R>>(func(std::move(args)...));
		};
	}
}
} // namespace details

template <typename Signature>
class ModuleFunction;

template <typename R, typename... Args>
class ModuleFunction<R(Args...)> {
	using ValReturnType = details::interpreted_return_t<std::conditional_t<std::is_void_v<R>, void, val<R>>>;
	using ValFuncType = std::function<ValReturnType(val<Args>...)>;
	using ImplType = std::function<R(Args...)>;

	/// One resolved implementation, keyed by what it dispatches into: the executable
	/// of the module (null for interpreted mode) or, for a function that was promoted
	/// on its own, the snapshot of its code (details::FunctionCode). The functor
	/// captures a shared_ptr to that object, so the key's address cannot be reused by
	/// another one while the entry exists.
	struct Entry {
		const void* key;
		std::unique_ptr<const ImplType> impl;
	};

	/// Every resolved implementation is immutable once published, and superseded
	/// implementations are retired rather than destroyed: they stay alive, together
	/// with the executable they capture, until the cache itself is destroyed. A
	/// thread that shares this handle and is still running inside an older
	/// implementation when another thread re-resolves after a swap therefore never
	/// has that functor or its JIT'd code freed under it (see issue #506). This keeps
	/// the hot path free of locks and reference counting: a version check plus one
	/// acquire load of the current implementation.
	///
	/// Re-resolving against an executable this cache has already seen reuses its
	/// entry, so the cache holds at most one entry per distinct executable (plus one
	/// for interpreted mode), however often the module swaps back and forth. The
	/// cost is that every executable this handle has resolved against lives as long
	/// as the handle does, even after the module has moved on to a newer one.
	struct Cache {
		std::atomic<const ImplType*> current {nullptr};
		std::atomic<uint64_t> version {~0ULL}; // force first resolve
		std::mutex mutex;
		std::vector<Entry> entries; // guarded by mutex
	};

	std::shared_ptr<details::ModuleState> state_;
	std::string name_;
	std::shared_ptr<Cache> cache_;

	void resolve() const {
		std::unique_lock<std::mutex> resolveLock(cache_->mutex);
		// Double-check after acquiring the local lock.
		if (cache_->version.load(std::memory_order_relaxed) == state_->version.load(std::memory_order_relaxed)) {
			return;
		}
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		// A function that is promoted on its own (20-function-tiering.md) runs the code of its snapshot, which then is
		// the key; every other one runs the executable of its module.
		const std::shared_ptr<details::FunctionTable> table = state_->functions;
		details::FunctionState* function = table ? table->find(name_) : nullptr;
		const std::shared_ptr<const details::FunctionCode> code =
		    function != nullptr ? table->codeOf(*function) : nullptr;
		const void* key = code ? static_cast<const void*>(code.get()) : state_->executable.get();
		const ImplType* reused = nullptr;
		for (const auto& entry : cache_->entries) {
			if (entry.key == key) {
				reused = entry.impl.get();
				break;
			}
		}
		if (reused != nullptr) {
			cache_->current.store(reused, std::memory_order_release);
		} else {
			cache_->entries.push_back({key, makeImpl(table, function, code)});
			cache_->current.store(cache_->entries.back().impl.get(), std::memory_order_release);
		}
		cache_->version.store(state_->version.load(std::memory_order_relaxed), std::memory_order_release);
	}

	/// How one piece of code is called: through the raw entry point where that is allowed, else through a functor.
	/// The wrappers of a counted or specialized function call it without a second std::function in between.
	struct Callee {
		using Pointer = R (*)(compiler::generated_code_argument_t<Args>...);
		/// Keeps the code alive for as long as the implementation that calls it is reachable.
		std::shared_ptr<compiler::Executable> executable;
		Pointer pointer = nullptr;
		ImplType function;

		// See NAUTILUS_NO_SANITIZE_FUNCTION in Executable.hpp: the pointer is a JIT entry point with no UBSan
		// type-hash prologue, so the indirect call through it must be exempted from -fsanitize=function.
		R operator()(Args... args) const NAUTILUS_NO_SANITIZE_FUNCTION {
			if (pointer != nullptr) {
				return pointer(static_cast<compiler::generated_code_argument_t<Args>>(args)...);
			}
			return function(std::forward<Args>(args)...);
		}
	};

	/// The way to call this function in @p executable, or the interpreted function for null. Caller holds a shared
	/// lock on state_->mutex.
	Callee calleeOf(std::shared_ptr<compiler::Executable> executable) const {
		Callee callee;
		if (executable) {
			// The callee takes its own reference to the executable so it outlives a concurrent
			// swap: the impl published below captures it, keeping the executable (and its
			// JIT'd code) alive for as long as this cached impl is reachable, even
			// after ModuleState::executable itself has moved on to a newer tier.
			// The version check in operator() is unlocked and happens *before* the
			// call, so ownership has to be held across the call itself, not just
			// checked ahead of it (see issue #449).
			// A NativeUnwind backend (MLIR), or a captured-host-rethrow function
			// with no exceptional call sites of its own, can be called through
			// the raw function pointer: neither ever touches the ExceptionFrame
			// machinery. Everything else must go through the Invocable wrapper
			// so the frame is pushed/rethrown around the call.
			if (executable->hasInvocableFunctionPtr() &&
			    executable->getExceptionPropagationMode(name_) == compiler::ExceptionPropagationMode::NativeUnwind) {
				callee.pointer = reinterpret_cast<typename Callee::Pointer>(executable->getInvocableFunctionPtr(name_));
			} else {
				auto invocable = std::make_shared<compiler::Executable::Invocable<R, Args...>>(
				    executable->getInvocableMember<R, Args...>(name_));
				callee.function = [executable, invocable](Args... args) -> R {
					return (*invocable)(std::forward<Args>(args)...);
				};
			}
			callee.executable = std::move(executable);
			return callee;
		}
		try {
			auto typedFunc = std::any_cast<ValFuncType>(state_->interpretedFunctions.at(name_));
			callee.function = [typedFunc = std::move(typedFunc)](Args... args) -> R {
				if constexpr (std::is_void_v<R>) {
					nautilus::details::callAsFunction([&]() { typedFunc(make_value(args)...); });
				} else {
					auto result = nautilus::details::callAsFunction([&]() { return typedFunc(make_value(args)...); });
					return static_cast<R>(
					    nautilus::details::RawValueResolver<typename ValReturnType::raw_type>::getRawValue(result));
				}
			};
		} catch (const std::bad_any_cast&) {
			throw std::runtime_error("ModuleFunction type mismatch for '" + name_ + "'");
		}
		return callee;
	}

	/// Builds the implementation for the current code of the function: that of @p code if the function was promoted
	/// on its own, else the module's current executable (or its interpreted function). Caller holds cache_->mutex and
	/// a shared lock on state_->mutex.
	std::unique_ptr<const ImplType> makeImpl(const std::shared_ptr<details::FunctionTable>& table,
	                                         details::FunctionState* function,
	                                         const std::shared_ptr<const details::FunctionCode>& code) const {
		Callee generic = calleeOf(code && code->generic ? code->generic : state_->executable);
		if (code && !code->variants.empty()) {
			// Specialized variants: the first whose guard accepts the arguments runs, else the unspecialized code.
			// The snapshot is captured: it is the key of this implementation.
			struct Variant {
				const details::FunctionCode::Variant* guard;
				Callee callee;
			};
			// A guard reads the arguments that this handle can turn into words. (A handle of another signature
			// than the function's is an error of the caller; it must not read past its arguments.)
			const uint32_t readable = details::profiledArguments<Args...>();
			std::vector<Variant> variants;
			variants.reserve(code->variants.size());
			for (const auto& variant : code->variants) {
				bool guarded = true;
				for (const auto& constraint : variant.constraints) {
					guarded = guarded && constraint.parameter < 32 && (readable >> constraint.parameter & 1u) != 0;
				}
				if (guarded) {
					variants.push_back({&variant, calleeOf(variant.executable)});
				}
			}
			return std::make_unique<const ImplType>([table, function, code, variants = std::move(variants),
			                                         generic = std::move(generic)](Args... args) -> R {
				const uint64_t words[sizeof...(Args) + 1] = {details::argumentWord(args)..., 0};
				for (const auto& variant : variants) {
					if (variant.guard->accepts(words)) {
						return variant.callee(std::forward<Args>(args)...);
					}
				}
				constexpr uint32_t readable = details::profiledArguments<Args...>();
				if ((function->shape.load(std::memory_order_relaxed) & ~readable) == 0 && function->miss(words))
				    [[unlikely]] {
					table->variantHot(*function, words);
				}
				return generic(std::forward<Args>(args)...);
			});
		}
		if (function != nullptr && function->counts()) {
			// Tier 0 of a function that is promoted when it is hot: count the call and record its integer arguments.
			// The implementation that a promotion publishes does neither.
			const uint32_t profiled = function->specializable & details::profiledArguments<Args...>() &
			                          ((1u << details::FunctionState::MAX_PROFILED) - 1);
			return std::make_unique<const ImplType>(
			    [table, function, profiled, generic = std::move(generic)](Args... args) -> R {
				    const uint64_t words[sizeof...(Args) + 1] = {details::argumentWord(args)..., 0};
				    if (function->enter(words, profiled)) [[unlikely]] {
					    table->hot(*function);
				    }
				    return generic(std::forward<Args>(args)...);
			    });
		}
		if (generic.pointer != nullptr) {
			return std::make_unique<const ImplType>(
			    [executable = std::move(generic.executable), fptr = generic.pointer](Args... args)
			        NAUTILUS_NO_SANITIZE_FUNCTION -> R {
				        return fptr(static_cast<compiler::generated_code_argument_t<Args>>(args)...);
			        });
		}
		// (a functor of `calleeOf` holds the executable it calls into itself)
		return std::make_unique<const ImplType>(std::move(generic.function));
	}

public:
	ModuleFunction(std::shared_ptr<details::ModuleState> state, std::string name)
	    : state_(std::move(state)), name_(std::move(name)), cache_(std::make_shared<Cache>()) {
	}

	/// Each copy gets its own cache, so copies resolve independently of one another.
	ModuleFunction(const ModuleFunction& other)
	    : state_(other.state_), name_(other.name_), cache_(std::make_shared<Cache>()) {
	}

	ModuleFunction(ModuleFunction&&) noexcept = default;
	ModuleFunction& operator=(const ModuleFunction& other) {
		if (this != &other) {
			state_ = other.state_;
			name_ = other.name_;
			cache_ = std::make_shared<Cache>();
		}
		return *this;
	}
	ModuleFunction& operator=(ModuleFunction&&) noexcept = default;

	R operator()(Args... args) const {
		if (cache_->version.load(std::memory_order_acquire) != state_->version.load(std::memory_order_acquire)) {
			resolve();
		}
		const ImplType* impl = cache_->current.load(std::memory_order_acquire);
		return (*impl)(std::forward<Args>(args)...);
	}
};

/**
 * @brief Result of compiling a NautilusModule. Owns the compiled executable and provides
 * typed access to individual functions by name.
 *
 * Supports two modes:
 * - Compiled: backed by a compiler::Executable (when compilation is enabled)
 * - Interpreted: directly invokes the original val<T>-based functions (when compilation is disabled)
 *
 * The implementation can be swapped at runtime via setExecutable(). All ModuleFunction
 * handles previously returned by getFunction() will automatically use the new implementation.
 *
 * Thread-safety: setExecutable() is safe to call while ModuleFunction handles are being invoked
 * from other threads. The swap is protected by a shared_mutex internally.
 */
class CompiledModule {
public:
	/// Compiled mode: owns the executable produced by a backend.
	explicit CompiledModule(std::unique_ptr<compiler::Executable> executable,
	                        std::unordered_map<std::string, std::any> interpretedFunctions)
	    : state_(std::make_shared<details::ModuleState>()) {
		state_->executable = std::move(executable);
		state_->interpretedFunctions = std::move(interpretedFunctions);
	}

	/// Interpreted mode: no compilation, functions are invoked directly.
	explicit CompiledModule(std::unordered_map<std::string, std::any> interpretedFunctions)
	    : state_(std::make_shared<details::ModuleState>()) {
		state_->interpretedFunctions = std::move(interpretedFunctions);
	}

	/// Construct from pre-built module state (used by NautilusModule for tiered compilation).
	explicit CompiledModule(std::shared_ptr<details::ModuleState> state) : state_(std::move(state)) {
	}

	CompiledModule(const CompiledModule&) = delete;
	CompiledModule(CompiledModule&&) noexcept = default;
	CompiledModule& operator=(const CompiledModule&) = delete;
	CompiledModule& operator=(CompiledModule&&) noexcept = default;

	/**
	 * @brief Retrieve a stable function handle by name.
	 *
	 * The returned ModuleFunction is a lightweight, copyable handle. It caches
	 * its dispatch target and automatically refreshes when the module's executable
	 * is swapped via setExecutable().
	 *
	 * @tparam Signature Raw function signature, e.g. int32_t(int32_t, int32_t)
	 * @param name The function name as registered in the module
	 * @return ModuleFunction handle callable via operator()
	 */
	template <typename Signature>
	ModuleFunction<Signature> getFunction(const std::string& name) {
		if (state_->signatureCheck) {
			state_->signatureCheck(name, requestedSignature<Signature>());
		}
		return ModuleFunction<Signature>(state_, name);
	}

	/**
	 * @brief Swap the underlying executable at runtime.
	 *
	 * After this call, all ModuleFunction handles will use the new executable
	 * on their next invocation. Pass nullptr to revert to interpreted mode.
	 *
	 * Thread-safe: can be called while ModuleFunction handles are invoked from other threads.
	 *
	 * The previous executable is not necessarily freed by this call: every
	 * ModuleFunction handle that has resolved against it keeps it alive until that
	 * handle is destroyed (see the ModuleFunction lifetime notes). Destroy or
	 * replace such handles to reclaim its memory.
	 *
	 * @param executable The new executable (or nullptr for interpreted mode). Accepts a
	 * unique_ptr (implicitly converted, e.g. from a fresh compile) or a shared_ptr
	 * (e.g. one previously obtained from releaseExecutable()).
	 */
	void setExecutable(std::shared_ptr<compiler::Executable> executable) {
		std::shared_ptr<compiler::Executable> superseded;
		{
			std::unique_lock<std::shared_mutex> lock(state_->mutex);
			// the caller's executable runs every function from now on: what the engine promoted on its own must
			// not shadow it
			state_->functions.reset();
			superseded = state_->installExecutable(std::move(executable), state_->tier.load(std::memory_order_relaxed));
		}
	}

	const compiler::Executable* getExecutable() const {
		return state_->executable.get();
	}

	/**
	 * @brief Statistics recorded while compiling this module's executable.
	 *
	 * Returns a null shared_ptr in interpreted mode (no executable) or if
	 * the active executable was produced by a path that did not attach
	 * statistics. When tiered compilation swaps in a tier‑1 executable,
	 * the pointer automatically reflects the new executable's stats.
	 */
	std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const {
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		if (!state_->executable) {
			return nullptr;
		}
		return state_->cacheStatistics ? state_->cacheStatistics : state_->executable->getCompilationStatistics();
	}

	/**
	 * @brief Release this module's reference to the underlying executable.
	 * Reverts this module to interpreted mode and returns the executable.
	 *
	 * Returns a shared_ptr rather than a unique_ptr: every ModuleFunction handle that
	 * resolved against this executable while it was active holds its own reference
	 * until the handle is destroyed (see the ModuleFunction lifetime notes), so this
	 * call cannot promise exclusive ownership of the result.
	 */
	std::shared_ptr<compiler::Executable> releaseExecutable() {
		std::unique_lock<std::shared_mutex> lock(state_->mutex);
		state_->functions.reset(); // interpreted means every function, also one that was promoted on its own
		return state_->installExecutable(nullptr, state_->tier.load(std::memory_order_relaxed));
	}

	/**
	 * @brief The tier that runs the module now (11-tiered-compilation.md §4.3).
	 *
	 * `interpreted` while the module has no executable, `tier0` after the fast compile, `tier1` once a promotion
	 * installed the optimized executable (or from the start, for a single-tier compile). With functions that are
	 * promoted one by one (20-function-tiering.md) it is the lowest tier of any of them: `tier1` once every function
	 * was promoted.
	 */
	[[nodiscard]] Tier tier() const {
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		if (const auto& table = state_->functions; table && !table->functions.empty()) {
			bool promoted = true;
			for (const auto& function : table->functions) {
				promoted = promoted && function.tier.load(std::memory_order_relaxed) == Tier::tier1;
			}
			if (promoted) {
				return Tier::tier1;
			}
		}
		return state_->executable ? state_->tier.load(std::memory_order_relaxed) : Tier::interpreted;
	}

	/**
	 * @brief Where the promotion to tier 1 stands, with the error message of a failed one.
	 *
	 * For a module whose functions are promoted one by one: `running` or `queued` while any function is compiled,
	 * `done` once all are promoted (or the module was promoted as a whole), the status of the first function whose
	 * promotion failed, was skipped or cancelled otherwise, and `none` while the functions that were not promoted
	 * are simply not hot. `functionStatus()` has each function.
	 */
	[[nodiscard]] PromotionStatus promotionStatus() const {
		const auto table = functionTable();
		const auto& state = state_->promotionState();
		const std::lock_guard<std::mutex> lock(state.promotionMutex);
		return state.promotionOf(table.get());
	}

	/**
	 * @brief Where the function @p name stands as a unit of tiering (20-function-tiering.md): its tier, its
	 * promotion, the calls counted so far and its specialized variants.
	 *
	 * A module that is promoted only as a whole (a single-tier compile, the policy `eager`) answers with the tier
	 * and the promotion of the module, and so does a function that is promoted with its module (`promote()`, or the
	 * only exported function of a module). Throws `std::invalid_argument` if the module counts its functions and has
	 * none of this name.
	 */
	[[nodiscard]] FunctionStatus functionStatus(const std::string& name) const {
		FunctionStatus status;
		const auto table = functionTable();
		auto* function = table ? table->find(name) : nullptr;
		if (function == nullptr) {
			if (table && !table->functions.empty()) {
				throw std::invalid_argument("the module has no function '" + name + "'");
			}
			status.tier = tier();
			status.promotion = promotionStatus();
			return status;
		}
		status.calls = function->calls.load(std::memory_order_relaxed);
		status.guardFailures = function->guardFailures.load(std::memory_order_relaxed);
		if (const auto code = table->codeOf(*function)) {
			for (const auto& variant : code->variants) {
				status.variants.push_back({variant.constraints});
			}
		}
		{
			std::shared_lock<std::shared_mutex> lock(state_->mutex);
			status.tier = function->tier.load(std::memory_order_relaxed);
			if (status.tier != Tier::tier1 && !state_->executable) {
				status.tier = Tier::interpreted;
			}
		}
		const auto& state = state_->promotionState();
		const std::lock_guard<std::mutex> lock(state.promotionMutex);
		status.promotion = function->promotion;
		if (status.promotion.state == PromotionState::none) {
			status.promotion = state.promotion; // promoted with the module, if at all
		}
		return status;
	}

	/**
	 * @brief The statistics of the tier-1 compiles whose code the function @p name runs: that of its promotion first
	 * (`tiering.function`, `tiering.calls`; or that of the module, if the function was promoted with it), then one
	 * per specialized variant that is installed (`tiering.variant`). Empty while the function runs tier 0, whose
	 * statistics are `getStatistics()`.
	 */
	[[nodiscard]] std::vector<std::shared_ptr<const compiler::CompilationStatistics>>
	functionStatistics(const std::string& name) const {
		std::vector<std::shared_ptr<const compiler::CompilationStatistics>> statistics;
		const auto table = functionTable();
		const auto* function = table ? table->find(name) : nullptr;
		if (function == nullptr) {
			return statistics;
		}
		const auto code = table->codeOf(*function);
		if (code && code->generic) {
			statistics.push_back(code->generic->getCompilationStatistics());
		} else if (function->tier.load(std::memory_order_relaxed) == Tier::tier1) {
			std::shared_lock<std::shared_mutex> lock(state_->mutex);
			if (state_->executable) {
				statistics.push_back(state_->executable->getCompilationStatistics());
			}
		}
		if (code) {
			for (const auto& variant : code->variants) {
				statistics.push_back(variant.executable->getCompilationStatistics());
			}
		}
		return statistics;
	}

	/**
	 * @brief One report of what the engine knows about this module: tiers and their backends, the promotion status,
	 * the functions with their attributes and sizes, the compile statistics, and the parts that are not built yet
	 * (persistability, inlining decisions), which say so. See `ModuleExplanation::toString()` and `toJson()`.
	 *
	 * Reads recorded state only; it never compiles and does not wait for a promotion.
	 */
	[[nodiscard]] ModuleExplanation explain() const;

	/**
	 * @brief Waits until no promotion of this module is queued or running: neither that of the module as a whole
	 * nor that of one of its functions or of a specialized variant.
	 *
	 * Waits for this module only. Returns at once if no promotion is pending (single-tier compile, a module whose
	 * functions are not hot, policy `manual` before `promote()`, or a promotion that ended). Returns false if
	 * @p timeout passed first.
	 */
	bool waitForPromotion(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const {
		const auto table = functionTable();
		const auto& state = state_->promotionState();
		std::unique_lock<std::mutex> lock(state.promotionMutex);
		const auto settled = [&state, &table] {
			return !state.promotionPending(table.get());
		};
		if (timeout == std::chrono::milliseconds::max()) {
			state.promotionChanged.wait(lock, settled);
			return true;
		}
		return state.promotionChanged.wait_for(lock, timeout, settled);
	}

	/**
	 * @brief Requests the promotion of the whole module to tier 1 now, in one compile (`engine.tiered.promotion`).
	 *
	 * Queues one promotion job however many threads call it at once. Returns true if this call queued it, false if
	 * it was requested already, the policy is `eager` (the job was queued by `compile()`), the module has nothing to
	 * promote to, or the engine was destroyed. A no-op after that; the outcome shows in `promotionStatus()`.
	 */
	bool promote() {
		const auto& control = state_->promotionState().promotionControl;
		return control != nullptr && control->promote();
	}

	/**
	 * @brief Requests the promotion of the function @p name alone, without waiting for it to become hot
	 * (20-function-tiering.md). It gets no specialized variants: those are for the arguments of the calls that
	 * make a function hot.
	 *
	 * Returns true if this call queued it; false if it was requested before (by a hot call as well), the module is
	 * promoted only as a whole (the policy `eager`, a single tier), it has no such function, or the engine was
	 * destroyed.
	 */
	bool promote(const std::string& name) {
		const auto table = functionTable();
		const auto* function = table ? table->find(name) : nullptr;
		const auto& control = state_->promotionState().promotionControl;
		return function != nullptr && control != nullptr && control->promoteFunction(function->index);
	}

	/// Get the shared module state (used by NautilusModule for tiered compilation).
	std::shared_ptr<details::ModuleState> getState() const {
		return state_;
	}

private:
	/// The type word of @p T, or 0xFFFFFFFF for a type NIR has no word for (an enum, a user type): such a position is
	/// not checked.
	template <typename T>
	static uint32_t word() {
		if constexpr (std::is_void_v<T> || requires { tracing::TypeResolver<T>::to_type(); }) {
			return details::signatureWordOf<T>();
		} else if constexpr (std::is_enum_v<T>) {
			return word<std::underlying_type_t<T>>(); // an enum crosses the boundary as its integer
		} else {
			return 0xFFFFFFFFu;
		}
	}
	template <typename Signature>
	struct SignatureWords;
	template <typename R, typename... Args>
	struct SignatureWords<R(Args...)> {
		static std::vector<uint32_t> get() {
			return {word<R>(), word<Args>()...};
		}
	};
	template <typename Signature>
	static std::vector<uint32_t> requestedSignature() {
		return SignatureWords<Signature>::get();
	}

	/// The table of the functions that are promoted one by one, or null.
	[[nodiscard]] std::shared_ptr<details::FunctionTable> functionTable() const {
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		return state_->functions;
	}

	std::shared_ptr<details::ModuleState> state_;
};

// ---- modules and linking (docs/plans/nautilus-0.4/13-nir-spec.md §4.4) ---------------------------------------------

namespace details {

/// A function a named module exports: its name and its signature as the type words of the NIR (the result, then the
/// parameters; 13 §4.5.1), and the guarantees it declares for its callers (13 §4.6.2).
struct ExportDeclaration {
	std::string name;
	std::vector<uint32_t> signature;
	FunctionAttributes attributes;
};

/// A function of another module that this module calls, as `NautilusModule::importFunction` declares it.
struct ImportDeclaration {
	std::string module;
	std::string function;
	/// The signature the importer is built against: the type words of the result, then of the parameters.
	std::vector<uint32_t> signature;
	/// What the importer assumes the exporter guarantees; the link fails if the export does not guarantee it.
	FunctionAttributes attributes;
	/// `compiler::captureThrowingCall<R, Args...>` and `compiler::callInExceptionFrame<R, Args...>` for the C++
	/// signature of the import. They bridge the exception propagation of the exporter (whatever tier it is in) to
	/// that of the importer's backend.
	void* captureThunk = nullptr;
	void* frameThunk = nullptr;
};

/// The type word of a traced type at a native boundary (13 §4.5.1).
uint32_t signatureWord(Type type);

template <typename T>
uint32_t signatureWordOf() {
	if constexpr (std::is_void_v<T>) {
		return signatureWord(Type::v);
	} else {
		return signatureWord(nautilus::details::callResultType<T>());
	}
}

/// The declaration of an exported function whose val-typed result is @p R (void or a `val<T>`) and whose parameters
/// have the raw types @p Args.
template <typename R, typename = void>
struct ExportedResult {
	using type = void;
};

template <typename R>
struct ExportedResult<R, std::void_t<typename R::raw_type>> {
	using type = typename R::raw_type;
};

template <typename R, typename... Args>
std::vector<uint32_t> exportSignature() {
	return {signatureWordOf<typename ExportedResult<R>::type>(), signatureWordOf<typename val<Args>::raw_type>()...};
}

template <typename R, typename... Args>
ExportDeclaration makeExportDeclaration(std::string name) {
	return ExportDeclaration {std::move(name), exportSignature<R, Args...>(), {}};
}

/// The declaration of an import of the raw signature @p Signature with its typed exception thunks.
template <typename Signature>
struct ImportBuilder;

template <typename R, typename... Args>
struct ImportBuilder<R(Args...)> {
	static ImportDeclaration declaration(std::string module, std::string function, FunctionAttributes attributes) {
		ImportDeclaration declaration;
		declaration.module = std::move(module);
		declaration.function = std::move(function);
		declaration.signature = {signatureWordOf<R>(), signatureWordOf<Args>()...};
		declaration.attributes = attributes;
		declaration.captureThunk = reinterpret_cast<void*>(&compiler::captureThrowingCall<R, Args...>);
		declaration.frameThunk = reinterpret_cast<void*>(&compiler::callInExceptionFrame<R, Args...>);
		return declaration;
	}
};

/// The NIR guarantee bits of `attributes` and back (13 §4.6.2).
uint32_t attributeBits(const FunctionAttributes& attributes);
FunctionAttributes attributesFromBits(uint32_t bits);

/// Checks `declaration` against the exporter if it is already compiled in the registry (the early check of
/// `importFunction`, 13 §4.4.4) and returns the guarantees of the export, or nothing if the exporter is not compiled
/// yet. Throws link::LinkError on a signature mismatch.
std::optional<FunctionAttributes> checkImport(const std::shared_ptr<link::ModuleRegistry>& registry,
                                              const ImportDeclaration& declaration);

/// The state of the compiled module `module` in the registry (to call it from interpreted code). Throws
/// link::LinkError if there is none.
std::shared_ptr<ModuleState> importedState(const std::shared_ptr<link::ModuleRegistry>& registry,
                                           const std::string& module);

/**
 * @brief The linking of one `NautilusModule::compile()` (13 §4.4.1-§4.4.2).
 *
 * Built -> linked -> compiled: the constructor reserves the module's name in the registry of its engine (a name refers
 * to one module, so a name that is taken fails here, before any work is done); the compilation pipeline calls back into
 * the session after tracing to resolve the imports against the registry and to publish the import slots to the
 * backends; `commit` registers the module's exports once its executable is installed. A session that is destroyed
 * without a commit (the compile failed) gives the name back. The session is current on the thread that compiles.
 */
class LinkSession {
public:
	LinkSession(std::shared_ptr<link::ModuleRegistry> registry, std::string moduleName,
	            std::vector<ExportDeclaration> exports, std::vector<ImportDeclaration> imports);
	~LinkSession();
	LinkSession(const LinkSession&) = delete;
	LinkSession& operator=(const LinkSession&) = delete;

	/// Registers the module as compiled, with `state` as the code importers call. Later promotions of the state point
	/// the import slots of its importers at the new code.
	void commit(const std::shared_ptr<ModuleState>& state);

	/// The session of the compile running on this thread, or null.
	static LinkSession* current() noexcept;

	struct Impl;

private:
	friend struct ::nautilus::link::SessionAccess;
	std::unique_ptr<Impl> impl_;
	LinkSession* previous_ = nullptr;
};

} // namespace details

/**
 * @brief A function of another, compiled module, callable from a traced function: `NautilusModule::importFunction`.
 *
 * Traced, a call is recorded as a call to an imported callee that goes through an import slot (the exporter's current
 * entry point), so the exporter can be promoted to another tier without recompiling the importer. Outside tracing (an
 * engine that interprets) the call runs the exporter's function.
 *
 * @tparam Signature Raw function signature, e.g. uint64_t(uint64_t)
 */
template <typename Signature>
class ImportedFunction;

template <typename R, typename... Args>
class ImportedFunction<R(Args...)> {
	using ValReturnType = std::conditional_t<std::is_void_v<R>, void, val<R>>;

public:
	ImportedFunction(std::shared_ptr<link::ModuleRegistry> registry, std::string module, std::string function,
	                 FunctionAttributes attributes)
	    : registry_(std::move(registry)), module_(std::move(module)), function_(std::move(function)),
	      attributes_(attributes) {
	}

	[[nodiscard]] const std::string& module() const {
		return module_;
	}
	[[nodiscard]] const std::string& function() const {
		return function_;
	}

	ValReturnType operator()(val<Args>... args) const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto references = getArgumentReferences(args...);
			if constexpr (std::is_void_v<R>) {
				tracing::traceImportedCall(module_, function_, Type::v, references, attributes_);
				return;
			} else {
				return nautilus::details::callResult<R>(tracing::traceImportedCall(
				    module_, function_, nautilus::details::callResultType<R>(), references, attributes_));
			}
		}
#endif
		// not tracing: the exporter runs in the interpreter or as compiled code, as any caller would call it
		ModuleFunction<R(Args...)> target(details::importedState(registry_, module_), function_);
		if constexpr (std::is_void_v<R>) {
			target(::nautilus::details::RawValueResolver<Args>::getRawValue(args)...);
		} else {
			return val<R>(target(::nautilus::details::RawValueResolver<Args>::getRawValue(args)...));
		}
	}

private:
	std::shared_ptr<link::ModuleRegistry> registry_;
	std::string module_;
	std::string function_;
	FunctionAttributes attributes_;
};

// Forward-declare for inline definition after NautilusEngine
class NautilusModule;

} // namespace nautilus::engine
