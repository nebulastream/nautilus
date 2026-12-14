#include "MLIRInt128Intrinsics.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <nautilus/builtin/int128/int128.hpp>

namespace nautilus::compiler::mlir {
namespace {
::mlir::Value load(NirIntrinsicCall& call, unsigned index) {
	[[maybe_unused]] auto& b = call.builder;
	auto ptr = call.args[index];
	return ::mlir::LLVM::LoadOp::create(*b, b->getUnknownLoc(), b->getIntegerType(128), ptr);
}

/// Returns the integer value of `value` if it is a compile-time constant
/// (either `arith.constant` or `llvm.mlir.constant`), else std::nullopt.
std::optional<::mlir::APInt> constantInteger(::mlir::Value value) {
	auto* op = value.getDefiningOp();
	if (op == nullptr) {
		return std::nullopt;
	}
	::mlir::Attribute attr;
	if (auto arithConst = ::mlir::dyn_cast<::mlir::arith::ConstantOp>(op)) {
		attr = arithConst.getValue();
	} else if (auto llvmConst = ::mlir::dyn_cast<::mlir::LLVM::ConstantOp>(op)) {
		attr = llvmConst.getValue();
	} else {
		return std::nullopt;
	}
	if (auto integerAttr = ::mlir::dyn_cast<::mlir::IntegerAttr>(attr)) {
		return integerAttr.getValue();
	}
	return std::nullopt;
}

void save(NirIntrinsicCall& call, ::mlir::Value value) {
	[[maybe_unused]] auto& b = call.builder;
	auto one = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), b->getI64Type(), b->getI64IntegerAttr(1));
	auto ptr = ::mlir::LLVM::AllocaOp::create(
	    *b, b->getUnknownLoc(), ::mlir::LLVM::LLVMPointerType::get(b->getContext()), b->getIntegerType(128), one, 16);
	::mlir::LLVM::StoreOp::create(*b, b->getUnknownLoc(), value, ptr);
	call.result = ptr;
}

template <typename Op>
bool binary(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	save(call, Op::create(*b, b->getUnknownLoc(), load(call, 0), load(call, 1)));
	return true;
}

bool negate(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto i128 = b->getIntegerType(128);
	auto zero = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), i128, b->getIntegerAttr(i128, 0));
	save(call, ::mlir::LLVM::SubOp::create(*b, b->getUnknownLoc(), zero, load(call, 0)));
	return true;
}

bool bitNot(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto i128 = b->getIntegerType(128);
	// True 128-bit all-ones. `getIntegerAttr(i128, -1)` would build a 64-bit
	// -1 and zero-extend it, flipping only the low 64 bits.
	auto onesAttr = ::mlir::IntegerAttr::get(i128, ::mlir::APInt::getAllOnes(128));
	auto ones = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), i128, onesAttr);
	save(call, ::mlir::LLVM::XOrOp::create(*b, b->getUnknownLoc(), load(call, 0), ones));
	return true;
}

bool make(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto i128 = b->getIntegerType(128);
	auto low = call.args[0];
	auto high = call.args[1];

	// When both halves are compile-time constants, fold them into a single
	// i128 constant instead of emitting the zext/sext/shl/or chain. This lets
	// the MLIR pipeline constant-fold whole int128 expressions instead of
	// treating them as runtime `make` calls. `int128_make_impl(low, high)`
	// builds (uint128)(uint64)high << 64 | (uint64)low, so `low` zero-extends
	// and `high` sign-extends.
	if (auto lowConst = constantInteger(low)) {
		if (auto highConst = constantInteger(high)) {
			auto low128 = lowConst->zext(128);
			auto high128 = highConst->sext(128);
			high128 <<= 64;
			high128 |= low128;
			auto attr = ::mlir::IntegerAttr::get(i128, high128);
			auto folded = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), i128, attr);
			// Store the folded constant into the usual boxed alloca so the
			// frame value stays a pointer (other int128 intrinsics load from
			// it). LLVM's mem2reg + constant propagation then folds it.
			save(call, folded);
			return true;
		}
	}

	auto lo = ::mlir::LLVM::ZExtOp::create(*b, b->getUnknownLoc(), i128, low);
	::mlir::Value hi = ::mlir::LLVM::SExtOp::create(*b, b->getUnknownLoc(), i128, high);
	auto shift = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), i128, b->getIntegerAttr(i128, 64));
	hi = ::mlir::LLVM::ShlOp::create(*b, b->getUnknownLoc(), hi, shift);
	save(call, ::mlir::LLVM::OrOp::create(*b, b->getUnknownLoc(), lo, hi));
	return true;
}

template <typename Op>
bool shift(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto amount = call.args[1];
	auto mask = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), b->getI32Type(), b->getI32IntegerAttr(127));
	amount = ::mlir::LLVM::AndOp::create(*b, b->getUnknownLoc(), amount, mask);
	amount = ::mlir::LLVM::ZExtOp::create(*b, b->getUnknownLoc(), b->getIntegerType(128), amount);
	save(call, Op::create(*b, b->getUnknownLoc(), load(call, 0), amount));
	return true;
}

bool compare(NirIntrinsicCall& call, ::mlir::LLVM::ICmpPredicate predicate) {
	[[maybe_unused]] auto& b = call.builder;
	auto result = ::mlir::LLVM::ICmpOp::create(*b, b->getUnknownLoc(), predicate, load(call, 0), load(call, 1));
	call.result = result;
	return true;
}
bool eq(NirIntrinsicCall& c) {
	[[maybe_unused]] auto& b = c.builder;
	return compare(c, ::mlir::LLVM::ICmpPredicate::eq);
}
bool lt(NirIntrinsicCall& c) {
	[[maybe_unused]] auto& b = c.builder;
	return compare(c, ::mlir::LLVM::ICmpPredicate::slt);
}

bool low(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto result = ::mlir::LLVM::TruncOp::create(*b, b->getUnknownLoc(), b->getI64Type(), load(call, 0));
	call.result = result;
	return true;
}
bool high(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto i128 = b->getIntegerType(128);
	auto amount = ::mlir::LLVM::ConstantOp::create(*b, b->getUnknownLoc(), i128, b->getIntegerAttr(i128, 64));
	auto shifted = ::mlir::LLVM::AShrOp::create(*b, b->getUnknownLoc(), load(call, 0), amount);
	call.result = ::mlir::LLVM::TruncOp::create(*b, b->getUnknownLoc(), b->getI64Type(), shifted);
	return true;
}

bool memoryLoad(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto ptr = call.args[0];
	auto value = ::mlir::LLVM::LoadOp::create(*b, b->getUnknownLoc(), b->getIntegerType(128), ptr, 1);
	save(call, value);
	return true;
}

bool memoryStore(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& b = call.builder;
	auto ptr = call.args[0];
	::mlir::LLVM::StoreOp::create(*b, b->getUnknownLoc(), load(call, 1), ptr, 1);
	return true;
}

class Plugin final : public MLIRIntrinsicPlugin {
public:
	void registerIntrinsics(MLIRIntrinsicManager& m) override {
#define ADD(FN, HANDLER) m.addIntrinsic(reinterpret_cast<void*>(::nautilus::builtin::detail::FN), HANDLER)
		ADD(int128_make_impl, make);
		ADD(int128_add_impl, binary<::mlir::LLVM::AddOp>);
		ADD(int128_sub_impl, binary<::mlir::LLVM::SubOp>);
		ADD(int128_mul_impl, binary<::mlir::LLVM::MulOp>);
		// no handler for div and rem: they throw ArithmeticException for a zero divisor and the minimum divided by -1
		// (D10), so they are calls of the fallback, which the exception reaches the landing pad through
		ADD(int128_and_impl, binary<::mlir::LLVM::AndOp>);
		ADD(int128_or_impl, binary<::mlir::LLVM::OrOp>);
		ADD(int128_xor_impl, binary<::mlir::LLVM::XOrOp>);
		ADD(int128_neg_impl, negate);
		ADD(int128_not_impl, bitNot);
		ADD(int128_shl_impl, shift<::mlir::LLVM::ShlOp>);
		ADD(int128_shr_impl, shift<::mlir::LLVM::AShrOp>);
		ADD(int128_eq_impl, eq);
		ADD(int128_lt_impl, lt);
		ADD(int128_low_impl, low);
		ADD(int128_high_impl, high);
		ADD(int128_load_impl, memoryLoad);
		ADD(int128_store_impl, memoryStore);
#undef ADD
	}
};
} // namespace

void RegisterMLIRInt128IntrinsicPlugin() {
	MLIRIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<Plugin>());
}
} // namespace nautilus::compiler::mlir
