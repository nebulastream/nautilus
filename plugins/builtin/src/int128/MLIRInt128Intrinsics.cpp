#include "MLIRInt128Intrinsics.hpp"
#include "int128_ops.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRExtensionLowering.hpp"
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>

// `builtin.i128` is LLVM's `i128` in this backend, and its operations are LLVM's.

namespace nautilus::compiler::mlir {
namespace {

using ::mlir::Location;
using ::mlir::OpBuilder;
using ::mlir::Value;
namespace L = ::mlir::LLVM;
using Operands = llvm::ArrayRef<Value>;

Value constant(OpBuilder& b, Location loc, const llvm::APInt& value) {
	const auto type = b.getIntegerType(128);
	return L::ConstantOp::create(b, loc, type, ::mlir::IntegerAttr::get(type, value));
}
Value constant(OpBuilder& b, Location loc, uint64_t value) {
	return constant(b, loc, llvm::APInt(128, value));
}

template <class Op>
Value binary(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, v[0], v[1]);
}
Value negate(OpBuilder& b, Location loc, Operands v) {
	return L::SubOp::create(b, loc, constant(b, loc, uint64_t {0}), v[0]);
}
Value bitNot(OpBuilder& b, Location loc, Operands v) {
	return L::XOrOp::create(b, loc, v[0], constant(b, loc, llvm::APInt::getAllOnes(128)));
}
Value make(OpBuilder& b, Location loc, Operands v) {
	const auto type = b.getIntegerType(128);
	const Value low = L::ZExtOp::create(b, loc, type, v[0]);
	const Value high = L::ZExtOp::create(b, loc, type, v[1]);
	return L::OrOp::create(b, loc, low, L::ShlOp::create(b, loc, high, constant(b, loc, 64)));
}
template <class Op>
Value shift(OpBuilder& b, Location loc, Operands v) {
	const Value mask = L::ConstantOp::create(b, loc, b.getI32Type(), b.getI32IntegerAttr(127));
	const Value amount = L::AndOp::create(b, loc, v[1], mask);
	return Op::create(b, loc, v[0], L::ZExtOp::create(b, loc, b.getIntegerType(128), amount));
}
template <L::ICmpPredicate Predicate>
Value compare(OpBuilder& b, Location loc, Operands v) {
	return L::ICmpOp::create(b, loc, Predicate, v[0], v[1]);
}
template <class Op>
Value overflows(OpBuilder& b, Location loc, Operands v) {
	const auto type = L::LLVMStructType::getLiteral(b.getContext(), {v[0].getType(), b.getI1Type()});
	return L::ExtractValueOp::create(b, loc, Op::create(b, loc, type, v[0], v[1]), 1);
}
Value low(OpBuilder& b, Location loc, Operands v) {
	return L::TruncOp::create(b, loc, b.getI64Type(), v[0]);
}
Value high(OpBuilder& b, Location loc, Operands v) {
	return L::TruncOp::create(b, loc, b.getI64Type(), L::LShrOp::create(b, loc, v[0], constant(b, loc, 64)));
}
Value memoryLoad(OpBuilder& b, Location loc, Operands v) {
	return L::LoadOp::create(b, loc, b.getIntegerType(128), v[0], 1);
}
Value memoryStore(OpBuilder& b, Location loc, Operands v) {
	L::StoreOp::create(b, loc, v[1], v[0], 1);
	return {};
}

} // namespace

void RegisterMLIRInt128IntrinsicPlugin() {
	using P = L::ICmpPredicate;
	const auto& ops = builtin::detail::int128Operations();
	NirExtensionHooks::instance().registerType(static_cast<nir::TypeId>(ops.type), [](::mlir::MLIRContext& context) {
		return ::mlir::IntegerType::get(&context, 128);
	});
	// div and rem are not operations: they throw ArithmeticException for a zero divisor and the minimum divided by -1
	// (D10), so they are calls of the fallback, which the exception reaches the landing pad through
	registerExtensionLowerings({
	    {ops.make.opcode, &make},
	    {ops.add.opcode, &binary<L::AddOp>},
	    {ops.sub.opcode, &binary<L::SubOp>},
	    {ops.mul.opcode, &binary<L::MulOp>},
	    {ops.bitAnd.opcode, &binary<L::AndOp>},
	    {ops.bitOr.opcode, &binary<L::OrOp>},
	    {ops.bitXor.opcode, &binary<L::XOrOp>},
	    {ops.neg.opcode, &negate},
	    {ops.bitNot.opcode, &bitNot},
	    {ops.shl.opcode, &shift<L::ShlOp>},
	    {ops.shr.opcode, &shift<L::AShrOp>},
	    {ops.eq.opcode, &compare<P::eq>},
	    {ops.lt.opcode, &compare<P::slt>},
	    {ops.addOverflows.opcode, &overflows<L::SAddWithOverflowOp>},
	    {ops.subOverflows.opcode, &overflows<L::SSubWithOverflowOp>},
	    {ops.mulOverflows.opcode, &overflows<L::SMulWithOverflowOp>},
	    {ops.low.opcode, &low},
	    {ops.high.opcode, &high},
	    {ops.load.opcode, &memoryLoad},
	    {ops.store.opcode, &memoryStore},
	});
}
} // namespace nautilus::compiler::mlir
