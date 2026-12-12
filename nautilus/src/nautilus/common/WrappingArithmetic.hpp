#pragma once

#include <type_traits>
#include <utility>

namespace nautilus::common {

/// Integer +, - and * with two's-complement wrap-around, as the compiled backends compute them.
///
/// The interpreting backends evaluate IR arithmetic in C++, where signed overflow is undefined behavior. These helpers
/// compute in the unsigned counterpart of the *promoted* operand type (8/16-bit operands, unsigned ones included,
/// promote to int, where e.g. a uint16_t product can overflow) and convert back, which is well-defined modulo 2^n.
/// The result has the promoted type, exactly like the built-in operator; any other operand type (floating point,
/// unsigned int and wider) uses the built-in operator unchanged.
template <typename T>
using promoted_t = decltype(+std::declval<T>());

template <typename T>
inline constexpr bool wraps_v = std::is_integral_v<promoted_t<T>> && std::is_signed_v<promoted_t<T>>;

template <typename T>
promoted_t<T> wrappingAdd(T left, T right) {
	if constexpr (wraps_v<T>) {
		using U = std::make_unsigned_t<promoted_t<T>>;
		return static_cast<promoted_t<T>>(static_cast<U>(left) + static_cast<U>(right));
	} else {
		return left + right;
	}
}

template <typename T>
promoted_t<T> wrappingSub(T left, T right) {
	if constexpr (wraps_v<T>) {
		using U = std::make_unsigned_t<promoted_t<T>>;
		return static_cast<promoted_t<T>>(static_cast<U>(left) - static_cast<U>(right));
	} else {
		return left - right;
	}
}

template <typename T>
promoted_t<T> wrappingMul(T left, T right) {
	if constexpr (wraps_v<T>) {
		using U = std::make_unsigned_t<promoted_t<T>>;
		return static_cast<promoted_t<T>>(static_cast<U>(left) * static_cast<U>(right));
	} else {
		return left * right;
	}
}

} // namespace nautilus::common
