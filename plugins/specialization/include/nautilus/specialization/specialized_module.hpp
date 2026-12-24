#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/specialization/profile.hpp"
#include "nautilus/specialization/speculation.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace nautilus {

/// Runs the compilations of specialized code. Derive from it to run them on the thread pool of the application.
class SpecializationExecutor {
public:
	virtual ~SpecializationExecutor() = default;
	/// Runs `task` once, from any thread, now or later. A task does not throw. An executor that throws here has not
	/// taken the task: the specialization is tried again later.
	virtual void execute(std::function<void()> task) = 0;

	/// `threads` threads of a low priority, started with the first task.
	static std::shared_ptr<SpecializationExecutor> create(size_t threads);
	/// The executor of every function that names none: one thread for the process, which ends when the last specialized
	/// function is gone.
	static std::shared_ptr<SpecializationExecutor> shared();
};

/// A compilation of a specialized function or module has ended.
struct SpecializationEvent {
	/// `SpecializationOptions::name`
	std::string_view name;
	/// What it was compiled for.
	SpecializationMode mode;
	std::chrono::nanoseconds duration;
	/// The message of the failure; empty if the version is installed.
	std::string_view error;
	/// Of a failure: whether nothing is tried again and the function stays with the version it has.
	bool final = false;
};

/// The options an engine sets (`specialization.*` in docs/options.md, also through `NAUTILUS_OPTIONS`) win over the
/// values here, so that a deployment can be tuned, or specialization switched off, without a new build.
struct SpecializationOptions {
	/// Calls of the profiling version before the first specialization.
	uint64_t warmupCalls = 1000;
	/// Failed guards of a specialized version before it is replaced. Below it the generic part of the version runs,
	/// which is correct and only slower.
	uint64_t deoptimizationThreshold = 16;
	/// Specialized versions before the function is compiled without speculation for good.
	uint32_t maxSpecializations = 8;
	/// Failed compilations in a row, each after twice the calls or failed guards of the one before, until the function
	/// is compiled without speculation instead. If that fails too, it stays as it is.
	uint32_t maxFailures = 3;
	/// Whether calls specialize the function. If false, only `specialize()` does.
	bool automatic = true;
	/// Whether an automatic specialization compiles on the `executor`, while all calls go on with the version there is.
	/// If false, the call that crosses the threshold compiles, and pays for it. The function is traced where it is
	/// compiled: with `true`, the native state it reads while tracing must be safe to read from another thread.
	bool background = true;
	/// If false, the function is compiled once, without profiles and without speculation.
	bool enabled = true;
	/// Names the function in logs, events and the status; the place where it is created if empty.
	std::string name = {};
	/// Called after every compilation, on the thread that compiled; it must not destroy or specialize the function.
	std::function<void(const SpecializationEvent&)> listener = {};
	/// Null for `SpecializationExecutor::shared()`.
	std::shared_ptr<SpecializationExecutor> executor = {};
};

/// A snapshot of what a specialized function or module is doing.
struct SpecializationStatus {
	std::string name;
	/// What the version that calls run now was compiled for, and what it relies on.
	SpecializationMode mode = SpecializationMode::Generic;
	std::vector<Speculation> speculations;
	/// Versions compiled for the profiles so far.
	uint32_t specializations = 0;
	/// Failed guards over all versions, and the guard that failed last.
	uint64_t deoptimizations = 0;
	std::optional<Speculation> lastFailedGuard;
	/// Failed compilations, and the message of the last one.
	uint32_t failures = 0;
	std::string lastError;
	/// A compilation is queued or running.
	bool pending = false;
	/// Compilations failed so often that none is tried again.
	bool gaveUp = false;
	/// Versions in memory: the one that runs and the replaced ones (`releaseReplacedVersions`).
	size_t versions = 0;
	/// Time spent compiling, over all versions.
	std::chrono::nanoseconds compileTime {0};

	/// Several lines of text, for a log.
	[[nodiscard]] std::string toString() const;
};

template <typename Signature>
class SpecializedModuleFunction;

/// A module that specializes itself. Its functions are compiled to record their profiles, compiled again for what they
/// saw once the module is warm, and again when the guards of that version fail too often:
///
///     profiling --warm--> specialized --guards fail--> specialized for more --...--> generic
///
/// A call never returns something else because of the version it runs, and a running call is never interrupted: a
/// version is replaced for the calls that follow. The functions share the versions and the counters of their calls.
/// The engine, the profiles and everything else the functions capture by address must outlive the module. Calls are
/// safe from any thread, and so is everything else unless it says otherwise.
///
///     SpecializedModule module(engine);
///     module.registerFunction<val<int64_t>(val<int64_t>)>("next", [&](val<int64_t> x) { ... });
///     module.compile();
///     auto next = module.getFunction<int64_t(int64_t)>("next");
///
/// A function is traced once per version, so its body must be repeatable, and it is wrapped in a `SpeculationScope`.
/// Functions it calls through `NautilusFunction` are specialized with it but have no scope of their own: open one in
/// them.
class SpecializedModule {
public:
	explicit SpecializedModule(const engine::NautilusEngine& engine, SpecializationOptions options = {},
	                           std::source_location location = std::source_location::current());
	/// Makes a version by itself, for a module that is not made of `val` functions (nautilus/c/specialization.h):
	/// called once per version, in its `SpecializationContext`. The result lives as long as the version. Nothing can be
	/// registered then; calls go through `enter()`.
	using CompileVersion = std::function<std::shared_ptr<void>()>;
	SpecializedModule(const engine::NautilusEngine& engine, CompileVersion compileVersion,
	                  SpecializationOptions options = {},
	                  std::source_location location = std::source_location::current());
	/// Waits for a compilation that is running; one that is queued does not start. No call may be running.
	~SpecializedModule();
	SpecializedModule(const SpecializedModule&) = delete;
	SpecializedModule& operator=(const SpecializedModule&) = delete;

	/// Adds a function, as `NautilusModule::registerFunction` does. Only before `compile()`, from one thread.
	template <typename Signature, typename F>
	void registerFunction(const std::string& name, F&& function,
	                      std::source_location location = std::source_location::current()) {
		add(name, std::function<Signature>(std::forward<F>(function)), location);
	}
	template <typename R, typename... Args>
	void registerFunction(const std::string& name, std::function<R(val<Args>...)> function,
	                      std::source_location location = std::source_location::current()) {
		add(name, std::move(function), location);
	}
	template <typename R, is_val... Args>
	void registerFunction(const std::string& name, R (*function)(Args...),
	                      std::source_location location = std::source_location::current()) {
		add(name, std::function<R(Args...)>(function), location);
	}

	/// Compiles the first version; once. Throws what the compilation throws.
	void compile();

	/// The function that was registered as `name`, for example `getFunction<int64_t(int64_t)>("next")`. It refers to
	/// this module. Throws if the module is not compiled or has no such function.
	template <typename Signature>
	[[nodiscard]] SpecializedModuleFunction<Signature> getFunction(std::string_view name) {
		return SpecializedModuleFunction<Signature>(this, indexOf(name, typeid(Signature)));
	}

	/// Of a module with a `CompileVersion`: what it returned for the version that the call which starts now runs.
	[[nodiscard]] void* enter() {
		return versionOfCall().custom.get();
	}

	/// Compiles for what the profiles have seen so far, on this thread, and returns when that version is installed.
	/// Throws what the compilation throws; the module keeps its version then. Does nothing if the module is generic
	/// already, as it is for an engine that does not compile.
	void specialize();
	/// Waits until no automatic specialization is queued or running; false if `timeout` passed first.
	bool waitForSpecialization(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const;

	/// Frees the versions that were replaced and returns their number. A call that started before a version was
	/// replaced may still run in it, and counting the calls would cost every one of them, so the caller must know that
	/// no call is running: at the end of a query, between two batches. Without it all versions, at most
	/// `maxSpecializations` + 2, are kept until the module is destroyed.
	size_t releaseReplacedVersions();

	/// What the version that calls run now was compiled for.
	[[nodiscard]] SpecializationMode mode() const {
		const auto* version = current_.load(std::memory_order_acquire);
		return version == nullptr ? SpecializationMode::Profile : version->mode;
	}
	/// The number of times the module was compiled for its profiles.
	[[nodiscard]] uint32_t specializations() const {
		return specializations_.load(std::memory_order_relaxed);
	}
	/// Failed guards, over all versions.
	[[nodiscard]] uint64_t deoptimizations() const;
	/// What the last automatic specialization that failed failed with, or null.
	[[nodiscard]] std::exception_ptr lastError() const;
	[[nodiscard]] SpecializationStatus status() const;
	/// The statistics of the version that calls run now; null if it is interpreted.
	[[nodiscard]] std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const;

private:
	template <typename Signature>
	friend class SpecializedModuleFunction;

	struct AnyFunction {
		virtual ~AnyFunction() = default;
	};
	template <typename Signature>
	struct TypedFunction final : AnyFunction {
		explicit TypedFunction(engine::ModuleFunction<Signature> f) : function(std::move(f)) {
		}
		engine::ModuleFunction<Signature> function;
	};
	/// A function as it is registered with the engine's module of each version.
	struct Declaration {
		std::string name;
		const std::type_info* signature;
		std::function<void(engine::NautilusModule&)> declare;
		std::function<std::unique_ptr<AnyFunction>(engine::CompiledModule&)> resolve;
	};
	/// The compiled code refers to `deoptimizations` by address: a version does not move.
	struct Version {
		explicit Version(SpecializationMode m) : mode(m) {
		}
		const SpecializationMode mode;
		/// Specialize when `calls` (while profiling) or the failed guards have reached this.
		std::atomic<uint64_t> dueAt {~uint64_t {0}};
		std::atomic<uint64_t> calls {0};
		Deoptimizations deoptimizations;
		std::vector<Speculation> speculations;
		std::optional<engine::CompiledModule> module; // set before the version is installed
		std::vector<std::unique_ptr<AnyFunction>> functions;
		std::shared_ptr<void> custom; // instead of the two, with a `CompileVersion`

		[[nodiscard]] uint64_t events() const noexcept {
			return (mode == SpecializationMode::Profile ? calls : deoptimizations.count)
			    .load(std::memory_order_relaxed);
		}
		/// Not due again before it has seen twice as much.
		void backOff() noexcept;
	};
	/// What a queued task refers to, so that the module can go away before the task runs.
	struct Ticket {
		std::mutex mutex; // held while the task compiles
		SpecializedModule* module;
	};

	template <typename Signature>
	struct RawSignature;
	template <typename... Args>
	struct RawSignature<void(val<Args>...)> {
		using type = void(Args...);
	};
	template <typename R, typename... Args>
	struct RawSignature<val<R>(val<Args>...)> {
		using type = R(Args...);
	};

	template <typename R, typename... Args>
	void add(const std::string& name, std::function<R(Args...)> function, std::source_location location) {
		using Signature = typename RawSignature<R(std::remove_cvref_t<Args>...)>::type;
		std::function<R(Args...)> body = [function = std::move(function)](Args... args) -> R {
			const SpeculationScope scope;
			return function(std::move(args)...);
		};
		addDeclaration({name, &typeid(Signature),
		                [name, body = std::move(body), location](engine::NautilusModule& module) {
			                module.registerFunction(name, body, location);
		                },
		                [name](engine::CompiledModule& module) -> std::unique_ptr<AnyFunction> {
			                return std::make_unique<TypedFunction<Signature>>(
			                    module.template getFunction<Signature>(name));
		                }});
	}
	void addDeclaration(Declaration declaration);
	[[nodiscard]] size_t indexOf(std::string_view name, const std::type_info& signature) const;

	/// The version that a call which starts now runs.
	Version& versionOfCall() {
		Version* version = current_.load(std::memory_order_acquire);
		if (automatic_) {
			// the call that is about to run is not recorded yet
			const uint64_t events = version->mode == SpecializationMode::Profile
			                            ? version->calls.fetch_add(1, std::memory_order_relaxed)
			                            : version->deoptimizations.count.load(std::memory_order_relaxed);
			if (events >= version->dueAt.load(std::memory_order_relaxed)) [[unlikely]] {
				version = specializeForCall(version);
			}
		}
		return *version;
	}
	Version* specializeForCall(Version* due) noexcept;
	void runPending(std::unique_lock<std::mutex> compiling) noexcept;
	void finishPending() noexcept;
	void specializeOrBackOff() noexcept;
	/// Returns the message of `error`.
	std::string recordFailure(std::exception_ptr error, std::chrono::nanoseconds duration, bool final) noexcept;
	[[nodiscard]] SpecializationMode nextMode() const;
	void install(SpecializationMode mode);
	void notify(const SpecializationEvent& event) const noexcept;

	const engine::NautilusEngine& engine_;
	SpecializationOptions options_;
	bool automatic_;
	CompileVersion compileVersion_;
	std::vector<Declaration> declarations_;
	const std::shared_ptr<Ticket> ticket_;

	std::atomic<Version*> current_ {nullptr};
	std::atomic<uint32_t> specializations_ {0};
	std::atomic<bool> pending_ {false}; // cleared with stateMutex_ held

	std::mutex compileMutex_;       // held while compiling; taken before stateMutex_
	uint32_t failuresInRow_ = 0;    // guarded by compileMutex_
	mutable std::mutex stateMutex_; // guards what follows; held for moments only
	mutable std::condition_variable idle_;
	std::vector<std::unique_ptr<Version>> versions_;
	uint64_t releasedDeoptimizations_ = 0;
	std::optional<Speculation> releasedFailedGuard_;
	std::exception_ptr error_;
	uint32_t failures_ = 0;
	bool gaveUp_ = false;
	std::chrono::nanoseconds compileTime_ {0};
};

/// A function of a `SpecializedModule`, which it refers to. Cheap to copy.
template <typename R, typename... Args>
class SpecializedModuleFunction<R(Args...)> {
public:
	R operator()(Args... args) const {
		const auto& version = module_->versionOfCall();
		// `getFunction` has checked the signature
		using Function = SpecializedModule::TypedFunction<R(Args...)>;
		return static_cast<const Function&>(*version.functions[index_]).function(std::forward<Args>(args)...);
	}

private:
	friend class SpecializedModule;
	SpecializedModuleFunction(SpecializedModule* module, size_t index) : module_(module), index_(index) {
	}
	SpecializedModule* module_;
	size_t index_;
};

} // namespace nautilus
