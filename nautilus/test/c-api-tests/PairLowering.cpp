#include "PairLowering.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinTypes.h>

namespace nautilus::capi::test {

namespace {

namespace M = ::mlir;

M::Value index(M::OpBuilder& builder, M::Location loc, int64_t value) {
	return M::arith::ConstantOp::create(builder, loc, builder.getI64IntegerAttr(value));
}

} // namespace

void registerPairLowering(const PairExtension& pair) {
	auto& hooks = compiler::mlir::NirExtensionHooks::instance();
	hooks.registerType(pair.type, [](M::MLIRContext& context) -> M::Type {
		return M::VectorType::get({2}, M::IntegerType::get(&context, 64));
	});
	hooks.registerOp(pair.make,
	                 [](M::OpBuilder& builder, M::Location loc, const nir::Module&, const nir::Inst&,
	                    llvm::ArrayRef<M::Value> operands) -> M::Value {
		                 M::Value result = M::LLVM::UndefOp::create(
		                     builder, loc, M::VectorType::get({2}, M::IntegerType::get(builder.getContext(), 64)));
		                 for (int64_t i = 0; i < 2; ++i) {
			                 result = M::LLVM::InsertElementOp::create(builder, loc, result, operands[i],
			                                                           index(builder, loc, i));
		                 }
		                 return result;
	                 });
	hooks.registerOp(pair.add,
	                 [](M::OpBuilder& builder, M::Location loc, const nir::Module&, const nir::Inst&,
	                    llvm::ArrayRef<M::Value> operands) -> M::Value {
		                 return M::arith::AddIOp::create(builder, loc, operands[0], operands[1]);
	                 });
	hooks.registerOp(pair.sum,
	                 [](M::OpBuilder& builder, M::Location loc, const nir::Module&, const nir::Inst&,
	                    llvm::ArrayRef<M::Value> operands) -> M::Value {
		                 return M::arith::AddIOp::create(
		                     builder, loc,
		                     M::LLVM::ExtractElementOp::create(builder, loc, operands[0], index(builder, loc, 0)),
		                     M::LLVM::ExtractElementOp::create(builder, loc, operands[0], index(builder, loc, 1)));
	                 });
	hooks.registerOp(pair.sumAll,
	                 [](M::OpBuilder& builder, M::Location loc, const nir::Module&, const nir::Inst&,
	                    llvm::ArrayRef<M::Value> operands) -> M::Value {
		                 M::Value sum = index(builder, loc, 0);
		                 for (const auto operand : operands) {
			                 sum = M::arith::AddIOp::create(builder, loc, sum, operand);
		                 }
		                 return sum;
	                 });
}

} // namespace nautilus::capi::test
