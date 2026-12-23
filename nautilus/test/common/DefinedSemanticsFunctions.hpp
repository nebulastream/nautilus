#pragma once

#include <cstdint>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>

// Kernels for the operations whose result C++ leaves undefined, which Nautilus defines the same way in the
// interpreter and on every backend (see docs/semantics.md): integer division and modulo by zero and MIN / -1,
// shift amounts outside the shifted type's width, and float -> integer casts out of range or of NaN.
namespace nautilus::engine {

template <typename T>
val<T> divValues(val<T> x, val<T> y) {
	return x / y;
}

template <typename T>
val<T> modValues(val<T> x, val<T> y) {
	return x % y;
}

template <typename T>
val<T> divAssign(val<T> x, val<T> y) {
	x /= y;
	return x;
}

template <typename T>
val<T> modAssign(val<T> x, val<T> y) {
	x %= y;
	return x;
}

// Narrow operands promote to int32_t before dividing, like in C++, so int8_t's MIN / -1 does not overflow.
inline val<int32_t> divInt8(val<int8_t> x, val<int8_t> y) {
	return x / y;
}

inline val<int32_t> divByLiteralZero(val<int32_t> x) {
	return x / 0;
}

inline val<int32_t> modByLiteralZero(val<int32_t> x) {
	return x % 0;
}

inline val<int32_t> divByLiteralMinusOne(val<int32_t> x) {
	return x / -1;
}

inline val<int64_t> divInt64ByLiteralMinusOne(val<int64_t> x) {
	return x / int64_t {-1};
}

inline val<int32_t> modByLiteralMinusOne(val<int32_t> x) {
	return x % -1;
}

inline val<int32_t> divByLiteralSeven(val<int32_t> x) {
	return x / 7;
}

inline val<uint32_t> divUnsignedByLiteralZero(val<uint32_t> x) {
	return x / 0u;
}

// The divisor is the traced operand here, the literal the dividend.
inline val<int32_t> literalDividedBy(val<int32_t> y) {
	return 100 / y;
}

// The zero check runs before anything the function does after the division.
inline val<int32_t> divThenStore(val<int32_t*> out, val<int32_t> x, val<int32_t> y) {
	*out = 1;
	val<int32_t> q = x / y;
	*out = 2;
	return q;
}

// A loop-invariant division, which ir.enableLICM must not hoist above its zero check.
inline val<int32_t> loopInvariantDiv(val<int32_t> x, val<int32_t> y, val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sum = sum + x / y;
	}
	return sum;
}

inline val<double> divFloatValues(val<double> x, val<double> y) {
	return x / y;
}

template <typename T>
val<T> shlValues(val<T> x, val<T> amount) {
	return x << amount;
}

template <typename T>
val<T> shrValues(val<T> x, val<T> amount) {
	return x >> amount;
}

template <typename T>
val<T> shlAssign(val<T> x, val<T> amount) {
	x <<= amount;
	return x;
}

// int8_t promotes to int32_t, so the amount is masked to 31, not 7.
inline val<int32_t> shlInt8(val<int8_t> x, val<int8_t> amount) {
	return x << amount;
}

// The shifted type decides the mask, not the amount's type.
inline val<int32_t> shlInt32ByInt64(val<int32_t> x, val<int64_t> amount) {
	return x << amount;
}

inline val<int32_t> shlByLiteral32(val<int32_t> x) {
	return x << 32;
}

inline val<int32_t> shlByLiteral33(val<int32_t> x) {
	return x << 33;
}

inline val<int32_t> shrByLiteral35(val<int32_t> x) {
	return x >> 35;
}

inline val<int64_t> shlInt64ByLiteral65(val<int64_t> x) {
	return x << 65;
}

inline val<int32_t> shlByLiteralMinusOne(val<int32_t> x) {
	return x << -1;
}

template <typename From, typename To>
val<To> castFloatToInt(val<From> x) {
	return static_cast<val<To>>(x);
}

// The CAST's input is computed in the kernel, so constant folding cannot see it.
inline val<int32_t> castProductToInt(val<double> x, val<double> y) {
	return static_cast<val<int32_t>>(x * y);
}

// A cast of a traced constant is folded; the folded result must agree with the executed one.
inline val<int32_t> castConstantNaNToInt() {
	val<double> zero = 0.0;
	return static_cast<val<int32_t>>(zero / zero);
}

inline val<int32_t> castConstantOutOfRangeToInt() {
	val<double> big = 1e10;
	return static_cast<val<int32_t>>(big);
}

} // namespace nautilus::engine
