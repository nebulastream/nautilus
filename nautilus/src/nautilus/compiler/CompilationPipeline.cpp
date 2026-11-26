#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/ir/IRGraph.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/logging.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fmt/chrono.h>
#include <fmt/core.h>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>

#ifdef ENABLE_COMPILER

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/compiler/CoroRuntime.hpp"
#include "nautilus/compiler/ir/operations/FunctionOperation.hpp"
#include "nautilus/compiler/ir/passes/AlgebraicSimplificationPass.hpp"
#include "nautilus/compiler/ir/passes/BlockArgumentPruningPass.hpp"
#include "nautilus/compiler/ir/passes/BlockMergingPass.hpp"
#include "nautilus/compiler/ir/passes/ConstantBranchFoldingPass.hpp"
#include "nautilus/compiler/ir/passes/ConstantFoldingAndCopyPropagationPass.hpp"
#include "nautilus/compiler/ir/passes/CoroSplitPass.hpp"
#include "nautilus/compiler/ir/passes/DeadCodeEliminationPass.hpp"
#include "nautilus/compiler/ir/passes/EmptyBlockEliminationPass.hpp"
#include "nautilus/compiler/ir/passes/ExceptionRegionPreparationPass.hpp"
#include "nautilus/compiler/ir/passes/FunctionAttributeInferencePass.hpp"
#include "nautilus/compiler/ir/passes/IRLocationPass.hpp"
#include "nautilus/compiler/ir/passes/IRPassManager.hpp"
#include "nautilus/compiler/ir/passes/IRStatistics.hpp"
#include "nautilus/compiler/ir/passes/LocalCSEPass.hpp"
#include "nautilus/compiler/ir/passes/LoopInvariantCodeMotionPass.hpp"
#include "nautilus/compiler/ir/passes/NoThrowInferencePass.hpp"
#include "nautilus/compiler/ir/passes/StrengthReductionPass.hpp"
#include "nautilus/compiler/ir/util/GraphVizUtil.hpp"
#include "nautilus/tracing/CopyAttribution.hpp"
#include "nautilus/tracing/TraceContext.hpp"
#include "nautilus/tracing/phases/TraceToIRConversionPhase.hpp"
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#endif

namespace nautilus::compiler {

CompilationPipeline::CompilationPipeline(engine::Options options, common::ArenaPool& traceArenaPool,
                                         common::ArenaPool& irArenaPool)
    : options(std::move(options)), backends(CompilationBackendRegistry::getInstance()),
      traceArenaPool_(&traceArenaPool), irArenaPool_(&irArenaPool) {
}

CompilationPipeline::~CompilationPipeline() = default;

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

std::string createCompilationUnitID() {
	// `<local date and time to the clock's precision>_#<7 hex digits>`. Every
	// compile makes two of these, so neither part may cost much: a
	// std::random_device opens the system's entropy source each time it is
	// constructed, and formatting the calendar part is most of the rest.
	const auto now = std::chrono::system_clock::now();
	const auto second = std::chrono::floor<std::chrono::seconds>(now);
	thread_local std::chrono::sys_seconds formattedSecond {};
	thread_local std::string formattedPrefix;
	if (formattedPrefix.empty() || second != formattedSecond) {
		formattedPrefix = fmt::format(fmt::runtime("{:%Y-%m-%d_%H-%M-%S}"), second);
		formattedSecond = second;
	}
	// The sub-second digits, as many as fmt prints for the clock's period.
	constexpr auto fractionDigits = [] {
		int digits = 0;
		for (auto den = std::chrono::system_clock::period::den; den > 1; den /= 10) {
			++digits;
		}
		return digits;
	}();
	const auto fraction = (now - second).count();

	// One process-wide splitmix64 sequence, seeded once: distinct suffixes for
	// every compile in this process, unpredictable across processes.
	static std::atomic<uint64_t> state = [] {
		std::random_device device;
		return (static_cast<uint64_t>(device()) << 32) | device();
	}();
	uint64_t mixed = state.fetch_add(0x9E3779B97F4A7C15ull, std::memory_order_relaxed) + 0x9E3779B97F4A7C15ull;
	mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
	mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
	mixed ^= mixed >> 31;
	char suffix[7];
	for (auto& digit : suffix) {
		digit = "0123456789ABCDEF"[mixed & 0xF];
		mixed >>= 4;
	}

	if constexpr (fractionDigits == 0) {
		return fmt::format("{}_#{}", formattedPrefix, std::string_view(suffix, sizeof(suffix)));
	} else {
		return fmt::format("{}.{:0{}}_#{}", formattedPrefix, fraction, fractionDigits,
		                   std::string_view(suffix, sizeof(suffix)));
	}
}

namespace {

/// The cleanup that makes trace-generated IR small: registers the fixed-point
/// group and the analyses feeding it. At `ArgumentPruning` only the pruning
/// pass is registered (see `IROptimizationLevel` for why that one still pays
/// for a self-optimizing backend); at `None` nothing is.
void addOptimizationPasses(ir::IRPassManager& passManager, const engine::ModuleOptions& moduleOptions,
                           IROptimizationLevel level) {
	if (level == IROptimizationLevel::None) {
		return;
	}
	if (level == IROptimizationLevel::ArgumentPruning) {
		if (!moduleOptions.getOptionOrDefault("ir.disableBlockArgumentPruning", false)) {
			passManager.addPass(std::make_unique<ir::BlockArgumentPruningPass>());
		}
		return;
	}
	std::vector<std::unique_ptr<ir::IRPass>> group;
	if (!moduleOptions.getOptionOrDefault("ir.disableConstantFolding", false)) {
		group.push_back(std::make_unique<ir::ConstantFoldingAndCopyPropagationPass>());
	}
	// Canonicalizes and folds local algebraic identities; see design
	// §4.3-B. Runs right after constant folding so the constants it
	// produces are canonicalized to the right operand immediately.
	if (!moduleOptions.getOptionOrDefault("ir.disableAlgebraicSimplification", false)) {
		group.push_back(std::make_unique<ir::AlgebraicSimplificationPass>());
	}
	// Closes the loop constant folding/simplification opens: a compare
	// that folded to a constant bool still drives a conditional branch
	// until this pass turns it into an unconditional one and sweeps the
	// dead arm; see design §4.3-C.
	if (!moduleOptions.getOptionOrDefault("ir.disableConstantBranchFolding", false)) {
		group.push_back(std::make_unique<ir::ConstantBranchFoldingPass>());
	}
	if (!moduleOptions.getOptionOrDefault("ir.disableEmptyBlockElimination", false)) {
		group.push_back(std::make_unique<ir::EmptyBlockEliminationPass>());
	}
	// Collapses the single-predecessor seams trace-generated IR is full
	// of (and that branch folding just created more of) into straight-line
	// blocks; see design §4.3-D. Runs after the empty-block pass so
	// trivial hops are gone before whole blocks are spliced.
	if (!moduleOptions.getOptionOrDefault("ir.disableBlockMerging", false)) {
		group.push_back(std::make_unique<ir::BlockMergingPass>());
	}
	// Block-local CSE over the long straight-line blocks block merging
	// just produced; see design §4.3-F. Opt-in (default off) pending the
	// benchmark sweep that gates promoting it to default-on
	// (`ir.disableLocalCSE`); DCE below sweeps the duplicates it removes.
	if (moduleOptions.getOptionOrDefault("ir.enableLocalCSE", false)) {
		group.push_back(std::make_unique<ir::LocalCSEPass>());
	}
	// Opt-in (default off), unlike the two passes above: correct, but
	// measured to regress the BC interpreter's dispatch-bound cost model
	// (see StrengthReductionPass.hpp) -- may still be worth enabling for
	// an ALU-bound backend.
	if (moduleOptions.getOptionOrDefault("ir.enableStrengthReduction", false)) {
		group.push_back(std::make_unique<ir::StrengthReductionPass>());
	}
	// Sweeps constant-folding and strength-reduction residue (dead
	// feeding constants, the neutralized multiply) every round; see
	// design §4.3-A. Runs last in the group so it cleans up whatever the
	// passes above it produced that round.
	if (!moduleOptions.getOptionOrDefault("ir.disableDeadCodeElimination", false)) {
		group.push_back(std::make_unique<ir::DeadCodeEliminationPass>());
	}
	// The only pass that changes block-argument arity: prunes unused and
	// same-value pass-through arguments; see design §4.3-E. Runs last in
	// the group because every CFG change above can strand arguments, and
	// DCE's sweep is what turns "used only by dead code" into "unused".
	if (!moduleOptions.getOptionOrDefault("ir.disableBlockArgumentPruning", false)) {
		group.push_back(std::make_unique<ir::BlockArgumentPruningPass>());
	}
	// Re-run the whole group until a full round changes nothing (e.g.
	// empty-block elimination exposing a new copy-propagation
	// opportunity for constant folding), capped at `ir.maxPipelineIterations`.
	const auto maxIterations = static_cast<size_t>(moduleOptions.getOptionOrDefault("ir.maxPipelineIterations", 4));

	// Derive what each in-module function does to memory before the passes
	// that could act on it. Every traced call to a Nautilus function
	// declares the pessimistic default, so without this no call is ever
	// eligible for CSE, hoisting or elimination.
	//
	// It runs first, on pre-cleanup IR, and that is safe in one direction
	// only: the later passes remove and move operations, never add them,
	// so a derived attribute can become stale by being *more* pessimistic
	// than the final body -- which costs optimisation, never correctness.
	if (!moduleOptions.getOptionOrDefault("ir.disableAttributeInference", false)) {
		passManager.addPass(std::make_unique<ir::FunctionAttributeInferencePass>());
	}
	passManager.addFixedPointGroup(std::move(group), maxIterations);
	// Loop-invariant code motion runs once, after the cleanup group has
	// canonicalized the CFG (single preheaders/latches), and stays opt-in
	// (default off) as the highest-risk pass; see design §4.3-G / §4.4.
	if (moduleOptions.getOptionOrDefault("ir.enableLICM", false)) {
		passManager.addPass(std::make_unique<ir::LoopInvariantCodeMotionPass>());
	}
}

} // namespace

std::shared_ptr<ir::IRGraph> CompilationPipeline::compileToIR(std::list<CompilableFunction>& functions,
                                                              const engine::ModuleOptions& moduleOptions,
                                                              CompilationStatistics* statistics,
                                                              IROptimizationLevel optimization) const {
	const CompilationUnitID compilationId = createCompilationUnitID();
	auto dumpHandler = DumpHandler(moduleOptions, compilationId);

	if (statistics != nullptr && !statistics->contains("compilation.unitId")) {
		statistics->set("compilation.unitId", compilationId);
	}

	std::unique_ptr<tracing::SourceLocationResolver> sourceLocationResolver;
	ir::IRPrintOptions irPrintOptions;
	if (moduleOptions.getOptionOrDefault("dump.sourceLocations", false)) {
		sourceLocationResolver = std::make_unique<tracing::SourceLocationResolver>();
		irPrintOptions.showSourceLocations = true;
		irPrintOptions.resolver = sourceLocationResolver.get();
	}

	const auto frontendStart = std::chrono::steady_clock::now();

	const auto tracingStart = std::chrono::steady_clock::now();
	// Acquire a fresh trace arena for the lifetime of this compile.  Each
	// concurrent compile() gets its own arena from the synchronized pool, so
	// there is no shared bump allocator to race on.  The handle stays alive
	// until the end of this function; on release the arena is softReset and
	// recycled back into the pool.  Trace data is dead once IR generation has
	// finished, so this is safe (the IRGraph owns a separate IR arena).
	auto traceArenaHandle = traceArenaPool_->acquire();
	common::Arena& arena = *traceArenaHandle;
	std::shared_ptr<tracing::TraceModule> traceModule = tracing::TraceContext::Trace(functions, moduleOptions, arena);
	if (statistics != nullptr) {
		statistics->recordTimingMs("tracing.ms", tracingStart);
	}
	dumpHandler.dump("after_tracing", "trace", [&]() { return traceModule->toString(); });
	// Not part of dump.all: resolving every copy's call stack through the debug information is slow.
	if (moduleOptions.getOptionOrDefault("dump.copySites", false)) {
		tracing::SourceLocationResolver copySiteResolver;
		dumpHandler.forceDump("copy_sites", "txt", tracing::formatCopySites(*traceModule, copySiteResolver));
	}

	const auto irGenStart = std::chrono::steady_clock::now();
	auto ir = tracing::TraceToIRConversionPhase().apply(std::move(traceModule), *irArenaPool_, compilationId);
	if (statistics != nullptr) {
		statistics->recordTimingMs("irGeneration.ms", irGenStart);
	}
	if (statistics != nullptr) {
		const auto snapshot = ir::computeStatistics(*ir);
		statistics->set("ir.functions", static_cast<int64_t>(snapshot.numFunctions));
		statistics->set("ir.blocks", static_cast<int64_t>(snapshot.numBlocks));
		statistics->set("ir.blockArguments", static_cast<int64_t>(snapshot.numBlockArguments));
		statistics->set("ir.operations", static_cast<int64_t>(snapshot.numOperations));
	}
	dumpHandler.dump("after_ir_creation", "nautilus", [&]() { return ir->toString(irPrintOptions); });
	if (moduleOptions.getOptionOrDefault("dump.graph", false)) {
		ir::createGraphVizFromIr(ir, moduleOptions, dumpHandler);
	}

	const std::string coroLowering = moduleOptions.getOptionOrDefault<std::string>("coro.lowering", "ir");
	if (coroLowering != "ir" && coroLowering != "llvm") {
		throw RuntimeException("Unknown value for option 'coro.lowering': '" + coroLowering +
		                       "' (expected 'ir' or 'llvm')");
	}
	bool hasCoroutineFunctions = false;
	for (const auto* fn : ir->getFunctionOperations()) {
		if (fn != nullptr && fn->hasAttribute("coroutine")) {
			hasCoroutineFunctions = true;
			break;
		}
	}

	if (moduleOptions.getOptionOrDefault("ir.runPasses", true)) {
		ir::IRPassManager passManager(moduleOptions, &dumpHandler, statistics, &irPrintOptions);
		// The optimization passes are for the backends that execute the IR as
		// it is; a backend that optimizes on its own (MLIR, through LLVM) gets
		// the same cleanups from its pipeline, so by default the graph gets
		// only what the backends compiling it ask for. The option pins it
		// either way.
		if (moduleOptions.hasOption("ir.runOptimizationPasses")) {
			optimization = moduleOptions.getOptionOrDefault("ir.runOptimizationPasses", true)
			                   ? IROptimizationLevel::Full
			                   : IROptimizationLevel::None;
		}
		addOptimizationPasses(passManager, moduleOptions, optimization);
		if (hasCoroutineFunctions && coroLowering == "ir" &&
		    !moduleOptions.getOptionOrDefault("coro.disableSplit", false)) {
			passManager.addPass(std::make_unique<ir::CoroSplitPass>());
		}
		// Proves Nautilus-to-Nautilus calls noUnwind via whole-module
		// call-graph analysis, downgrading calls the trace-time heuristic
		// pessimistically marked exception-handling; see
		// NoThrowInferencePass.hpp. Must run before exception-region
		// preparation so a proven-noThrow function skips landing-pad
		// construction entirely.
		passManager.addPass(std::make_unique<ir::NoThrowInferencePass>());
		// Exception-region preparation: collects cleanup metadata for backends.
		// Terminal pass -- runs once after all optimisation. Every backend
		// lowers its landing pads from this side table, so it is not optional.
		passManager.addPass(std::make_unique<ir::ExceptionRegionPreparationPass>());
		// Records where every operation lands in a rendering of the final IR,
		// and publishes it on the graph for the backend. Strictly last: a map
		// is a snapshot, and any pass that mints or removes an operation after
		// it invalidates every line.
		//
		// Opt-in, because it renders the whole module to a string: only when
		// the MLIR backend is going to point DWARF line numbers at a
		// Nautilus-IR dump. `perf` needs this exactly as much as `debug`
		// does -- both are the MLIR backend's DebugInfoOptions::
		// emitDebugInfo() axis, mirrored here via raw options since this
		// file is backend-agnostic and cannot depend on the MLIR backend's
		// headers. Skipping it when only perf is set would not break
		// correctness (MLIRCompilationBackend falls back to computing the
		// map itself for a locationMap-less graph), only duplicate the work
		// IRLocationPass would otherwise have cached.
		const bool writesDwarfSource =
		    moduleOptions.getOptionOrDefault("debug", false) || moduleOptions.getOptionOrDefault("perf", false);
		if (writesDwarfSource) {
			passManager.addPass(std::make_unique<ir::IRLocationPass>());
		}
		passManager.run(*ir);
		dumpHandler.dump("after_ir_passes", "nautilus", [&]() { return ir->toString(irPrintOptions); });
	} else if (hasCoroutineFunctions && coroLowering == "ir" &&
	           !moduleOptions.getOptionOrDefault("coro.disableSplit", false)) {
		ir::IRPassManager passManager(moduleOptions, &dumpHandler, statistics, &irPrintOptions);
		passManager.addPass(std::make_unique<ir::CoroSplitPass>());
		passManager.addPass(std::make_unique<ir::ExceptionRegionPreparationPass>());
		passManager.run(*ir);
		dumpHandler.dump("after_ir_passes", "nautilus", [&]() { return ir->toString(irPrintOptions); });
	}

	if (hasCoroutineFunctions && coroLowering == "llvm") {
		for (auto* fn : ir->getFunctionOperations()) {
			if (fn == nullptr || !fn->hasAttribute("coroutine")) {
				continue;
			}
			fn->setAttribute("coroutine", "llvm");
			if (const auto fnId = ir->getFunctionTable().findByDefinition(fn); fnId != ir::INVALID_FUNCTION_ID) {
				ir->getFunctionTableMut().getMut(fnId).setDerivedAttributes(FunctionAttributes {});
			}
			CoroutineMetadata meta;
			meta.lowering = CoroutineMetadata::Lowering::LLVMSwitchABI;
			meta.frameSize = 64;
			meta.resultOffset = CoroFrameHeader::kResultOffset;
			meta.emissionName = ir->getEmissionName(fn);
			ir->setCoroutineMetadata(fn->getName(), std::move(meta));
		}
	}

	if (statistics != nullptr) {
		statistics->recordTimingMs("frontend.totalMs", frontendStart);
	}
	return ir;
}

std::unique_ptr<Executable> CompilationPipeline::compileIR(const std::shared_ptr<ir::IRGraph>& ir,
                                                           const std::string& backendName,
                                                           const engine::ModuleOptions& moduleOptions,
                                                           CompilationStatistics* statistics) const {
	const std::string coroLowering = moduleOptions.getOptionOrDefault<std::string>("coro.lowering", "ir");
	if (coroLowering == "llvm" && backendName != "mlir") {
		for (const auto* fn : ir->getFunctionOperations()) {
			if (fn != nullptr && fn->hasAttribute("coroutine")) {
				throw RuntimeException("Option 'coro.lowering = \"llvm\"' requires the 'mlir' backend, got '" +
				                       backendName + "'");
			}
		}
	}

	const CompilationUnitID compilationId = createCompilationUnitID();
	auto dumpHandler = DumpHandler(moduleOptions, compilationId);

	if (statistics != nullptr) {
		if (!statistics->contains("compilation.unitId")) {
			statistics->set("compilation.unitId", compilationId);
		}
		statistics->set("backend.name", backendName);
	}

	const auto backend = backends->getBackend(backendName);
	auto executable = backend->compile(ir, dumpHandler, moduleOptions, statistics);
	if (executable->getCoroutineMetadataMap().empty() && !ir->getCoroutineMetadata().empty()) {
		executable->setCoroutineMetadata(ir->getCoroutineMetadata());
	}
	executable->setGeneratedFiles(dumpHandler.getGeneratedFiles());
	return executable;
}

#else

std::shared_ptr<ir::IRGraph> CompilationPipeline::compileToIR(std::list<CompilableFunction>&,
                                                              const engine::ModuleOptions&, CompilationStatistics*,
                                                              IROptimizationLevel) const {
	throw RuntimeException("Jit not initialised");
}

std::unique_ptr<Executable> CompilationPipeline::compileIR(const std::shared_ptr<ir::IRGraph>&, const std::string&,
                                                           const engine::ModuleOptions&, CompilationStatistics*) const {
	throw RuntimeException("Jit not initialised");
}

#endif

IROptimizationLevel CompilationPipeline::irOptimizationLevel(std::initializer_list<std::string> backendNames) const {
	bool any = false;
	auto level = IROptimizationLevel::None;
	for (const auto& name : backendNames) {
		if (!backends->hasBackend(name)) {
			continue;
		}
		any = true;
		level = std::max(level, backends->getBackend(name)->irOptimizationLevel());
	}
	return any ? level : IROptimizationLevel::Full;
}

} // namespace nautilus::compiler
