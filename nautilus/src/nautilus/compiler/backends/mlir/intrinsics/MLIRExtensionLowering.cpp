#include "nautilus/compiler/backends/mlir/intrinsics/MLIRExtensionLowering.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"

namespace nautilus::compiler::mlir {

void registerExtensionLowerings(const std::vector<ExtensionLowering>& lowerings) {
	auto& hooks = NirExtensionHooks::instance();
	for (const auto& [opcode, lowering] : lowerings) {
		hooks.registerOp(opcode,
		                 [lowering = lowering](::mlir::OpBuilder& builder, ::mlir::Location loc, const nir::Module&,
		                                       const nir::Inst&, llvm::ArrayRef<::mlir::Value> operands) {
			                 return lowering(builder, loc, operands);
		                 });
	}
}

} // namespace nautilus::compiler::mlir
