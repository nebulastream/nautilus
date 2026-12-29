
#pragma once

// The tiers and the promotion status of a module, and the state that a CompiledModule and its ModuleFunction handles
// share. Include nautilus/Module.hpp: this header is a part of it.

#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/config.hpp"
#include "nautilus/options.hpp"
#include <any>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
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
};

struct ModuleState;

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
};

uint64_t ModuleVersion::fetch_add(uint64_t delta, std::memory_order order) {
	const auto previous = value_.fetch_add(delta, order);
	for (auto& observer : owner_.installObservers) {
		observer(owner_);
	}
	return previous;
}

} // namespace details

} // namespace nautilus::engine
