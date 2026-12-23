#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/specialization/profile.hpp"
#include "nautilus/specialization/speculation.hpp"
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <source_location>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus {

struct SpecializationOptions {
	/// Calls of the profiling version before the first specialization.
	uint64_t warmupCalls = 1000;
	/// Failed guards of a specialized version before it is replaced. Below it the generic part of the version runs,
	/// which is correct and only slower.
	uint64_t deoptimizationThreshold = 16;
	/// Specialized versions before the function is compiled without speculation for good.
	uint32_t maxSpecializations = 8;
	/// Whether calls specialize the function: the call that crosses a threshold compiles, the calls of other threads go
	/// on with the version there is. If false, only `specialize()` does.
	bool automatic = true;
};

/// A function that specializes itself. It is compiled to record its profiles, compiled again for what they saw once it
/// is warm, and again when the guards of that version fail too often:
///
///     profiling --warm--> specialized --guards fail--> specialized for more --...--> generic
///
/// A call never returns something else because of the version it runs, and a running call is never interrupted: a
/// version is replaced for the calls that follow. The engine, the profiles and everything else the function captures by
/// address must outlive it. Calls are safe from any thread. All versions stay alive until the function is destroyed (at
/// most `maxSpecializations` + 2).
///
/// The function is traced once per version, so its body must be repeatable, and it is wrapped in a `SpeculationScope`.
/// Functions it calls through `NautilusFunction` are specialized with it but have no scope of their own: open one in
/// them.
template <typename Signature>
class SpecializedFunction;

template <typename R, typename... Args>
class SpecializedFunction<R(Args...)> {
public:
	using ValResult = std::conditional_t<std::is_void_v<R>, void, val<R>>;
	using Function = std::function<ValResult(val<Args>...)>;

	SpecializedFunction(const engine::NautilusEngine& engine, Function function, SpecializationOptions options = {},
	                    std::source_location location = std::source_location::current())
	    : engine_(engine), function_(std::move(function)), options_(options), location_(location) {
#ifdef ENABLE_TRACING
		const bool specializes = engine.isCompiled();
#else
		const bool specializes = false; // every call runs the C++ function: there is nothing to compile
#endif
		install(specializes ? SpecializationMode::Profile : SpecializationMode::Generic);
	}
	SpecializedFunction(const SpecializedFunction&) = delete;
	SpecializedFunction& operator=(const SpecializedFunction&) = delete;

	R operator()(Args... args) {
		Version* version = current_.load(std::memory_order_acquire);
		if (version->mode != SpecializationMode::Generic && options_.automatic && isDue(*version)) [[unlikely]] {
			version = replace(version);
		}
		return version->function(std::forward<Args>(args)...);
	}

	/// Compiles the function for what the profiles have seen so far and returns when that version is installed. For an
	/// embedder that specializes on a thread of its own (`SpecializationOptions::automatic` = false). Throws what the
	/// compilation throws; the function keeps its version then. Does nothing for an engine that does not compile.
	void specialize() {
		const std::lock_guard<std::mutex> lock(mutex_);
		if (current_.load(std::memory_order_relaxed)->mode != SpecializationMode::Generic) {
			install(nextMode());
		}
	}

	/// What the version that calls run now was compiled for.
	[[nodiscard]] SpecializationMode mode() const {
		return current_.load(std::memory_order_acquire)->mode;
	}
	/// The number of times the function was compiled for its profiles.
	[[nodiscard]] uint32_t specializations() const {
		return specializations_.load(std::memory_order_relaxed);
	}
	/// Failed guards, over all versions.
	[[nodiscard]] uint64_t deoptimizations() const {
		const std::lock_guard<std::mutex> lock(mutex_);
		uint64_t sum = 0;
		for (const auto& version : versions_) {
			sum += version->deoptimizations->count.load(std::memory_order_relaxed);
		}
		return sum;
	}
	/// What the last automatic specialization failed with, or null. The function then keeps its version for good.
	[[nodiscard]] std::exception_ptr lastError() const {
		const std::lock_guard<std::mutex> lock(mutex_);
		return error_;
	}
	/// The statistics of the version that calls run now; null if it is interpreted.
	[[nodiscard]] std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const {
		return current_.load(std::memory_order_acquire)->module.getStatistics();
	}

private:
	struct Version {
		Version(SpecializationMode mode, std::unique_ptr<Deoptimizations> counter, engine::CompiledModule compiled)
		    : mode(mode), deoptimizations(std::move(counter)), module(std::move(compiled)),
		      function(module.template getFunction<R(Args...)>("execute")) {
		}
		SpecializationMode mode;
		std::atomic<uint64_t> calls {0}; // counted while profiling
		std::unique_ptr<Deoptimizations> deoptimizations;
		engine::CompiledModule module;
		engine::ModuleFunction<R(Args...)> function;
	};

	bool isDue(Version& version) const {
		if (stalled_.load(std::memory_order_relaxed)) {
			return false;
		}
		if (version.mode == SpecializationMode::Profile) {
			// the call that is about to run is not recorded yet
			return version.calls.fetch_add(1, std::memory_order_relaxed) >= options_.warmupCalls;
		}
		return version.deoptimizations->count.load(std::memory_order_relaxed) >= options_.deoptimizationThreshold;
	}

	SpecializationMode nextMode() const {
		return specializations_.load(std::memory_order_relaxed) < options_.maxSpecializations
		           ? SpecializationMode::Speculate
		           : SpecializationMode::Generic;
	}

	/// The version to run instead of `version`, which is due: a new one, or `version` itself if another thread is
	/// already compiling or the compilation fails.
	Version* replace(Version* version) {
		const std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
		if (lock.owns_lock() && current_.load(std::memory_order_relaxed) == version) {
			try {
				install(nextMode());
			} catch (...) {
				// the call has a version that works; do not compile again on every call
				error_ = std::current_exception();
				stalled_.store(true, std::memory_order_relaxed);
			}
		}
		return current_.load(std::memory_order_acquire);
	}

	void install(SpecializationMode mode) {
		auto module = engine_.createModule();
		Function body = [function = function_](val<Args>... args) -> ValResult {
			const SpeculationScope scope;
			return function(std::move(args)...);
		};
		module.registerFunction("execute", std::move(body), location_);
		// the counter exists before the code that refers to it by address
		auto deoptimizations = std::make_unique<Deoptimizations>();
		const SpecializationContext context(mode, deoptimizations.get());
		versions_.push_back(std::make_unique<Version>(mode, std::move(deoptimizations), module.compile()));
		if (mode == SpecializationMode::Speculate) {
			specializations_.fetch_add(1, std::memory_order_relaxed);
		}
		current_.store(versions_.back().get(), std::memory_order_release);
	}

	const engine::NautilusEngine& engine_;
	const Function function_;
	const SpecializationOptions options_;
	const std::source_location location_;
	std::atomic<Version*> current_ {nullptr};
	std::atomic<uint32_t> specializations_ {0};
	std::atomic<bool> stalled_ {false};
	mutable std::mutex mutex_; // compiling and installing; guards what follows
	std::vector<std::unique_ptr<Version>> versions_;
	std::exception_ptr error_;
};

namespace details {

template <typename F>
struct SpecializedSignature;
template <typename... Args>
struct SpecializedSignature<std::function<void(val<Args>...)>> {
	using type = void(Args...);
};
template <typename R, typename... Args>
struct SpecializedSignature<std::function<val<R>(val<Args>...)>> {
	using type = R(Args...);
};

} // namespace details

/// `auto f = makeSpecialized(engine, kernel);` for a function or a lambda over `val`s.
template <typename F>
auto makeSpecialized(const engine::NautilusEngine& engine, F&& function, SpecializationOptions options = {},
                     std::source_location location = std::source_location::current()) {
	using Function = decltype(std::function(std::forward<F>(function)));
	return SpecializedFunction<typename details::SpecializedSignature<Function>::type>(
	    engine, std::forward<F>(function), options, location);
}

} // namespace nautilus
