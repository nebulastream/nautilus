#pragma once
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include <mlir/IR/BuiltinOps.h>
#include <mlir/Pass/Pass.h>
#include <string>
#include <vector>

namespace nautilus::compiler::mlir {

// The MLIRPassManager takes a generated MLIR module,
// and applies configured lowering & optimization passes to it.
class MLIRPassManager {
public:
	enum class OptimizationPass : uint8_t { Inline, Canonicalize };

	// Run the lowering/optimization pipeline on `module`.  When
	// `debugInfo.enable` is true, inserts the
	// Nautilus debug-info passes (location snapshot for mlir source
	// mode, DIScopeForLLVMFuncOp to materialize a DISubprogram on every
	// llvm.func).  Returns non-zero on pass-pipeline failure.
	//
	// `passPipeline` selects the optimization passes that run before the
	// lowering to the LLVM dialect, in MLIR's textual pass-pipeline syntax
	// (`mlir-opt --pass-pipeline`), e.g. `inline,canonicalize,cse` or
	// `func.func(sroa),canonicalize`. Empty keeps the default, which is
	// `optimizationPasses`, or the inliner if that is empty too;
	// `none` runs no optimization pass at all. The lowering passes
	// that follow are fixed. A malformed or unknown pipeline throws a
	// RuntimeException carrying the parser's message.
	static int lowerAndOptimizeMLIRModule(::mlir::OwningOpRef<::mlir::ModuleOp>& module,
	                                      const std::vector<OptimizationPass>& optimizationPasses,
	                                      const DebugInfoOptions& debugInfo = {}, const std::string& passPipeline = {},
	                                      bool verifyPasses = true);
};
} // namespace nautilus::compiler::mlir
