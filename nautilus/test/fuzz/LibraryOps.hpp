#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <type_traits>

/// The functions of the `std` and `builtin` plugins that the programs of the extended grammar call (Kind::LibUnary,
/// LibBinary, LibTernary and Overflow in Ast.hpp), and the values the oracle expects of them. EvalLibrary.hpp has the
/// traced side. A backend either calls the C++ function or replaces the call by instructions of its own, and both have
/// to compute the same value.
///
/// Only functions with one correct result are here: no sine and no exponential, whose last bit depends on the library.
/// Where C++ leaves a case open, both sides steer around it the same way, as they do for a division by zero:
///   - the absolute value of the smallest integer, and std::bit_ceil of a value without a next power of two;
///   - the sign of a zero that fmin and fmax return for +0 and -0, and what they do with a signaling NaN;
///   - the sign of a NaN, which copysign and signbit would show;
///   - a rounded value outside of the integer type (lround, llrint).
namespace nautilus::fuzz {

enum class LibUnary : uint8_t {
	CountlZero,
	CountlOne,
	CountrZero,
	CountrOne,
	Popcount,
	HasSingleBit,
	BitWidth,
	BitCeil,
	BitFloor,
	Byteswap,
	Abs,
	Fabs,
	Sqrt,
	Ceil,
	Floor,
	Trunc,
	Round,
	Rint,
	NearbyInt,
	Lround,
	Llrint,
	IsNan,
	IsInf,
	IsFinite,
	SignBit
};
enum class LibBinary : uint8_t { Rotl, Rotr, Fmin, Fmax, Fmod, CopySign, Fdim };
enum class OverflowOp : uint8_t { Add, Sub, Mul };

inline constexpr LibUnary INT_LIB_UNARY[] = {LibUnary::CountlZero, LibUnary::CountlOne, LibUnary::CountrZero,
                                             LibUnary::CountrOne,  LibUnary::Popcount,  LibUnary::HasSingleBit,
                                             LibUnary::BitWidth,   LibUnary::BitCeil,   LibUnary::BitFloor,
                                             LibUnary::Byteswap,   LibUnary::Abs};
inline constexpr LibUnary FLOAT_LIB_UNARY[] = {
    LibUnary::Fabs,  LibUnary::Sqrt,  LibUnary::Ceil,      LibUnary::Floor,  LibUnary::Trunc,
    LibUnary::Round, LibUnary::Rint,  LibUnary::NearbyInt, LibUnary::Lround, LibUnary::Llrint,
    LibUnary::IsNan, LibUnary::IsInf, LibUnary::IsFinite,  LibUnary::SignBit};
inline constexpr LibBinary INT_LIB_BINARY[] = {LibBinary::Rotl, LibBinary::Rotr};
inline constexpr LibBinary FLOAT_LIB_BINARY[] = {LibBinary::Fmin, LibBinary::Fmax, LibBinary::Fmod, LibBinary::CopySign,
                                                 LibBinary::Fdim};
inline constexpr uint32_t NUM_OVERFLOW_OPS = 3;

/// The operation that the byte @p choice of an input selects for a program over T.
template <typename T>
LibUnary pickLibUnary(uint8_t choice) {
	if constexpr (std::is_floating_point_v<T>) {
		return FLOAT_LIB_UNARY[choice % std::size(FLOAT_LIB_UNARY)];
	} else {
		return INT_LIB_UNARY[choice % std::size(INT_LIB_UNARY)];
	}
}
template <typename T>
LibBinary pickLibBinary(uint8_t choice) {
	if constexpr (std::is_floating_point_v<T>) {
		return FLOAT_LIB_BINARY[choice % std::size(FLOAT_LIB_BINARY)];
	} else {
		return INT_LIB_BINARY[choice % std::size(INT_LIB_BINARY)];
	}
}

inline const char* libraryName(LibUnary op) {
	constexpr const char* names[] = {
	    "countl_zero", "countl_one", "countr_zero", "countr_one", "popcount",  "has_single_bit", "bit_width",
	    "bit_ceil",    "bit_floor",  "byteswap",    "abs",        "fabs",      "sqrt",           "ceil",
	    "floor",       "trunc",      "round",       "rint",       "nearbyint", "lround",         "llrint",
	    "isnan",       "isinf",      "isfinite",    "signbit"};
	return names[static_cast<size_t>(op)];
}
inline const char* libraryName(LibBinary op) {
	constexpr const char* names[] = {"rotl", "rotr", "fmin", "fmax", "fmod", "copysign", "fdim"};
	return names[static_cast<size_t>(op)];
}
inline const char* libraryName(OverflowOp op) {
	constexpr const char* names[] = {"add_overflow", "sub_overflow", "mul_overflow"};
	return names[static_cast<size_t>(op)];
}

/// The signed type in which a program over T calls the functions that exist for int32_t and int64_t only.
template <typename T>
using LibSigned = std::conditional_t<sizeof(T) == 8, int64_t, int32_t>;

/// lround and llrint get arguments in [-LIB_ROUND_LIMIT, LIB_ROUND_LIMIT]: `long` has 32 bits on some platforms.
inline constexpr double LIB_ROUND_LIMIT = 1073741824.0;

template <typename T>
T nativeLibUnary(LibUnary op, T v) noexcept {
	if constexpr (std::is_same_v<T, bool>) {
		return v; // no program over bool has one
	} else if constexpr (std::is_floating_point_v<T>) {
		// NaN fails both comparisons and becomes 0
		const T bounded = v >= T(-LIB_ROUND_LIMIT) && v <= T(LIB_ROUND_LIMIT) ? v : T(0);
		switch (op) {
		case LibUnary::Fabs:
			return std::fabs(v);
		case LibUnary::Sqrt:
			return std::sqrt(v);
		case LibUnary::Ceil:
			return std::ceil(v);
		case LibUnary::Floor:
			return std::floor(v);
		case LibUnary::Trunc:
			return std::trunc(v);
		case LibUnary::Round:
			return std::round(v);
		case LibUnary::Rint:
			return std::rint(v);
		case LibUnary::NearbyInt:
			return std::nearbyint(v);
		case LibUnary::Lround:
			return static_cast<T>(std::lround(bounded));
		case LibUnary::Llrint:
			return static_cast<T>(std::llrint(bounded));
		case LibUnary::IsNan:
			return std::isnan(v) ? T(1) : T(0);
		case LibUnary::IsInf:
			return std::isinf(v) ? T(1) : T(0);
		case LibUnary::IsFinite:
			return std::isfinite(v) ? T(1) : T(0);
		default: // SignBit
			return !std::isnan(v) && std::signbit(v) ? T(1) : T(0);
		}
	} else {
		using U = std::make_unsigned_t<T>;
		const U u = static_cast<U>(v);
		switch (op) {
		case LibUnary::CountlZero:
			return static_cast<T>(std::countl_zero(u));
		case LibUnary::CountlOne:
			return static_cast<T>(std::countl_one(u));
		case LibUnary::CountrZero:
			return static_cast<T>(std::countr_zero(u));
		case LibUnary::CountrOne:
			return static_cast<T>(std::countr_one(u));
		case LibUnary::Popcount:
			return static_cast<T>(std::popcount(u));
		case LibUnary::HasSingleBit:
			return std::has_single_bit(u) ? T(1) : T(0);
		case LibUnary::BitWidth:
			return static_cast<T>(std::bit_width(u));
		case LibUnary::BitCeil:
			return static_cast<T>(std::bit_ceil(static_cast<U>(u >> 1)));
		case LibUnary::BitFloor:
			return static_cast<T>(std::bit_floor(u));
		case LibUnary::Byteswap: {
			U swapped = 0;
			for (size_t i = 0; i < sizeof(U); ++i) {
				swapped = static_cast<U>(swapped | (((uint64_t {u} >> (8 * i)) & 0xFF) << (8 * (sizeof(U) - 1 - i))));
			}
			return static_cast<T>(swapped);
		}
		default: { // Abs
			const auto s = static_cast<LibSigned<T>>(v);
			return static_cast<T>(s == std::numeric_limits<LibSigned<T>>::min() ? LibSigned<T>(0) : std::abs(s));
		}
		}
	}
}

/// Turns a signaling NaN into a quiet one: what fmin and fmax return for one is not settled.
template <typename T>
T quietNan(T v) {
	return v != v ? std::numeric_limits<T>::quiet_NaN() : v;
}

template <typename T>
T nativeLibBinary(LibBinary op, T l, T r) noexcept {
	if constexpr (std::is_same_v<T, bool>) {
		return l;
	} else if constexpr (std::is_floating_point_v<T>) {
		switch (op) {
		case LibBinary::Fmin:
			return std::fmin(quietNan(l), quietNan(r)) + T(0); // -0 + 0 is +0
		case LibBinary::Fmax:
			return std::fmax(quietNan(l), quietNan(r)) + T(0);
		case LibBinary::Fmod:
			return std::fmod(l, r);
		case LibBinary::CopySign:
			return std::copysign(l, r != r ? T(0) : r);
		default: // Fdim
			return std::fdim(l, r);
		}
	} else {
		using U = std::make_unsigned_t<T>;
		// the amount as the functions of the plugin convert it
		const int amount = static_cast<int>(static_cast<U>(r));
		return static_cast<T>(op == LibBinary::Rotl ? std::rotl(static_cast<U>(l), amount)
		                                            : std::rotr(static_cast<U>(l), amount));
	}
}

/// std::fma(a, b, c): one rounding, not the two of `a * b + c`.
template <typename T>
T nativeLibTernary(T a, T b, T c) noexcept {
	if constexpr (std::is_floating_point_v<T>) {
		return std::fma(a, b, c);
	} else {
		return a;
	}
}

/// The wrapped result of the operation in LibSigned<T>, and its complement if it overflowed, so that a wrong flag is as
/// visible as a wrong result.
template <typename T>
T nativeOverflow(OverflowOp op, T l, T r) noexcept {
	if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
		using S = LibSigned<T>;
		const S a = static_cast<S>(l);
		const S b = static_cast<S>(r);
		S out = 0;
		const bool overflowed = op == OverflowOp::Add   ? __builtin_add_overflow(a, b, &out)
		                        : op == OverflowOp::Sub ? __builtin_sub_overflow(a, b, &out)
		                                                : __builtin_mul_overflow(a, b, &out);
		return static_cast<T>(overflowed ? ~out : out);
	} else {
		return l;
	}
}

} // namespace nautilus::fuzz
