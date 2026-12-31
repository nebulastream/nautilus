#pragma once
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_queries.hpp"
#include <iostream>
#include <memory>
#include <type_traits>
#include <utility>

#ifdef ENABLE_TRACING

#include "nautilus/tracing/TracingUtil.hpp"

#endif

namespace nautilus {

namespace tracing {
/// An enum is traced as its underlying type.
template <is_enum E>
struct TypeResolver<E> : TypeResolver<std::underlying_type_t<std::remove_cv_t<E>>> {};
template <is_enum E>
struct TypeResolver<E&> : TypeResolver<E> {};
} // namespace tracing

/// A value of a scoped or unscoped enum, traced as its underlying type. It has the operations of the plain enum: a
/// scoped one is compared with values and enumerators of its own type, and converted to another type by static_cast; an
/// unscoped one also takes part in integer arithmetic and comparisons, promoted as in C++. Deviations: both convert
/// implicitly to and from the val of the underlying type, and an unscoped one converts to every other arithmetic val
/// only explicitly.
template <typename T>
    requires std::is_enum_v<T>
class val<T> : public val_queries<val<T>> {
public:
	using underlying_type_t = std::underlying_type_t<T>;
	using raw_type = underlying_type_t;
	using basic_type = T;

	[[nodiscard]] static constexpr Type getType() {
		return tracing::TypeResolver<underlying_type_t>::to_type();
	}

#ifdef ENABLE_TRACING
	/// The value 0, like the default constructor of the other vals.
	val() : val(static_cast<T>(0)) {
	}
	val(val<underlying_type_t> t)
	    : state(t.state), value((T) details::RawValueResolver<underlying_type_t>::getRawValue(t)) {
	}
	val(const val<T>& t) : state(tracing::holdCopy(t.state)), value(t.value) {
	}
	val(val<T>&& t) : state(tracing::holdCopy(t.state)), value(t.value) {
	}
	val(T val) : state(tracing::holdConstant(static_cast<std::underlying_type_t<T>>(val))), value(val) {
	}
	val<T>& operator=(const val<T>& other) {
		if (tracing::skipsOperand()) [[unlikely]] {
			return *this;
		}
		tracing::traceAssignment(state, other.state, getType());
		this->value = other.value;
		return *this;
	}
#else
	val() : val(static_cast<T>(0)) {
	}
	val(val<underlying_type_t> t) : value((T) details::RawValueResolver<underlying_type_t>::getRawValue(t)) {
	}
	val(const val<T>& t) = default;
	val<T>& operator=(const val<T>& other) {
		value = other.value;
		return *this;
	}
	val(T val) : value(val) {
	}
#endif

	/// Conversion from an arithmetic value of another type, a value of another enum, or an element or field of these
	/// types: `static_cast<val<E>>(x)`.
	template <typename Source>
	    requires((std::is_enum_v<std::remove_cvref_t<Source>> || is_arithmetic<std::remove_cvref_t<Source>>) &&
	             !std::is_same_v<std::remove_cvref_t<Source>, T> && !std::is_same_v<Source, std::underlying_type_t<T>>)
	explicit val(const val<Source>& source) : val(static_cast<val<underlying_type_t>>(source)) {
	}

	// These two are not templates, so that a val<underlying_type_t> is accepted as an operand (it converts implicitly).
	// The enumerator has overloads on both sides: a rewritten `x == E::A` would have to return a native bool.
	friend val<bool> operator==(const val<T>& left, const val<T>& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto tc = tracing::traceBinaryOp(tracing::EQ, Type::b, left.state, right.state);
			return val<bool>(tc);
		}
#endif
		return left.value == right.value;
	}

	friend val<bool> operator==(const val<T>& left, const T& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			return val<bool>(tracing::traceBinaryOp(tracing::EQ, Type::b, left.state, constantOperand(right)));
		}
#endif
		return left.value == right;
	}

	friend val<bool> operator==(const T& left, const val<T>& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			return val<bool>(tracing::traceBinaryOp(tracing::EQ, Type::b, constantOperand(left), right.state));
		}
#endif
		return left == right.value;
	}

	friend val<bool> operator!=(const val<T>& left, const val<T>& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto tc = tracing::traceBinaryOp(tracing::NEQ, Type::b, left.state, right.state);
			return val<bool>(tc);
		}
#endif
		return left.value != right.value;
	}

	friend val<bool> operator!=(const val<T>& left, const T& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			return val<bool>(tracing::traceBinaryOp(tracing::NEQ, Type::b, left.state, constantOperand(right)));
		}
#endif
		return left.value != right;
	}

	friend val<bool> operator!=(const T& left, const val<T>& right) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			return val<bool>(tracing::traceBinaryOp(tracing::NEQ, Type::b, constantOperand(left), right.state));
		}
#endif
		return left != right.value;
	}

	operator val<underlying_type_t>() const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			// A CAST like that of val_arith.hpp's conversions: the result is a value of its own, which can be
			// assigned to independently of this one.
			auto resultRef =
			    tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<underlying_type_t>::to_type(), state);
			return val<underlying_type_t>(resultRef);
		}
#endif
		return val<underlying_type_t>(static_cast<std::underlying_type_t<T>>(value));
	}

	/// Conversion to any other arithmetic type. Explicit for an unscoped enum too: next to the implicit conversion to
	/// the underlying type, a second one would make a call of a function overloaded for several vals ambiguous.
	template <typename OtherType>
	    requires(is_arithmetic<OtherType> && !std::is_same_v<OtherType, std::underlying_type_t<T>>)
	explicit operator val<OtherType>() const {
		if constexpr (std::is_same_v<underlying_type_t, bool>) {
			// a bool is converted by a select, not by a CAST (see val<bool>)
			return static_cast<val<OtherType>>(static_cast<val<bool>>(*this));
		} else {
#ifdef ENABLE_TRACING
			if (tracing::inTracer()) {
				auto resultRef =
				    tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), state);
				return val<OtherType>(resultRef);
			}
#endif
			return val<OtherType>(static_cast<OtherType>(value));
		}
	}

#ifdef ENABLE_TRACING
	tracing::StaticValueRefHolder<tracing::TypeResolver<underlying_type_t>::to_type()> state;
#endif

private:
#ifdef ENABLE_TRACING
	/// An enumerator that is compared with a val: a part of the comparison, not a traced value of its own.
	static tracing::TypedValueRef constantOperand(const T& enumerator) {
		return tracing::constantOperand(static_cast<underlying_type_t>(enumerator));
	}
#endif

	friend details::RawValueResolver<T>;
	// Not const: operator=() above assigns through this member, which would
	// be ill-formed (and was, until this fix -- never previously exercised)
	// if it stayed const like the constructors' member-init-list style might
	// suggest.
	T value;
};

template <typename Type>
    requires std::is_enum_v<Type>
auto inline make_value(const Type& value) {
	return val<Type>(value);
}

namespace details {

/// Whether @p Left is a val of an enum, or one of its enumerators, and @p Right an element or field of that enum.
template <typename Left, typename Right>
inline constexpr bool compares_enum_with_element = false;
template <is_enum E, typename Element>
    requires std::is_same_v<std::remove_cv_t<Element>, E>
inline constexpr bool compares_enum_with_element<E, val<Element&>> = true;
template <is_enum E, typename Element>
    requires std::is_same_v<std::remove_cv_t<Element>, E>
inline constexpr bool compares_enum_with_element<val<E>, val<Element&>> = true;

} // namespace details

// The comparisons with an element or field on the right, and the relational ones. Unlike == and != above, the latter do
// not accept a val of the underlying type for a scoped enum: C++ does not compare the two either. The operators with an
// element on the left are those of the element (val_ptr.hpp).
#define DEFINE_ENUM_ELEMENT_COMPARISON(OP)                                                                             \
	template <typename LHS, typename RHS>                                                                              \
	    requires details::compares_enum_with_element<LHS, RHS>                                                         \
	val<bool> inline operator OP(const LHS& left, const RHS& right) {                                                  \
		return left OP static_cast<val<typename RHS::baseType>>(right);                                                \
	}

#define DEFINE_ENUM_RELATIONAL_OPERATOR(OP, OP_TRACE)                                                                  \
	template <is_enum E>                                                                                               \
	val<bool> inline operator OP(const val<E>& left, const val<E>& right) {                                            \
		if constexpr (std::is_same_v<std::underlying_type_t<E>, bool>) {                                               \
			/* the IR orders integers, not bools */                                                                    \
			return static_cast<val<int>>(left) OP static_cast<val<int>>(right);                                        \
		}                                                                                                              \
		if SHOULD_TRACE () {                                                                                           \
			auto tc = tracing::traceBinaryOp(tracing::OP_TRACE, Type::b,                                               \
			                                 details::StateResolver<const val<E>&>::getState(left),                    \
			                                 details::StateResolver<const val<E>&>::getState(right));                  \
			return val<bool>(tc);                                                                                      \
		}                                                                                                              \
		return val<bool>(details::RawValueResolver<E>::getRawValue(left)                                               \
		                     OP details::RawValueResolver<E>::getRawValue(right));                                     \
	}                                                                                                                  \
	template <is_enum E>                                                                                               \
	val<bool> inline operator OP(const val<E>& left, std::type_identity_t<E> right) {                                  \
		return left OP val<E>(right);                                                                                  \
	}                                                                                                                  \
	template <is_enum E>                                                                                               \
	val<bool> inline operator OP(std::type_identity_t<E> left, const val<E>& right) {                                  \
		return val<E>(left) OP right;                                                                                  \
	}                                                                                                                  \
	DEFINE_ENUM_ELEMENT_COMPARISON(OP)

DEFINE_ENUM_ELEMENT_COMPARISON(==)
DEFINE_ENUM_ELEMENT_COMPARISON(!=)
DEFINE_ENUM_RELATIONAL_OPERATOR(<, LT)
DEFINE_ENUM_RELATIONAL_OPERATOR(<=, LTE)
DEFINE_ENUM_RELATIONAL_OPERATOR(>, GT)
DEFINE_ENUM_RELATIONAL_OPERATOR(>=, GTE)

#undef DEFINE_ENUM_RELATIONAL_OPERATOR
#undef DEFINE_ENUM_ELEMENT_COMPARISON

// ============================================================================
// Integer operators of unscoped enums
// ============================================================================

namespace details {

/// What an operand is to the operators of an unscoped enum.
enum class EnumOperandKind : uint8_t {
	Other,
	Literal,     // a native arithmetic value or a static_val
	Value,       // a val<A> of an arithmetic type
	Element,     // a val<A&>
	Enumerator,  // a native value of the enum
	EnumValue,   // a val<U>
	EnumElement, // a val<U&>
};

template <typename T>
struct enum_operand {
	using raw = literal_raw_t<T>;
	static constexpr EnumOperandKind kind = is_unscoped_enum<T>  ? EnumOperandKind::Enumerator
	                                        : is_arithmetic<raw> ? EnumOperandKind::Literal
	                                                             : EnumOperandKind::Other;
};

template <typename T>
struct enum_operand<val<T>> {
	using raw = std::remove_cvref_t<T>;
	static constexpr EnumOperandKind kind =
	    is_unscoped_enum<raw> ? (std::is_reference_v<T> ? EnumOperandKind::EnumElement : EnumOperandKind::EnumValue)
	    : is_arithmetic<raw>  ? (std::is_reference_v<T> ? EnumOperandKind::Element : EnumOperandKind::Value)
	                          : EnumOperandKind::Other;
};

/// Whether `left OP right` is one of the operators defined below: at least one operand is of an unscoped enum, at least
/// one is a val, and the operands do not belong to two different enums (deprecated in C++20). Excluded is what other
/// operators cover: an element on the left (members of val<T&>), and a val of the underlying type on the left.
template <typename Left, typename Right>
consteval bool unscoped_enum_operands() {
	using enum EnumOperandKind;
	using L = enum_operand<std::remove_cvref_t<Left>>;
	using R = enum_operand<std::remove_cvref_t<Right>>;
	constexpr bool leftEnum = L::kind >= Enumerator;
	constexpr bool rightEnum = R::kind >= Enumerator;
	if constexpr (L::kind == Other || R::kind == Other || !(leftEnum || rightEnum)) {
		return false;
	} else if constexpr (leftEnum && rightEnum) {
		return std::is_same_v<typename L::raw, typename R::raw> && L::kind != EnumElement &&
		       !(L::kind == Enumerator && R::kind == Enumerator);
	} else if constexpr (rightEnum) {
		if constexpr (R::kind == EnumValue && L::kind == Value) {
			return !std::is_same_v<typename L::raw, std::underlying_type_t<typename R::raw>>;
		} else {
			return L::kind == Value || (L::kind == Literal && R::kind != Enumerator);
		}
	} else if constexpr (L::kind == Enumerator) {
		return R::kind == Value;
	} else {
		return true;
	}
}

template <typename Left, typename Right>
concept unscoped_enum_arithmetic = unscoped_enum_operands<Left, Right>();

/// The comparisons of two operands of one enum are those of every enum.
template <typename Left, typename Right>
concept unscoped_enum_comparison =
    unscoped_enum_arithmetic<Left, Right> && !std::is_same_v<typename enum_operand<std::remove_cvref_t<Left>>::raw,
                                                             typename enum_operand<std::remove_cvref_t<Right>>::raw>;

/// A value, a val or an element of an unscoped enum.
template <typename T>
concept unscoped_enum_operand = enum_operand<std::remove_cvref_t<T>>::kind >= EnumOperandKind::Enumerator;

/// The operand of an integer operator: a value of an unscoped enum is promoted as by the unary +, others are kept.
template <typename Operand>
decltype(auto) promoteEnum(const Operand& operand) {
	using Info = enum_operand<Operand>;
	using Raw = typename Info::raw;
	if constexpr (Info::kind == EnumOperandKind::Enumerator) {
		return +operand;
	} else if constexpr (Info::kind == EnumOperandKind::EnumValue) {
		return static_cast<val<decltype(+std::declval<Raw>())>>(operand);
	} else if constexpr (Info::kind == EnumOperandKind::EnumElement) {
		return static_cast<val<decltype(+std::declval<Raw>())>>(static_cast<val<Raw>>(operand));
	} else if constexpr (Info::kind == EnumOperandKind::Element) {
		return static_cast<val<Raw>>(operand);
	} else {
		return (operand);
	}
}

} // namespace details

#define DEFINE_UNSCOPED_ENUM_OPERATOR(OP, OPERANDS)                                                                    \
	template <typename LHS, typename RHS>                                                                              \
	    requires(OPERANDS<LHS, RHS>)                                                                                   \
	auto inline operator OP(const LHS& left, const RHS& right) {                                                       \
		return details::promoteEnum(left) OP details::promoteEnum(right);                                              \
	}

DEFINE_UNSCOPED_ENUM_OPERATOR(+, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(-, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(*, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(/, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(%, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(|, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(&, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(^, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(<<, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(>>, details::unscoped_enum_arithmetic)
DEFINE_UNSCOPED_ENUM_OPERATOR(==, details::unscoped_enum_comparison)
DEFINE_UNSCOPED_ENUM_OPERATOR(!=, details::unscoped_enum_comparison)
DEFINE_UNSCOPED_ENUM_OPERATOR(<, details::unscoped_enum_comparison)
DEFINE_UNSCOPED_ENUM_OPERATOR(<=, details::unscoped_enum_comparison)
DEFINE_UNSCOPED_ENUM_OPERATOR(>, details::unscoped_enum_comparison)
DEFINE_UNSCOPED_ENUM_OPERATOR(>=, details::unscoped_enum_comparison)

#undef DEFINE_UNSCOPED_ENUM_OPERATOR

// The bitwise and shift assignments with an operand of an unscoped enum; those of val_arith.hpp take integral operands
// only, unlike += and its likes.
#define DEFINE_UNSCOPED_ENUM_ASSIGNMENT(OP)                                                                            \
	template <is_integral_val LHS, typename RHS>                                                                       \
	    requires(!std::is_const_v<LHS> && details::unscoped_enum_operand<RHS>)                                         \
	auto& operator OP## = (LHS & left, const RHS& right) {                                                             \
		left = left OP details::promoteEnum(right);                                                                    \
		return left;                                                                                                   \
	}

DEFINE_UNSCOPED_ENUM_ASSIGNMENT(|)
DEFINE_UNSCOPED_ENUM_ASSIGNMENT(&)
DEFINE_UNSCOPED_ENUM_ASSIGNMENT(^)
DEFINE_UNSCOPED_ENUM_ASSIGNMENT(<<)
DEFINE_UNSCOPED_ENUM_ASSIGNMENT(>>)

#undef DEFINE_UNSCOPED_ENUM_ASSIGNMENT

template <is_unscoped_enum E>
auto inline operator+(const val<E>& value) {
	return details::promoteEnum(value);
}

template <is_unscoped_enum E>
auto inline operator-(const val<E>& value) {
	return -details::promoteEnum(value);
}

template <is_unscoped_enum E>
auto inline operator~(const val<E>& value) {
	return ~details::promoteEnum(value);
}

} // namespace nautilus
