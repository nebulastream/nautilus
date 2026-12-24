#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>
#include <string>

namespace nautilus::compiler::asmjit {

ExtensionLowerings& ExtensionLowerings::instance() {
	static ExtensionLowerings lowerings;
	return lowerings;
}

ModuleExtensions::ModuleExtensions(const nir::Module& module, arch::Compiler& compiler, ExtensionOperands& operands,
                                   const engine::Options& options) {
	// (`module.extensions` does not tell: the names of operations and types are added when a module is written)
	const auto& factories = ExtensionLowerings::instance().factories();
	if (factories.empty() || std::none_of(module.insts.begin(), module.insts.end(),
	                                      [](const nir::Inst& inst) { return inst.op >= nir::FIRST_EXTENSION_OP; })) {
		return;
	}
	for (const auto& factory : factories) {
		lowerings_.push_back(factory(module, compiler, operands, options));
	}
}

ExtensionLowering* ModuleExtensions::findOperation(uint16_t opcode) const {
	for (const auto& lowering : lowerings_) {
		if (lowering->lowersOperation(opcode)) {
			return lowering.get();
		}
	}
	return nullptr;
}

ExtensionLowering& ModuleExtensions::operation(uint16_t opcode) const {
	if (auto* lowering = findOperation(opcode)) {
		return *lowering;
	}
	const auto* info = ext::ExtensionRegistry::instance().op(opcode);
	throw NotImplementedException("asmjit: the extension operation " +
	                              (info != nullptr ? "'" + info->name + "'" : std::to_string(opcode)) +
	                              " has no lowering");
}

ExtensionLowering& ModuleExtensions::type(nir::TypeId type) const {
	for (const auto& lowering : lowerings_) {
		if (lowering->lowersType(type)) {
			return *lowering;
		}
	}
	const auto* info = ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(type));
	throw NotImplementedException(
	    "asmjit: values of the extension type " +
	    (info != nullptr ? "'" + info->name + "'" : std::to_string(static_cast<unsigned>(type))) +
	    " are not supported");
}

ExtensionLowering* ModuleExtensions::ownerOf(const ::asmjit::BaseReg& r) const {
	for (const auto& lowering : lowerings_) {
		if (lowering->ownsRegister(r)) {
			return lowering.get();
		}
	}
	return nullptr;
}

} // namespace nautilus::compiler::asmjit
