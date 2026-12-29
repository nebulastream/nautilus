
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

	/// One resolved implementation, keyed by the executable it dispatches into
	/// (null for interpreted mode). The functor captures a shared_ptr to that
	/// executable, so the key's address cannot be reused by another executable
	/// while the entry exists.
	struct Entry {
		const compiler::Executable* executable;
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
		const compiler::Executable* key = state_->executable.get();
		const ImplType* reused = nullptr;
		for (const auto& entry : cache_->entries) {
			if (entry.executable == key) {
				reused = entry.impl.get();
				break;
			}
		}
		if (reused != nullptr) {
			cache_->current.store(reused, std::memory_order_release);
		} else {
			cache_->entries.push_back({key, makeImpl()});
			cache_->current.store(cache_->entries.back().impl.get(), std::memory_order_release);
		}
		cache_->version.store(state_->version.load(std::memory_order_relaxed), std::memory_order_release);
	}

	/// Builds the implementation for the module's current executable (or its
	/// interpreted function). Caller holds cache_->mutex and a shared lock on
	/// state_->mutex.
	std::unique_ptr<const ImplType> makeImpl() const {
		std::unique_ptr<const ImplType> impl;
		if (state_->executable) {
			// Take our own reference to the executable so it outlives a concurrent
			// swap: the impl published below captures it, keeping the executable (and its
			// JIT'd code) alive for as long as this cached impl is reachable, even
			// after ModuleState::executable itself has moved on to a newer tier.
			// The version check in operator() is unlocked and happens *before* the
			// call, so ownership has to be held across the call itself, not just
			// checked ahead of it (see issue #449).
			std::shared_ptr<compiler::Executable> executable = state_->executable;
			// A NativeUnwind backend (MLIR), or a captured-host-rethrow function
			// with no exceptional call sites of its own, can be called through
			// the raw function pointer: neither ever touches the ExceptionFrame
			// machinery. Everything else must go through the Invocable wrapper
			// so the frame is pushed/rethrown around the call.
			if (executable->hasInvocableFunctionPtr() &&
			    executable->getExceptionPropagationMode(name_) == compiler::ExceptionPropagationMode::NativeUnwind) {
				auto* fptr = reinterpret_cast<R (*)(compiler::generated_code_argument_t<Args>...)>(
				    executable->getInvocableFunctionPtr(name_));
				// See NAUTILUS_NO_SANITIZE_FUNCTION in Executable.hpp: fptr is a JIT
				// entry point with no UBSan type-hash prologue, so the indirect call
				// through it must be exempted from -fsanitize=function.
				impl = std::make_unique<const ImplType>(
				    [executable, fptr](Args... args) NAUTILUS_NO_SANITIZE_FUNCTION -> R {
					    return fptr(static_cast<compiler::generated_code_argument_t<Args>>(args)...);
				    });
			} else {
				auto invocable = std::make_shared<compiler::Executable::Invocable<R, Args...>>(
				    executable->getInvocableMember<R, Args...>(name_));
				impl = std::make_unique<const ImplType>(
				    [executable, invocable](Args... args) -> R { return (*invocable)(std::forward<Args>(args)...); });
			}
		} else {
			try {
				auto typedFunc = std::any_cast<ValFuncType>(state_->interpretedFunctions.at(name_));
				impl = std::make_unique<const ImplType>([typedFunc = std::move(typedFunc)](Args... args) -> R {
					if constexpr (std::is_void_v<R>) {
						nautilus::details::callAsFunction([&]() { typedFunc(make_value(args)...); });
					} else {
						auto result =
						    nautilus::details::callAsFunction([&]() { return typedFunc(make_value(args)...); });
						return static_cast<R>(
						    nautilus::details::RawValueResolver<typename ValReturnType::raw_type>::getRawValue(result));
					}
				});
			} catch (const std::bad_any_cast&) {
				throw std::runtime_error("ModuleFunction type mismatch for '" + name_ + "'");
			}
		}
		return impl;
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
		return state_->installExecutable(nullptr, state_->tier.load(std::memory_order_relaxed));
	}

	/**
	 * @brief The tier that runs the module now (11-tiered-compilation.md §4.3).
	 *
	 * `interpreted` while the module has no executable, `tier0` after the fast compile, `tier1` once a promotion
	 * installed the optimized executable (or from the start, for a single-tier compile).
	 */
	[[nodiscard]] Tier tier() const {
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		return state_->executable ? state_->tier.load(std::memory_order_relaxed) : Tier::interpreted;
	}

	/// Where the promotion to tier 1 stands, with the error message of a failed one.
	[[nodiscard]] PromotionStatus promotionStatus() const {
		const auto& state = state_->promotionState();
		const std::lock_guard<std::mutex> lock(state.promotionMutex);
		return state.promotion;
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
	 * @brief Waits until this module's promotion is no longer queued or running.
	 *
	 * Waits for this module only. Returns at once if no promotion is pending (single-tier compile, policy `manual`
	 * before `promote()`, or a promotion that ended). Returns false if @p timeout passed first.
	 */
	bool waitForPromotion(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const {
		const auto& state = state_->promotionState();
		std::unique_lock<std::mutex> lock(state.promotionMutex);
		const auto settled = [&state] {
			return state.promotion.state != PromotionState::queued && state.promotion.state != PromotionState::running;
		};
		if (timeout == std::chrono::milliseconds::max()) {
			state.promotionChanged.wait(lock, settled);
			return true;
		}
		return state.promotionChanged.wait_for(lock, timeout, settled);
	}

	/**
	 * @brief Requests the promotion to tier 1 now (policy `manual`, `engine.tiered.promotion`).
	 *
	 * Queues one promotion job however many threads call it at once. Returns true if this call queued it, false if
	 * it was requested already, the policy is `eager` (the job was queued by `compile()`), the module has nothing to
	 * promote to, or the engine was destroyed. A no-op after that; the outcome shows in `promotionStatus()`.
	 */
	bool promote() {
		const auto& control = state_->promotionState().promotionControl;
		return control != nullptr && control->promote();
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
