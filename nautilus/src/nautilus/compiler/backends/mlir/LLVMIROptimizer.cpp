

#include "nautilus/compiler/backends/mlir/LLVMIROptimizer.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/LoopCounterHiding.hpp"
#include "nautilus/compiler/backends/mlir/MLIRThreadState.hpp"
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include <array>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/FileCollector.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <optional>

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

/// Runs the passes that @p addPasses adds to the pass manager it is given.
llvm::Error runLLVMPasses(
    llvm::Module& module, llvm::TargetMachine* targetMachine, const llvm::PipelineTuningOptions& tuning,
    llvm::function_ref<llvm::Error(llvm::PassBuilder& passBuilder, llvm::ModulePassManager& passes)> addPasses) {
	llvm::LoopAnalysisManager loopAnalyses;
	llvm::FunctionAnalysisManager functionAnalyses;
	llvm::CGSCCAnalysisManager cgsccAnalyses;
	llvm::ModuleAnalysisManager moduleAnalyses;

	llvm::PassInstrumentationCallbacks callbacks;
	hideLoopCountersFromSCCP(module, callbacks);

	// A file system of its own: the default is one object that all threads count references to, from code in this file.
	// LLVM creates it without the instrumentation of ThreadSanitizer, which then reports a race.
	llvm::PassBuilder passBuilder(targetMachine, tuning, std::nullopt, &callbacks,
	                              llvm::vfs::createPhysicalFileSystem());
	// The default alias-analysis pipeline, so GVN, DSE, LICM and friends see
	// the same alias information in a user-selected pipeline as in the -O levels.
	functionAnalyses.registerPass([&] { return passBuilder.buildDefaultAAPipeline(); });
	passBuilder.registerModuleAnalyses(moduleAnalyses);
	passBuilder.registerCGSCCAnalyses(cgsccAnalyses);
	passBuilder.registerFunctionAnalyses(functionAnalyses);
	passBuilder.registerLoopAnalyses(loopAnalyses);
	passBuilder.crossRegisterProxies(loopAnalyses, functionAnalyses, cgsccAnalyses, moduleAnalyses);

	llvm::ModulePassManager modulePasses;
	if (auto error = addPasses(passBuilder, modulePasses)) {
		return error;
	}
	modulePasses.run(module, moduleAnalyses);
	return llvm::Error::success();
}

/// Runs the passes of an -O level. This is mlir::makeOptimizingTransformer, which has no way to observe the passes.
llvm::Error runLLVMOptimizationLevel(llvm::Module& module, int level, llvm::TargetMachine* targetMachine) {
	const std::array levels {llvm::OptimizationLevel::O0, llvm::OptimizationLevel::O1, llvm::OptimizationLevel::O2,
	                         llvm::OptimizationLevel::O3};
	if (level < 0 || level >= static_cast<int>(levels.size())) {
		return llvm::createStringError(llvm::inconvertibleErrorCode(),
		                               "Invalid optimization level " + std::to_string(level));
	}
	llvm::PipelineTuningOptions tuning;
	tuning.LoopUnrolling = true;
	tuning.LoopInterleaving = true;
	tuning.LoopVectorization = true;
	tuning.SLPVectorization = true;
	return runLLVMPasses(module, targetMachine, tuning,
	                     [&](llvm::PassBuilder& passBuilder, llvm::ModulePassManager& passes) {
		                     passes.addPass(passBuilder.buildPerModuleDefaultPipeline(levels[level]));
		                     return llvm::Error::success();
	                     });
}

/// The pipeline `llvm.passPipeline=light`: the passes of -O2 that pay off for generated code, most of them once instead
/// of several times. What the inlining plugin splices in was optimized by clang already.
constexpr const char* LIGHT_PIPELINE =
    // the simplifications that the inliner needs to see the size of a function
    "always-inline,function(sroa,early-cse<memssa>,simplifycfg,instcombine<no-verify-fixpoint>),"
    "cgscc(inline),globaldce,"
    // loads, redundant computations and loops
    "function(sroa,early-cse<memssa>,instcombine<no-verify-fixpoint>,simplifycfg,loop-mssa(loop-rotate,licm),"
    "loop(indvars,loop-idiom,loop-deletion),gvn,dse,instcombine<no-verify-fixpoint>,simplifycfg,"
    // the target
    "loop-vectorize,loop-unroll<O2>,instcombine<no-verify-fixpoint>,simplifycfg)";

/// Runs a user-selected pass pipeline, in LLVM's textual new-pass-manager syntax
/// (`opt -passes=...`), instead of one of the fixed -O levels. `default<O2>`
/// names a preset, a comma-separated list such as `sroa,instcombine` runs those
/// passes in that order (nesting as in `function(loop-mssa(licm))` is allowed).
llvm::Error runLLVMPassPipeline(llvm::Module& module, const std::string& pipeline, llvm::TargetMachine* targetMachine) {
	return runLLVMPasses(module, targetMachine, llvm::PipelineTuningOptions(),
	                     [&](llvm::PassBuilder& passBuilder, llvm::ModulePassManager& passes) -> llvm::Error {
		                     if (auto error = passBuilder.parsePassPipeline(passes, pipeline)) {
			                     // createStringError, not make_error<StringError>: LLVM is built without
			                     // RTTI, so instantiating ErrorInfo<StringError> in this TU crashes (see
			                     // makeStringError in jit/MLIRJit.cpp).
			                     const std::string message = "Invalid LLVM pass pipeline '" + pipeline +
			                                                 "': " + llvm::toString(std::move(error));
			                     return llvm::createStringError(llvm::inconvertibleErrorCode(), message);
		                     }
		                     return llvm::Error::success();
	                     });
}

/// Marks the calls of functions that the module defines under the name of a library function, such as `labs`. LLVM
/// knows what the library function computes and would replace the call by that. A name alone is no such promise here.
void keepCallsOfOwnFunctions(llvm::Module& module) {
	const llvm::TargetLibraryInfoImpl library(llvm::Triple(module.getTargetTriple()));
	for (auto& function : module) {
		llvm::LibFunc known;
		if (function.isDeclaration() || !library.getLibFunc(function.getName(), known)) {
			continue;
		}
		for (auto* user : function.users()) {
			if (auto* call = llvm::dyn_cast<llvm::CallBase>(user);
			    call != nullptr && call->getCalledOperand() == &function) {
				call->addFnAttr(llvm::Attribute::NoBuiltin);
			}
		}
	}
}

/// Marks the calls that run in a loop, directly or through the function they are in, to be inlined if the callee is not
/// too large. All other calls are left to the cost model of LLVM's inliner.
///
/// LLVM has no profile that tells it which calls are hot, and its threshold leaves a helper of about a hundred
/// operations a call. In a loop that costs far more than the call: the loop is not vectorized and nothing is hoisted
/// out of the helper. Elsewhere the threshold is right, and keeps a module that calls a large helper from many places
/// from being compiled once per place. (The string attributes that adjust the threshold do not help: LLVM reads them
/// after its analysis, which stops at the unadjusted threshold.)
void inlineCallsInLoops(llvm::Module& module) {
	constexpr unsigned MAX_INSTRUCTIONS = 1000;
	llvm::SmallPtrSet<llvm::Function*, 8> calledInLoop;
	llvm::SmallVector<llvm::Function*, 8> worklist;
	const auto definedCallee = [](llvm::Instruction& instruction) -> llvm::Function* {
		auto* call = llvm::dyn_cast<llvm::CallBase>(&instruction);
		auto* callee = call != nullptr ? call->getCalledFunction() : nullptr;
		return callee != nullptr && !callee->isDeclaration() ? callee : nullptr;
	};
	const auto visit = [&](llvm::Instruction& instruction) {
		auto* callee = definedCallee(instruction);
		if (callee == nullptr) {
			return;
		}
		auto& call = llvm::cast<llvm::CallBase>(instruction);
		if (callee->getInstructionCount() <= MAX_INSTRUCTIONS && !call.isNoInline()) {
			call.addFnAttr(llvm::Attribute::AlwaysInline);
		}
		if (calledInLoop.insert(callee).second) {
			worklist.push_back(callee);
		}
	};
	for (auto& function : module) {
		// most functions call nothing that could be inlined: no loop analysis for them
		if (llvm::none_of(llvm::instructions(function), definedCallee)) {
			continue;
		}
		const llvm::DominatorTree dominators(function);
		const llvm::LoopInfo loops(dominators);
		for (const auto* loop : loops) {
			for (auto* block : loop->blocks()) {
				for (auto& instruction : *block) {
					visit(instruction);
				}
			}
		}
	}
	while (!worklist.empty()) {
		for (auto& instruction : llvm::instructions(*worklist.pop_back_val())) {
			visit(instruction);
		}
	}
}

} // namespace

LLVMIROptimizer::LLVMIROptimizer() = default;
LLVMIROptimizer::~LLVMIROptimizer() = default;

std::function<llvm::Error(llvm::Module*)> LLVMIROptimizer::getLLVMOptimizerPipeline(const engine::Options& options,
                                                                                    const DumpHandler& handler,
                                                                                    llvm::TargetMachine* machine) {
	// Return LLVM optimizer pipeline.
	return [options, &handler, machine](llvm::Module* llvmIRModule) {
		const std::string pinnedCpu = options.getOptionOrDefault<std::string>("mlir.targetCpu", "");
		// With debug info active, lower the codegen opt level to `Less`
		// (-O1 equivalent) so the register allocator does not collapse
		// separate SSA values into the same physical register.
		// `None` triggers fast-regalloc which spills everything to stack
		// and breaks LLVM's DWARF emission for dbg.value expressions.
		// Keyed on `enableDebug` alone: perf-only mode keeps the codegen
		// level the IR optimizer above chose.
		const auto debugInfoForCodegen = debugInfoOptionsFromEngineOptions(options);
		// The target machine of this thread is reused from compile to compile (M4.5); the pipeline runs
		// synchronously on the compiling thread. The `mlir.targetCpu` option pins the CPU (and drops the host
		// feature set) so IR-generation and optimization decisions -- most visibly the LLVM loop vectorizer's width --
		// are deterministic across machines, which the LLVM IR reference tests rely on. `engine.mlir.targetCpu` is the
		// option for users: the CPU with all of its features (07-serialization.md §2).
		const auto codegenLevel =
		    debugInfoForCodegen.enableDebug ? llvm::CodeGenOptLevel::Less : llvm::CodeGenOptLevel::Aggressive;
		llvm::TargetMachine* targetMachinePtr = machine;
		if (targetMachinePtr == nullptr) {
			auto& state = MLIRThreadState::current();
			targetMachinePtr =
			    pinnedCpu.empty()
			        ? &state.targetMachineFor(options.getOptionOrDefault<std::string>("engine.mlir.targetCpu", "host"),
			                                  codegenLevel)
			        : &state.targetMachine(pinnedCpu, codegenLevel);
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

		// Add target-specific attributes to all non-declaration functions in the module, also to those
		// that the transform added: what is left of them runs on the same CPU.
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

		// Nothing the module only declares is within reach of a 32-bit offset from its code. The bitcode that the
		// inlining plugin links was compiled for the host program, where `dso_local` and hidden visibility state the
		// opposite.
		for (auto& global : llvmIRModule->global_values()) {
			if (global.isDeclarationForLinker()) {
				global.setVisibility(llvm::GlobalValue::DefaultVisibility);
				global.setDSOLocal(false);
			}
		}

		keepCallsOfOwnFunctions(*llvmIRModule);
		if (getOptimizationLevel(options) > 0) {
			inlineCallsInLoops(*llvmIRModule);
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
				return runLLVMOptimizationLevel(*llvmIRModule, getOptimizationLevel(options), targetMachinePtr);
			}
			return runLLVMPassPipeline(*llvmIRModule, llvmPassPipeline == "light" ? LIGHT_PIPELINE : llvmPassPipeline,
			                           targetMachinePtr);
		}();
		if (const auto& hook = getLLVMBackendHooks().postOptModuleTransform; hook && !optimizedModule) {
			hook(*llvmIRModule);
		}

		handler.dump("after_llvm_generation", "ll", [&]() {
			std::string llvmIRString;
			llvm::raw_string_ostream llvmStringStream(llvmIRString);
			llvmIRModule->print(llvmStringStream, nullptr);
			return llvmIRString;
		});

		// A frame larger than the guard page below the stack must not reach past it: its pages are touched from the top
		// down. That is a matter of code generation alone, so the dumps are without the attribute.
		for (auto& function : *llvmIRModule) {
			if (!function.isDeclaration()) {
				function.addFnAttr("probe-stack", "inline-asm");
			}
		}

		return optimizedModule;
	};
}
} // namespace nautilus::compiler::mlir
