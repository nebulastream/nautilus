#include "nautilus/compiler/backends/mlir/intrinsics/MLIRExtensionLowering.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <memory>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>

namespace nautilus::compiler::mlir {

namespace {

/// Lowers a call of the fallback of an operation: a value of an extension type is the address of its slot, the
/// result's the first argument.
bool lowerFallbackCall(const ext::ExtOpInfo& info, ExtensionValueLowering lowering, NirIntrinsicCall& call) {
	auto& builder = *call.builder;
	const auto loc = builder.getUnknownLoc();
	const auto& registry = ext::ExtensionRegistry::instance();
	const auto typeOf = [&](nir::TypeId type) {
		return (*NirExtensionHooks::instance().type(type))(*builder.getContext());
	};
	const bool resultInSlot = nir::isExtension(info.sig.result);
	llvm::SmallVector<::mlir::Value> operands;
	for (size_t i = 0; i < info.sig.operandTypes.size(); ++i) {
		const auto type = info.sig.operandTypes[i];
		auto operand = call.args[i + (resultInSlot ? 1 : 0)];
		if (nir::isExtension(type)) {
			operand = ::mlir::LLVM::LoadOp::create(builder, loc, typeOf(type), operand,
			                                       registry.type(static_cast<uint8_t>(type))->align);
		}
		operands.push_back(operand);
	}
	const auto result = lowering(builder, loc, operands);
	if (resultInSlot) {
		::mlir::LLVM::StoreOp::create(builder, loc, result, call.args[0],
		                              registry.type(static_cast<uint8_t>(info.sig.result))->align);
	} else if (result) {
		call.result = result;
	}
	return true;
}

class Plugin final : public MLIRIntrinsicPlugin {
public:
	explicit Plugin(const std::vector<ExtensionLowering>& lowerings) : lowerings_(lowerings) {
	}
	void registerIntrinsics(MLIRIntrinsicManager& manager) override {
		for (const auto& [opcode, lowering] : lowerings_) {
			auto* fallback = ext::ExtensionRegistry::instance().op(opcode)->nativeFallback;
			manager.addIntrinsic(fallback, [opcode = opcode, lowering = lowering](NirIntrinsicCall& call) {
				return lowerFallbackCall(*ext::ExtensionRegistry::instance().op(opcode), lowering, call);
			});
		}
	}

private:
	std::vector<ExtensionLowering> lowerings_;
};

} // namespace

void registerExtensionLowerings(const std::vector<ExtensionLowering>& lowerings) {
	auto& hooks = NirExtensionHooks::instance();
	for (const auto& [opcode, lowering] : lowerings) {
		hooks.registerOp(opcode,
		                 [lowering = lowering](::mlir::OpBuilder& builder, ::mlir::Location loc, const nir::Module&,
		                                       const nir::Inst&, llvm::ArrayRef<::mlir::Value> operands) {
			                 return lowering(builder, loc, operands);
		                 });
	}
	MLIRIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<Plugin>(lowerings));
}

} // namespace nautilus::compiler::mlir
