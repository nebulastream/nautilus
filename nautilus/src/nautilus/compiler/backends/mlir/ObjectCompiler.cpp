#include "nautilus/compiler/backends/mlir/ObjectCompiler.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/MLIRPassManager.hpp"
#include "nautilus/compiler/backends/mlir/MLIRThreadState.hpp"
#include "nautilus/compiler/backends/mlir/SymbolPolicy.hpp"
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <llvm/ADT/StringMap.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/ExecutionEngine/Orc/CompileUtils.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/TargetParser/AArch64TargetParser.h>
#include <llvm/TargetParser/Host.h>
#include <mlir/Target/LLVMIR/Export.h>

namespace nautilus::compiler::mlir {

namespace {

bool isAddressConstant(const llvm::Value* value) {
	const auto* expression = llvm::dyn_cast<llvm::ConstantExpr>(value);
	if (expression == nullptr || expression->getOpcode() != llvm::Instruction::IntToPtr) {
		return false;
	}
	const auto* integer = llvm::dyn_cast<llvm::ConstantInt>(expression->getOperand(0));
	return integer != nullptr && !integer->isZero();
}

/// Whether the module has an integer constant as a pointer: an address of this process that the lowering of an
/// extension or an intrinsic put there. The lowering of the core refers to everything by symbol.
bool embedsAddress(const llvm::Module& module) {
	for (const auto& function : module) {
		for (const auto& instruction : llvm::instructions(function)) {
			if (const auto* cast = llvm::dyn_cast<llvm::IntToPtrInst>(&instruction)) {
				const auto* integer = llvm::dyn_cast<llvm::ConstantInt>(cast->getOperand(0));
				if (integer != nullptr && !integer->isZero()) {
					return true;
				}
			}
			for (const auto& operand : instruction.operands()) {
				if (isAddressConstant(operand.get())) {
					return true;
				}
			}
		}
	}
	return false;
}

/// The empty `asm` around an imported address (MLIRNirLowering.cpp) only hides where the address comes from.
void markAddressBarriers(llvm::Module& module) {
	for (auto& function : module) {
		for (auto& instruction : llvm::instructions(function)) {
			auto* call = llvm::dyn_cast<llvm::CallInst>(&instruction);
			const auto* code = call == nullptr ? nullptr : llvm::dyn_cast<llvm::InlineAsm>(call->getCalledOperand());
			if (code != nullptr && code->getAsmString().empty() && !code->hasSideEffects()) {
				call->setDoesNotAccessMemory();
				call->setDoesNotThrow();
				call->addFnAttr(llvm::Attribute::WillReturn);
			}
		}
	}
}

#if defined(__aarch64__)
/// Whether code that uses the feature `name` faults on a CPU without it. The other features of a target machine are
/// tuning. Linux reports only some of the extensions of an AArch64 CPU, and LLVM derives the others from its name, so
/// what counts here is LLVM's list of extensions, and the versions of the architecture (`v8.2a`), which stand for
/// several.
bool isInstructionSetFeature(llvm::StringRef name) {
	static const llvm::StringSet<> extensions = [] {
		llvm::StringSet<> names;
		for (const auto& extension : llvm::AArch64::Extensions) {
			names.insert(extension.PosTargetFeature.ltrim('+'));
		}
		return names;
	}();
	return extensions.contains(name) || name.starts_with("v8") || name.starts_with("v9");
}
#else
/// Whether code that uses the feature `name` faults on a CPU without it. Host detection knows every such feature; what
/// a target machine enables beyond them is tuning.
bool isInstructionSetFeature(llvm::StringRef name) {
	static const llvm::StringMap<bool> features = llvm::sys::getHostCPUFeatures();
	return features.contains(name);
}
#endif

} // namespace

MLIRNirModule lowerForObject(const nir::Module& module, const nirbackend::HostEnvironment& host,
                             const engine::Options& options) {
	auto& context = MLIRThreadState::current().context(options.getOptionOrDefault("mlir.enableMultithreading", false));
	MLIRIntrinsicManager intrinsics;
	if (options.getOptionOrDefault("mlir.enableIntrinsics", true)) {
		MLIRIntrinsicPluginRegistry::instance().registerAllIntrinsics(intrinsics);
	}
	return lowerNirToMLIR(context, module, host, options, &intrinsics, nullptr, &loaderSymbolPolicy());
}

std::unique_ptr<llvm::Module> translateForObject(MLIRNirModule& lowered, const engine::Options& options,
                                                 llvm::TargetMachine& machine, llvm::LLVMContext& context) {
	if (MLIRPassManager::lowerAndOptimizeMLIRModule(lowered.module, {}, debugInfoOptionsFromEngineOptions(options),
	                                                options.getOptionOrDefault<std::string>("mlir.passPipeline", ""),
	                                                false)) {
		throw RuntimeException("Could not lower and optimize MLIR module.");
	}
	auto llvmModule = ::mlir::translateModuleToLLVMIR(*lowered.module, context);
	if (!llvmModule) {
		throw RuntimeException("Could not translate the MLIR module to LLVM IR.");
	}
	llvmModule->setDataLayout(machine.createDataLayout());
	llvmModule->setTargetTriple(machine.getTargetTriple());
	llvmModule->setPICLevel(llvm::PICLevel::BigPIC);
	if (embedsAddress(*llvmModule)) {
		return nullptr;
	}
	markAddressBarriers(*llvmModule);
	return llvmModule;
}

std::vector<uint8_t> generateObject(llvm::Module& module, llvm::TargetMachine& machine) {
	auto object = llvm::orc::SimpleCompiler(machine)(module);
	if (!object) {
		throw RuntimeException("Could not generate the object: " + llvm::toString(object.takeError()));
	}
	const auto* begin = reinterpret_cast<const uint8_t*>((*object)->getBufferStart());
	return {begin, begin + (*object)->getBufferSize()};
}

bool transformsModule(const engine::Options& options) {
	const auto& hooks = getLLVMBackendHooks();
	return options.getOptionOrDefault("mlir.inline_invoke_calls", false) &&
	       (hooks.preOptModuleTransform || hooks.jitSymbolAddress || hooks.callNameOverride);
}

std::set<std::string> enabledFeatures(const llvm::TargetMachine& machine) {
	std::set<std::string> enabled;
	for (const auto& feature : machine.getMCSubtargetInfo()->getEnabledProcessorFeatures()) {
		if (isInstructionSetFeature(feature.Key)) {
			enabled.insert(feature.Key);
		}
	}
	return enabled;
}

std::string featuresOf(const llvm::TargetMachine& machine) {
	std::string text;
	for (const auto& name : enabledFeatures(machine)) {
		text += (text.empty() ? "+" : ",+") + name;
	}
	return text;
}

} // namespace nautilus::compiler::mlir
