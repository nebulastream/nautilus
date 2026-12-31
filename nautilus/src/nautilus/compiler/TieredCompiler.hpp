#pragma once

#include "CompilationPipeline.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/JITCompiler.hpp"
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace nautilus::engine::details {
struct ModuleState;
struct FunctionTable;
} // namespace nautilus::engine::details

namespace nautilus::nir {
class Module;
} // namespace nautilus::nir

namespace nautilus::persist {
struct Persistence;
} // namespace nautilus::persist

namespace nautilus::compiler {
class CacheRequest;
class ModuleCache;
class PromotionJob;
class PromotionService;
} // namespace nautilus::compiler

namespace nautilus::engine {

/// Sentinel tier-0 backend name: skip the synchronous tier-0 compile and run
/// the module interpreted (direct invocation of the original callable) until
/// the background tier-1 compilation swaps in its executable.
inline constexpr auto INTERPRETER_BACKEND = "interpreter";

/// When the code of a module is promoted to tier 1 (`engine.tiered.promotion`, 11-tiered-compilation.md §4.4,
/// 20-function-tiering.md §2).
enum class PromotionPolicy {
	/// Function by function: a function is promoted, alone, once its handles counted `hotThreshold` calls.
	hot,
	/// The whole module, queued right after conversion, before the tier-0 code generation.
	eager,
	/// Only on `CompiledModule::promote()` (the module) or `CompiledModule::promote(name)` (one function).
	manual,
};

/**
 * @brief Configuration for a single compilation tier.
 */
struct TierConfig {
	std::string backend; // backend name ("tbc", "mlir", "cpp", "asmjit"), or
	                     // INTERPRETER_BACKEND for tier 0
};

/**
 * @brief Configuration for multi-tier JIT compilation.
 *
 * Tier 0 is the fast compilation tier used immediately.
 * Tier 1 is the high-performance tier compiled in the background.
 *
 * When constructed from options without explicit tier settings, tier 0 is
 * selected by availability in the order: asmjit, tbc, interpreter. The
 * interpreter tier runs the module uncompiled until tier 1 is promoted.
 */
struct TieredCompilationConfig {
	TierConfig tier0 {"tbc"};  // low-latency tier (compiled synchronously)
	TierConfig tier1 {"mlir"}; // high-performance tier (compiled in background)

	/// When true (default) the compiler runs two-tier: a fast tier-0 compile is
	/// returned immediately and the high-performance tier-1 backend is compiled
	/// in the background. When false the compiler runs single-tier: it compiles
	/// directly with the high-performance @ref tier1 backend and performs no
	/// tier-0 compile and no background promotion.
	bool backgroundPromotion {true};

	/// When a two-tier module is promoted. The options constructor reads it from `engine.tiered.promotion`.
	PromotionPolicy policy {PromotionPolicy::hot};

	/// The number of calls through its handles that makes a function hot (`engine.tiered.hotThreshold`), at least 1.
	uint64_t hotThreshold {DEFAULT_HOT_THRESHOLD};
	static constexpr uint64_t DEFAULT_HOT_THRESHOLD = 32;

	/// Whether a hot function whose integer arguments were the same on every counted call also gets a variant that
	/// is compiled for these arguments (`engine.tiered.specialize`, 20-function-tiering.md §5).
	bool specialize {true};

	/// How many specialized variants a function may have (`engine.tiered.maxVariants`); 0 is `specialize` off.
	uint32_t maxVariants {2};

	/// Whether a promotion compiles with the tier-0 backend first, with the optional passes that the caller's tier-0
	/// compile left out, if they have something to do in the module (`engine.tiered.optimizeTier0`).
	bool optimizeTier0 {true};

	/// How long after the caller's compile an `eager` tier-1 compile starts at the earliest
	/// (`engine.tiered.promotionDelayMs`).
	std::chrono::milliseconds promotionDelay {0};

	/// Set if both tiers have the same backend: only a module for which the optional passes have something to do is
	/// promoted then, and any other is compiled once, as tier 1.
	bool promoteOnlyForPasses {false};
};

} // namespace nautilus::engine

namespace nautilus::compiler {

/**
 * @brief Multi-tier JIT compiler implementation.
 *
 * Compiles functions first with a fast backend (tier 0) for immediate execution,
 * then promotes to a high-performance backend (tier 1) in the background, on the
 * workers of the compiler's @ref PromotionService (one per compiler, hence one per
 * engine).
 *
 * This is the only JITCompiler strategy. Single-tier compilation is a
 * configuration of it: setting `engine.backend=<x>` compiles synchronously
 * with exactly that backend (tier1=<x>, no tier-0 compile, no promotion),
 * and `engine.tiered.backgroundPromotion=false` compiles single-tier with
 * the configured tier-1 backend.
 *
 * A promotion job holds the module state weakly and, when it completes, swaps the
 * executable and increments the version counter under the module's exclusive lock.
 * This eliminates the need for swap callbacks on executables.
 */
class TieredJITCompiler : public JITCompiler {
public:
	/// Construct a tiered compiler that draws trace arenas from
	/// @p traceArenaPool, which must outlive the compiler.
	TieredJITCompiler(engine::Options options, common::ArenaPool& traceArenaPool);
	TieredJITCompiler(engine::Options options, engine::TieredCompilationConfig config,
	                  common::ArenaPool& traceArenaPool);
	~TieredJITCompiler() override;

	/// Makes every later compile go through @p cache. Called once, before the first compile.
	void setCache(std::shared_ptr<ModuleCache> cache) {
		cache_ = std::move(cache);
	}

	[[nodiscard]] std::unique_ptr<Executable> compile(wrapper_function function,
	                                                  const engine::ModuleOptions& moduleOptions = {}) const override;
	[[nodiscard]] std::unique_ptr<Executable> compile(std::list<CompilableFunction>& functions,
	                                                  const engine::ModuleOptions& moduleOptions = {}) const override;

	/**
	 * @brief Compile tier-0 into @p state and queue the background tier-1 promotion.
	 *
	 * The unit produced for tier-0 is handed directly to the promotion for this
	 * module -- no compiler-level cache is shared between calls, so concurrent
	 * compileModule() invocations on a single shared compiler are race-free.
	 * With the policy `eager` the job is queued right after conversion, before
	 * the tier-0 code generation (11-tiered-compilation.md §4.5); with `manual`
	 * it waits for `CompiledModule::promote()`.
	 */
	void compileModule(std::list<CompilableFunction>& functions, const engine::ModuleOptions& moduleOptions,
	                   std::shared_ptr<engine::details::ModuleState> state) const override;

	/// Compiles the SSA-level NIR module of a loaded image (a `nir::Module`; `persistence` is its
	/// `persist::Persistence`) into @p state exactly as `compileModule` compiles a traced one: tier 0 now, tier 1 by
	/// promotion.
	void compileLoaded(std::shared_ptr<const void> module, std::shared_ptr<const void> persistence,
	                   const engine::ModuleOptions& moduleOptions,
	                   std::shared_ptr<engine::details::ModuleState> state) const override;

	/// Compiles a recorded pre-SSA NIR module into @p state exactly as `compileModule` compiles a traced one.
	void compileRecorded(std::shared_ptr<const void> module, const engine::ModuleOptions& moduleOptions,
	                     std::shared_ptr<engine::details::ModuleState> state) const override;

	std::string getName() const override;
	const engine::Options& getOptions() const override;

	/// Blocks until no promotion of this compiler is queued or running. No lock is held while waiting.
	bool waitForPromotions(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const override;

	/// True if no promotion is queued or running.
	bool allPromotionsComplete() const;

	/// The promotion workers created so far: at most `engine.tiered.promotionThreads`, however many modules were
	/// compiled.
	size_t promotionWorkerCount() const;

private:
	/// Installs a native payload of `persistence` in @p state, at tier 1, if the tier-1 backend accepts one; nothing is
	/// compiled then. Otherwise gives the reason, and leaves @p state as it is.
	[[nodiscard]] bool installPayload(const std::shared_ptr<const void>& module,
	                                  const std::shared_ptr<const void>& persistence,
	                                  const engine::ModuleOptions& moduleOptions, engine::details::ModuleState& state,
	                                  std::string& reason, const CacheRequest* request = nullptr) const;

	/// `compileModule` with a cache: looks the module up before tracing and after conversion, and compiles what is not
	/// found (08-caching.md §2).
	void compileCached(std::list<CompilableFunction>& functions, const engine::ModuleOptions& moduleOptions,
	                   const std::shared_ptr<engine::details::ModuleState>& state) const;
	[[nodiscard]] std::shared_ptr<CacheRequest> beginRequest(const std::list<CompilableFunction>& functions,
	                                                         const engine::ModuleOptions& moduleOptions) const;
	/// The part of a compile with a cache after conversion. @p unit is what the front end made of @p module, with the
	/// statistics @p front, or null if the module was found before tracing.
	void compileConverted(const std::shared_ptr<CacheRequest>& request,
	                      const std::shared_ptr<const persist::Persistence>& module,
	                      const std::shared_ptr<const CompilationUnit>& unit, const CompilationStatistics& front,
	                      const engine::ModuleOptions& moduleOptions,
	                      const std::shared_ptr<engine::details::ModuleState>& state) const;

	/// How the caller's thread compiles a module.
	struct TierPlan {
		std::string backend;
		std::string label; ///< in the statistics: "tier0" or "tier1"
		/// The tier-0 compile of a module that is promoted: the optional passes do not run in it (03 §5), the
		/// promotion runs them.
		bool latencyCritical = false;
	};
	/// Called with the converted unit, before the tier backend compiles it. It may still change the plan.
	using UnitReady = std::function<void(const std::shared_ptr<const CompilationUnit>&, TierPlan&)>;
	/// Makes the unit a tier compiles: traces and converts the functions of a module, or wraps the module of a loaded
	/// image. The statistics are null when the caller does not collect them.
	using Frontend = std::function<std::shared_ptr<const CompilationUnit>(CompilationStatistics*)>;

	/**
	 * @brief Trace and compile @p functions as @p plan says.
	 *
	 * @p unitReady, if set, is called between conversion and the backend: the
	 * point where an eager promotion starts (§4.5).
	 */
	[[nodiscard]] std::unique_ptr<Executable> compileTier(std::list<CompilableFunction>& functions,
	                                                      const engine::ModuleOptions& moduleOptions,
	                                                      TierPlan plan) const;

	[[nodiscard]] std::unique_ptr<Executable> compileTier(const Frontend& frontend,
	                                                      const engine::ModuleOptions& moduleOptions, TierPlan plan,
	                                                      const UnitReady& unitReady = {},
	                                                      CacheRequest* request = nullptr) const;

	/// `compileModule` for any front end: the tiers, the promotion and the state are the same.
	void compileModuleFrom(const Frontend& frontend, const engine::ModuleOptions& moduleOptions,
	                       std::shared_ptr<engine::details::ModuleState> state,
	                       const std::shared_ptr<CacheRequest>& request = nullptr) const;

	/// Queues the promotion of a module from the cache once more if it was skipped or failed (policy `eager`). Without
	/// this every module that shares the entry would stay on tier 0.
	void promoteAgain(engine::details::ModuleState& state) const;

	/// Queues @p job for a module that was compiled just now.
	void submitEager(const std::shared_ptr<PromotionJob>& job) const;

	/// The promotion job of @p state: compiles @p unit with the tier-1 backend on a worker. Installs the job as the
	/// state's promotion control and, under the policy `manual`, parks it.
	[[nodiscard]] std::shared_ptr<PromotionJob>
	createPromotion(const std::shared_ptr<engine::details::ModuleState>& state,
	                std::shared_ptr<const CompilationUnit> unit, const engine::ModuleOptions& options,
	                std::shared_ptr<CacheRequest> request = nullptr) const;

	/// The table of the functions of @p module that handles can call, for a module whose functions are promoted one
	/// by one: counted if the policy is `hot`.
	[[nodiscard]] std::shared_ptr<engine::details::FunctionTable> makeFunctionTable(engine::details::ModuleState& owner,
	                                                                                const nir::Module& module) const;

	/// Whether there are two tiers. A WebAssembly program has no thread to compile the second one: it always compiles
	/// with the tier-1 backend, and does not contain the code for promotions.
	[[nodiscard]] bool promotes() const {
#ifdef __EMSCRIPTEN__
		return false;
#else
		return config_.backgroundPromotion;
#endif
	}

	CompilationPipeline pipeline_;
	engine::TieredCompilationConfig config_;
	/// Created with the compiler, starts its first worker with the first job. Shared with the promotion controls of
	/// the modules, weakly, so that `promote()` after the engine is gone is a no-op.
	std::shared_ptr<PromotionService> service_;
	/// Null without a cache. The promotions use it, so it is set once, before the first compile.
	std::shared_ptr<ModuleCache> cache_;
};

} // namespace nautilus::compiler
