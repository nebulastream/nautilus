#pragma once

#include "nautilus/call_arguments.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/function.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_queries.hpp"
#include <cstddef>
#include <type_traits>
#include <utility>

namespace nautilus {

/// val<> specialization for function pointer types R(*)(Args...) and R(*)(Args...) noexcept.
///
/// Holds the function address and its tracing state like val<T*> in val_ptr.hpp;
/// its operations are those of a val<void*>.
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
class val<R (*)(Args...) noexcept(IsNoexcept)> : public val_queries<val<R (*)(Args...) noexcept(IsNoexcept)>> {
public:
	using raw_type = R (*)(Args...) noexcept(IsNoexcept);
	using basic_type = raw_type;
	using return_type = R;

	[[nodiscard]] static constexpr Type getType() {
		return Type::ptr;
	}

#ifdef ENABLE_TRACING
	const tracing::StaticValueRefHolder<Type::ptr> state;
#endif

	val() : val(static_cast<raw_type>(nullptr)) {
	}

	val(std::nullptr_t) : val(static_cast<raw_type>(nullptr)) {
	}

	/// A lambda without captures, which converts to the function pointer.
	template <typename Callable>
	    requires(std::is_class_v<Callable> && std::is_convertible_v<const Callable&, raw_type>)
	val(const Callable& callable) : val(static_cast<raw_type>(callable)) {
	}

#ifdef ENABLE_TRACING
	val(raw_type fnptr) : state(tracing::holdConstant(reinterpret_cast<void*>(fnptr))), value(fnptr) {
	}

	/// A pointer to a noexcept function converts to one that may throw, as in C++.
	val(const val<R (*)(Args...) noexcept>& other)
	    requires(!IsNoexcept)
	    : state(tracing::holdCopy(other.state)),
	      value(details::RawValueResolver<R (*)(Args...) noexcept>::getRawValue(other)) {
	}

	/// Also moves: see val<T>'s move constructor in val_arith.hpp.
	val(const val& other) : state(tracing::holdCopy(other.state)), value(other.value) {
	}

	// Used by the pointer casts, val<void*>::operator val<OtherType>().
	val(raw_type fnptr, tracing::TypedValueRef tc) : state(tc), value(fnptr) {
	}

	// Constructor used by createTraceableArgument() in Engine.hpp: receives a
	// traced function argument reference with no known concrete address yet.
	explicit val(tracing::TypedValueRef tc) : state(tc), value(nullptr) {
	}

	val& operator=(const val& other) {
		if (tracing::skipsOperand()) [[unlikely]] {
			return *this;
		}
		tracing::traceAssignment(state, other.state, Type::ptr);
		value = other.value;
		return *this;
	}
#else
	val(raw_type fnptr) : value(fnptr) {
	}

	/// A pointer to a noexcept function converts to one that may throw, as in C++.
	val(const val<R (*)(Args...) noexcept>& other)
	    requires(!IsNoexcept)
	    : value(details::RawValueResolver<R (*)(Args...) noexcept>::getRawValue(other)) {
	}

	val(const val& other) = default;
	val& operator=(const val& other) {
		value = other.value;
		return *this;
	}
#endif

	// ---- Null check ----
	// Intentionally no implicit `operator bool()`. Converting a function pointer to a
	// native bool materializes the null test into a control-flow branch (traceBool)
	// that can be split from the call/dereference it guards, leaving an unchecked use
	// that LLVM assumes non-null and miscompiles at -O3. Use the explicit
	// `== nullptr` / `!= nullptr` below, which stay symbolic `val<bool>` data values.

	// ---- Equality ----

	val<bool> operator==(const val& other) const {
		return opaque() == other.opaque();
	}

	val<bool> operator==(std::nullptr_t) const {
		return opaque() == nullptr;
	}

	val<bool> operator!=(const val& other) const {
		return opaque() != other.opaque();
	}

	val<bool> operator!=(std::nullptr_t) const {
		return opaque() != nullptr;
	}

	// ---- Order: by address ----

	val<bool> operator<(const val& other) const {
		return opaque() < other.opaque();
	}

	val<bool> operator<=(const val& other) const {
		return opaque() <= other.opaque();
	}

	val<bool> operator>(const val& other) const {
		return opaque() > other.opaque();
	}

	val<bool> operator>=(const val& other) const {
		return opaque() >= other.opaque();
	}

	// ---- Conversion to val<void*> ----

	operator val<void*>() const {
#ifdef ENABLE_TRACING
		return val<void*>(reinterpret_cast<void*>(value), tracing::holdCopy(state));
#else
		return opaque();
#endif
	}

	/// The casts C++ spells reinterpret_cast: to another function pointer type, and to an integer.
	template <typename OtherType>
	    requires((is_function_ptr<OtherType> && !std::is_same_v<OtherType, raw_type>) ||
	             (is_arithmetic<OtherType> && std::is_integral_v<OtherType> && !std::is_same_v<OtherType, bool>) )
	explicit operator val<OtherType>() const {
		return static_cast<val<OtherType>>(opaque());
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
	/// The pointer as an operand of the operations of val<void*>. The two share a reference, so neither may be assigned
	/// to while the result is alive.
	val<void*> opaque() const {
#ifdef ENABLE_TRACING
		return val<void*>(reinterpret_cast<void*>(value), static_cast<tracing::TypedValueRef>(state));
#else
		return val<void*>(reinterpret_cast<void*>(value));
#endif
	}

	template <typename... ValueArgs>
	decltype(auto) call(ValueArgs&&... args) const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto argRefs = getArgumentReferences(std::forward<ValueArgs>(args)...);
			auto& resultRef = traceCall(state, argRefs);
			if constexpr (std::is_void_v<R>) {
				(void) resultRef;
				return;
			} else {
				return details::callResult<R>(resultRef);
			}
		}
#endif
		if constexpr (std::is_void_v<R>) {
			value(details::RawValueResolver<Args>::getRawValue(std::forward<ValueArgs>(args))...);
		} else {
			return val<R>(value(details::RawValueResolver<Args>::getRawValue(std::forward<ValueArgs>(args))...));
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

	template <typename>
	friend struct details::RawValueResolver;

	raw_type value;
};

/// The element reference of a function pointer in memory: what `node.get(&Node::callback)` returns for a function
/// pointer field. Reads load the pointer, assignments store one; see val<T&> in val_ptr.hpp.
template <typename ValueType>
    requires(std::is_reference_v<ValueType> && is_function_ptr<std::remove_cvref_t<ValueType>>)
class val<ValueType> : public base_ref_val<ValueType> {
public:
	using typename base_ref_val<ValueType>::baseType;
	using base_ref_val<ValueType>::base_ref_val;

	/// Loads the function pointer.
	operator val<baseType>() const {
		return this->load();
	}

	val(const val&) = default;

	/// Copies the element, as for a C++ reference: it does not make this one refer to the other.
	void operator=(const val& other) {
		this->store(other.load());
	}

	/// Stores @p value.
	void operator=(const val<baseType>& value) {
		this->store(value);
	}

	val<baseType> operator*() const {
		return *this;
	}

	/// Loads the function pointer and calls it.
	template <typename... ValueArgs>
	decltype(auto) operator()(ValueArgs&&... args) const {
		return static_cast<val<baseType>>(*this)(std::forward<ValueArgs>(args)...);
	}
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
