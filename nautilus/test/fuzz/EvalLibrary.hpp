#pragma once

#include "LibraryOps.hpp"
#include <nautilus/function.hpp>
#include <nautilus/select.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>
#include <nautilus/val_std.hpp>

#ifdef NAUTILUS_FUZZ_HAS_STD
#include <nautilus/std/bit.h>
#include <nautilus/std/cmath.h>
#include <nautilus/std/plugin.hpp>
#endif
#ifdef NAUTILUS_FUZZ_HAS_BUILTIN
#include <nautilus/builtin/overflow/overflow.hpp>
#include <nautilus/builtin/plugin.hpp>
#endif

/// The traced side of LibraryOps.hpp. In a build without the plugins, a node calls the function of the oracle instead,
/// so an input is the same program in every build.
namespace nautilus::fuzz::detail {

template <typename T>
val<T> truthTraced(const val<bool>& b) {
	return select(b, val<T>(T(1)), val<T>(T(0)));
}

template <typename T>
val<T> libUnaryTraced(LibUnary op, const val<T>& v) {
#ifdef NAUTILUS_FUZZ_HAS_STD
	if constexpr (std::is_same_v<T, bool>) {
		return v;
	} else if constexpr (std::is_floating_point_v<T>) {
		switch (op) {
		case LibUnary::Fabs:
			return nautilus::fabs(v);
		case LibUnary::Sqrt:
			return nautilus::sqrt(v);
		case LibUnary::Ceil:
			return nautilus::ceil(v);
		case LibUnary::Floor:
			return nautilus::floor(v);
		case LibUnary::Trunc:
			return nautilus::trunc(v);
		case LibUnary::Round:
			return nautilus::round(v);
		case LibUnary::Rint:
			return nautilus::rint(v);
		case LibUnary::NearbyInt:
			return nautilus::nearbyint(v);
		case LibUnary::Lround:
		case LibUnary::Llrint: {
			const val<bool> inRange = v >= val<T>(T(-LIB_ROUND_LIMIT)) && v <= val<T>(T(LIB_ROUND_LIMIT));
			const val<T> bounded = select(inRange, v, val<T>(T(0)));
			if (op == LibUnary::Lround) {
				return static_cast<val<T>>(nautilus::lround(bounded));
			}
			return static_cast<val<T>>(nautilus::llrint(bounded));
		}
		// the classification functions exist for double only
		case LibUnary::IsNan:
			return truthTraced<T>(nautilus::isnan(static_cast<val<double>>(v)));
		case LibUnary::IsInf:
			return truthTraced<T>(nautilus::isinf(static_cast<val<double>>(v)));
		case LibUnary::IsFinite:
			return truthTraced<T>(nautilus::isfinite(static_cast<val<double>>(v)));
		default: { // SignBit
			const val<T> number = select(v != v, val<T>(T(0)), v);
			return truthTraced<T>(nautilus::signbit(static_cast<val<double>>(number)));
		}
		}
	} else {
		using U = std::make_unsigned_t<T>;
		const val<U> u = static_cast<val<U>>(v);
		switch (op) {
		case LibUnary::CountlZero:
			return static_cast<val<T>>(nautilus::countl_zero(u));
		case LibUnary::CountlOne:
			return static_cast<val<T>>(nautilus::countl_one(u));
		case LibUnary::CountrZero:
			return static_cast<val<T>>(nautilus::countr_zero(u));
		case LibUnary::CountrOne:
			return static_cast<val<T>>(nautilus::countr_one(u));
		case LibUnary::Popcount:
			return static_cast<val<T>>(nautilus::popcount(u));
		case LibUnary::HasSingleBit:
			return truthTraced<T>(nautilus::has_single_bit(u));
		case LibUnary::BitWidth:
			return static_cast<val<T>>(nautilus::bit_width(u));
		case LibUnary::BitCeil: {
			const val<U> half = static_cast<val<U>>(u >> val<U>(U(1)));
			return static_cast<val<T>>(nautilus::bit_ceil(half));
		}
		case LibUnary::BitFloor:
			return static_cast<val<T>>(nautilus::bit_floor(u));
		case LibUnary::Byteswap:
			if constexpr (sizeof(T) == 1) {
				return v;
			} else {
				return static_cast<val<T>>(nautilus::byteswap(u));
			}
		default: { // Abs
			using S = LibSigned<T>;
			const val<S> s = static_cast<val<S>>(v);
			const val<S> defined = select(s == val<S>(std::numeric_limits<S>::min()), val<S>(S(0)), s);
			return static_cast<val<T>>(nautilus::abs(defined));
		}
		}
	}
#else
	return invoke(&nativeLibUnary<T>, val<LibUnary>(op), v);
#endif
}

template <typename T>
val<T> libBinaryTraced(LibBinary op, const val<T>& l, const val<T>& r) {
#ifdef NAUTILUS_FUZZ_HAS_STD
	if constexpr (std::is_same_v<T, bool>) {
		return l;
	} else if constexpr (std::is_floating_point_v<T>) {
		const auto quiet = [](const val<T>& v) {
			return select(v != v, val<T>(std::numeric_limits<T>::quiet_NaN()), v);
		};
		switch (op) {
		case LibBinary::Fmin:
			return nautilus::fmin(quiet(l), quiet(r)) + val<T>(T(0));
		case LibBinary::Fmax:
			return nautilus::fmax(quiet(l), quiet(r)) + val<T>(T(0));
		case LibBinary::Fmod:
			return nautilus::fmod(l, r);
		case LibBinary::CopySign:
			return nautilus::copysign(l, select(r != r, val<T>(T(0)), r));
		default: // Fdim
			return nautilus::fdim(l, r);
		}
	} else {
		using U = std::make_unsigned_t<T>;
		const val<U> value = static_cast<val<U>>(l);
		const val<U> amount = static_cast<val<U>>(r);
		return static_cast<val<T>>(op == LibBinary::Rotl ? nautilus::rotl(value, amount)
		                                                 : nautilus::rotr(value, amount));
	}
#else
	return invoke(&nativeLibBinary<T>, val<LibBinary>(op), l, r);
#endif
}

template <typename T>
val<T> libTernaryTraced(const val<T>& a, const val<T>& b, const val<T>& c) {
#ifdef NAUTILUS_FUZZ_HAS_STD
	if constexpr (std::is_floating_point_v<T>) {
		return nautilus::fma(a, b, c);
	} else {
		return a;
	}
#else
	return invoke(&nativeLibTernary<T>, a, b, c);
#endif
}

#ifdef NAUTILUS_FUZZ_HAS_BUILTIN
/// The memory that receives the result of an overflow function: on the stack of the kernel.
template <typename S>
struct OverflowOut {
	S value;
};
#endif

template <typename T>
val<T> overflowTraced(OverflowOp op, const val<T>& l, const val<T>& r) {
#ifdef NAUTILUS_FUZZ_HAS_BUILTIN
	if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
		using S = LibSigned<T>;
		const val<S> a = static_cast<val<S>>(l);
		const val<S> b = static_cast<val<S>>(r);
		val<OverflowOut<S>> out;
		const val<S*> target = static_cast<val<S*>>(&out);
		const val<bool> overflowed = op == OverflowOp::Add   ? nautilus::builtin::add_overflow(a, b, target)
		                             : op == OverflowOp::Sub ? nautilus::builtin::sub_overflow(a, b, target)
		                                                     : nautilus::builtin::mul_overflow(a, b, target);
		const val<S> value = out.get(&OverflowOut<S>::value);
		return static_cast<val<T>>(select(overflowed, val<S>(~value), value));
	} else {
		return l;
	}
#else
	return invoke(&nativeOverflow<T>, val<OverflowOp>(op), l, r);
#endif
}

} // namespace nautilus::fuzz::detail
