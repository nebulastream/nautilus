#pragma once

#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/options.hpp"
#include <initializer_list>
#include <list>
#include <memory>
#include <string>

namespace nautilus::nir {
class Module;
}

namespace nautilus::compiler {

class CompilationStatistics;
class Executable;
class CompilationBackendRegistry;
class CompilableFunction;

namespace ir {
class IRGraph;
}

/**
 * @brief Frontend + backend compilation pipeline shared by all tiers.
 *
 * Provides the tracing → SSA → IR-generation → backend machinery that the
 * TieredJITCompiler runs for every tier compile. It is an internal helper,
 * not a JITCompiler strategy of its own.
 *
 * The pipeline never owns an Arena.  It draws a fresh trace arena from the
 * supplied trace ArenaPool for the duration of each compileToIR() and
 * returns it (softReset and recycled) when done.  Because the pool is
 * internally synchronized and hands every concurrent compile a distinct
 * arena, the pipeline is safe to use from multiple threads.  Both the
 * trace pool and the IR-arena pool must outlive the pipeline.
 */
class CompilationPipeline {
public:
	/// Construct a pipeline that draws trace arenas from @p traceArenaPool and
	/// IR-graph arenas from @p irArenaPool.  Both must outlive the pipeline.
	CompilationPipeline(engine::Options options, common::ArenaPool& traceArenaPool, common::ArenaPool& irArenaPool);
	~CompilationPipeline();

	const engine::Options& getOptions() const {
		return options;
	}

	/**
	 * @brief Trace and convert functions to IR without backend compilation.
	 *
	 * When @p statistics is non-null, tracing/SSA/IR-generation/IR-pass
	 * timings and entity counts are recorded into it. Logging of the
	 * final report is the caller's responsibility.
	 *
	 * @param optimization How much of the IR optimization pipeline to run.
	 *        The caller derives it from the backends that will compile the
	 *        graph (see @ref irOptimizationLevel); an explicit
	 *        `ir.runOptimizationPasses` module option overrides it (true:
	 *        Full, false: None). The exception-handling analyses every
	 *        backend lowers from run at every level (unless `ir.runPasses`
	 *        is off altogether).
	 * @return Shared IR graph that can be compiled by any backend
	 */
	[[nodiscard]] std::shared_ptr<ir::IRGraph>
	compileToIR(std::list<CompilableFunction>& functions, const engine::ModuleOptions& moduleOptions,
	            CompilationStatistics* statistics = nullptr,
	            IROptimizationLevel optimization = IROptimizationLevel::Full) const;

	/**
	 * @brief The IR optimization level a graph compiled by every backend in
	 * @p backendNames needs: the highest any of them asks for
	 * (`CompilationBackend::irOptimizationLevel`). Names that resolve to no
	 * backend (the interpreter tier, an unknown name) do not count; with no
	 * backend at all the answer is Full.
	 */
	[[nodiscard]] IROptimizationLevel irOptimizationLevel(std::initializer_list<std::string> backendNames) const;

	/**
	 * @brief Compile a pre-built IR graph with a specific backend.
	 *
	 * When @p statistics is non-null the selected backend records its
	 * per-phase timings and code-size metrics into it.
	 *
	 * @param ir The IR graph
	 * @param backendName Which backend to use
	 * @param statistics Optional statistics sink populated by the backend.
	 * @param unitId The compilation unit ID of this compile (dump directory, statistics). Empty: a fresh one. A
	 *        promotion passes the tier-0 unit ID plus `_tier1`, so the dumps of one module sit side by side.
	 * @param cancellation Checked by the backend at stage boundaries (null for a synchronous compile).
	 * @param latencyCritical The compile is the tier-0 compile of a module that is promoted: the optional passes
	 *        (03 §5) do not run unless `ir.runOptimizationPasses` is true, the required passes of plugins do.
	 * @return Compiled executable; null only if @p cancellation was set
	 */
	[[nodiscard]] std::unique_ptr<Executable>
	compileIR(const std::shared_ptr<ir::IRGraph>& ir, const std::string& backendName,
	          const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics = nullptr,
	          const CompilationUnitID& unitId = {}, const nirbackend::CancellationToken* cancellation = nullptr,
	          bool latencyCritical = false) const;

	/// Whether the latency-critical compile of @p ir leaves out an optional pass that has something to do in it.
	[[nodiscard]] static bool leavesOutPasses(const ir::IRGraph& ir, const engine::ModuleOptions& moduleOptions);

	/// `compileIR` with the optional passes, for a module that runs without them already: null as well if the passes
	/// changed nothing.
	[[nodiscard]] std::unique_ptr<Executable>
	compileOptimized(const std::shared_ptr<ir::IRGraph>& ir, const std::string& backendName,
	                 const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
	                 const CompilationUnitID& unitId, const nirbackend::CancellationToken* cancellation) const;

	/**
	 * @brief Compiles a native payload (07-serialization.md §2.1) for @p module, the self-contained module of an image.
	 *
	 * The passes of a compile with @p backendName run first, on a copy. Gives a reason instead if the backend makes
	 * none, the module or the options do not allow one, or a pass left something that lives in this process only.
	 */
	[[nodiscard]] static nirbackend::PayloadResult
	compilePayload(const std::shared_ptr<const nir::Module>& module, const std::string& backendName,
	               const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
	               const nirbackend::CancellationToken* cancellation = nullptr);

	/**
	 * @brief Links the first payload of @p artifact that @p backendName can use into this process, or says why it can
	 * use none. @p module is the module of the artifact's image.
	 */
	[[nodiscard]] static nirbackend::LoadedPayload loadPayload(const std::shared_ptr<const nir::Module>& module,
	                                                           const nir::Artifact& artifact,
	                                                           const std::string& backendName,
	                                                           const engine::ModuleOptions& moduleOptions,
	                                                           CompilationStatistics* statistics);

	/**
	 * @brief The graph of a module that was loaded from an image: it carries the SSA module and no IR, like the graph
	 * of a traced one, so the backends compile it as they do that (`prepareFor`).
	 *
	 * @p module is the `nir::Module` and @p persistence its `persist::Persistence`. The eligibility of the loaded
	 * module is recorded in @p statistics as `artifact.eligible` (with `artifact.loaded`).
	 */
	[[nodiscard]] std::shared_ptr<ir::IRGraph> graphFromNir(std::shared_ptr<const void> module,
	                                                        std::shared_ptr<const void> persistence,
	                                                        CompilationStatistics* statistics) const;

	/// The graph of a module that was recorded instead of traced (the C API): @p module, a pre-SSA `nir::Module`, goes
	/// through the conversion and the plugin passes like the module of a trace.
	[[nodiscard]] std::shared_ptr<ir::IRGraph> graphFromRecording(const std::shared_ptr<const void>& module,
	                                                              const engine::ModuleOptions& moduleOptions,
	                                                              CompilationStatistics* statistics) const;

	/// The compilation unit ID of @p ir: the ID the front end gave the compile that produced the graph. Empty without
	/// tracing, where no graph exists.
	[[nodiscard]] static CompilationUnitID unitIdOf(const ir::IRGraph& ir);

	/// Whether @p ir is the carrier of the NIR front end: it holds the NIR module and no 0.3 IR (yet).
	[[nodiscard]] static bool carriesOnlyNir(const ir::IRGraph& ir);

	/**
	 * @brief Makes @p ir ready for the backend @p backendName.
	 *
	 * The NIR front end hands on a graph that only carries the NIR module. A backend that compiles NIR
	 * (`CompilationBackend::compilesNir`) takes it as it is; for the others the 0.3 IR is built from the module (the
	 * temporary bridge of the cut-over, `NirToIR.hpp`). A graph that has its IR already is left alone. `compileIR`
	 * calls this; a caller that hands the graph to a backend itself (the background promotion) must call it first, on
	 * the thread that compiles.
	 */
	void prepareFor(const std::shared_ptr<ir::IRGraph>& ir, const std::string& backendName,
	                const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics = nullptr) const;

private:
	/// What `compileIR` does with the optional passes.
	enum class OptionalPassesAre : uint8_t { leftOut, run, theReason };
	[[nodiscard]] std::unique_ptr<Executable>
	compileWith(const std::shared_ptr<ir::IRGraph>& ir, const std::string& backendName,
	            const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
	            const CompilationUnitID& unitId, const nirbackend::CancellationToken* cancellation,
	            OptionalPassesAre optionalPasses) const;

	/// The NIR front end: traces with the direct NIR tracer, converts, and returns a graph that carries the SSA module.
	[[nodiscard]] std::shared_ptr<ir::IRGraph> traceToNir(std::list<CompilableFunction>& functions,
	                                                      const engine::ModuleOptions& moduleOptions,
	                                                      CompilationStatistics* statistics,
	                                                      const CompilationUnitID& compilationId,
	                                                      const DumpHandler& dumpHandler) const;
	/// The NIR front end after tracing: converts the pre-SSA @p module, runs the passes that plugins
	/// require, and returns the graph that carries the result.
	[[nodiscard]] std::shared_ptr<ir::IRGraph> convertToGraph(const nir::Module& preSSA,
	                                                          const engine::ModuleOptions& moduleOptions,
	                                                          CompilationStatistics* statistics,
	                                                          const CompilationUnitID& compilationId,
	                                                          const DumpHandler& dumpHandler) const;
	/// Builds the 0.3 IR of the graph's NIR module into the graph and runs the passes the backends need on it.
	void lowerToIR(ir::IRGraph& graph, const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
	               DumpHandler& dumpHandler) const;

	const engine::Options options;
	const CompilationBackendRegistry* backends;

	/// Non-owning pointer to the externally supplied trace-arena pool.  Each
	/// compileToIR() acquires a fresh arena from it for the duration of
	/// tracing and IR generation, then returns it.  Marked mutable because
	/// compileToIR() is const but acquire() mutates the pool.
	///
	/// [[maybe_unused]] because compileToIR() -- the only reader of this and of
	/// irArenaPool_ below -- is compiled only when ENABLE_COMPILER and ENABLE_TRACING are
	/// both set, while the constructor that stores them is not conditional. Without it
	/// clang rejects an ENABLE_TRACING=OFF build under -Werror=unused-private-field.
	[[maybe_unused]] mutable common::ArenaPool* traceArenaPool_;
	/// Non-owning pointer to the externally supplied IR-arena pool.  Each
	/// IRGraph created during compileToIR acquires its arena from here, so
	/// successive compiles reuse heap chunks across IR graphs.
	[[maybe_unused]] mutable common::ArenaPool* irArenaPool_;
};
} // namespace nautilus::compiler
