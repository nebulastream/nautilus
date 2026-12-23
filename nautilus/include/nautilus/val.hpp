#pragma once

#include "nautilus/val_arith.hpp"
#include "nautilus/val_bool.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include <cmath>
#include <concepts>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

#ifdef ENABLE_TRACING

#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/tracing/TracingUtil.hpp"

#endif

namespace nautilus {

// The declarations and implementations of make_value and cast_value are in val_details.hpp

/// Thrown by integer `/` and `%` when the divisor is zero, the same way in the interpreter and on every backend.
class IntegerDivisionByZero : public std::domain_error {
public:
	IntegerDivisionByZero() : std::domain_error("nautilus: integer division by zero") {
	}
};

namespace details {

/// Throws IntegerDivisionByZero. Compiled code reaches it through a call, which unwinds like any throwing invoke().
[[noreturn]] inline void throwIntegerDivisionByZero() {
	throw IntegerDivisionByZero();
}

/// Raises IntegerDivisionByZero: throws right away when executed, and records a call that throws while tracing.
inline void raiseIntegerDivisionByZero() {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		tracing::traceCallWithExceptionHandling(reinterpret_cast<void*>(&throwIntegerDivisionByZero), Type::v, {},
		                                        FunctionAttributes {},
		                                        reinterpret_cast<void*>(&compiler::captureThrowingCall<void>));
		return;
	}
#endif
	throwIntegerDivisionByZero();
}

/// A traced SELECT (or a plain choice when executed). The same as nautilus::select, which is declared after val.hpp.
template <typename T>
val<T> selectValue(const val<bool>& condition, const val<T>& ifTrue, const val<T>& ifFalse) {
	if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
		auto resultRef = tracing::traceTernaryOp(
		    tracing::SELECT, tracing::TypeResolver<T>::to_type(), StateResolver<const val<bool>&>::getState(condition),
		    StateResolver<const val<T>&>::getState(ifTrue), StateResolver<const val<T>&>::getState(ifFalse));
		return val<T>(resultRef);
#endif
	}
	return val<T>(RawValueResolver<bool>::getRawValue(condition) ? RawValueResolver<T>::getRawValue(ifTrue)
	                                                             : RawValueResolver<T>::getRawValue(ifFalse));
}

template <typename LHS, typename RHS>
using operand_base_t = typename std::remove_cvref_t<LHS>::basic_type;

// Integer division and modulo. `x / 0` and `x % 0` throw IntegerDivisionByZero; for signed types `MIN / -1` is MIN
// (the two's-complement wrap of -MIN) and `MIN % -1` is 0. A -1 divisor is replaced by 1 before the DIV/MOD and the
// quotient negated afterwards, so the DIV/MOD itself never sees MIN / -1, which traps on x86. The zero check is a
// branch to a throwing call before the DIV/MOD, which is never executed with a zero divisor: no pass speculates a
// DIV/MOD whose divisor is not a non-zero constant (see LoopInvariantCodeMotionPass).
template <typename LHS, typename RHS>
auto div(LHS&& left, RHS&& right) {
	using T = div_operand_t<operand_base_t<LHS, RHS>, operand_base_t<RHS, LHS>>;
	if constexpr (!std::is_integral_v<T>) {
		return divUnchecked(std::forward<LHS>(left), std::forward<RHS>(right));
	} else {
		auto&& l = cast_value<LHS, T>(std::forward<LHS>(left));
		auto&& r = cast_value<RHS, T>(std::forward<RHS>(right));
		if constexpr (std::is_signed_v<T>) {
			// Compared before the zero check, so that the comparison is not traced once per arm of its branch.
			val<bool> isMinusOne = r == T(-1);
			if (r == T(0)) {
				raiseIntegerDivisionByZero();
			}
			auto quotient = divUnchecked(l, selectValue(isMinusOne, val<T>(T(1)), r));
			return selectValue(isMinusOne, val<T>(T(0)) - l, quotient);
		} else {
			if (r == T(0)) {
				raiseIntegerDivisionByZero();
			}
			return divUnchecked(l, r);
		}
	}
}

template <typename LHS, typename RHS>
auto mod(LHS&& left, RHS&& right) {
	using T = mod_operand_t<operand_base_t<LHS, RHS>, operand_base_t<RHS, LHS>>;
	auto&& l = cast_value<LHS, T>(std::forward<LHS>(left));
	auto&& r = cast_value<RHS, T>(std::forward<RHS>(right));
	if constexpr (std::is_signed_v<T>) {
		// x % -1 is 0 for every x, as is x % 1, which cannot overflow.
		val<bool> isMinusOne = r == T(-1);
		if (r == T(0)) {
			raiseIntegerDivisionByZero();
		}
		return modUnchecked(l, selectValue(isMinusOne, val<T>(T(1)), r));
	} else {
		if (r == T(0)) {
			raiseIntegerDivisionByZero();
		}
		return modUnchecked(l, r);
	}
}

/// `val / literal`: the literal's value is known in C++, so the checks are made here and none is traced.
template <typename LHS, typename Operand>
auto divLiteral(LHS&& left, Operand right) {
	if constexpr (std::is_integral_v<Operand>) {
		if (right == Operand(0)) {
			raiseIntegerDivisionByZero();
			return divUnchecked(std::forward<LHS>(left), val<Operand>(Operand(1)));
		}
		if constexpr (std::is_signed_v<Operand>) {
			if (right == Operand(-1)) {
				return sub(val<Operand>(Operand(0)), std::forward<LHS>(left));
			}
		}
	}
	return divUnchecked(std::forward<LHS>(left), val<Operand>(right));
}

template <typename LHS, typename Operand>
auto modLiteral(LHS&& left, Operand right) {
	if (right == Operand(0)) {
		raiseIntegerDivisionByZero();
		return modUnchecked(std::forward<LHS>(left), val<Operand>(Operand(1)));
	}
	if constexpr (std::is_signed_v<Operand>) {
		if (right == Operand(-1)) {
			return modUnchecked(std::forward<LHS>(left), val<Operand>(Operand(1)));
		}
	}
	return modUnchecked(std::forward<LHS>(left), val<Operand>(right));
}

// Shifts. The amount is masked to the width of the shifted (promoted) type, `x << n` is `x << (n & (bits - 1))`, as
// x86 and Wasm do; a negative or too large amount is undefined in C++ and poison in LLVM.
template <typename Result>
inline constexpr int shift_mask_v = static_cast<int>(sizeof(Result) * 8 - 1);

template <typename LHS, typename RHS>
using shift_result_t = decltype(std::declval<operand_base_t<LHS, RHS>>() << std::declval<operand_base_t<RHS, LHS>>());

template <typename LHS, typename RHS>
auto shl(LHS&& left, RHS&& right) {
	using T = shl_operand_t<operand_base_t<LHS, RHS>, operand_base_t<RHS, LHS>>;
	auto&& r = cast_value<RHS, T>(std::forward<RHS>(right));
	return shlUnchecked(std::forward<LHS>(left), r & T(shift_mask_v<shift_result_t<LHS, RHS>>));
}

template <typename LHS, typename RHS>
auto shr(LHS&& left, RHS&& right) {
	using T = shr_operand_t<operand_base_t<LHS, RHS>, operand_base_t<RHS, LHS>>;
	auto&& r = cast_value<RHS, T>(std::forward<RHS>(right));
	return shrUnchecked(std::forward<LHS>(left), r & T(shift_mask_v<shift_result_t<LHS, RHS>>));
}

template <typename LHS, typename Operand>
auto shlLiteral(LHS&& left, Operand right) {
	using Result = decltype(std::declval<operand_base_t<LHS, Operand>>() << std::declval<Operand>());
	return shlUnchecked(std::forward<LHS>(left), val<Operand>(static_cast<Operand>(right & shift_mask_v<Result>)));
}

template <typename LHS, typename Operand>
auto shrLiteral(LHS&& left, Operand right) {
	using Result = decltype(std::declval<operand_base_t<LHS, Operand>>() >> std::declval<Operand>());
	return shrUnchecked(std::forward<LHS>(left), val<Operand>(static_cast<Operand>(right & shift_mask_v<Result>)));
}

/// Float -> integer cast that saturates: a value below the integer's range gives its minimum, one above gives its
/// maximum, and NaN gives 0 (like Rust's `as` and LLVM's fptosi.sat). The CAST only ever sees a value in range, so it
/// is defined in C++ and on every backend.
template <typename To, typename From>
    requires(std::is_floating_point_v<From> && std::is_integral_v<To> && !std::is_same_v<To, bool>)
val<To> saturatingFloatToInt(const val<From>& value) {
	// 2^digits is the first value above the range and exact in every float type; for a signed type, -2^digits is its
	// minimum, also exact. A value is in range iff lo <= value < hi (signed) or -1 < value < hi (unsigned), where
	// casting truncates toward zero.
	const From hi = std::ldexp(From(1), std::numeric_limits<To>::digits);
	val<bool> aboveRange = value >= hi;
	val<bool> belowRange = [&] {
		if constexpr (std::is_signed_v<To>) {
			return value < -hi;
		} else {
			return value <= From(-1);
		}
	}();
	val<bool> notBelowRange = [&] {
		if constexpr (std::is_signed_v<To>) {
			return value >= -hi;
		} else {
			return value > From(-1);
		}
	}();
	// NaN fails every comparison, so it is neither above nor below the range, and is replaced by 0 here.
	val<From> inRange =
	    selectValue(value < hi, selectValue(notBelowRange, value, val<From>(From(0))), val<From>(From(0)));
	val<To> truncated = inRange.template castUnchecked<To>();
	return selectValue(aboveRange, val<To>(std::numeric_limits<To>::max()),
	                   selectValue(belowRange, val<To>(std::numeric_limits<To>::min()), truncated));
}

} // namespace details

} // namespace nautilus
