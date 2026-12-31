#include "nautilus/compiler/backends/mlir/SymbolPolicy.hpp"
#include "nautilus/compiler/backends/mlir/ExceptionPersonality.hpp"
#include <stdexcept>

namespace nautilus::compiler::mlir {

namespace {

class LoaderSymbolPolicy final : public SymbolPolicy {
public:
	std::string external(const nir::Module& /*module*/, const SymbolReference& reference) const override {
		auto name = prefix(reference.cls) + std::to_string(reference.index);
		if (reference.use == SymbolReference::Use::Address) {
			name += ".addr";
		}
		if (reference.declaration != 0) {
			name += "." + std::to_string(reference.declaration);
		}
		return name;
	}

	std::string function(const nir::Module& module, uint32_t index) const override {
		return std::string(module.name(module.functions[index].nameId));
	}

	const char* personality() const override {
		return PAYLOAD_PERSONALITY;
	}

private:
	static std::string prefix(nir::ImportClass cls) {
		switch (cls) {
		case nir::ImportClass::Pointer:
			return "__nautilus_ptr_";
		case nir::ImportClass::Binding:
			return "__nautilus_bind_";
		case nir::ImportClass::Data:
			return "__nautilus_data_";
		case nir::ImportClass::Intrinsic:
			return "__nautilus_intr_";
		default:
			throw std::logic_error("mlir: an import class without an index");
		}
	}
};

} // namespace

SymbolPolicy::~SymbolPolicy() = default;

const SymbolPolicy& loaderSymbolPolicy() {
	static const LoaderSymbolPolicy policy;
	return policy;
}

} // namespace nautilus::compiler::mlir
