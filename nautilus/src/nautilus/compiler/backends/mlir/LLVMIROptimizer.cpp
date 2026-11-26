

#include "nautilus/compiler/backends/mlir/LLVMIROptimizer.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include <algorithm>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Passes/PassBuilder.h>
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

LLVMIROptimizer::LLVMIROptimizer() = default;
LLVMIROptimizer::~LLVMIROptimizer() = default;

std::function<llvm::Error(llvm::Module*)>
LLVMIROptimizer::getLLVMOptimizerPipeline(const engine::Options& options, const DumpHandler& handler,
                                          std::unordered_map<std::string, size_t>* coroFrameSizes) {
	// Return LLVM optimizer pipeline.
	return [options, &handler, coroFrameSizes](llvm::Module* llvmIRModule) {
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

		// Promote string passthrough "presplitcoroutine" to LLVM's enum attribute
		// before plugin pre-opt hooks and LLVM's optimization/coroutine pipeline.
		std::vector<std::string> coroFuncNames;
		for (auto& func : *llvmIRModule) {
			if (func.isDeclaration()) {
				continue;
			}
			if (func.hasFnAttribute("presplitcoroutine") || func.hasFnAttribute(llvm::Attribute::PresplitCoroutine)) {
				func.removeFnAttr("presplitcoroutine");
				func.addFnAttr(llvm::Attribute::PresplitCoroutine);
				coroFuncNames.push_back(func.getName().str());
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

		const int optLevel = getOptimizationLevel(options);
		llvm::Error optimizedModule = llvm::Error::success();
		if (optLevel == 0 && !coroFuncNames.empty()) {
			// mlir::makeOptimizingTransformer skips the pass pipeline at -O0
			// (buildPerModuleDefaultPipeline asserts Level != O0), whereas
			// buildO0DefaultPipeline runs CoroEarly/CoroSplit/CoroCleanup.
			llvm::LoopAnalysisManager lam;
			llvm::FunctionAnalysisManager fam;
			llvm::CGSCCAnalysisManager cgam;
			llvm::ModuleAnalysisManager mam;
			llvm::PassBuilder pb(targetMachinePtr);
			pb.registerModuleAnalyses(mam);
			pb.registerCGSCCAnalyses(cgam);
			pb.registerFunctionAnalyses(fam);
			pb.registerLoopAnalyses(lam);
			pb.crossRegisterProxies(lam, fam, cgam, mam);
			llvm::ModulePassManager mpm = pb.buildO0DefaultPipeline(llvm::OptimizationLevel::O0);
			mpm.run(*llvmIRModule, mam);
		} else {
			auto optPipeline = ::mlir::makeOptimizingTransformer(optLevel, SIZE_LEVEL, targetMachinePtr);
			optimizedModule = optPipeline(llvmIRModule);
		}

		if (!optimizedModule && coroFrameSizes != nullptr) {
			for (const auto& fnName : coroFuncNames) {
				size_t frameSize = 0;
				if (const auto* resumeFn = llvmIRModule->getFunction(fnName + ".resume")) {
					if (!resumeFn->arg_empty()) {
						frameSize = std::max<size_t>(frameSize, resumeFn->getArg(0)->getDereferenceableBytes());
						frameSize = std::max<size_t>(frameSize, resumeFn->getArg(0)->getDereferenceableOrNullBytes());
					}
				}
				if (const auto* rampFn = llvmIRModule->getFunction(fnName)) {
					for (const auto& bb : *rampFn) {
						for (const auto& inst : bb) {
							const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
							if (call == nullptr) {
								continue;
							}
							const auto* callee = call->getCalledFunction();
							if (callee != nullptr && callee->getName() == "__nautilus_coro_alloc" &&
							    call->arg_size() >= 1) {
								if (const auto* ci = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(0))) {
									frameSize = std::max<size_t>(frameSize, static_cast<size_t>(ci->getZExtValue()));
								}
							}
						}
					}
				}
				frameSize = (std::max<size_t>(frameSize, 64) + 7U) & ~size_t {7U};
				(*coroFrameSizes)[fnName] = frameSize;
			}
		}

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
