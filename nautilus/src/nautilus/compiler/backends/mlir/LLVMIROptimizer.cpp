

#include "nautilus/compiler/backends/mlir/LLVMIROptimizer.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Module.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/FileCollector.h>
#include <mlir/ExecutionEngine/OptUtils.h>

namespace nautilus::compiler::mlir {

int getOptimizationLevel(const engine::Options& options) {
	// When debug info is active, clamp to -O0 regardless of the user's
	// request.  At -O3 the IR pipeline runs SROA/DSE/GVN and codegen runs
	// aggressive register allocation — every $N SSA value lives only as
	// long as the single register holding it, so once the next add
	// overwrites that register GDB reads the wrong value for the earlier
	// variable.  -O0 skips those passes and keeps a one-to-one mapping
	// between our dbg.value records and the values the user sees.  The
	// explicit `optimizationLevel` option still takes precedence so
	// a caller can override this for diagnostic purposes.
	const int defaultLevel = debugInfoOptionsFromEngineOptions(options).enableDebug ? 0 : 3;
	return options.getOptionOrDefault("optimizationLevel", defaultLevel);
}

namespace {

/// Runs a user-selected pass pipeline, in LLVM's textual new-pass-manager syntax
/// (`opt -passes=...`), instead of one of the fixed -O levels. `default<O2>`
/// names a preset, a comma-separated list such as `sroa,instcombine` runs those
/// passes in that order (nesting as in `function(loop-mssa(licm))` is allowed).
llvm::Error runLLVMPassPipeline(llvm::Module& module, const std::string& pipeline, llvm::TargetMachine* targetMachine) {
	llvm::LoopAnalysisManager loopAnalyses;
	llvm::FunctionAnalysisManager functionAnalyses;
	llvm::CGSCCAnalysisManager cgsccAnalyses;
	llvm::ModuleAnalysisManager moduleAnalyses;

	llvm::PassBuilder passBuilder(targetMachine);
	// The default alias-analysis pipeline, so GVN, DSE, LICM and friends see
	// the same alias information as in the -O levels.
	functionAnalyses.registerPass([&] { return passBuilder.buildDefaultAAPipeline(); });
	passBuilder.registerModuleAnalyses(moduleAnalyses);
	passBuilder.registerCGSCCAnalyses(cgsccAnalyses);
	passBuilder.registerFunctionAnalyses(functionAnalyses);
	passBuilder.registerLoopAnalyses(loopAnalyses);
	passBuilder.crossRegisterProxies(loopAnalyses, functionAnalyses, cgsccAnalyses, moduleAnalyses);

	llvm::ModulePassManager modulePasses;
	if (auto error = passBuilder.parsePassPipeline(modulePasses, pipeline)) {
		// createStringError, not make_error<StringError>: LLVM is built without
		// RTTI, so instantiating ErrorInfo<StringError> in this TU crashes (see
		// makeStringError in jit/MLIRJit.cpp).
		const std::string message =
		    "Invalid LLVM pass pipeline '" + pipeline + "': " + llvm::toString(std::move(error));
		return llvm::createStringError(llvm::inconvertibleErrorCode(), message);
	}
	modulePasses.run(module, moduleAnalyses);
	return llvm::Error::success();
}

} // namespace

LLVMIROptimizer::LLVMIROptimizer() = default;
LLVMIROptimizer::~LLVMIROptimizer() = default;

std::function<llvm::Error(llvm::Module*)> LLVMIROptimizer::getLLVMOptimizerPipeline(const engine::Options& options,
                                                                                    const DumpHandler& handler) {
	// Return LLVM optimizer pipeline.
	return [options, &handler](llvm::Module* llvmIRModule) {
		// Currently, we do not increase the sizeLevel requirement of the
		// optimizingTransformer beyond 0.
		constexpr int SIZE_LEVEL = 0;
		// Create A target-specific target machine for the host. The `mlir.targetCpu`
		// option pins the CPU (and drops the host feature set) so IR-generation and
		// optimization decisions — most visibly the LLVM loop vectorizer's width —
		// are deterministic across machines. This is what the LLVM IR reference
		// tests rely on; without the pin, a runner with AVX-512 vectorizes wider
		// than one without, so the generated IR differs run to run.
		auto tmBuilderOrError = llvm::orc::JITTargetMachineBuilder::detectHost();
		const std::string pinnedCpu = options.getOptionOrDefault<std::string>("mlir.targetCpu", "");
		if (!pinnedCpu.empty()) {
			tmBuilderOrError->setCPU(pinnedCpu);
			// Pin an explicit baseline feature set (rather than leaving the
			// host's) so TTI-driven decisions are deterministic. A non-empty
			// feature string also keeps the reference-IR normalizer's
			// target-features stripping effective.
			tmBuilderOrError->setFeatures("+64bit,+sse2");
		}
		auto targetMachine = tmBuilderOrError->createTargetMachine();
		llvm::TargetMachine* targetMachinePtr = targetMachine->get();
		// With debug info active, lower the codegen opt level to `Less`
		// (-O1 equivalent) so the register allocator does not collapse
		// separate SSA values into the same physical register.
		// `None` triggers fast-regalloc which spills everything to stack
		// and breaks LLVM's DWARF emission for dbg.value expressions.
		// Keyed on `enableDebug` alone: perf-only mode keeps the codegen
		// level the IR optimizer above chose.
		const auto debugInfoForCodegen = debugInfoOptionsFromEngineOptions(options);
		targetMachinePtr->setOptLevel(debugInfoForCodegen.enableDebug ? llvm::CodeGenOptLevel::Less
		                                                              : llvm::CodeGenOptLevel::Aggressive);

		// Add target-specific attributes to all non-declaration functions in the module.
		for (auto& func : *llvmIRModule) {
			if (func.isDeclaration()) {
				continue;
			}
			func.addAttributeAtIndex(
			    ~0, llvm::Attribute::get(llvmIRModule->getContext(), "target-cpu", targetMachinePtr->getTargetCPU()));
			func.addAttributeAtIndex(~0, llvm::Attribute::get(llvmIRModule->getContext(), "target-features",
			                                                  targetMachinePtr->getTargetFeatureString()));
			func.addAttributeAtIndex(
			    ~0, llvm::Attribute::get(llvmIRModule->getContext(), "tune-cpu", targetMachinePtr->getTargetCPU()));
			// At -O3 LLVM omits frame pointers by default, so a
			// frame-pointer-based unwinder cannot walk out of a JIT frame into
			// the host application's stack. That is true of `perf record -g`
			// out of process and of an in-process sampler's callchain alike,
			// so both `perf` and `perf.sample` ask for this. Cheap either way.
			if (debugInfoForCodegen.emitPerfMetadata() && debugInfoForCodegen.perfFramePointers) {
				func.addAttributeAtIndex(~0, llvm::Attribute::get(llvmIRModule->getContext(), "frame-pointer", "all"));
			}
		}

		// When debug info was requested during MLIR lowering, the translated
		// LLVM module needs the `Debug Info Version` and `Dwarf Version` module
		// flags so LLVM's codegen emits the DWARF sections that GDB's JIT
		// interface (and PerfSupportPlugin's DWARFContext) read.  MLIR's
		// DebugTranslation only sets these when a DICompileUnit is present in
		// the module; we defensively add them regardless so that a bare
		// function with only FileLineColLocs still yields a valid line table.
		// `emitDebugInfo()`: a perf-only compile needs these flags just as
		// much as a debug one to get a DWARF line table at all.
		const auto debugInfo = debugInfoOptionsFromEngineOptions(options);
		if (debugInfo.emitDebugInfo()) {
			if (!llvmIRModule->getModuleFlag("Debug Info Version")) {
				llvmIRModule->addModuleFlag(llvm::Module::Warning, "Debug Info Version", llvm::DEBUG_METADATA_VERSION);
			}
			if (!llvmIRModule->getModuleFlag("Dwarf Version")) {
				llvmIRModule->addModuleFlag(llvm::Module::Warning, "Dwarf Version", debugInfo.dwarfVersion);
			}
		}

		// Apply optional pre-optimization module transforms installed by plugins
		// (e.g. the inlining plugin's JIT-time LLVM inliner).
		if (options.getOptionOrDefault("mlir.inline_invoke_calls", false)) {
			if (const auto& hook = getLLVMBackendHooks().preOptModuleTransform) {
				hook(*llvmIRModule);
			}
		}

		// Dump LLVM IR BEFORE optimization so tests / developers can see
		// which debug intrinsics survived MLIR -> LLVM translation but
		// before LLVM's opt pipeline potentially strips them.
		handler.dump("before_llvm_optimization", "ll", [&]() {
			std::string llvmIRString;
			llvm::raw_string_ostream llvmStringStream(llvmIRString);
			llvmIRModule->print(llvmStringStream, nullptr);
			return llvmIRString;
		});

		// `llvm.passPipeline` replaces the fixed -O level with an explicit pass
		// pipeline; unset keeps `optimizationLevel` (default -O3, -O0 with debug).
		const auto llvmPassPipeline = options.getOptionOrDefault<std::string>("llvm.passPipeline", "");
		// (An llvm::Error must be checked before it is overwritten, so it is
		// produced by a single expression instead of being assigned twice.)
		auto optimizedModule = [&]() -> llvm::Error {
			if (llvmPassPipeline.empty()) {
				auto optPipeline =
				    ::mlir::makeOptimizingTransformer(getOptimizationLevel(options), SIZE_LEVEL, targetMachinePtr);
				return optPipeline(llvmIRModule);
			}
			return runLLVMPassPipeline(*llvmIRModule, llvmPassPipeline, targetMachinePtr);
		}();

		handler.dump("after_llvm_generation", "ll", [&]() {
			std::string llvmIRString;
			llvm::raw_string_ostream llvmStringStream(llvmIRString);
			llvmIRModule->print(llvmStringStream, nullptr);
			return llvmIRString;
		});

		return optimizedModule;
	};
}
} // namespace nautilus::compiler::mlir
