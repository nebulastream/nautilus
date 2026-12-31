#include "nautilus/compiler/backends/mlir/LinkNames.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/compiler/backends/mlir/ExceptionPersonality.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include <algorithm>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>
#include <set>
#include <span>
#include <stdexcept>
#include <utility>

namespace nautilus::compiler::mlir {

namespace {

/// Says at the calls of `function` what the declaration says about it, and removes it there. Declarations of one
/// function that promise different things can then become one, and every call keeps what the optimizer and the calling
/// convention know about it.
void moveAttributesToCalls(llvm::Function& function) {
	auto& context = function.getContext();
	for (auto* user : function.users()) {
		auto* call = llvm::dyn_cast<llvm::CallBase>(user);
		if (call != nullptr && call->getCalledOperand() == &function) {
			call->setAttributes(llvm::AttributeList::get(context, {call->getAttributes(), function.getAttributes()}));
		}
	}
	function.setAttributes({});
}

/// Code generation knows library functions by name, such as `memcmp`, and expands calls of them. A function of the
/// module or of the application that has such a name is not known to be the one of the library.
void callAsWritten(const llvm::GlobalValue& target) {
	for (auto* user : target.users()) {
		auto* call = llvm::dyn_cast<llvm::CallBase>(const_cast<llvm::User*>(user));
		if (call != nullptr && call->getCalledOperand() == &target) {
			call->addFnAttr(llvm::Attribute::NoBuiltin);
		}
	}
}

/// Makes `name` free, or returns the declaration that has it.
llvm::GlobalValue* claim(llvm::Module& module, const std::string& name) {
	auto* other = module.getNamedValue(name);
	if (other == nullptr || other->isDeclaration()) {
		return other;
	}
	if (!other->hasLocalLinkage()) {
		throw std::logic_error("mlir: two definitions of the symbol " + name);
	}
	other->setName(name + ".local"); // LLVM adds a number if that is taken as well
	return nullptr;
}

} // namespace

void defineDataObjects(llvm::Module& llvmModule, const nir::Module& module,
                       const std::vector<nir::PayloadImport>& imports) {
	for (const auto& import : imports) {
		auto* declared = import.cls == nir::ImportClass::Data ? llvmModule.getNamedGlobal(import.symbol) : nullptr;
		if (declared == nullptr) {
			continue;
		}
		const auto& record = module.data.at(import.index);
		const auto bytes = std::span(module.dataBytes).subspan(record.byteOffset, record.size);
		auto* content = llvm::ConstantDataArray::get(
		    llvmModule.getContext(), llvm::ArrayRef(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
		auto* defined = new llvm::GlobalVariable(llvmModule, content->getType(), /*isConstant=*/true,
		                                         llvm::GlobalValue::InternalLinkage, content);
		defined->setAlignment(llvm::Align(std::max(record.align, 1u)));
		declared->replaceAllUsesWith(defined);
		defined->takeName(declared);
		declared->eraseFromParent();
	}
}

std::string linkNameOf(const nir::Module& module, uint32_t extension) {
	nir::CalleeRecord callee {};
	callee.kind = static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
	callee.target = extension;
	const auto* info = nir::intrinsicOf(module, callee);
	if (info == nullptr) {
		throw std::logic_error("mlir: an intrinsic of the module is not registered");
	}
	return info->linkName;
}

std::vector<std::string> referredIntrinsics(const llvm::Module& llvmModule, const nir::Module& module,
                                            const std::vector<nir::PayloadImport>& imports) {
	std::set<std::string> names;
	for (const auto& import : imports) {
		if (import.cls != nir::ImportClass::Intrinsic) {
			continue;
		}
		const auto* global = llvmModule.getNamedValue(import.symbol);
		if (global != nullptr && !global->use_empty() && linkNameOf(module, import.index).empty()) {
			names.emplace(module.name(module.extensions.at(import.index).nameId));
		}
	}
	return {names.begin(), names.end()};
}

void giveLinkNames(llvm::Module& llvmModule, const nir::Module& module, const std::vector<nir::PayloadImport>& imports,
                   const nirbackend::LinkableRequest& request) {
	// Everything that gets a name is found by its old one, and gives that up before the first new one is assigned: a
	// kernel `hash` may well call a function of the application of that name.
	std::vector<std::pair<llvm::Function*, std::string>> exported;
	for (const auto& function : module.functions) {
		if (function.visibility == static_cast<uint8_t>(nir::Visibility::Exported)) {
			const auto name = module.name(function.nameId);
			auto* defined = llvmModule.getFunction(llvm::StringRef(name.data(), name.size()));
			if (defined == nullptr || defined->isDeclaration()) {
				throw std::logic_error("mlir: the exported function " + std::string(name) + " is not in the module");
			}
			exported.emplace_back(defined, request.prefix + std::string(name));
		}
	}
	std::vector<std::pair<llvm::GlobalValue*, std::string>> external;
	for (const auto& import : imports) {
		auto* declared = llvmModule.getNamedValue(import.symbol);
		if (declared == nullptr) {
			continue; // no use of it is left
		}
		if (import.cls == nir::ImportClass::Pointer) {
			external.emplace_back(declared, std::string(module.name(module.pointers.at(import.index).nameId)));
		} else if (import.cls == nir::ImportClass::Binding) {
			external.emplace_back(declared,
			                      runtime_binding::symbolName(module.name(module.bindings.at(import.index).nameId)));
		} else if (import.cls == nir::ImportClass::Intrinsic && !declared->use_empty()) {
			external.emplace_back(declared, linkNameOf(module, import.index));
		} else if (import.symbol == PAYLOAD_PERSONALITY) {
			// a linked object has unwind tables that the system knows, so it needs no bridge
			external.emplace_back(declared, PERSONALITY);
		}
	}
	for (const auto& [function, name] : exported) {
		function->setName("");
	}
	for (const auto& [declared, name] : external) {
		declared->setName("");
	}

	for (const auto& [function, name] : exported) {
		if (claim(llvmModule, name) != nullptr) {
			throw std::logic_error("mlir: the module defines and refers to the symbol " + name);
		}
		function->setName(name);
		callAsWritten(*function);
	}
	// a function that is also used as a value, and declared as data for that, stays a function
	std::stable_partition(external.begin(), external.end(),
	                      [](const auto& entry) { return llvm::isa<llvm::Function>(entry.first); });
	for (const auto& [declared, name] : external) {
		if (declared->use_empty()) {
			declared->eraseFromParent();
			continue;
		}
		if (auto* function = llvm::dyn_cast<llvm::Function>(declared)) {
			moveAttributesToCalls(*function);
		}
		callAsWritten(*declared);
		if (auto* same = claim(llvmModule, name)) {
			if (auto* function = llvm::dyn_cast<llvm::Function>(same)) {
				moveAttributesToCalls(*function);
			}
			declared->replaceAllUsesWith(same);
			declared->eraseFromParent();
		} else {
			declared->setName(name);
		}
	}

	// A constant that points to the symbol: a linker looks for a definition only if something refers to one. It is
	// `used`, so that `--gc-sections` keeps it.
	auto& context = llvmModule.getContext();
	if (claim(llvmModule, request.runtimeVersion) != nullptr) {
		throw std::logic_error("mlir: the module refers to the symbol " + request.runtimeVersion);
	}
	auto* version = new llvm::GlobalVariable(llvmModule, llvm::Type::getInt8Ty(context), /*isConstant=*/true,
	                                         llvm::GlobalValue::ExternalLinkage, nullptr, request.runtimeVersion);
	auto* reference =
	    new llvm::GlobalVariable(llvmModule, version->getType(), /*isConstant=*/true,
	                             llvm::GlobalValue::InternalLinkage, version, "nautilus_aot_runtime_version");
	llvm::appendToUsed(llvmModule, {reference});
}

} // namespace nautilus::compiler::mlir
