#include "llvm/Config/llvm-config.h"
#include "llvm/IR/InstrTypes.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
// LLVM 22 moved PassPlugin.h from llvm/Passes to llvm/Plugins.
#if LLVM_VERSION_MAJOR >= 22
#include "llvm/Plugins/PassPlugin.h"
#else
#include "llvm/Passes/PassPlugin.h"
#endif

namespace nautilus::passes {

/// Keeps every call of the source a call of its own, with a return address of its own. The tracer tells operations
/// apart by the return addresses on the stack: one call made of two is one place in the code to it, where paths merge.
class KeepCallSitesPass : public llvm::PassInfoMixin<KeepCallSitesPass> {
public:
	static llvm::PreservedAnalyses run(llvm::Module& module, llvm::ModuleAnalysisManager&) {
		for (auto& function : module) {
			if (function.isDeclaration()) {
				continue;
			}
			// The outliner (AArch64, -Oz) moves equal machine code, calls included, into a function of its own.
			addNoOutline(function);
			for (auto& block : function) {
				for (auto& instruction : block) {
					auto* call = llvm::dyn_cast<llvm::CallBase>(&instruction);
					if (call != nullptr && !call->isInlineAsm() && !llvm::isa<llvm::IntrinsicInst>(call)) {
						keep(*call);
					}
				}
			}
		}
		return llvm::PreservedAnalyses::none();
	}

	/// Also at -O0 and for functions with `optnone`: a linker may still optimize them.
	static bool isRequired() {
		return true;
	}

private:
	static void keep(llvm::CallBase& call) {
		// Respected by sinking, hoisting and tail merging, on LLVM IR and on machine code, and passed on by the
		// inliner.
		call.addFnAttr(llvm::Attribute::NoMerge);
		// A tail call takes the caller off the stack, and with it the return address that tells the caller's call.
		if (auto* plain = llvm::dyn_cast<llvm::CallInst>(&call); plain != nullptr && !plain->isMustTailCall()) {
			plain->setTailCallKind(llvm::CallInst::TCK_NoTail);
		}
	}

	static void addNoOutline(llvm::Function& function) {
		// a string until LLVM made it an attribute of its own
		const auto kind = llvm::Attribute::getAttrKindFromName("nooutline");
		if (kind != llvm::Attribute::None) {
			function.addFnAttr(kind);
		} else {
			function.addFnAttr("nooutline");
		}
	}
};

} // namespace nautilus::passes

extern "C" LLVM_ATTRIBUTE_WEAK LLVM_ATTRIBUTE_VISIBILITY_DEFAULT llvm::PassPluginLibraryInfo llvmGetPassPluginInfo() {
	return {LLVM_PLUGIN_API_VERSION, "NautilusKeepCallSites", "0.0.1", [](llvm::PassBuilder& builder) {
		        // before the first optimization, as long as every call of the source is there
		        builder.registerPipelineStartEPCallback([](llvm::ModulePassManager& passes, auto&&...) {
			        passes.addPass(nautilus::passes::KeepCallSitesPass {});
		        });
	        }};
}
