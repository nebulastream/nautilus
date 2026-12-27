#pragma once

#include "../api-compat/common/ExpressionFunctions.hpp"
#include <nautilus/static.hpp>

namespace nautilus::engine {

// A -0.0 constant in the trace. Its sign is observable: x / -0.0 is -inf for x > 0.
template <typename T>
val<T> divideByNegativeZeroConstant(val<T> x) {
	val<T> negativeZero = static_cast<T>(-0.0);
	return x / negativeZero;
}

template <typename T>
val<T> negativeZeroConstant(val<T> x) {
	val<T> negativeZero = static_cast<T>(-0.0);
	return negativeZero + (x - x) * negativeZero;
}

// A static_val is a value C++ knows, like a literal: it is traced as one constant of the type the operator converts it
// to.
inline val<int64_t> addInt64AndStaticVal(val<int64_t> x) {
	static_val<int32_t> i = 3;
	return x + i;
}

inline val<bool> compareUInt32AndStaticVal(val<uint32_t> x) {
	static_val<int32_t> i = -1;
	return i < x;
}

} // namespace nautilus::engine
