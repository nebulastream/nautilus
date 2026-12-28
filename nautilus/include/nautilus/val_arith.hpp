#pragma once

#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_queries.hpp"
#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

namespace nautilus {

/// Generic val<T> template specialization for arithmetic types (integer, float, but NOT bool).
///
/// This template wraps arithmetic values to track their operations during execution,
/// enabling JIT compilation with optimization. It provides:
///
/// 1. **Transparent Arithmetic Operations**: All standard operators (+, -, *, /, %, <<, >>)
///    with automatic type promotion and tracing.
///
/// 2. **Comparison Operations**: Equality and relational comparisons (==, !=, <, >, <=, >=)
///    with proper bool result type.
///
/// 3. **Bitwise Operations**: Bitwise AND, OR, XOR for integral types with automatic tracing.
///
/// 4. **Type Conversion**: Implicit conversion to underlying type and explicit casts between
///    compatible arithmetic types.
///
/// 5. **Prefix and Postfix Operators**: Support for ++ and -- operators with proper semantics.
///
/// # Template Parameters
/// - `ValueType`: Must satisfy `is_arithmetic` concept (integral or floating-point, NOT bool).
///
/// # Tracing Behavior
/// When `ENABLE_TRACING` is enabled, all operations are recorded in the execution trace,
/// allowing the JIT compiler to analyze and optimize the computation.
///
/// # Example
/// ```cpp
/// Engine engine;
/// auto result = engine.Compile<int64_t(val<int64_t>)>(
///     [](val<int64_t> x) {
///         val<int64_t> y = 10;
///         return x + y;  // Operation is traced
///     }
/// );
/// ```
///
/// @note Boolean values use a specialized `val<bool>` template (see val_bool.hpp)
///       with additional probability tracking for branch prediction.
///
/// @see val_bool.hpp for the bool specialization
/// @see val_details.hpp for implementation utilities

namespace details {
/// Forward declaration: negation (bitwise NOT for integral types, IEEE-754
/// sign-flip for floating-point types). Defined below; declared here so
/// `operator-()`'s inline float branch can call it by qualified name.
template <is_arithmetic LHS>
val<LHS> neg(const val<LHS>& value);
} // namespace details

// Partial specialization for arithmetic types only
template <typename ValueType>
    requires is_arithmetic<ValueType>
class val<ValueType> : public val_queries<val<ValueType>> {
public:
	/// The raw type stored by this value wrapper
	using raw_type = ValueType;

	/// The basic underlying type
	using basic_type = ValueType;

#ifdef ENABLE_TRACING
	/// Default constructor. Initializes with constant 0 and records in trace.
	val() : state(tracing::holdConstant<raw_type>(0)), value(0) {
	}

	/// Value constructor. Initializes with provided value and records in trace.
	val(ValueType value) : state(tracing::holdConstant(value)), value(value) {
	}

	/// Copy constructor. Copies value and tracing state.
	val(const val<ValueType>& other) : state(tracing::holdCopy(other.state)), value(other.value) {
	}

	/// Move constructor. Copies the traced value: the source stays a variable that can be assigned again (std::swap
	/// does), and an assignment is recorded on its reference, which must not be the one of this value too. Not
	/// noexcept, since recording an operation can throw.
	val(val<ValueType>&& other) : state(tracing::holdCopy(other.state)), value(other.value) {
	}

	/// Tracing constructor. Creates from TypedValueRef for internal use.
	val(tracing::TypedValueRef& tc) : state(tc), value() {
	}

	/// Assignment operator, of a copied and of a moved value. Assigns value and records it in the trace.
	val<ValueType>& operator=(const val<ValueType>& other) {
		tracing::traceAssignment(state, other.state, tracing::TypeResolver<ValueType>::to_type());
		this->value = other.value;
		return *this;
	}
#else
	/// Default constructor. Initializes with 0.
	val() : value(0) {
	}

	/// Value constructor. Initializes with provided value.
	val(ValueType value) : value(value) {
	}

	/// Copies and moves the value. Trivial, so that a val<T> is passed in registers like a T.
	val(const val<ValueType>& other) = default;
	/// Not trivial, here and in the other vals: GCC takes `a = a = b` for an unsequenced one then (-Wsequence-point).
	val<ValueType>& operator=(const val<ValueType>& other) {
		value = other.value;
		return *this;
	}
#endif

	/// Assignment of a static_val: that of its value, converted to ValueType as in C++.
	template <typename OtherType>
	val<ValueType>& operator=(const static_val<OtherType>& other) {
		return *this = val<ValueType>(static_cast<ValueType>(static_cast<OtherType>(other)));
	}

	/// Assignment of an element of another type, `x = shorts[i]`: loads it and converts it as in C++. One of the same
	/// type converts to val<ValueType> by itself.
	template <typename OtherType>
	    requires(std::is_arithmetic_v<std::remove_cvref_t<OtherType>> &&
	             !std::is_same_v<std::remove_cv_t<OtherType>, ValueType>)
	val<ValueType>& operator=(const val<OtherType&>& other) {
		return *this = static_cast<val<ValueType>>(static_cast<val<std::remove_cv_t<OtherType>>>(other));
	}

	/// Type conversion operator. Casts to compatible arithmetic types with tracing.
	template <typename OtherType>
	    requires std::is_convertible_v<ValueType, OtherType>
	operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef = tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(value);
	}

	/// Conversion from integral type to pointer type (int→ptr).
	/// Only available for integral value types (not float).
	template <typename OtherType>
	    requires std::is_pointer_v<OtherType> && std::is_integral_v<ValueType>
	operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef = tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(reinterpret_cast<OtherType>(static_cast<uintptr_t>(value)));
	}

	/// Converts to a native bool: a traced branch on `x != 0`, as in C++ (NaN is true, -0.0 is false).
	///
	/// Explicit: conditions (`if`, `while`, `for`, `?:`) convert, every other conversion needs a `static_cast<bool>`.
	/// `!`, `&&` and `||` do not convert, they are operators on `val<bool>` (see below). To test a value without a
	/// branch, convert it to a `val<bool>`.
	explicit operator bool() const
	    requires(!std::is_same_v<ValueType, bool>)
	{
		return static_cast<bool>(*this != static_cast<ValueType>(0));
	}

	/// Prefix increment operator.
	/// Returns a non-const reference to allow chaining like ++(++x).
	val<ValueType>& operator++() {
		*this = *this + (ValueType) 1;
		return *this;
	}

	/// Postfix increment operator.
	val<ValueType> operator++(int) {
		auto temp = *this;
		*this = *this + (ValueType) 1;
		return temp;
	}

	/// Unary plus operator. Performs integral promotion if needed.
	/// Const-qualified to work on const values, matching C++ semantics.
	/// For integral types smaller than int, promotes to val<int> (C++ integral promotion).
	/// For other types, returns val<ValueType>.
	auto operator+() const
	    -> std::conditional_t<std::integral<ValueType> && (sizeof(ValueType) < sizeof(int)), val<int>, val<ValueType>> {
		if constexpr (std::integral<ValueType> && sizeof(ValueType) < sizeof(int)) {
			return static_cast<val<int>>(*this);
		} else {
			return *this;
		}
	}

	/// Unary negation operator.
	/// Const-qualified to work on const values, matching C++ semantics.
	/// Promotes like the unary plus: the negation of a val<int8_t> is a val<int>, so that of -128 is 128.
	auto operator-() const -> val<decltype(+std::declval<ValueType>())> {
		if constexpr (std::floating_point<ValueType>) {
			// `0 - x` is not IEEE-754 negation: subtraction of two exactly
			// equal-magnitude operands rounds to +0.0 in the default
			// round-to-nearest mode, so `0.0 - 0.0` is `+0.0`, not the `-0.0`
			// that negating `+0.0` must produce. Route through NEGATE instead,
			// a real sign-bit flip that is correct for zero (and every other
			// value) instead of going through cancellation.
			return details::neg(*this);
		} else {
			return decltype(+std::declval<ValueType>())(0) - *this;
		}
	}

	/// Prefix decrement operator.
	/// Returns a non-const reference to allow chaining like --(--x).
	val<ValueType>& operator--() {
		*this = *this - (ValueType) 1;
		return *this;
	}

	/// Postfix decrement operator.
	val<ValueType> operator--(int) {
		auto temp = *this;
		*this = *this - (ValueType) 1;
		return temp;
	}

	[[nodiscard]] static constexpr Type getType() {
		return tracing::TypeResolver<ValueType>::to_type();
	}

#ifdef ENABLE_TRACING
	/// Holds the tracing state for this value when tracing is enabled
	const tracing::StaticValueRefHolder<tracing::TypeResolver<ValueType>::to_type()> state;
#endif

private:
	template <typename>
	friend struct details::RawValueResolver;

	/// The underlying arithmetic value
	ValueType value;
};

// ============================================================================
// Arithmetic Operators for val<arithmetic types>
// ============================================================================

namespace details {

/// Negation operation: bitwise NOT (~x) for integral types, IEEE-754
/// sign-flip (-x) for floating-point types.
template <is_arithmetic LHS>
val<LHS> neg(const val<LHS>& val) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceUnaryOp(tracing::NEGATE, tracing::TypeResolver<LHS>::to_type(), val.state);
		return tc;
	}
#endif
	if constexpr (std::floating_point<LHS>) {
		return -RawValueResolver<LHS>::getRawValue(val);
	} else {
		return ~RawValueResolver<LHS>::getRawValue(val);
	}
}

// Type helper for integer promotion rules
template <typename LHS, typename RHS>
using ArithmeticResultType = std::common_type_t<decltype(+std::declval<LHS>()), decltype(+std::declval<RHS>())>;

/// Signed integer addition, subtraction and multiplication wrap in traced code (two's complement). The interpreter
/// computes them in the unsigned type, since signed overflow is undefined behavior in C++.
template <typename T>
constexpr T wrappingAdd(T a, T b) {
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
		using U = std::make_unsigned_t<T>;
		return static_cast<T>(static_cast<U>(a) + static_cast<U>(b));
	} else {
		return a + b;
	}
}
template <typename T>
constexpr T wrappingSub(T a, T b) {
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
		using U = std::make_unsigned_t<T>;
		return static_cast<T>(static_cast<U>(a) - static_cast<U>(b));
	} else {
		return a - b;
	}
}
template <typename T>
constexpr T wrappingMul(T a, T b) {
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
		using U = std::make_unsigned_t<T>;
		return static_cast<T>(static_cast<U>(a) * static_cast<U>(b));
	} else {
		return a * b;
	}
}
#define NAUTILUS_EVAL_ADD(a, b) wrappingAdd<resultType>(a, b)
#define NAUTILUS_EVAL_SUB(a, b) wrappingSub<resultType>(a, b)
#define NAUTILUS_EVAL_MUL(a, b) wrappingMul<resultType>(a, b)
#define NAUTILUS_EVAL_DIV(a, b) ((a) / (b))
#define NAUTILUS_EVAL_MOD(a, b) ((a) % (b))
#define NAUTILUS_EVAL_SHR(a, b) ((a) >> (b))
#define NAUTILUS_EVAL_SHL(a, b) ((a) << (b))

/// The type a shift converts its operands to: the promoted type of the shifted (left) operand. The type of `a << b` is
/// the promoted type of `a` alone, so a wider amount must not widen the shift: a shift recorded with the type of its
/// amount is a shift at the wrong width, and does not wrap where the shifted value does. The amount takes the type of
/// the shifted value too, where it is masked (an amount of 2^32 + 3 and one of 3 shift an int by the same), and the
/// operands of the trace have one type, as NIR requires.
template <typename LBase, typename>
using ShiftOperandType = decltype(+std::declval<LBase>());

/// Binary operator helper for arithmetic operations with integer promotion. LEFT_T is the type the left operand is
/// converted to, RIGHT_T the one of the right operand, RIGHT_CONVERT how it gets there.
#define DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(OP, OP_NAME, OP_TRACE, EVAL, LEFT_T, RIGHT_T, RIGHT_CONVERT)      \
	template <typename LHS, typename RHS>                                                                              \
	auto inline OP_NAME(LHS&& left, RHS&& right) {                                                                     \
		using LHSVal = std::remove_cvref_t<LHS>;                                                                       \
		using RHSVal = std::remove_cvref_t<RHS>;                                                                       \
		using LBase = typename LHSVal::basic_type;                                                                     \
		using RBase = typename RHSVal::basic_type;                                                                     \
		using leftType = LEFT_T<LBase, RBase>;                                                                         \
		using rightType = RIGHT_T<LBase, RBase>;                                                                       \
		using resultType = decltype(std::declval<LBase>() OP std::declval<RBase>());                                   \
                                                                                                                       \
		auto&& lValue = cast_value<LHS, leftType>(std::forward<LHS>(left));                                            \
		auto&& rValue = RIGHT_CONVERT<RHS, rightType>(std::forward<RHS>(right));                                       \
                                                                                                                       \
		if SHOULD_TRACE () {                                                                                           \
			auto tc = tracing::traceBinaryOp(tracing::OP_TRACE, tracing::TypeResolver<resultType>::to_type(),          \
			                                 StateResolver<decltype(lValue)>::getState(lValue),                        \
			                                 StateResolver<decltype(rValue)>::getState(rValue));                       \
			return val<resultType>(tc);                                                                                \
		}                                                                                                              \
                                                                                                                       \
		return val<resultType>(                                                                                        \
		    EVAL(RawValueResolver<resultType>::getRawValue(std::forward<decltype(lValue)>(lValue)),                    \
		         RawValueResolver<resultType>::getRawValue(std::forward<decltype(rValue)>(rValue))));                  \
	}                                                                                                                  \
	/* The type OP_NAME converts both operands to. */                                                                  \
	template <typename LBase, typename RBase>                                                                          \
	using OP_NAME##_operand_t = RIGHT_T<LBase, RBase>;                                                                 \
	/* The type of `a OP b` in C++, for operands of type A and B. */                                                   \
	template <typename A, typename B>                                                                                  \
	using OP_NAME##_result_t = decltype(std::declval<A>() OP std::declval<B>());

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(+, add, ADD, NAUTILUS_EVAL_ADD, ArithmeticResultType, ArithmeticResultType,
                                             cast_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(-, sub, SUB, NAUTILUS_EVAL_SUB, ArithmeticResultType, ArithmeticResultType,
                                             cast_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(*, mul, MUL, NAUTILUS_EVAL_MUL, ArithmeticResultType, ArithmeticResultType,
                                             cast_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(/, div, DIV, NAUTILUS_EVAL_DIV, ArithmeticResultType, ArithmeticResultType,
                                             cast_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(%, mod, MOD, NAUTILUS_EVAL_MOD, ArithmeticResultType, ArithmeticResultType,
                                             cast_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(>>, shr, RSH, NAUTILUS_EVAL_SHR, ShiftOperandType, ShiftOperandType,
                                             convert_value)

DEFINE_BINARY_OPERATOR_HELPER_WITH_PROMOTION(<<, shl, LSH, NAUTILUS_EVAL_SHL, ShiftOperandType, ShiftOperandType,
                                             convert_value)

constexpr bool isOrder(tracing::Op op) {
	return op == tracing::LT || op == tracing::LTE || op == tracing::GT || op == tracing::GTE;
}

/// The order of two bools, false < true, as a logical operation: a backend has no ordered comparison of bools.
template <tracing::Op Comparison>
tracing::TypedValueRef traceBoolOrder(const tracing::TypedValueRef& left, const tracing::TypedValueRef& right) {
	constexpr bool negatesLeft = Comparison == tracing::LT || Comparison == tracing::LTE;
	constexpr auto combine = Comparison == tracing::LT || Comparison == tracing::GT ? tracing::AND : tracing::OR;
	const tracing::TypedValueRefHolder negated =
	    tracing::traceUnaryOp(tracing::NOT, Type::b, negatesLeft ? left : right);
	return negatesLeft ? tracing::traceBinaryOp(combine, Type::b, negated, right)
	                   : tracing::traceBinaryOp(combine, Type::b, left, negated);
}

/// Binary operator helper for comparison operations (no promotion)
#define DEFINE_BINARY_OPERATOR_HELPER(OP, OP_NAME, OP_TRACE, RES_TYPE)                                                 \
	template <typename LHS, typename RHS>                                                                              \
	auto inline OP_NAME(LHS&& left, RHS&& right) {                                                                     \
		using LHSVal = std::remove_cvref_t<LHS>;                                                                       \
		using RHSVal = std::remove_cvref_t<RHS>;                                                                       \
		using LBase = typename LHSVal::basic_type;                                                                     \
		using RBase = typename RHSVal::basic_type;                                                                     \
		using commonType = std::common_type_t<LBase, RBase>;                                                           \
                                                                                                                       \
		auto&& lValue = cast_value<LHS, commonType>(std::forward<LHS>(left));                                          \
		auto&& rValue = cast_value<RHS, commonType>(std::forward<RHS>(right));                                         \
                                                                                                                       \
		if SHOULD_TRACE () {                                                                                           \
			if constexpr (std::is_same_v<commonType, bool> && isOrder(tracing::OP_TRACE)) {                            \
				auto order = traceBoolOrder<tracing::OP_TRACE>(StateResolver<decltype(lValue)>::getState(lValue),      \
				                                               StateResolver<decltype(rValue)>::getState(rValue));     \
				return val<RES_TYPE>(order);                                                                           \
			}                                                                                                          \
			auto tc = tracing::traceBinaryOp(tracing::OP_TRACE, tracing::TypeResolver<RES_TYPE>::to_type(),            \
			                                 StateResolver<decltype(lValue)>::getState(lValue),                        \
			                                 StateResolver<decltype(rValue)>::getState(rValue));                       \
			return val<RES_TYPE>(tc);                                                                                  \
		}                                                                                                              \
                                                                                                                       \
		return val<RES_TYPE>(RawValueResolver<commonType>::getRawValue(std::forward<decltype(lValue)>(                 \
		    lValue)) OP RawValueResolver<commonType>::getRawValue(std::forward<decltype(rValue)>(rValue)));            \
	}                                                                                                                  \
	/* The type OP_NAME converts both operands to. */                                                                  \
	template <typename LBase, typename RBase>                                                                          \
	using OP_NAME##_operand_t = std::common_type_t<LBase, RBase>;                                                      \
	/* The type of `a OP b` in C++, for operands of type A and B. */                                                   \
	template <typename A, typename B>                                                                                  \
	using OP_NAME##_result_t = decltype(std::declval<A>() OP std::declval<B>());

DEFINE_BINARY_OPERATOR_HELPER(==, eq, EQ, bool)

DEFINE_BINARY_OPERATOR_HELPER(!=, neq, NEQ, bool)

DEFINE_BINARY_OPERATOR_HELPER(<, lt, LT, bool)

DEFINE_BINARY_OPERATOR_HELPER(<=, lte, LTE, bool)

DEFINE_BINARY_OPERATOR_HELPER(>, gt, GT, bool)

DEFINE_BINARY_OPERATOR_HELPER(>=, gte, GTE, bool)

// bAnd/bOr's OP is applied directly to two raw commonType values pulled out
// of RawValueResolver; when commonType is bool (val<bool> & val<bool> etc. --
// unexercised before val<bool> gained integral-category operators) that's
// `bool & bool`/`bool | bool`, which Clang's -Wall flags as likely-meant-
// logical. It's the deliberate, well-defined bitwise-as-logical behavior for
// a 0/1 domain (see val_bool.hpp), so silence the warning at the template
// definition rather than disabling it project-wide; ^ has no logical
// counterpart and isn't covered by the warning.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wbitwise-instead-of-logical"
#endif

DEFINE_BINARY_OPERATOR_HELPER(&, bAnd, BAND, COMMON_RETURN_TYPE)

DEFINE_BINARY_OPERATOR_HELPER(|, bOr, BOR, COMMON_RETURN_TYPE)

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

DEFINE_BINARY_OPERATOR_HELPER(^, bXOr, BXOR, COMMON_RETURN_TYPE)

/// How a raw literal (or a `static_val`, see literal_raw) enters `val<ValBase> OP literal` (or `literal OP
/// val<ValBase>`), where the operator converts both operands to `Operand<ValBase, Raw>`. When that conversion gives
/// the same result as the traced CAST for every value of the literal's type (integral to integral, floating point to
/// floating point, or an integer every value of which the floating-point type represents exactly), the literal is
/// converted in C++; otherwise it is traced with its own type, and the operator traces the CAST. A literal that has the
/// type of the operand, converted or not, is a part of the traced operation (constant_operand).
template <template <typename, typename> typename Operand, typename ValBase, typename Raw>
struct literal_operand {
	static constexpr bool converts_in_cpp = false;
	static constexpr bool has_operand_type = false;
};

template <template <typename, typename> typename Operand, typename ValBase, typename Raw>
    requires(is_arithmetic<ValBase> && is_arithmetic<Raw>)
struct literal_operand<Operand, ValBase, Raw> {
	using type = Operand<ValBase, Raw>;
	static constexpr bool has_operand_type = tracing::same_nautilus_type<Raw, type>::value;
	static constexpr bool converts_in_cpp = !tracing::same_nautilus_type<Raw, type>::value &&
	                                        ((std::is_integral_v<Raw> && std::is_integral_v<type>) ||
	                                         (std::is_floating_point_v<Raw> && std::is_floating_point_v<type>) ||
	                                         (std::is_integral_v<Raw> && std::is_floating_point_v<type> &&
	                                          std::numeric_limits<Raw>::digits <= std::numeric_limits<type>::digits));
};

/// Whether literals are converted in C++ (see literal_operand): always outside of tracing, where it is plain C++
/// arithmetic, and while tracing unless `engine.foldStaticConstants` is off.
bool inline convertsLiteralsInCpp() {
#ifdef ENABLE_TRACING
	return !tracing::inTracer() || tracing::foldsStaticConstants();
#else
	return true;
#endif
}

} // namespace details

// Operator overloads for arithmetic types
#define DEFINE_ARITHMETIC_OPERATOR(OP, FUNC, CATEGORY)                                                                 \
	template <typename LHS, typename RHS>                                                                              \
	    requires(is_##CATEGORY##_val<LHS> && is_##CATEGORY##_val<RHS>)                                                 \
	auto inline operator OP(LHS&& left, RHS&& right) {                                                                 \
		return details::FUNC(std::forward<LHS>(left), std::forward<RHS>(right));                                       \
	}                                                                                                                  \
                                                                                                                       \
	template <typename LHS, typename RHS>                                                                              \
	    requires(is_##CATEGORY##_val<LHS> && convertible_to_##CATEGORY<RHS>)                                           \
	auto inline operator OP(LHS&& left, RHS&& right) {                                                                 \
		using Literal =                                                                                                \
		    details::literal_operand<details::FUNC##_operand_t, typename std::remove_cvref_t<LHS>::basic_type,         \
		                             details::literal_raw_t<RHS>>;                                                     \
		if constexpr (Literal::converts_in_cpp) {                                                                      \
			using Operand = typename Literal::type;                                                                    \
			using LBase = typename std::remove_cvref_t<LHS>::basic_type;                                               \
			/* the folded operator must have the result type of the unfolded one */                                    \
			if constexpr (std::is_same_v<details::FUNC##_result_t<LBase, details::literal_raw_t<RHS>>,                 \
			                             details::FUNC##_result_t<LBase, Operand>>) {                                  \
				if (details::convertsLiteralsInCpp()) {                                                                \
					return details::FUNC(std::forward<LHS>(left),                                                      \
					                     details::constant_operand<Operand> {static_cast<Operand>(right)});            \
				}                                                                                                      \
			}                                                                                                          \
		}                                                                                                              \
		if constexpr (Literal::has_operand_type) {                                                                     \
			using Raw = details::literal_raw_t<RHS>;                                                                   \
			return details::FUNC(std::forward<LHS>(left), details::constant_operand<Raw> {static_cast<Raw>(right)});   \
		} else {                                                                                                       \
			auto&& rhsV = make_value(std::forward<RHS>(right));                                                        \
			return details::FUNC(std::forward<LHS>(left), std::forward<decltype(rhsV)>(rhsV));                         \
		}                                                                                                              \
	}                                                                                                                  \
                                                                                                                       \
	template <typename LHS, typename RHS>                                                                              \
	    requires(convertible_to_##CATEGORY<LHS> && is_##CATEGORY##_val<RHS>)                                           \
	auto inline operator OP(LHS&& left, RHS&& right) {                                                                 \
		using Literal =                                                                                                \
		    details::literal_operand<details::FUNC##_operand_t, typename std::remove_cvref_t<RHS>::basic_type,         \
		                             details::literal_raw_t<LHS>>;                                                     \
		if constexpr (Literal::converts_in_cpp) {                                                                      \
			using Operand = typename Literal::type;                                                                    \
			using RBase = typename std::remove_cvref_t<RHS>::basic_type;                                               \
			/* a shift has the type of its left operand: `3 << x` is an int whatever the type of x is */               \
			if constexpr (std::is_same_v<details::FUNC##_result_t<details::literal_raw_t<LHS>, RBase>,                 \
			                             details::FUNC##_result_t<Operand, RBase>>) {                                  \
				if (details::convertsLiteralsInCpp()) {                                                                \
					return details::FUNC(details::constant_operand<Operand> {static_cast<Operand>(left)},              \
					                     std::forward<RHS>(right));                                                    \
				}                                                                                                      \
			}                                                                                                          \
		}                                                                                                              \
		if constexpr (Literal::has_operand_type) {                                                                     \
			using Raw = details::literal_raw_t<LHS>;                                                                   \
			return details::FUNC(details::constant_operand<Raw> {static_cast<Raw>(left)}, std::forward<RHS>(right));   \
		} else {                                                                                                       \
			auto&& lhsV = make_value(std::forward<LHS>(left));                                                         \
			return details::FUNC(std::forward<decltype(lhsV)>(lhsV), std::forward<RHS>(right));                        \
		}                                                                                                              \
	}                                                                                                                  \
                                                                                                                       \
	template <typename LHS, typename RHS>                                                                              \
	    requires(is_##CATEGORY##_val<LHS> && !is_##CATEGORY##_val<RHS> &&                                              \
	             !std::is_##CATEGORY##_v<std::remove_cvref_t<RHS>> && convertible_to_##CATEGORY##_val<RHS, LHS>)       \
	auto inline operator OP(LHS&& left, RHS&& right) {                                                                 \
		auto rV = static_cast<std::remove_cvref_t<LHS>>(right);                                                        \
		return details::FUNC(std::forward<LHS>(left), std::forward<decltype(rV)>(rV));                                 \
	}

DEFINE_ARITHMETIC_OPERATOR(+, add, fundamental)
DEFINE_ARITHMETIC_OPERATOR(-, sub, fundamental)
DEFINE_ARITHMETIC_OPERATOR(*, mul, fundamental)
DEFINE_ARITHMETIC_OPERATOR(/, div, fundamental)
DEFINE_ARITHMETIC_OPERATOR(%, mod, integral)
DEFINE_ARITHMETIC_OPERATOR(==, eq, fundamental)
DEFINE_ARITHMETIC_OPERATOR(!=, neq, fundamental)
DEFINE_ARITHMETIC_OPERATOR(>, gt, fundamental)
DEFINE_ARITHMETIC_OPERATOR(>=, gte, fundamental)
DEFINE_ARITHMETIC_OPERATOR(<, lt, fundamental)
DEFINE_ARITHMETIC_OPERATOR(<=, lte, fundamental)
DEFINE_ARITHMETIC_OPERATOR(>>, shr, integral)
DEFINE_ARITHMETIC_OPERATOR(<<, shl, integral)
DEFINE_ARITHMETIC_OPERATOR(|, bOr, integral)
DEFINE_ARITHMETIC_OPERATOR(&, bAnd, integral)
DEFINE_ARITHMETIC_OPERATOR(^, bXOr, integral)

// Compound assignment operators for arithmetic types. The operand is taken by value: the copy of an lvalue is what
// makes `sum += c ? x : y` work, where each path of the native `?:` has another source (NAUT-T006 by reference).
template <typename LHS, typename RHS>
    requires(is_arithmetic<LHS> && requires(val<LHS>& l, RHS r) { l = l + r; })
auto& operator+=(val<LHS>& left, RHS right) {
	left = left + right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_arithmetic<LHS> && requires(val<LHS>& l, RHS r) { l = l - r; })
auto& operator-=(val<LHS>& left, RHS right) {
	left = left - right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_arithmetic<LHS> && requires(val<LHS>& l, RHS r) { l = l * r; })
auto& operator*=(val<LHS>& left, RHS right) {
	left = left * right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_arithmetic<LHS> && requires(val<LHS>& l, RHS r) { l = l / r; })
auto& operator/=(val<LHS>& left, RHS right) {
	left = left / right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> && requires(val<LHS>& l, RHS r) { l = l % r; })
auto& operator%=(val<LHS>& left, RHS right) {
	left = left % right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> &&
             (is_integral_val<RHS> || convertible_to_integral<RHS> || requires(val<LHS>& l, RHS r) { l = l | r; }))
auto& operator|=(val<LHS>& left, RHS right) {
	left = left | right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> &&
             (is_integral_val<RHS> || convertible_to_integral<RHS> || requires(val<LHS>& l, RHS r) { l = l ^ r; }))
auto& operator^=(val<LHS>& left, RHS right) {
	left = left ^ right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> &&
             (is_integral_val<RHS> || convertible_to_integral<RHS> || requires(val<LHS>& l, RHS r) { l = l & r; }))
auto& operator&=(val<LHS>& left, RHS right) {
	left = left & right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> &&
             (is_integral_val<RHS> || convertible_to_integral<RHS> || requires(val<LHS>& l, RHS r) { l = l << r; }))
auto& operator<<=(val<LHS>& left, RHS right) {
	left = left << right;
	return left;
}

template <typename LHS, typename RHS>
    requires(is_integral<LHS> &&
             (is_integral_val<RHS> || convertible_to_integral<RHS> || requires(val<LHS>& l, RHS r) { l = l >> r; }))
auto& operator>>=(val<LHS>& left, RHS right) {
	left = left >> right;
	return left;
}

namespace details {

/// A val<T> of an arithmetic type other than bool.
template <typename T>
struct is_number_val : std::false_type {};
template <typename T>
struct is_number_val<val<T>> : std::bool_constant<is_arithmetic<T> && !std::is_same_v<T, bool>> {};

/// The other operand of `&&` and `||`: a value that is a val<bool> or can be one, or that C++ takes for a bool there.
template <typename T>
concept logical_operand = std::is_convertible_v<T, val<bool>> || std::is_constructible_v<bool, T>;

/// A val<bool> is taken as it is: a copy would be an operation of the trace.
template <logical_operand T>
decltype(auto) toLogicalOperand(const T& value) {
	if constexpr (std::is_same_v<T, val<bool>>) {
		return (value);
	} else if constexpr (std::is_convertible_v<const T&, val<bool>>) {
		return static_cast<val<bool>>(value);
	} else {
		return val<bool>(static_cast<bool>(value));
	}
}

template <typename LHS, typename RHS>
concept number_logical_operands = (is_number_val<LHS>::value && logical_operand<const RHS&>) ||
                                  (is_number_val<RHS>::value && logical_operand<const LHS&>);

} // namespace details

// Logical operators with a val of a number. They convert their operands to val<bool> and stay data operations. Without
// these overloads, the built-in operators would convert the operands to a native bool, which is a branch of the trace.
template <typename T>
    requires(details::is_number_val<val<T>>::value)
auto inline operator!(const val<T>& value) {
	return !details::toLogicalOperand(value);
}

// See val_bool.hpp: with ENABLE_SHORT_CIRCUIT_BOOL, && and || are the built-in operators.
#ifndef ENABLE_SHORT_CIRCUIT_BOOL

template <typename LHS, typename RHS>
    requires(details::number_logical_operands<LHS, RHS>)
auto inline operator&&(const LHS& left, const RHS& right) {
	return details::toLogicalOperand(left) && details::toLogicalOperand(right);
}

template <typename LHS, typename RHS>
    requires(details::number_logical_operands<LHS, RHS>)
auto inline operator||(const LHS& left, const RHS& right) {
	return details::toLogicalOperand(left) || details::toLogicalOperand(right);
}

#endif // !ENABLE_SHORT_CIRCUIT_BOOL

// Bitwise NOT for integral types. Promotes as in C++: `~` of a val<uint16_t> or a val<bool> is a val<int>.
template <is_integral_val LHS>
auto inline operator~(LHS left) {
	using Promoted = decltype(+std::declval<typename LHS::basic_type>());
	if constexpr (tracing::same_nautilus_type<typename LHS::basic_type, Promoted>::value) {
		return details::neg(left);
	} else {
		return details::neg(static_cast<val<Promoted>>(left));
	}
}

} // namespace nautilus
