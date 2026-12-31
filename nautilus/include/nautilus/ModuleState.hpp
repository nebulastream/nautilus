
#pragma once

// The tiers and the promotion status of a module, and the state that a CompiledModule and its ModuleFunction handles
// share. Include nautilus/Module.hpp: this header is a part of it.

#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/config.hpp"
#include "nautilus/options.hpp"
#include <any>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::link {
class ModuleRegistry;
struct SessionAccess;
} // namespace nautilus::link

namespace nautilus::persist {
struct Persistence;
} // namespace nautilus::persist

namespace nautilus::engine {

/// The executable a module runs (11-tiered-compilation.md §4.3).
enum class Tier : uint8_t {
	/// No executable: the original callables are invoked directly, until a promotion installs one.
	interpreted,
	/// The fast executable that is compiled before `compile()` returns.
	tier0,
	/// The optimized executable: from a promotion, or the only one of a single-tier compile.
	tier1,
};

/// Where the promotion of a module to tier 1 stands.
enum class PromotionState : uint8_t {
	/// No promotion is under way: the module has none (single-tier), or the policy is `manual` and `promote()` was not
	/// called yet.
	none,
	/// Waiting for a worker of the engine's promotion service.
	queued,
	/// A worker compiles the tier-1 executable.
	running,
	/// The tier-1 executable runs the module (or, if it was ready before tier 0, tier 0 was dropped).
	done,
	/// The tier-1 compile threw; the module stays on tier 0. `PromotionStatus::error` has the message. Not retried,
	/// unless a cache finds the module again (docs/cache-plugin.md).
	failed,
	/// The module was dropped, or the engine shut down, before the promotion finished; nothing was installed.
	cancelled,
	/// The admission cap (`engine.tiered.maxQueuedPromotions`) was reached: the module stays on tier 0,
	/// unless a cache finds it again.
	skipped,
};

/// The result of `CompiledModule::promotionStatus()`.
struct PromotionStatus {
	PromotionState state = PromotionState::none;
	/// The message of the exception of a `failed` promotion; empty otherwise.
	std::string error;
};

/// What a specialized variant of a function relies on for one argument (20-function-tiering.md §5): the argument, as a
/// signed 64-bit integer, lies in [`low`, `high`]. A handle checks it before it calls the variant.
struct ArgumentConstraint {
	uint32_t parameter = 0;
	int64_t low = 0;
	int64_t high = 0;

	/// The variant was compiled with the argument as a constant.
	[[nodiscard]] bool isConstant() const {
		return low == high;
	}
	bool operator==(const ArgumentConstraint&) const = default;
};

/// The constraints of a variant as text: `#0 == 1, #2 in [0, 9]`.
[[nodiscard]] inline std::string toString(const std::vector<ArgumentConstraint>& constraints) {
	std::string text;
	for (const auto& constraint : constraints) {
		text += text.empty() ? "" : ", ";
		text += "#" + std::to_string(constraint.parameter);
		text += constraint.isConstant()
		            ? " == " + std::to_string(constraint.low)
		            : " in [" + std::to_string(constraint.low) + ", " + std::to_string(constraint.high) + "]";
	}
	return text;
}

/// The result of `CompiledModule::functionStatus()`: where one function of a module stands (20-function-tiering.md).
struct FunctionStatus {
	/// The tier of the code a call of the function runs when no specialized variant accepts its arguments.
	Tier tier = Tier::tier0;
	/// The promotion of the function alone; `none` while it is not hot, or if the module is promoted as a whole.
	PromotionStatus promotion;
	/// Calls through handles that were counted: those before the function was promoted.
	uint64_t calls = 0;
	/// The specialized variants that are installed, in the order a handle tries them.
	struct Variant {
		std::vector<ArgumentConstraint> constraints;
	};
	std::vector<Variant> variants;
	/// Calls since the first variant was installed that no variant accepted; they ran the unspecialized code.
	uint64_t guardFailures = 0;
};

namespace details {

/// The part of a module's promotion that the compiler implements: the module asks it to queue the job (`promote()`),
/// and destroying it, with the module's state, cancels the job. Set once by the compiler before `compileModule`
/// returns.
class PromotionControl {
public:
	virtual ~PromotionControl() = default;
	/// Queues the promotion if nobody has yet. Returns true if this call queued it, false if the promotion was
	/// requested before, was skipped, or the engine is gone.
	virtual bool promote() = 0;
	/// The backends of the two tiers, for `CompiledModule::explain()`.
	struct TierBackends {
		std::string tier0;
		std::string tier1;
	};
	[[nodiscard]] virtual TierBackends tierBackends() const = 0;

	/// Queues the promotion of one function (an index in the module's `FunctionTable`) if nobody has yet. Returns true
	/// if this call queued it.
	virtual bool promoteFunction(uint32_t /*function*/) {
		return false;
	}
	/// A handle counted the call that makes the function hot. Called once per function, from the calling thread, so it
	/// only queues work and never throws.
	virtual void functionHot(uint32_t /*function*/) noexcept {
	}
	/// The arguments @p words (one 64-bit word per parameter) missed every variant of the function often enough to be
	/// worth a variant of their own. As `functionHot`.
	virtual void variantHot(uint32_t /*function*/, const uint64_t* /*words*/) noexcept {
	}
};

/// An argument of a call as the 64-bit word that the profile of a function records and a variant's guard tests: the
/// value of an integer, sign-extended if it is signed, and 0 for every type no variant binds.
template <typename T>
constexpr uint64_t argumentWord(const T& argument) noexcept {
	if constexpr (std::is_enum_v<T>) {
		return argumentWord(static_cast<std::underlying_type_t<T>>(argument));
	} else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
		return static_cast<uint64_t>(static_cast<int64_t>(argument));
	} else if constexpr (std::is_integral_v<T>) {
		return static_cast<uint64_t>(argument);
	} else {
		return 0;
	}
}

/// Bit i is set if argument i of a handle with these parameter types has a word to profile.
template <typename... Args>
constexpr uint32_t profiledArguments() noexcept {
	uint32_t mask = 0;
	uint32_t bit = 1;
	((mask |= (std::is_integral_v<Args> || std::is_enum_v<Args>) ? bit : 0u, bit <<= 1), ...);
	return mask;
}

/// The code one function runs at a moment: immutable once published, so a handle that resolved it tests the guards of
/// its variants without a lock. An installation publishes a new one.
struct FunctionCode {
	struct Variant {
		std::vector<ArgumentConstraint> constraints;
		std::shared_ptr<compiler::Executable> executable;

		[[nodiscard]] bool accepts(const uint64_t* words) const noexcept {
			for (const auto& constraint : constraints) {
				const auto value = static_cast<int64_t>(words[constraint.parameter]);
				if (value < constraint.low || value > constraint.high) {
					return false;
				}
			}
			return true;
		}
	};
	/// The promoted, unspecialized code of the function; null while it runs the code of its module.
	std::shared_ptr<compiler::Executable> generic;
	std::vector<Variant> variants;
};

struct FunctionTable;

/**
 * @brief One function of a module as a unit of tiering (20-function-tiering.md §3).
 *
 * The handles of the function count its calls and record its integer arguments here while it runs tier 0. Everything
 * they write is a relaxed atomic: two threads may lose a count or mix two observations, which costs a later promotion
 * or a variant whose guard fails, never a wrong result.
 */
struct FunctionState {
	static constexpr uint32_t MAX_PROFILED = 8;
	static constexpr uint64_t NEVER = ~uint64_t {0};

	std::string name;
	/// The index in the table, which is what the promotion control is asked with.
	uint32_t index = 0;
	/// The index of the function in the NIR module of the unit.
	uint32_t irFunction = 0;
	/// Bit i: parameter i is an integer that a variant may bind. 0 if the engine does not specialize.
	uint32_t specializable = 0;
	/// The width in bits of each such parameter (1 for a bool).
	std::array<uint8_t, MAX_PROFILED> widths {};

	// ---- written by the handles ----
	std::atomic<uint64_t> calls {0};
	/// The count that makes the function hot; NEVER if calls do not promote (policy `manual`).
	std::atomic<uint64_t> hotAt {NEVER};
	/// Set by the call that reached `hotAt`: handles that resolve afterwards do not count any more.
	std::atomic<bool> hot {false};
	struct Parameter {
		/// 0: no call yet, 1: every call had the value `first`, 2: several values.
		std::atomic<uint8_t> seen {0};
		std::atomic<uint64_t> first {0};
		std::atomic<int64_t> low {0};
		std::atomic<int64_t> high {0};

		void record(uint64_t word) noexcept {
			const auto value = static_cast<int64_t>(word);
			const auto state = seen.load(std::memory_order_relaxed);
			if (state == 0) {
				first.store(word, std::memory_order_relaxed);
				low.store(value, std::memory_order_relaxed);
				high.store(value, std::memory_order_relaxed);
				seen.store(1, std::memory_order_relaxed);
				return;
			}
			if (state == 1 && first.load(std::memory_order_relaxed) != word) {
				seen.store(2, std::memory_order_relaxed);
			}
			if (value < low.load(std::memory_order_relaxed)) {
				low.store(value, std::memory_order_relaxed);
			}
			if (value > high.load(std::memory_order_relaxed)) {
				high.store(value, std::memory_order_relaxed);
			}
		}
	};
	std::array<Parameter, MAX_PROFILED> parameters;

	/// Calls that no variant accepted.
	std::atomic<uint64_t> guardFailures {0};
	/// The parameters that the variants of the function bind to constants; 0 once no further variant is made.
	std::atomic<uint32_t> shape {0};
	/// The arguments (a hash over `shape`) of the last calls that missed every variant, and how many in a row.
	std::atomic<uint64_t> candidate {0};
	std::atomic<uint64_t> candidateCalls {0};
	std::atomic<bool> candidateRequested {false};
	/// How many calls in a row with the same arguments make a variant for them worth compiling.
	std::atomic<uint64_t> variantAt {NEVER};

	// ---- written by the engine ----
	/// Set when the promotion of the function was queued, by a hot call or by `promote(name)`.
	std::atomic<bool> submitted {false};
	std::atomic<Tier> tier {Tier::tier0};
	/// Guarded by `FunctionTable::mutex`. Null while the function runs the code of its module.
	std::shared_ptr<const FunctionCode> code;
	/// Guarded by the `promotionMutex` of the module state that owns the table.
	PromotionStatus promotion;
	/// Variants whose compile is queued or running; guarded like `promotion`.
	uint32_t pendingVariants = 0;

	/// Whether a handle that resolves now counts the calls.
	[[nodiscard]] bool counts() const noexcept {
		return hotAt.load(std::memory_order_relaxed) != NEVER && !hot.load(std::memory_order_relaxed);
	}

	/// One call through a handle: counts it and records the arguments named by @p mask. True for the call that makes
	/// the function hot.
	[[nodiscard]] bool enter(const uint64_t* words, uint32_t mask) noexcept {
		const uint64_t count = calls.load(std::memory_order_relaxed) + 1;
		calls.store(count, std::memory_order_relaxed);
		for (; mask != 0; mask &= mask - 1) {
			const auto parameter = static_cast<uint32_t>(std::countr_zero(mask));
			parameters[parameter].record(words[parameter]);
		}
		return count >= hotAt.load(std::memory_order_relaxed) && !hot.load(std::memory_order_relaxed) &&
		       !hot.exchange(true, std::memory_order_acq_rel);
	}

	/// A call that no variant accepted. True if its arguments came often enough in a row for a variant of their own.
	[[nodiscard]] bool miss(const uint64_t* words) noexcept {
		guardFailures.store(guardFailures.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
		const uint32_t bound = shape.load(std::memory_order_relaxed);
		if (bound == 0 || candidateRequested.load(std::memory_order_relaxed)) {
			return false;
		}
		uint64_t key = 0x9E3779B97F4A7C15ull;
		for (uint32_t mask = bound; mask != 0; mask &= mask - 1) {
			key = (key ^ words[std::countr_zero(mask)]) * 0x100000001B3ull;
		}
		if (candidate.load(std::memory_order_relaxed) != key) {
			candidate.store(key, std::memory_order_relaxed);
			candidateCalls.store(1, std::memory_order_relaxed);
			return variantAt.load(std::memory_order_relaxed) <= 1 &&
			       !candidateRequested.exchange(true, std::memory_order_acq_rel);
		}
		const uint64_t count = candidateCalls.load(std::memory_order_relaxed) + 1;
		candidateCalls.store(count, std::memory_order_relaxed);
		return count >= variantAt.load(std::memory_order_relaxed) &&
		       !candidateRequested.exchange(true, std::memory_order_acq_rel);
	}
};

struct ModuleState;

/**
 * @brief The functions of a module that are promoted one by one (20-function-tiering.md §3).
 *
 * Made by the compiler for a two-tier module whose policy is not `eager`, before the module is returned; the modules
 * that a cache lets share the code share the table. The functions never move.
 *
 * Locking: `mutex` guards the `code` of every function and nothing else; it is a leaf, taken with or without the
 * mutex of a module state and never while taking another lock.
 */
struct FunctionTable {
	/// The state whose promotion control compiles the functions and whose `promotionMutex` guards their status. It
	/// outlives the table's users: a handle holds its state, and a state that shares the table holds the owner.
	ModuleState* owner = nullptr;
	std::deque<FunctionState> functions;
	/// How many variants a function may have.
	uint32_t maxVariants = 0;
	mutable std::mutex mutex;

	[[nodiscard]] FunctionState* find(std::string_view name) noexcept {
		for (auto& function : functions) {
			if (function.name == name) {
				return &function;
			}
		}
		return nullptr;
	}

	[[nodiscard]] std::shared_ptr<const FunctionCode> codeOf(const FunctionState& function) const {
		const std::lock_guard<std::mutex> lock(mutex);
		return function.code;
	}

	/// Publishes @p executable as the promoted code of @p function or, with @p variant, as a specialized variant of
	/// it. The caller bumps the version of the owner afterwards, which makes the handles resolve again.
	void install(FunctionState& function, std::shared_ptr<compiler::Executable> executable,
	             const std::vector<ArgumentConstraint>* variant) {
		std::shared_ptr<const FunctionCode> superseded;
		{
			const std::lock_guard<std::mutex> lock(mutex);
			auto next =
			    function.code ? std::make_shared<FunctionCode>(*function.code) : std::make_shared<FunctionCode>();
			if (variant == nullptr) {
				next->generic = std::move(executable);
				function.tier.store(Tier::tier1, std::memory_order_relaxed);
			} else if (next->variants.size() < maxVariants) {
				next->variants.push_back({*variant, std::move(executable)});
			}
			const bool full = next->variants.size() >= maxVariants;
			superseded = std::exchange(function.code, std::move(next));
			if (variant != nullptr) {
				// the next arguments that keep missing get the next variant, unless there is no room for one
				function.candidate.store(0, std::memory_order_relaxed);
				function.candidateCalls.store(0, std::memory_order_relaxed);
				if (full) {
					function.shape.store(0, std::memory_order_relaxed);
				}
				function.candidateRequested.store(false, std::memory_order_release);
			}
		}
	}

	/// The module as a whole was promoted: every function runs its code now, and nothing is counted any more. A
	/// function keeps its variants, which are tier-1 code for some of its calls as before. Returns what the functions
	/// ran until now, for the caller to release outside its locks.
	[[nodiscard]] std::vector<std::shared_ptr<const FunctionCode>> promoted() {
		std::vector<std::shared_ptr<const FunctionCode>> superseded;
		const std::lock_guard<std::mutex> lock(mutex);
		for (auto& function : functions) {
			if (function.code && function.code->generic) {
				std::shared_ptr<const FunctionCode> next;
				if (!function.code->variants.empty()) {
					auto variants = std::make_shared<FunctionCode>();
					variants->variants = function.code->variants;
					next = std::move(variants);
				}
				superseded.push_back(std::exchange(function.code, std::move(next)));
			}
			function.tier.store(Tier::tier1, std::memory_order_relaxed);
			function.hot.store(true, std::memory_order_relaxed);
			function.submitted.store(true, std::memory_order_relaxed);
		}
		return superseded;
	}

	/// The promoted code of the function named @p name, or null if it runs the code of its module.
	[[nodiscard]] std::shared_ptr<compiler::Executable> genericOf(std::string_view name) {
		const std::lock_guard<std::mutex> lock(mutex);
		for (const auto& function : functions) {
			if (function.name == name) {
				return function.code ? function.code->generic : nullptr;
			}
		}
		return nullptr;
	}

	/// Called by a handle, outside every lock.
	inline void hot(const FunctionState& function) const noexcept;
	inline void variantHot(const FunctionState& function, const uint64_t* words) const noexcept;
};

/**
 * @brief The version counter of a ModuleState, with a notification when the executable changes.
 *
 * Every path that installs an executable (CompiledModule::setExecutable, the tier-1 promotion) bumps the version after
 * it has stored the executable, while holding the state's mutex exclusively. That makes the bump the single point where
 * the module registry (docs/plans/nautilus-0.4/13-nir-spec.md §4.4.2) learns that importers must be pointed at new
 * code: it registers an observer on the state, and fetch_add calls it.
 */
class ModuleVersion {
public:
	explicit ModuleVersion(ModuleState& owner) noexcept : owner_(owner) {
	}

	uint64_t load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
		return value_.load(order);
	}

	/// Increments the version, then calls the owner's install observers. The caller holds the state's mutex
	/// exclusively: an observer reads `ModuleState::executable` directly and must not lock the mutex.
	inline uint64_t fetch_add(uint64_t delta, std::memory_order order = std::memory_order_seq_cst);

private:
	std::atomic<uint64_t> value_ {0};
	ModuleState& owner_;
};

/**
 * @brief Shared mutable state backing a CompiledModule and all its ModuleFunction handles.
 *
 * Holds the current executable (may be null for interpreted mode) and the interpreted
 * function map. A monotonically increasing version counter allows ModuleFunction handles
 * to detect when they need to re-resolve their cached implementation.
 *
 * Thread-safety: a shared_mutex protects the executable pointer. The version counter
 * is atomic so the fast path (version check in operator()) requires no lock.
 */
struct ModuleState {
	/// The module's membership in its engine's module registry and the exporters it is linked to (a
	/// link::ModuleHandle, type-erased). Declared first so that it is destroyed last: the module's code goes before the
	/// modules it calls.
	std::shared_ptr<void> link;
	/// What `saveModule` and `explain()` read of the compile: the NIR the module was compiled from and the result of
	/// the eligibility scan. Null for a module without NIR (an interpreted module). Set once, before
	/// the module is returned.
	std::shared_ptr<const persist::Persistence> persistence;
	/// The options the module was compiled with, for `saveArtifact`. Set together with `persistence`.
	std::shared_ptr<const ModuleOptions> compileOptions;
	/// Set for a module loaded from an image: checks the signature a caller requests with `getFunction<Signature>`
	/// against the image's (width and extension kind of the result and of every parameter, 07 §2). Throws on a
	/// mismatch.
	std::function<void(const std::string& function, const std::vector<uint32_t>& requested)> signatureCheck;
	std::shared_ptr<compiler::Executable> executable;
	std::unordered_map<std::string, std::any> interpretedFunctions;
	/// `tracing.shortCircuit` of the module, for its interpreted functions. Set before the module is returned.
	bool shortCircuitInterpreted = false;
	ModuleVersion version {*this};
	mutable std::shared_mutex mutex;
	/// Called by ModuleVersion::fetch_add; added and read with the mutex held exclusively.
	std::vector<std::function<void(ModuleState&)>> installObservers;

	/// Set for a module that a cache lets share the code of an equal module (08-caching.md, L0): the state that owns
	/// the promotion. This state has the executable of that one, and follows it when the promotion installs another.
	std::shared_ptr<ModuleState> sharedWith;
	/// The states that share this one, for the promotion; written and read with the mutex held exclusively.
	std::vector<std::weak_ptr<ModuleState>> sharers;
	/// What `CompiledModule::getStatistics` returns instead of the executable's statistics, if set: those of a module
	/// that was not compiled but found in a cache. Guarded by `mutex`.
	std::shared_ptr<const compiler::CompilationStatistics> cacheStatistics;

	/// The state whose promotion fields hold for this module.
	[[nodiscard]] ModuleState& promotionState() {
		return sharedWith ? *sharedWith : *this;
	}

	/// The functions of the module as units of tiering (20-function-tiering.md), or null if the module is promoted
	/// only as a whole (a single-tier compile, the policy `eager`). Read and written with `mutex` held.
	std::shared_ptr<FunctionTable> functions;

	/// The code that a call of @p function from other compiled code runs: its promoted code, or that of the module.
	/// The caller holds `mutex`.
	[[nodiscard]] std::shared_ptr<compiler::Executable> executableOf(std::string_view function) const {
		if (functions) {
			if (auto promoted = functions->genericOf(function)) {
				return promoted;
			}
		}
		return executable;
	}

	/// The tier of `executable`; written under `mutex` together with it. A module with an executable and no
	/// promotion runs its only tier, hence the default.
	std::atomic<Tier> tier {Tier::tier1};

	/// The promotion status and the signal for the waiters of `CompiledModule::waitForPromotion`. Separate from
	/// `mutex` so that a waiter never holds up a call that re-resolves.
	mutable std::mutex promotionMutex;
	mutable std::condition_variable promotionChanged;
	PromotionStatus promotion; // guarded by promotionMutex

	/// Declared last: destroyed first, so a cancelled job never sees a half-destroyed state.
	std::unique_ptr<PromotionControl> promotionControl;

	/// Stores the executable and its tier in a state that no handle and no other thread knows yet, or that nobody
	/// has resolved against (its version is 0 and the caller holds `mutex`). Nobody is told: there is nobody to tell.
	void setInitialExecutable(std::shared_ptr<compiler::Executable> code, Tier codeTier) {
		executable = std::move(code);
		tier.store(codeTier, std::memory_order_relaxed);
	}

	/// Replaces the executable of a state that is in use and returns the one it had. The caller holds `mutex`
	/// exclusively. The version is bumped after the executable is stored, which tells the handles and the install
	/// observers (see `ModuleVersion`). The caller frees the returned executable after it has released the lock:
	/// that can take a while.
	[[nodiscard]] std::shared_ptr<compiler::Executable> installExecutable(std::shared_ptr<compiler::Executable> code,
	                                                                      Tier codeTier) {
		auto superseded = std::exchange(executable, std::move(code));
		tier.store(codeTier, std::memory_order_relaxed);
		version.fetch_add(1, std::memory_order_release);
		return superseded;
	}

	/// Publishes a new promotion status and wakes the waiters.
	void setPromotion(PromotionState state, std::string error = {}) {
		{
			const std::lock_guard<std::mutex> lock(promotionMutex);
			promotion.state = state;
			promotion.error = std::move(error);
		}
		promotionChanged.notify_all();
	}

	/// Publishes the status of the promotion of @p function, a function of the table this state owns.
	void setFunctionPromotion(FunctionState& function, PromotionState state, std::string error = {}) {
		{
			const std::lock_guard<std::mutex> lock(promotionMutex);
			function.promotion.state = state;
			function.promotion.error = std::move(error);
		}
		promotionChanged.notify_all();
	}

	/// Counts a variant of @p function whose compile was queued (@p delta 1) or has ended (-1).
	void countPendingVariant(FunctionState& function, int delta) {
		{
			const std::lock_guard<std::mutex> lock(promotionMutex);
			function.pendingVariants += static_cast<uint32_t>(delta);
		}
		promotionChanged.notify_all();
	}

	/// Whether a promotion of the module or of one of the functions in @p table (null: none) is queued or running.
	/// The caller holds `promotionMutex`.
	[[nodiscard]] bool promotionPending(const FunctionTable* table) const {
		const auto pending = [](PromotionState state) {
			return state == PromotionState::queued || state == PromotionState::running;
		};
		if (pending(promotion.state)) {
			return true;
		}
		if (table != nullptr) {
			for (const auto& function : table->functions) {
				if (pending(function.promotion.state) || function.pendingVariants != 0) {
					return true;
				}
			}
		}
		return false;
	}

	/// The status of the module as a whole: that of its own promotion, or what the promotions of the functions in
	/// @p table add up to. The caller holds `promotionMutex`.
	[[nodiscard]] PromotionStatus promotionOf(const FunctionTable* table) const {
		if (table == nullptr || table->functions.empty() || promotion.state == PromotionState::queued ||
		    promotion.state == PromotionState::running) {
			return promotion;
		}
		// a function that is compiled makes the module busy; otherwise the module's own promotion counts if it
		// came about, and else the functions: all promoted, or the first that is not and has a reason
		const PromotionStatus* queued = nullptr;
		const PromotionStatus* unsettled = nullptr;
		bool allDone = true;
		for (const auto& function : table->functions) {
			const auto state = function.promotion.state;
			if (state == PromotionState::running) {
				return function.promotion;
			}
			if (state == PromotionState::queued || function.pendingVariants != 0) {
				queued = queued == nullptr ? &function.promotion : queued;
			}
			allDone = allDone && state == PromotionState::done;
			if (unsettled == nullptr && state != PromotionState::done && state != PromotionState::none &&
			    state != PromotionState::queued) {
				unsettled = &function.promotion;
			}
		}
		if (queued != nullptr) {
			return {PromotionState::queued, {}};
		}
		if (promotion.state != PromotionState::none) {
			return promotion;
		}
		if (allDone) {
			return {PromotionState::done, {}};
		}
		return unsettled != nullptr ? *unsettled : PromotionStatus {};
	}
};

void FunctionTable::hot(const FunctionState& function) const noexcept {
	if (owner != nullptr && owner->promotionControl != nullptr) {
		owner->promotionControl->functionHot(function.index);
	}
}

void FunctionTable::variantHot(const FunctionState& function, const uint64_t* words) const noexcept {
	if (owner != nullptr && owner->promotionControl != nullptr) {
		owner->promotionControl->variantHot(function.index, words);
	}
}

uint64_t ModuleVersion::fetch_add(uint64_t delta, std::memory_order order) {
	const auto previous = value_.fetch_add(delta, order);
	for (auto& observer : owner_.installObservers) {
		observer(owner_);
	}
	return previous;
}

} // namespace details

} // namespace nautilus::engine
