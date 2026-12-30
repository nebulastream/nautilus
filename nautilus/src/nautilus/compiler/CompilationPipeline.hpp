#pragma once

#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/options.hpp"
#include <list>
#include <memory>
#include <string>

namespace nautilus::nir {
class Module;
}
namespace nautilus::persist {
struct Persistence;
}

namespace nautilus::compiler {

class CompilationStatistics;
class Executable;
class CompilationBackendRegistry;
class CompilableFunction;
struct CompilationUnit;

/**
 * @brief Frontend + backend compilation pipeline shared by all tiers.
 *
 * Provides the tracing → conversion → passes → backend machinery that the
 * TieredJITCompiler runs for every tier compile. It is an internal helper,
 * not a JITCompiler strategy of its own.
 *
 * The pipeline never owns an Arena.  It draws a fresh trace arena from the
 * supplied trace ArenaPool for the duration of each compileToIR() and
 * returns it (softReset and recycled) when done.  Because the pool is
 * internally synchronized and hands every concurrent compile a distinct
 * arena, the pipeline is safe to use from multiple threads.  The pool must
 * outlive the pipeline.
 */
class CompilationPipeline {
public:
	/// Construct a pipeline that draws trace arenas from @p traceArenaPool, which must outlive the pipeline.
	CompilationPipeline(engine::Options options, common::ArenaPool& traceArenaPool);
	~CompilationPipeline();

	const engine::Options& getOptions() const {
		return options;
	}

	/**
	 * @brief Traces @p functions and converts the trace to SSA-level NIR, without compiling it.
	 *
	 * When @p statistics is non-null, the timings and counts of tracing and conversion are recorded into it. Logging
	 * of the final report is the caller's responsibility.
	 *
	 * @return The unit that every backend compiles, shared by the tiers
	 */
	[[nodiscard]] std::shared_ptr<const CompilationUnit> compileToIR(std::list<CompilableFunction>& functions,
	                                                                 const engine::ModuleOptions& moduleOptions,
	                                                                 CompilationStatistics* statistics = nullptr) const;

	/**
	 * @brief Compiles what the front end made with a specific backend.
	 *
	 * When @p statistics is non-null the selected backend records its
	 * per-phase timings and code-size metrics into it.
	 *
	 * @param unit What the front end made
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
	compileIR(const std::shared_ptr<const CompilationUnit>& unit, const std::string& backendName,
	          const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics = nullptr,
	          const CompilationUnitID& unitId = {}, const nirbackend::CancellationToken* cancellation = nullptr,
	          bool latencyCritical = false) const;

	/// Whether the latency-critical compile of @p unit leaves out an optional pass that has something to do in it.
	[[nodiscard]] static bool leavesOutPasses(const CompilationUnit& unit, const engine::ModuleOptions& moduleOptions);

	/// `compileIR` with the optional passes, for a module that runs without them already: null as well if the passes
	/// changed nothing.
	[[nodiscard]] std::unique_ptr<Executable>
	compileOptimized(const std::shared_ptr<const CompilationUnit>& unit, const std::string& backendName,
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
	 * @brief Compiles @p module, the self-contained module of an image, into an object for a linker (21-aot.md §4.3).
	 *
	 * The passes of a compile with @p backendName run first, on a copy. A name that no resolver of the options knows is
	 * looked up as a symbol of this process, to find the function that a backend expands calls of.
	 */
	[[nodiscard]] static nirbackend::LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>& module,
	                                                                const std::string& backendName,
	                                                                const nirbackend::LinkableRequest& request,
	                                                                const engine::ModuleOptions& moduleOptions);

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
	 * @brief The unit of a module that was loaded from an image, which the backends compile as they do that of a traced
	 * one.
	 *
	 * The eligibility of the loaded module is recorded in @p statistics as `artifact.eligible` (with
	 * `artifact.loaded`).
	 */
	[[nodiscard]] std::shared_ptr<const CompilationUnit>
	unitFromNir(std::shared_ptr<const nir::Module> module, std::shared_ptr<const persist::Persistence> persistence,
	            CompilationStatistics* statistics) const;

	/// The unit of a module that was recorded instead of traced (the C API): @p module, a pre-SSA `nir::Module`, goes
	/// through the conversion and the plugin passes like the module of a trace.
	[[nodiscard]] std::shared_ptr<const CompilationUnit> unitFromRecording(const std::shared_ptr<const void>& module,
	                                                                       const engine::ModuleOptions& moduleOptions,
	                                                                       CompilationStatistics* statistics) const;

private:
	/// What `compileIR` does with the optional passes.
	enum class OptionalPassesAre : uint8_t { leftOut, run, theReason };
	[[nodiscard]] std::unique_ptr<Executable>
	compileWith(const std::shared_ptr<const CompilationUnit>& unit, const std::string& backendName,
	            const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
	            const CompilationUnitID& unitId, const nirbackend::CancellationToken* cancellation,
	            OptionalPassesAre optionalPasses) const;

	/// The front end after tracing: converts the pre-SSA @p module, runs the passes that plugins require, and returns
	/// the unit of the result.
	[[nodiscard]] std::shared_ptr<const CompilationUnit> convertToUnit(const nir::Module& preSSA, nir::Module* owned,
	                                                                   const engine::ModuleOptions& moduleOptions,
	                                                                   CompilationStatistics* statistics,
	                                                                   const CompilationUnitID& compilationId,
	                                                                   const DumpHandler& dumpHandler) const;

	const engine::Options options;
	const CompilationBackendRegistry* backends;

	/// Non-owning pointer to the externally supplied trace-arena pool.  Each
	/// compileToIR() acquires a fresh arena from it for the duration of
	/// tracing and conversion, then returns it.  Marked mutable because
	/// compileToIR() is const but acquire() mutates the pool.
	///
	/// [[maybe_unused]] because compileToIR() -- the only reader -- is
	/// compiled only when ENABLE_COMPILER and ENABLE_TRACING are both set,
	/// while the constructor that stores it is not conditional. Without it
	/// clang rejects an ENABLE_TRACING=OFF build under -Werror=unused-private-field.
	[[maybe_unused]] mutable common::ArenaPool* traceArenaPool_;
};
} // namespace nautilus::compiler
