#pragma once
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_base.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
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

/// A value of an enum, traced as its underlying type. It is compared with values and enumerators of its own type. It
/// converts implicitly to and from the val of the underlying type, also where the plain enum does not, and to and from
/// every other arithmetic val and enum by static_cast.
template <typename T>
    requires std::is_enum_v<T>
class val<T> : public val_base {
public:
	using underlying_type_t = std::underlying_type_t<T>;
	using raw_type = underlying_type_t;
	using basic_type = T;

	[[nodiscard]] Type getType() const override {
		return tracing::TypeResolver<underlying_type_t>::to_type();
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<T>>();
	}

#ifdef ENABLE_TRACING
	/// The value 0, like the default constructor of the other vals.
	val() : val(static_cast<T>(0)) {
	}
	val(val<underlying_type_t> t)
	    : state(t.state), value((T) details::RawValueResolver<underlying_type_t>::getRawValue(t)) {
	}
	val(const val<T>& t) : state(tracing::traceCopy(t.state)), value(t.value) {
	}
	val(val<T>&& t) : state(tracing::traceCopy(t.state)), value(t.value) {
	}
	val(T val) : state(tracing::traceConstant(static_cast<std::underlying_type_t<T>>(val))), value(val) {
	}
#else
	val() : val(static_cast<T>(0)) {
	}
	val(val<underlying_type_t> t) : value((T) details::RawValueResolver<underlying_type_t>::getRawValue(t)) {
	}
	val(const val<T>& t) : value(t.value) {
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
		return left == val<T>(right);
	}

	friend val<bool> operator==(const T& left, const val<T>& right) {
		return val<T>(left) == right;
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
		return left != val<T>(right);
	}

	friend val<bool> operator!=(const T& left, const val<T>& right) {
		return val<T>(left) != right;
	}

	operator val<underlying_type_t>() const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			// Mirrors val_arith.hpp's cross-type cast operator: `state` is a
			// const TypedValueRefHolder, but val<underlying_type_t>'s
			// trace-state constructor takes a non-const TypedValueRef&, so a
			// real CAST op (rather than reusing `state` directly) is needed to
			// get a bindable, non-const result reference.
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

	val<T>& operator=(const val<T>& other) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceAssignment(state, other.state, tracing::TypeResolver<underlying_type_t>::to_type());
		}
#endif
		this->value = other.value;
		return *this;
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}

	tracing::TypedValueRefHolder state;
#endif

private:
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

} // namespace nautilus
