
#include "nautilus/compiler/backends/mlir/JITCompiler.hpp"
#include "fmt/format.h"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/MLIRLoweringProvider.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <llvm/Support/Error.h>
#include <mlir/ExecutionEngine/OptUtils.h>
#include <mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h>
#include <mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h>
#include <mlir/Target/LLVMIR/Export.h>

namespace nautilus::compiler::mlir {

std::unique_ptr<MLIRJit> JITCompiler::jitCompileModule(
    ::mlir::OwningOpRef<::mlir::ModuleOp>& mlirModule, llvm::function_ref<llvm::Error(llvm::Module*)> optPipeline,
    const std::vector<std::string>& jitProxyFunctionSymbols, const std::vector<void*>& jitProxyFunctionTargetAddresses,
    llvm::CodeGenOptLevel codeGenOptLevel, bool enableDebuggerSupport, bool enablePerfSupport, bool perfEmitDebugInfo,
    bool perfEmitUnwindInfo, bool perfRegionSymbols, bool enableJitSymbolRegistration,
    const std::string& compilationUnitId) {

	// Register the translation from MLIR to LLVM IR, which must happen before we
	// can JIT-compile.
	::mlir::registerBuiltinDialectTranslation(*mlirModule->getContext());
	::mlir::registerLLVMDialectTranslation(*mlirModule->getContext());

	MLIRJit::Options jitOptions;
	jitOptions.codeGenOptLevel = codeGenOptLevel;
	jitOptions.transformer = optPipeline;
	jitOptions.enableDebuggerSupport = enableDebuggerSupport;
	jitOptions.enablePerfSupport = enablePerfSupport;
	jitOptions.perfEmitDebugInfo = perfEmitDebugInfo;
	jitOptions.perfEmitUnwindInfo = perfEmitUnwindInfo;
	jitOptions.perfRegionSymbols = perfRegionSymbols;
	jitOptions.enableJitSymbolRegistration = enableJitSymbolRegistration;
	jitOptions.compilationUnitId = compilationUnitId;
	jitOptions.callees = jitProxyFunctionTargetAddresses;

	auto maybeJit = MLIRJit::create(*mlirModule, jitOptions);
	// The LLVM pass pipeline runs inside create() (see `llvm.passPipeline`), so
	// a bad pipeline surfaces here. An assert alone is compiled out in release
	// builds, and reading the value of a failed Expected is undefined behavior.
	if (!maybeJit) {
		throw RuntimeException(
		    fmt::format("Could not create the JIT execution engine: {}", llvm::toString(maybeJit.takeError())));
	}

	// We register all external functions (symbols) that we do not inline.
	const auto runtimeSymbolMap = [&](llvm::orc::MangleAndInterner interner) {
		auto symbolMap = llvm::orc::SymbolMap();
		for (int i = 0; i < (int) jitProxyFunctionSymbols.size(); ++i) {
			auto address = jitProxyFunctionTargetAddresses.at(i);
			symbolMap[interner(jitProxyFunctionSymbols.at(i))] = {llvm::orc::ExecutorAddr::fromPtr(address),
			                                                      llvm::JITSymbolFlags::Exported};
		}

		// Let plugins contribute additional (name -> address) entries to the
		// ORC symbol map (e.g. the inlining plugin adds the hex-formatted
		// runtime addresses of inlinable helpers so linked bitcode resolves).
		if (const auto& hook = getLLVMBackendHooks().jitSymbolContributor) {
			hook([&](const std::string& name, void* addr) {
				symbolMap[interner(name)] = {llvm::orc::ExecutorAddr::fromPtr(addr), llvm::JITSymbolFlags::Exported};
			});
		}
		return symbolMap;
	};
	auto& jit = maybeJit.get();
	jit->registerSymbols(runtimeSymbolMap);
	return std::move(jit);
}
} // namespace nautilus::compiler::mlir
