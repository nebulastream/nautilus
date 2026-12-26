#pragma once

#include "nautilus/static.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <type_traits>
#include <utility>

namespace nautilus {

/**
 * @brief Select operation - chooses one value based on a boolean condition.
 *
 * This operation behaves like LLVM's select or MLIR's arith.select:
 * - If condition is true, returns true_value
 * - If condition is false, returns false_value
 *
 * This is implemented as a proper IR operation that can be more efficient than branching
 * for simple value selection, as it can be compiled to conditional move instructions
 * rather than control flow branches.
 *
 * Works with any val<T> type (integers, floats, booleans, enums, pointers, etc.)
 *
 * @param condition Boolean condition to test
 * @param true_value Value to return if condition is true
 * @param false_value Value to return if condition is false
 * @return The selected value (true_value if condition is true, false_value otherwise)
 */
template <typename T>
    requires is_arithmetic<T> || is_enum<T>
val<T> select(val<bool> condition, val<T> true_value, val<T> false_value) {
	if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
		auto resultRef = tracing::traceTernaryOp(tracing::SELECT, tracing::TypeResolver<T>::to_type(),
		                                         details::StateResolver<const val<bool>&>::getState(condition),
		                                         details::StateResolver<const val<T>&>::getState(true_value),
		                                         details::StateResolver<const val<T>&>::getState(false_value));
		return val<T>(resultRef);
#endif
	}
	// Non-tracing path: just use ternary operator
	return val<T>(details::RawValueResolver<bool>::getRawValue(condition)
	                  ? details::RawValueResolver<T>::getRawValue(true_value)
	                  : details::RawValueResolver<T>::getRawValue(false_value));
}

/// The enumerators of an enum are accepted as they are: `select(condition, state, State::Done)`.
template <is_enum E>
val<E> select(const val<bool>& condition, const val<E>& true_value, std::type_identity_t<E> false_value) {
	return select(condition, true_value, val<E>(false_value));
}

template <is_enum E>
val<E> select(const val<bool>& condition, std::type_identity_t<E> true_value, const val<E>& false_value) {
	return select(condition, val<E>(true_value), false_value);
}

template <is_enum E>
val<E> select(const val<bool>& condition, E true_value, E false_value) {
	return select(condition, val<E>(true_value), val<E>(false_value));
}

/**
 * @brief Select operation for pointer types.
 *
 * Selects between two pointer values based on a boolean condition.
 * Works with any pointer type val<T*>.
 *
 * @param condition Boolean condition to test
 * @param true_value Pointer value to return if condition is true
 * @param false_value Pointer value to return if condition is false
 * @return The selected pointer value
 */
template <typename T>
    requires std::is_pointer_v<T>
val<T> select(val<bool> condition, val<T> true_value, val<T> false_value) {
	if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
		auto resultRef = tracing::traceTernaryOp(tracing::SELECT, tracing::TypeResolver<T>::to_type(),
		                                         details::StateResolver<const val<bool>&>::getState(condition),
		                                         details::StateResolver<const val<T>&>::getState(true_value),
		                                         details::StateResolver<const val<T>&>::getState(false_value));
		return val<T>(resultRef);
#endif
	}
	// Non-tracing path: just use ternary operator
	return val<T>(details::RawValueResolver<bool>::getRawValue(condition)
	                  ? details::RawValueResolver<T>::getRawValue(true_value)
	                  : details::RawValueResolver<T>::getRawValue(false_value));
}

namespace details {

template <typename Operand>
struct select_operand {
	static constexpr bool is_val = false;
	static constexpr bool is_element = false;
	/// The type of the value: a function decays to a pointer.
	using type = std::decay_t<Operand>;
};
template <typename T>
struct select_operand<val<T>> {
	static constexpr bool is_val = true;
	static constexpr bool is_element = std::is_reference_v<T>;
	/// An element reference (`p[i]`) is the value it refers to.
	using type = std::remove_cvref_t<T>;
};
template <typename T>
struct select_operand<static_val<T>> {
	static constexpr bool is_val = false;
	static constexpr bool is_element = false;
	using type = T;
};

template <typename Operand>
using select_operand_t = typename select_operand<std::remove_cvref_t<Operand>>::type;

template <typename T>
concept is_selectable = is_arithmetic<T> || std::is_pointer_v<T> || std::is_null_pointer_v<T>;

/// The type of `condition ? a : b` for values of type A and B.
template <typename A, typename B>
using conditional_t = std::decay_t<decltype(true ? std::declval<A>() : std::declval<B>())>;

/// An element that is not a bool is a condition too, as in `if (p[i])`; it only converts to a val<bool> explicitly.
template <typename Condition>
concept is_element_condition = select_operand<std::remove_cvref_t<Condition>>::is_element && is_condition<Condition> &&
                               !std::is_convertible_v<Condition, val<bool>>;

/// Enums have overloads of their own, which do not take an element.
template <typename A, typename B>
concept is_enum_element_select =
    (is_enum<select_operand_t<A>> || is_enum<select_operand_t<B>>) &&
    (select_operand<std::remove_cvref_t<A>>::is_element || select_operand<std::remove_cvref_t<B>>::is_element) &&
    std::is_same_v<select_operand_t<A>, select_operand_t<B>>;

/// The operands of a select that C++ has to convert first: a literal, an element of memory or two values of different
/// types. At least one operand or the condition is a val, and two vals of the same type have overloads of their own.
template <typename Condition, typename A, typename B>
concept converted_select =
    std::is_convertible_v<Condition, val<bool>> &&
    ((is_selectable<select_operand_t<A>> && is_selectable<select_operand_t<B>>) || is_enum_element_select<A, B>) &&
    (select_operand<std::remove_cvref_t<Condition>>::is_val || select_operand<std::remove_cvref_t<A>>::is_val ||
     select_operand<std::remove_cvref_t<B>>::is_val) &&
    !(std::is_same_v<std::remove_cvref_t<A>, std::remove_cvref_t<B>> &&
      std::is_same_v<std::remove_cvref_t<A>, val<select_operand_t<A>>>) &&
    requires { typename conditional_t<select_operand_t<A>, select_operand_t<B>>; } &&
    !std::is_null_pointer_v<conditional_t<select_operand_t<A>, select_operand_t<B>>>;

/// @p operand as a val<Result>. A val of that type is passed on, a literal is converted in C++.
template <typename Result, typename Operand>
decltype(auto) selectOperand(Operand&& operand) {
	using Plain = std::remove_cvref_t<Operand>;
	using Value = select_operand_t<Operand>;
	if constexpr (std::is_same_v<Plain, val<Result>>) {
		return std::forward<Operand>(operand);
	} else if constexpr (std::is_same_v<Plain, val<Value>>) {
		return static_cast<val<Result>>(operand);
	} else if constexpr (select_operand<Plain>::is_val) {
		return static_cast<val<Result>>(static_cast<val<Value>>(operand)); // loads the element
	} else {
		return val<Result>(static_cast<Result>(static_cast<Value>(operand)));
	}
}

} // namespace details

/**
 * @brief Select between two operands that differ in type, or of which one is a literal.
 *
 * The result has the type of `condition ? true_value : false_value` in C++: the operands are converted by the usual
 * arithmetic conversions, or to the common pointer type. Both are evaluated, unlike those of `?:`.
 *
 * ```cpp
 * val<int64_t> clamped = select(x < 0, 0, x);            // literals on either side
 * val<double> scaled = select(flag, x, 0.5);             // val<int> and double: a val<double>
 * val<const int*> source = select(flag, ptr, nullptr);
 * ```
 */
template <typename Condition, typename TrueValue, typename FalseValue>
    requires details::converted_select<Condition, TrueValue, FalseValue>
auto select(Condition&& condition, TrueValue&& true_value, FalseValue&& false_value) {
	using Result = details::conditional_t<details::select_operand_t<TrueValue>, details::select_operand_t<FalseValue>>;
	return select(static_cast<const val<bool>&>(condition),
	              details::selectOperand<Result>(std::forward<TrueValue>(true_value)),
	              details::selectOperand<Result>(std::forward<FalseValue>(false_value)));
}

/// Select on an element that is not a bool, `select(p[i], a, b)`: true if it is not zero.
template <typename Condition, typename TrueValue, typename FalseValue>
    requires details::is_element_condition<Condition>
auto select(Condition&& condition, TrueValue&& true_value, FalseValue&& false_value) {
	return select(details::truthValue(condition), std::forward<TrueValue>(true_value),
	              std::forward<FalseValue>(false_value));
}

} // namespace nautilus
