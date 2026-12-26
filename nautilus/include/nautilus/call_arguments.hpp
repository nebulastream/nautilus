#pragma once

#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include <type_traits>
#include <utility>
#include <vector>

// The arguments and the result of a traced call: what invoke(), function(), memberFunc(), a val<R (*)(Args...)> and a
// NautilusFunction have in common. A call passes its operands as they are, so an argument has to have the type of the
// parameter before the call is recorded.

namespace nautilus {

namespace details {
template <typename T>
struct is_ref_val_type : std::false_type {};

template <typename T>
struct is_ref_val_type<val<T&>> : std::true_type {};

/// True for a val<T&>, e.g. the element reference `ptr[i]` returns.
template <typename T>
concept is_ref_val = is_ref_val_type<std::remove_cvref_t<T>>::value;

/// Loads a val<T&> call argument into a val<T>; any other argument is passed through. The trace state of a val<T&> is
/// the address it refers to, so a call traced with it would hand the callee that address instead of the element
/// (#525). Call operators route their arguments through this before tracing the call.
template <typename Argument>
decltype(auto) loadReference(Argument&& argument) {
	if constexpr (is_ref_val<Argument>) {
		return val<typename std::remove_cvref_t<Argument>::baseType>(argument);
	} else {
		return std::forward<Argument>(argument);
	}
}

template <typename Argument>
using loaded_t = decltype(loadReference(std::declval<Argument>()));

/// The type T of an argument that is a val<T> or a class derived from one; no member for any other argument.
template <typename T>
std::type_identity<T> wrappedType(const val<T>*);
template <typename Argument>
concept is_val_argument = requires(const std::remove_cvref_t<Argument>* argument) { wrappedType(argument); };
template <is_val_argument Argument>
using wrapped_type_t = typename decltype(wrappedType(static_cast<const std::remove_cvref_t<Argument>*>(nullptr)))::type;

/// Whether a value of type @p Argument has the traced type of a parameter of type @p Parameter already.
template <typename Parameter, typename Argument>
consteval bool hasTypeOfParameter() {
	if constexpr (std::is_same_v<Parameter, Argument>) {
		return true;
	} else if constexpr (std::is_enum_v<Parameter>) {
		return hasTypeOfParameter<std::underlying_type_t<Parameter>, Argument>();
	} else if constexpr (std::is_enum_v<Argument>) {
		return hasTypeOfParameter<Parameter, std::underlying_type_t<Argument>>();
	} else if constexpr (std::is_pointer_v<Parameter> && std::is_pointer_v<Argument>) {
		// a pointer to a base class can be another address
		using To = std::remove_cv_t<std::remove_pointer_t<Parameter>>;
		using From = std::remove_cv_t<std::remove_pointer_t<Argument>>;
		return std::is_same_v<To, From> || !std::is_class_v<To> || !std::is_class_v<From>;
	} else if constexpr (is_arithmetic<Parameter> && is_arithmetic<Argument>) {
		return tracing::same_nautilus_type_v<Argument, Parameter>;
	} else {
		return false;
	}
}

/// Whether @p Argument, a val, is passed as it is to a parameter of type @p Parameter.
template <typename Parameter, typename Argument>
consteval bool passesUnconverted() {
	using Wrapped = wrapped_type_t<Argument>;
	if constexpr (std::is_same_v<Wrapped, Parameter>) {
		return true;
	} else {
		return std::is_convertible_v<Argument, val<Parameter>> && hasTypeOfParameter<Parameter, Wrapped>();
	}
}

template <typename Parameter, typename Argument>
concept converts_unscoped_enum = std::is_enum_v<wrapped_type_t<Argument>> && is_arithmetic<Parameter> &&
                                 std::is_convertible_v<wrapped_type_t<Argument>, Parameter>;

/// An argument of a call as the val the callee's parameter needs: C++ converts an argument to the type of the
/// parameter, so a val<int> passed for a double or an int8_t is cast, and a literal becomes a constant of the
/// parameter's type. An argument that has the type of the parameter is passed through and records nothing. The result
/// can share the reference of the argument: it is good for the call only.
template <typename Parameter, typename Argument>
decltype(auto) callArgument(Argument&& argument) {
	if constexpr (is_val_argument<Argument>) {
		using Wrapped = wrapped_type_t<Argument>;
		if constexpr (passesUnconverted<Parameter, Argument>()) {
			return std::forward<Argument>(argument);
		} else if constexpr (is_ptr<Parameter> && is_ptr<Wrapped> && std::is_convertible_v<Wrapped, Parameter>) {
			return aliasingPointerCast<Parameter>(static_cast<const val<Wrapped>&>(argument));
		} else if constexpr (converts_unscoped_enum<Parameter, Argument>) {
			using Underlying = std::underlying_type_t<Wrapped>;
			return static_cast<val<Parameter>>(static_cast<val<Underlying>>(argument));
		} else {
			static_assert(std::is_convertible_v<Argument, val<Parameter>>,
			              "an argument of the call does not convert to the type of the callee's parameter");
			return val<Parameter>(static_cast<val<Parameter>>(argument));
		}
	} else if constexpr (!std::is_same_v<literal_raw_t<Argument>, std::remove_cvref_t<Argument>>) {
		return val<Parameter>(static_cast<Parameter>(static_cast<literal_raw_t<Argument>>(argument)));
	} else if constexpr (std::is_convertible_v<Argument, Parameter>) {
		return val<Parameter>(static_cast<Parameter>(std::forward<Argument>(argument)));
	} else {
		static_assert(std::is_convertible_v<Argument, val<Parameter>>,
		              "an argument of the call does not convert to the type of the callee's parameter");
		return val<Parameter>(static_cast<val<Parameter>>(std::forward<Argument>(argument)));
	}
}

/// The Nautilus type of a call result: an enum is traced as its underlying type.
template <typename R>
constexpr Type callResultType() {
	if constexpr (std::is_enum_v<R>) {
		return tracing::TypeResolver<std::underlying_type_t<R>>::to_type();
	} else {
		return tracing::TypeResolver<R>::to_type();
	}
}

#ifdef ENABLE_TRACING
/// The val of a call result that was traced as @p result.
template <typename R>
val<R> callResult(tracing::TypedValueRef& result) {
	if constexpr (std::is_enum_v<R>) {
		return val<R>(val<std::underlying_type_t<R>>(result));
	} else {
		return val<R>(result);
	}
}
#endif

} // namespace details

template <typename... ValueArguments>
auto getArgumentReferences(const ValueArguments&... arguments) {
	return std::vector<tracing::TypedValueRef> {details::StateResolver<const ValueArguments&>::getState(arguments)...};
}

} // namespace nautilus
