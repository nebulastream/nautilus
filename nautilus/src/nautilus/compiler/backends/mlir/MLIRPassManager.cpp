

#include "nautilus/compiler/backends/mlir/MLIRPassManager.hpp"
#include "nautilus/compiler/backends/mlir/PropagatePersonalityPass.hpp"
#include "nautilus/compiler/backends/mlir/debug/EmitDbgValuePass.hpp"
#include "nautilus/compiler/backends/mlir/debug/NormalizeInlineLocationsPass.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <fmt/format.h>
#include <mlir/Conversion/ArithToLLVM/ArithToLLVM.h>
#include <mlir/Conversion/ControlFlowToLLVM/ControlFlowToLLVM.h>
#include <mlir/Conversion/FuncToLLVM/ConvertFuncToLLVMPass.h>
#include <mlir/Conversion/MathToLLVM/MathToLLVM.h>
#include <mlir/Conversion/ReconcileUnrealizedCasts/ReconcileUnrealizedCasts.h>
#include <mlir/Dialect/LLVMIR/Transforms/Passes.h>
#include <mlir/ExecutionEngine/OptUtils.h>
#include <mlir/Pass/PassManager.h>
#include <mlir/Pass/PassRegistry.h>
#include <mlir/Transforms/Passes.h>
#include <mutex>

namespace nautilus::compiler::mlir {

using namespace ::mlir;

/// The configuration of the canonicalizer, with a bound on its rewrites.
///
/// The greedy driver behind the canonicalizer has no limit of its own. It does not terminate on a loop it has itself
/// made unreachable by folding a branch: with the entry edge gone the loop counter becomes its own operand
/// (`%i = arith.addi %i, %c0`), and the fold of `addi(x, 0)` then returns the operation's own result, which the driver
/// takes for an in-place update and repeats forever. The bound is 64 rewrites per operation of the module (at least
/// 65,536); a function that reaches it keeps valid IR, and LLVM removes the dead loop.
mlir::GreedyRewriteConfig boundedRewrites(mlir::ModuleOp module) {
	int64_t operations = 0;
	module->walk([&](mlir::Operation*) { ++operations; });
	mlir::GreedyRewriteConfig config;
	config.setMaxNumRewrites(std::max<int64_t>(int64_t {1} << 16, operations * 64));
	return config;
}

/// The inliner, which also canonicalizes every function.
std::unique_ptr<mlir::Pass> createBoundedInlinerPass(mlir::ModuleOp module) {
	return mlir::createInlinerPass({}, [config = boundedRewrites(module)](mlir::OpPassManager& pipeline) {
		pipeline.addPass(mlir::createCanonicalizerPass(config));
	});
}

/**
 * @brief Takes a OptimizationPass Enum and returns the corresponding mlir
 * optimization pass.
 *
 * @param optimizationPass: Used to get the correct mlir optimization pass.
 * @param module: The module the pass will run on.
 * @return std::unique_ptr<mlir::Pass>: MLIR optimization pass corresponding to
 * supplied Enum.
 */
std::unique_ptr<mlir::Pass> getMLIROptimizationPass(MLIRPassManager::OptimizationPass optimizationPass,
                                                    mlir::ModuleOp module) {
	switch (optimizationPass) {
	case MLIRPassManager::OptimizationPass::Inline:
		return createBoundedInlinerPass(module);
	case MLIRPassManager::OptimizationPass::Canonicalize:
		return mlir::createCanonicalizerPass(boundedRewrites(module));
	}
	throw NotImplementedException("pass is not supported");
}

namespace {

/// Makes the generic MLIR transform passes (canonicalize, cse, sccp, inline,
/// symbol-dce, ...) addressable by name from a textual pass pipeline.
void registerTransformPassesOnce() {
	static std::once_flag registered;
	std::call_once(registered, [] { ::mlir::registerTransformsPasses(); });
}

} // namespace

int MLIRPassManager::lowerAndOptimizeMLIRModule(mlir::OwningOpRef<mlir::ModuleOp>& module,
                                                const std::vector<OptimizationPass>& optimizationPasses,
                                                const DebugInfoOptions& debugInfo, const std::string& passPipeline,
                                                bool verifyPasses) {
	mlir::PassManager passManager(module->getContext());
	passManager.enableVerifier(verifyPasses);

	const bool debugEnabled = debugInfo.enableDebug;
	// Debugging wants predictable, un-inlined frames to step through, so it
	// skips the inliner entirely. A perf-only compile keeps it: MLIR's
	// inliner rewrites locations into inlinedAt chains, one level per inlined
	// hop, which is what lets a profile attribute an inlined callee's time to
	// where it was called from -- the actual point of profiling
	// production-optimized code. It also leaves some frames with no source
	// position at all, which the debug-info passes below must not be handed
	// -- see NormalizeInlineLocationsPass.
	const bool skipInliner = debugEnabled;

	if (!passPipeline.empty()) {
		// An explicit pipeline replaces the default one, debug info or not:
		// whoever names passes wants exactly those. "none" runs no optimization
		// pass at all (MLIR's parser rejects an empty pipeline such as
		// `builtin.module()`).
		if (passPipeline != "none") {
			registerTransformPassesOnce();
			std::string parseError;
			llvm::raw_string_ostream parseErrorStream(parseError);
			if (mlir::failed(mlir::parsePassPipeline(passPipeline, passManager, parseErrorStream))) {
				parseErrorStream.flush();
				throw RuntimeException(fmt::format("Invalid MLIR pass pipeline '{}': {}", passPipeline, parseError));
			}
			// Passes such as the inliner can move landing pads between functions.
			passManager.addPass(createPropagatePersonalityPass());
		}
	} else if (!skipInliner) {
		if (!optimizationPasses.empty()) {
			for (auto optimizationPass : optimizationPasses) {
				passManager.addPass(getMLIROptimizationPass(optimizationPass, *module));
			}
		} else {
			passManager.addPass(createBoundedInlinerPass(*module));
		}
		// The inliner moves landing pads into callers without carrying the
		// callee's `personality` attribute along; restore it before
		// convert-func-to-llvm forwards it onto the llvm.func.
		passManager.addPass(createPropagatePersonalityPass());
	}

	// Apply lowering passes.
	passManager.addPass(mlir::createConvertMathToLLVMPass());
	passManager.addPass(mlir::createConvertFuncToLLVMPass());
	passManager.addPass(mlir::createConvertControlFlowToLLVMPass());
	passManager.addPass(mlir::createArithToLLVMConversionPass());
	passManager.addPass(mlir::createReconcileUnrealizedCastsPass());

	// Materialize a DISubprogram on every llvm.func.  Required so that
	// the FileLineColLocs MLIRLoweringProvider attached (from positions in
	// the Nautilus IR dump) translate into valid DWARF line tables; it may
	// already have attached a DISubprogramAttr itself, in which case this
	// pass is a no-op on that function.
	if (debugInfo.emitDebugInfo()) {
		// DIScopeForLLVMFuncOpPass dereferences the file location of an
		// inlined-call frame without checking that one was found, at the first
		// level and again at every level it recurses through. A frame the
		// inliner left without a source position -- routine for a materialized
		// constant -- therefore crashes the compile outright. This drops
		// exactly those frames and keeps the rest, at any depth.
		passManager.addPass(createNormalizeInlineLocationsPass());
		// Full emission (not the default LineTablesOnly) is only needed
		// when stepping: it keeps the DILocalVariables / dbg.value records
		// EmitDbgValuePass is about to insert for `$N`. A perf-only compile
		// has no such records to keep, and jitdump only reads line tables,
		// so LineTablesOnly is both sufficient and cheaper there.
		mlir::LLVM::DIScopeForLLVMFuncOpPassOptions scopeOpts;
		scopeOpts.emissionKind =
		    debugEnabled ? mlir::LLVM::DIEmissionKind::Full : mlir::LLVM::DIEmissionKind::LineTablesOnly;
		passManager.addPass(mlir::LLVM::createDIScopeForLLVMFuncOpPass(scopeOpts));
		// Emit llvm.intr.dbg.value intrinsics for each Nautilus SSA
		// value so GDB/LLDB can resolve `p $N` at a breakpoint (when
		// `enableDebug`), and/or fuse per-block and region() scopes onto
		// every op so a line table exists at all (always, when this pass
		// runs).  Must run after the subprogram pass because dbg.value's
		// DILocalVariable requires a DISubprogram scope.
		passManager.addPass(createEmitDbgValuePass());
	}

	// Run passes.
	if (mlir::failed(passManager.run(*module))) {
		llvm::errs() << "MLIRPassManager::lowerAndOptimizeMLIRModule: Failed to "
		                "apply passes to generated MLIR"
		             << '\n';
		return 1;
	}
	return 0;
}
} // namespace nautilus::compiler::mlir
