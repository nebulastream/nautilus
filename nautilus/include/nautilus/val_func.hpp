#pragma once

#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/function.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val_base.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstddef>
#include <type_traits>
#include <utility>

namespace nautilus {

namespace details {

/// The Nautilus type of a call result: an enum is traced as its underlying type.
template <typename R>
constexpr Type callResultType() {
	if constexpr (std::is_enum_v<R>) {
		return tracing::TypeResolver<std::underlying_type_t<R>>::to_type();
	} else {
		return tracing::TypeResolver<R>::to_type();
	}
}

/// Whether a value of type @p Argument can be passed as it is where the callee declares a parameter of type
/// @p Parameter: the traced value already has the parameter's type.
template <typename Parameter, typename Argument>
consteval bool passesUnconverted() {
	if constexpr (std::is_same_v<Parameter, Argument>) {
		return true;
	} else if constexpr (std::is_enum_v<Parameter>) {
		return passesUnconverted<std::underlying_type_t<Parameter>, Argument>();
	} else if constexpr (std::is_enum_v<Argument>) {
		return passesUnconverted<Parameter, std::underlying_type_t<Argument>>();
	} else if constexpr (std::is_pointer_v<Parameter> && std::is_pointer_v<Argument>) {
		return std::is_convertible_v<Argument, Parameter>;
	} else if constexpr (is_arithmetic<Parameter> && is_arithmetic<Argument>) {
		return tracing::same_nautilus_type_v<Argument, Parameter>;
	} else {
		return false;
	}
}

template <typename T>
struct val_value_type {};
template <typename T>
struct val_value_type<val<T>> {
	using type = T;
};

/// The argument of a call through a function pointer as the val the callee's parameter needs: C++ converts an argument
/// to the type of the parameter, so a val<int> passed for a double or an int8_t is cast, and a literal becomes a
/// constant of the parameter's type. An argument of the right type is passed through and records nothing.
template <typename Parameter, typename Argument>
decltype(auto) callArgument(Argument&& argument) {
	using Plain = std::remove_cvref_t<Argument>;
	if constexpr (is_an_val<Plain>::value) {
		if constexpr (passesUnconverted<Parameter, typename val_value_type<Plain>::type>()) {
			return std::forward<Argument>(argument);
		} else {
			static_assert(std::is_convertible_v<Argument, val<Parameter>>,
			              "the argument of a call through a val<R (*)(Args...)> does not convert to the parameter");
			return val<Parameter>(static_cast<val<Parameter>>(argument));
		}
	} else {
		using Literal = literal_raw_t<Argument>;
		if constexpr (std::is_same_v<Literal, Plain>) {
			static_assert(std::is_convertible_v<Argument, Parameter>,
			              "the argument of a call through a val<R (*)(Args...)> does not convert to the parameter");
			return val<Parameter>(static_cast<Parameter>(argument));
		} else {
			return val<Parameter>(static_cast<Parameter>(static_cast<Literal>(argument)));
		}
	}
}

} // namespace details

/// val<> specialization for function pointer types R(*)(Args...) and R(*)(Args...) noexcept.
///
/// Internally wraps a val<void*> to carry the function address and its
/// tracing state, following the same pattern as val<T*> in val_ptr.hpp.
///
/// Supported operations:
///   - Construction from a raw function pointer, nullptr or a lambda without captures
///   - Copy construction / copy assignment
///   - Calling through the pointer, `f(x, 10)` or `(*f)(x, 10)`: the arguments are
///     vals or literals and convert to the parameter types as in C++. The call is
///     traced as an indirect call on the runtime address. The callee may throw
///     (docs/exception_handling.md) unless the pointer type is noexcept, which
///     saves the exception handling.
///   - Null check via explicit == nullptr / != nullptr (no implicit operator bool())
///   - Comparison with another val<FuncPtr> or a raw function pointer of the same type
///   - Implicit conversion to val<void*> for passing to runtime functions that
///     accept a generic opaque callback pointer; explicit casts to integers and
///     other function pointer types
///   - Use as a struct field, `node.get(&Node::callback)`, through val<R(*&)(Args...)>
///
/// Limitations:
///   - Capturing lambdas and std::bind results cannot be wrapped here because
///     they are callable objects, not plain function pointers.  Use the
///     memberFunc() helper in function.hpp instead.
///   - Member function pointers (R (C::*)(Args...)) have a different ABI;
///     use memberFunc() in function.hpp.

template <typename R, bool IsNoexcept, typename... Args>
class val<R (*)(Args...) noexcept(IsNoexcept)> : public val_base {
public:
	using raw_type = R (*)(Args...) noexcept(IsNoexcept);
	using basic_type = raw_type;
	using return_type = R;

	[[nodiscard]] Type getType() const override {
		return Type::ptr;
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<raw_type>>();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}
#endif

	val() : ptr(static_cast<void*>(nullptr)) {
	}

	val(raw_type fnptr) : ptr(reinterpret_cast<void*>(fnptr)) {
	}

	val(std::nullptr_t) : ptr(static_cast<void*>(nullptr)) {
	}

	/// A lambda without captures, which converts to the function pointer.
	template <typename Callable>
	    requires(std::is_class_v<Callable> && std::is_convertible_v<const Callable&, raw_type>)
	val(const Callable& callable) : val(static_cast<raw_type>(callable)) {
	}

	/// A pointer to a noexcept function converts to one that may throw, as in C++.
	val(const val<R (*)(Args...) noexcept>& other)
	    requires(!IsNoexcept)
	    : ptr(static_cast<val<void*>>(other)) {
	}

	val(const val& other) : ptr(other.ptr) {
	}

	val(val&& other) : ptr(std::move(other.ptr)) {
	}

	val& operator=(const val& other) {
		ptr = other.ptr;
		return *this;
	}

#ifdef ENABLE_TRACING
	// Constructors used by val<void*>::operator val<OtherType>() when casting
	// an opaque void* back to a typed function pointer val.
	val(raw_type fnptr, tracing::TypedValueRef tc) : ptr(reinterpret_cast<void*>(fnptr), tc) {
	}

	val(raw_type fnptr, const tracing::TypedValueRefHolder& tc)
	    : ptr(reinterpret_cast<void*>(fnptr), static_cast<tracing::TypedValueRef>(tc)) {
	}

	// Constructor used by createTraceableArgument() in Engine.hpp: receives a
	// traced function argument reference with no known concrete address yet.
	explicit val(tracing::TypedValueRef tc) : ptr(tc) {
	}
#endif

	// ---- Tracing state ----
	// StateResolver<val<FuncPtr>> accesses .state, so expose it as a const
	// reference to the inner val<void*>'s state.
#ifdef ENABLE_TRACING
	const tracing::TypedValueRefHolder& state = ptr.state;
#endif

	// ---- Null check ----
	// Intentionally no implicit `operator bool()`. Converting a function pointer to a
	// native bool materializes the null test into a control-flow branch (traceBool)
	// that can be split from the call/dereference it guards, leaving an unchecked use
	// that LLVM assumes non-null and miscompiles at -O3. Use the explicit
	// `== nullptr` / `!= nullptr` below, which stay symbolic `val<bool>` data values.

	// ---- Equality ----

	val<bool> operator==(const val& other) const {
		return ptr == other.ptr;
	}

	val<bool> operator==(std::nullptr_t) const {
		return ptr == nullptr;
	}

	val<bool> operator!=(const val& other) const {
		return ptr != other.ptr;
	}

	val<bool> operator!=(std::nullptr_t) const {
		return ptr != nullptr;
	}

	// ---- Order: by address ----

	val<bool> operator<(const val& other) const {
		return ptr < other.ptr;
	}

	val<bool> operator<=(const val& other) const {
		return ptr <= other.ptr;
	}

	val<bool> operator>(const val& other) const {
		return ptr > other.ptr;
	}

	val<bool> operator>=(const val& other) const {
		return ptr >= other.ptr;
	}

	// ---- Conversion to val<void*> ----

	operator val<void*>() const {
		return ptr;
	}

	/// The casts C++ spells reinterpret_cast: to another function pointer type, and to an integer.
	template <typename OtherType>
	    requires((is_function_ptr<OtherType> && !std::is_same_v<OtherType, raw_type>) ||
	             (is_arithmetic<OtherType> && std::is_integral_v<OtherType> && !std::is_same_v<OtherType, bool>) )
	explicit operator val<OtherType>() const {
		return static_cast<val<OtherType>>(ptr);
	}

	// ---- Dereference ----

	/// A dereferenced function pointer is only good for a call, `(*f)(x)`: it is the pointer itself.
	const val& operator*() const {
		return *this;
	}

	val operator+() const {
		return *this;
	}

	// ---- Indirect call ----
	// When tracing is active, records an indirect call so the
	// function pointer is treated as a runtime SSA value rather than a
	// compile-time constant address.  When not tracing, calls through the
	// raw function pointer directly.

	template <typename... ValueArgs>
	    requires(sizeof...(ValueArgs) == sizeof...(Args))
	decltype(auto) operator()(ValueArgs&&... args) const {
		if constexpr ((details::is_ref_val<ValueArgs> || ...)) {
			return (*this)(details::loadReference(std::forward<ValueArgs>(args))...);
		} else {
			return call(details::callArgument<Args>(std::forward<ValueArgs>(args))...);
		}
	}

private:
	template <typename... ValueArgs>
	decltype(auto) call(ValueArgs&&... args) const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto fnPtrRef = details::StateResolver<const val<void*>&>::getState(ptr);
			auto argRefs = getArgumentReferences(std::forward<ValueArgs>(args)...);
			auto& resultRef = traceCall(fnPtrRef, argRefs);
			if constexpr (std::is_void_v<R>) {
				(void) resultRef;
				return;
			} else if constexpr (std::is_enum_v<R>) {
				return val<R>(val<std::underlying_type_t<R>>(resultRef));
			} else {
				return val<R>(resultRef);
			}
		}
#endif
		auto rawPtr = reinterpret_cast<raw_type>(details::RawValueResolver<void*>::getRawValue(ptr));
		if constexpr (std::is_void_v<R>) {
			rawPtr(details::RawValueResolver<Args>::getRawValue(std::forward<ValueArgs>(args))...);
		} else {
			return val<R>(rawPtr(details::RawValueResolver<Args>::getRawValue(std::forward<ValueArgs>(args))...));
		}
	}

#ifdef ENABLE_TRACING
	/// Compiled code has no unwind tables on most backends, so a callee that can throw needs the capture thunk, like
	/// one called by invoke(): without it, the exception would terminate the process.
	static tracing::TypedValueRef& traceCall(const tracing::TypedValueRef& target,
	                                         const std::vector<tracing::TypedValueRef>& arguments) {
		if constexpr (IsNoexcept) {
			FunctionAttributes attributes;
			attributes.noUnwind = true;
			return tracing::traceIndirectCall(target, details::callResultType<R>(), arguments, attributes);
		} else {
			return tracing::traceIndirectCallWithExceptionHandling(
			    target, details::callResultType<R>(), arguments, {},
			    reinterpret_cast<void*>(&compiler::captureThrowingCall<R, Args...>));
		}
	}
#endif

	val<void*> ptr;

	template <typename>
	friend struct details::RawValueResolver;
};

/// The element reference of a function pointer in memory: what `node.get(&Node::callback)` returns for a function
/// pointer field. Reads load the pointer, assignments store one; see val<T&> in val_ptr.hpp.
template <typename ValueType>
    requires(std::is_reference_v<ValueType> && is_function_ptr<std::remove_cvref_t<ValueType>>)
class val<ValueType> : public val_base {
public:
	using baseType = std::remove_cvref_t<ValueType>;
	using ptrType = std::remove_reference_t<ValueType>*;

	[[nodiscard]] Type getType() const override {
		return Type::ptr;
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<ValueType>>();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}

	const tracing::TypedValueRefHolder state;

	// See val<T&>: an rvalue pointer is adopted, an lvalue one copied.
	val(const val<ptrType>& ptr, tracing::TypedValueRef ref) : state(ref), ptr(ptr) {
	}
	val(val<ptrType>&& ptr, tracing::TypedValueRef ref)
	    : state(ref), ptr(details::RawValueResolver<ptrType>::getRawValue(ptr), ptr.state) {
	}
#else
	val(const val<ptrType>& ptr) : ptr(ptr) {
	}
#endif

	val(const val&) = default;
	val(val&&) = default;

	/// Loads the function pointer.
	operator val<baseType>() const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& ref = tracing::traceUnaryOp(tracing::LOAD, Type::ptr, ptr.state);
			return val<baseType>(ref);
		}
#endif
		return val<baseType>(*details::RawValueResolver<ptrType>::getRawValue(ptr));
	}

	/// Copies the element, as for a C++ reference: it does not make this one refer to the other.
	void operator=(const val& other) {
		*this = static_cast<val<baseType>>(other);
	}

	/// Stores @p value.
	void operator=(const val<baseType>& value) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceBinaryOp(tracing::STORE, Type::v, ptr.state, value.state);
			return;
		}
#endif
		*details::RawValueResolver<ptrType>::getRawValue(ptr) = details::RawValueResolver<baseType>::getRawValue(value);
	}

	val<baseType> operator*() const {
		return *this;
	}

	/// Loads the function pointer and calls it.
	template <typename... ValueArgs>
	decltype(auto) operator()(ValueArgs&&... args) const {
		return static_cast<val<baseType>>(*this)(std::forward<ValueArgs>(args)...);
	}

private:
	val<ptrType> ptr;
};

namespace details {

template <typename T>
struct function_val_type {};
template <typename T>
    requires is_function_ptr<T>
struct function_val_type<val<T>> {
	using type = T;
};
template <typename T>
    requires(std::is_reference_v<T> && is_function_ptr<std::remove_cvref_t<T>>)
struct function_val_type<val<T>> {
	using type = std::remove_cvref_t<T>;
};

/// A val of a function pointer or of a reference to one.
template <typename T>
concept is_function_val = requires { typename function_val_type<std::remove_cvref_t<T>>::type; };

template <typename T>
using function_val_type_t = typename function_val_type<std::remove_cvref_t<T>>::type;

/// Whether @p Function is a val of a function pointer and @p Operand converts to that pointer.
template <typename Operand, typename Function>
concept function_operand =
    is_function_val<Function> && std::is_convertible_v<Operand, val<function_val_type_t<Function>>>;

/// The function pointer type to compare @p Left and @p Right in, if one of them is a val of a function pointer and the
/// other one converts to it: a raw pointer, a function, nullptr or a pointer in memory. A noexcept pointer converts to
/// one that may throw, not the other way round.
template <typename Left, typename Right>
struct common_function {};
template <typename Left, typename Right>
    requires function_operand<Right, Left>
struct common_function<Left, Right> {
	using type = function_val_type_t<Left>;
};
template <typename Left, typename Right>
    requires(function_operand<Left, Right> && !function_operand<Right, Left>)
struct common_function<Left, Right> {
	using type = function_val_type_t<Right>;
};

template <typename Left, typename Right>
concept comparable_functions = requires { typename common_function<Left, Right>::type; };

} // namespace details

// Two val<R(*)(Args...)> of one type compare with the members; these are the other operands.
#define DEFINE_FUNCTION_COMPARISON(OP, ...)                                                                            \
	template <typename Left, typename Right>                                                                           \
	    requires(details::comparable_functions<Left, Right> __VA_ARGS__)                                               \
	val<bool> inline operator OP(const Left& left, const Right& right) {                                               \
		using Function = val<typename details::common_function<Left, Right>::type>;                                    \
		return static_cast<const Function&>(left).operator OP(static_cast<const Function&>(right));                    \
	}

DEFINE_FUNCTION_COMPARISON(==)
DEFINE_FUNCTION_COMPARISON(!=)
DEFINE_FUNCTION_COMPARISON(<, &&!std::is_null_pointer_v<Left> && !std::is_null_pointer_v<Right>)
DEFINE_FUNCTION_COMPARISON(<=, &&!std::is_null_pointer_v<Left> && !std::is_null_pointer_v<Right>)
DEFINE_FUNCTION_COMPARISON(>, &&!std::is_null_pointer_v<Left> && !std::is_null_pointer_v<Right>)
DEFINE_FUNCTION_COMPARISON(>=, &&!std::is_null_pointer_v<Left> && !std::is_null_pointer_v<Right>)

#undef DEFINE_FUNCTION_COMPARISON

/// `nullptr == f`: more specialized than the operators of val_ptr.hpp, which take any pointer.
template <typename R, bool IsNoexcept, typename... Args>
val<bool> inline operator==(std::nullptr_t, const val<R (*)(Args...) noexcept(IsNoexcept)>& right) {
	return right == nullptr;
}

template <typename R, bool IsNoexcept, typename... Args>
val<bool> inline operator!=(std::nullptr_t, const val<R (*)(Args...) noexcept(IsNoexcept)>& right) {
	return right != nullptr;
}

// ---- Free helper ----

/// Wraps a raw function pointer in a val<R(*)(Args...)>.
/// Non-capturing lambdas can be decayed first: make_fn_val(+myLambda).
template <typename R, typename... Args>
val<R (*)(Args...)> make_fn_val(R (*fnptr)(Args...)) {
	return val<R (*)(Args...)>(fnptr);
}

} // namespace nautilus

namespace nautilus::details {

/// RawValueResolver specialisation for function pointer types R(*)(Args...).
///
/// Recovers the typed function pointer from a val<R(*)(Args...)> by extracting
/// the stored void* and reinterpreting it as the concrete type.  This lets
/// invoke() pass a val<FuncPtr> to a callee that declares the exact typed
/// function pointer parameter.
template <typename R, bool IsNoexcept, typename... Args>
struct RawValueResolver<R (*)(Args...) noexcept(IsNoexcept)> {
	using raw_type = R (*)(Args...) noexcept(IsNoexcept);
	static raw_type getRawValue(const val<raw_type>& v) {
		return reinterpret_cast<raw_type>(RawValueResolver<void*>::getRawValue(static_cast<val<void*>>(v)));
	}
};

} // namespace nautilus::details
