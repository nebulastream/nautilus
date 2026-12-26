#include "int128/int128_ops.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <cstring>
#include <nautilus/builtin/overflow/overflow.hpp>
#include <nautilus/function.hpp>
#include <nautilus/val_ext.hpp>

namespace nautilus::builtin {
namespace detail {
namespace {
__extension__ typedef __int128 native_int;

native_int load(const void* p) {
	native_int v;
	std::memcpy(&v, p, sizeof(v));
	return v;
}
void store(void* p, native_int v) {
	std::memcpy(p, &v, sizeof(v));
}
} // namespace

bool add_overflow_i32_impl(int32_t a, int32_t b, int32_t* out) noexcept {
	return __builtin_add_overflow(a, b, out);
}
bool sub_overflow_i32_impl(int32_t a, int32_t b, int32_t* out) noexcept {
	return __builtin_sub_overflow(a, b, out);
}
bool mul_overflow_i32_impl(int32_t a, int32_t b, int32_t* out) noexcept {
	return __builtin_mul_overflow(a, b, out);
}
bool add_overflow_i64_impl(int64_t a, int64_t b, int64_t* out) noexcept {
	return __builtin_add_overflow(a, b, out);
}
bool sub_overflow_i64_impl(int64_t a, int64_t b, int64_t* out) noexcept {
	return __builtin_sub_overflow(a, b, out);
}
bool mul_overflow_i64_impl(int64_t a, int64_t b, int64_t* out) noexcept {
	return __builtin_mul_overflow(a, b, out);
}
bool add_overflow_i128_impl(const void* a, const void* b, void* out) noexcept {
	native_int r;
	bool o = __builtin_add_overflow(load(a), load(b), &r);
	store(out, r);
	return o;
}
bool sub_overflow_i128_impl(const void* a, const void* b, void* out) noexcept {
	native_int r;
	bool o = __builtin_sub_overflow(load(a), load(b), &r);
	store(out, r);
	return o;
}
bool mul_overflow_i128_impl(const void* a, const void* b, void* out) noexcept {
	native_int r;
	bool o = __builtin_mul_overflow(load(a), load(b), &r);
	store(out, r);
	return o;
}

#define NAUTILUS_OVERFLOWS(OP, WIDTH, T)                                                                               \
	bool OP##_overflows_##WIDTH##_impl(T a, T b) noexcept {                                                            \
		T ignored;                                                                                                     \
		return __builtin_##OP##_overflow(a, b, &ignored);                                                              \
	}
NAUTILUS_OVERFLOWS(add, i32, int32_t)
NAUTILUS_OVERFLOWS(sub, i32, int32_t)
NAUTILUS_OVERFLOWS(mul, i32, int32_t)
NAUTILUS_OVERFLOWS(add, i64, int64_t)
NAUTILUS_OVERFLOWS(sub, i64, int64_t)
NAUTILUS_OVERFLOWS(mul, i64, int64_t)
#undef NAUTILUS_OVERFLOWS

namespace {

using nir::Op;
using nir::Ref;
using NirType = nir::TypeId;

constexpr uint8_t kNotEqual = 1, kLessSigned = 2;

/// `builtin.<op>_overflows_<type>`: whether the exact result of `a op b` does not fit the type. Pure, so the flag of a
/// result nobody checks costs nothing, and the wrapped result is the core instruction.
struct OverflowOperations {
	using Test32 = ext::Operation<bool, int32_t, int32_t>;
	using Test64 = ext::Operation<bool, int64_t, int64_t>;
	Test32 add32, sub32, mul32;
	Test64 add64, sub64, mul64;
};

template <class T>
ext::Operation<bool, T, T> registerTest(const char* name, bool (*fn)(T, T) noexcept, bool commutative,
                                        std::function<void(ext::ExpandContext&)> expand) {
	constexpr auto type = sizeof(T) == 4 ? NirType::I32 : NirType::I64;
	ext::ExtOpInfo info;
	info.name = name;
	info.shape.a = info.shape.b = ext::FieldKind::Value;
	info.sig.operands = 2;
	info.sig.result = NirType::Bool;
	info.sig.operandTypes = {type, type};
	info.traits = ext::TraitPure | (commutative ? ext::TraitCommutative : 0);
	info.nativeFallback = reinterpret_cast<void*>(fn);
	info.expand = std::move(expand);
	info.simplify = [fn](ext::SimplifyContext& c) -> Ref {
		const auto a = c.constant(c.operands[0]), b = c.constant(c.operands[1]);
		return a.has_value() && b.has_value()
		           ? c.makeConstant(NirType::Bool, fn(static_cast<T>(*a), static_cast<T>(*b)))
		           : nir::NONE;
	};
	return {ext::ExtensionRegistry::instance().registerOp(std::move(info)), fn};
}

/// The overflow of an addition from the signs: the operands agree and the sum does not (`a ^ sum & b ^ sum`). For a
/// subtraction the operands differ and the difference is not of the sign of `a`.
template <class T>
std::function<void(ext::ExpandContext&)> signTest(Op op) {
	return [op](ext::ExpandContext& c) {
		constexpr auto type = sizeof(T) == 4 ? NirType::I32 : NirType::I64;
		const auto a = c.operand(0), b = c.operand(1);
		const auto result = c.emit(op, type, 0, a, b);
		const auto x = c.emit(Op::BXor, type, 0, a, result);
		const auto y = c.emit(Op::BXor, type, 0, b, op == Op::Add ? result : a);
		const auto both = c.emit(Op::BAnd, type, 0, x, y);
		c.setResult(0, c.emit(Op::Cmp, NirType::Bool, kLessSigned, both, c.constant(type, 0)));
	};
}
/// A 32-bit multiplication overflows if the 64-bit product is not the extension of its low half.
void expandMultiply(ext::ExpandContext& c) {
	const auto sext = static_cast<uint8_t>(nir::CastKind::Sext);
	const auto product = c.emit(Op::Mul, NirType::I64, 0, c.emit(Op::Cast, NirType::I64, sext, c.operand(0)),
	                            c.emit(Op::Cast, NirType::I64, sext, c.operand(1)));
	const auto low = c.emit(Op::Cast, NirType::I32, static_cast<uint8_t>(nir::CastKind::Trunc), product);
	c.setResult(0, c.emit(Op::Cmp, NirType::Bool, kNotEqual, c.emit(Op::Cast, NirType::I64, sext, low), product));
}

const OverflowOperations& operations() {
	static const OverflowOperations ops {
	    registerTest("builtin.add_overflows_i32", &add_overflows_i32_impl, true, signTest<int32_t>(Op::Add)),
	    registerTest("builtin.sub_overflows_i32", &sub_overflows_i32_impl, false, signTest<int32_t>(Op::Sub)),
	    registerTest("builtin.mul_overflows_i32", &mul_overflows_i32_impl, true, &expandMultiply),
	    registerTest("builtin.add_overflows_i64", &add_overflows_i64_impl, true, signTest<int64_t>(Op::Add)),
	    registerTest("builtin.sub_overflows_i64", &sub_overflows_i64_impl, false, signTest<int64_t>(Op::Sub)),
	    // no expansion: the core has no 64 x 64 -> 128 multiplication
	    registerTest("builtin.mul_overflows_i64", &mul_overflows_i64_impl, true, nullptr),
	};
	return ops;
}

/// Whether the checks are recorded as the operations above. Outside a trace they are one call of the
/// function that also writes the result.
bool tracesTests() {
#ifdef ENABLE_TRACING
	return tracing::inTracer();
#else
	return false;
#endif
}

} // namespace
} // namespace detail

val<bool> add_overflow(val<int32_t> a, val<int32_t> b, val<int32_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().add32, a, b);
		*out = a + b;
		return overflows;
	}
	return invoke(detail::add_overflow_i32_impl, a, b, out);
}
val<bool> add_overflow(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().add64, a, b);
		*out = a + b;
		return overflows;
	}
	return invoke(detail::add_overflow_i64_impl, a, b, out);
}
val<bool> sub_overflow(val<int32_t> a, val<int32_t> b, val<int32_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().sub32, a, b);
		*out = a - b;
		return overflows;
	}
	return invoke(detail::sub_overflow_i32_impl, a, b, out);
}
val<bool> sub_overflow(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().sub64, a, b);
		*out = a - b;
		return overflows;
	}
	return invoke(detail::sub_overflow_i64_impl, a, b, out);
}
val<bool> mul_overflow(val<int32_t> a, val<int32_t> b, val<int32_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().mul32, a, b);
		*out = a * b;
		return overflows;
	}
	return invoke(detail::mul_overflow_i32_impl, a, b, out);
}
val<bool> mul_overflow(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	if (detail::tracesTests()) {
		auto overflows = ext::extensionCall(detail::operations().mul64, a, b);
		*out = a * b;
		return overflows;
	}
	return invoke(detail::mul_overflow_i64_impl, a, b, out);
}
val<bool> add_overflow_i128(val<const void*> a, val<const void*> b, val<void*> out) {
	if (detail::tracesTests()) {
		// both operands are read before `out` is written: it may alias one
		const auto x = detail::int128_load(a), y = detail::int128_load(b);
		auto overflows = detail::int128_add_overflows(x, y);
		detail::int128_store(out, detail::int128_add(x, y));
		return overflows;
	}
	return invoke(detail::add_overflow_i128_impl, a, b, out);
}
val<bool> sub_overflow_i128(val<const void*> a, val<const void*> b, val<void*> out) {
	if (detail::tracesTests()) {
		// both operands are read before `out` is written: it may alias one
		const auto x = detail::int128_load(a), y = detail::int128_load(b);
		auto overflows = detail::int128_sub_overflows(x, y);
		detail::int128_store(out, detail::int128_sub(x, y));
		return overflows;
	}
	return invoke(detail::sub_overflow_i128_impl, a, b, out);
}
val<bool> mul_overflow_i128(val<const void*> a, val<const void*> b, val<void*> out) {
	if (detail::tracesTests()) {
		// both operands are read before `out` is written: it may alias one
		const auto x = detail::int128_load(a), y = detail::int128_load(b);
		auto overflows = detail::int128_mul_overflows(x, y);
		detail::int128_store(out, detail::int128_mul(x, y));
		return overflows;
	}
	return invoke(detail::mul_overflow_i128_impl, a, b, out);
}
} // namespace nautilus::builtin

// The backend-neutral registration (04 §3.5) of the operations and of the functions that also write the result, which
// images saved by earlier versions and traced code that calls them itself refer to. The scalar forms only write through
// `out`; the 128-bit forms also read their operands through pointers. None throws, and each returns.
namespace {

struct OverflowIntrinsicRegistrar {
	OverflowIntrinsicRegistrar() {
		using namespace nautilus::ext;
		using namespace nautilus::builtin::detail;
		operations();
		constexpr uint32_t scalar = AttrNoArgRead | AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
		constexpr uint32_t wide = AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
#define NAUTILUS_REGISTER_OVERFLOW(op, width, attrs)                                                                   \
	registerIntrinsicFor("builtin." #op "_overflow_" #width, &op##_overflow_##width##_impl, attrs)
		NAUTILUS_REGISTER_OVERFLOW(add, i32, scalar);
		NAUTILUS_REGISTER_OVERFLOW(sub, i32, scalar);
		NAUTILUS_REGISTER_OVERFLOW(mul, i32, scalar);
		NAUTILUS_REGISTER_OVERFLOW(add, i64, scalar);
		NAUTILUS_REGISTER_OVERFLOW(sub, i64, scalar);
		NAUTILUS_REGISTER_OVERFLOW(mul, i64, scalar);
		NAUTILUS_REGISTER_OVERFLOW(add, i128, wide);
		NAUTILUS_REGISTER_OVERFLOW(sub, i128, wide);
		NAUTILUS_REGISTER_OVERFLOW(mul, i128, wide);
#undef NAUTILUS_REGISTER_OVERFLOW
	}
};
const OverflowIntrinsicRegistrar overflowRegistrar_;

} // namespace
