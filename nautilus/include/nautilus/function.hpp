#pragma once

#include "nautilus/call_arguments.hpp"
#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/effects.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <functional>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace nautilus {

/// `NoUnwind` is a compile-time counterpart to `FunctionAttributes::noUnwind`: it is `true` only
/// for the `invoke()`/`function()` overloads that take a genuinely `noexcept`-qualified function
/// pointer. When `true`, `operator()` never references `compiler::captureThrowingCall<R, ...>`,
/// so `R` does not need to be default-constructible for such calls (see issue #474). Calls made
/// with a runtime-only `FunctionAttributes::noUnwind` (set manually for a non-`noexcept`-qualified
/// function pointer) still go through the runtime-checked exception path below and therefore still
/// require a default-constructible `R`.
template <typename R, bool NoUnwind, typename... FunctionArguments>
class CallableRuntimeFunction {
public:
	explicit CallableRuntimeFunction(R (*fnptr)(FunctionArguments...)) : fnptr(fnptr) {
	}

	explicit CallableRuntimeFunction(R (*fnptr)(FunctionArguments...), const FunctionAttributes fnAttrs)
	    : fnAttrs(fnAttrs), fnptr(fnptr) {
	}

	/// The arguments are vals or literals and convert to the parameter types as in C++.
	template <typename... FunctionArgumentsRaw>
	    requires(sizeof...(FunctionArgumentsRaw) == sizeof...(FunctionArguments))
	auto operator()(FunctionArgumentsRaw&&... args) {
		if constexpr ((details::is_ref_val<FunctionArgumentsRaw> || ...)) {
			return (*this)(details::loadReference(std::forward<FunctionArgumentsRaw>(args))...);
		} else {
			return call(details::callArgument<FunctionArguments>(std::forward<FunctionArgumentsRaw>(args))...);
		}
	}

	template <is_integral... FunctionArgumentsRaw>
	auto invoke(FunctionArgumentsRaw&&... args) {
		return (*this)(std::forward<FunctionArgumentsRaw>(args)...);
	}

private:
	/// Calls with arguments that have the types of the parameters.
	template <typename... Arguments>
	auto call(const Arguments&... args) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& resultRef = traceCall(getArgumentReferences(args...));
			if constexpr (std::is_void_v<R>) {
				(void) resultRef;
				return;
			} else {
				return details::callResult<R>(resultRef);
			}
		}
#endif
		if constexpr (std::is_void_v<R>) {
			fnptr(details::RawValueResolver<FunctionArguments>::getRawValue(args)...);
		} else {
			return val<R>(fnptr(details::RawValueResolver<FunctionArguments>::getRawValue(args)...));
		}
	}

#ifdef ENABLE_TRACING
	tracing::TypedValueRef& traceCall(const std::vector<tracing::TypedValueRef>& arguments) const {
		const Type resultType = details::callResultType<R>();
		auto* target = reinterpret_cast<void*>(fnptr);
		if (void* checkThunk = declarationCheckThunk()) {
			// engine.checkDeclarations: the declaration is verified on every call instead of relied on
			return tracing::traceCallWithExceptionHandling(target, resultType, arguments, checkedAttributes(),
			                                               checkThunk);
		}
		if constexpr (!NoUnwind) {
			if (!fnAttrs.noUnwind) {
				return tracing::traceCallWithExceptionHandling(
				    target, resultType, arguments, fnAttrs,
				    reinterpret_cast<void*>(&compiler::captureThrowingCall<R, FunctionArguments...>));
			}
		}
		return tracing::traceCall(target, resultType, arguments, fnAttrs);
	}
#endif

	/// The checking thunk of a declared call while `engine.checkDeclarations` is on
	/// (nautilus/common/DeclarationChecks), null for a call that is not declared, has nothing to verify, or when the
	/// checks are off.
	void* declarationCheckThunk() const {
		if (!fnAttrs.declared || !compiler::declarationChecksActive()) {
			return nullptr;
		}
		unsigned checks = 0;
		if (fnAttrs.noUnwind) {
			checks |= compiler::CheckNoThrow;
		}
		const bool writesNothing = fnAttrs.modRefInfo == ModRefInfo::NoModRef || fnAttrs.modRefInfo == ModRefInfo::Ref;
		if (writesNothing && !std::is_void_v<R>) {
			checks |= compiler::CheckResultStable;
		}
		return compiler::declarationCheckThunk<R, FunctionArguments...>(checks);
	}
	/// What a checked call states: it may throw (the thunk captures what the callee throws), so the call keeps its
	/// exception handling and is not merged or moved on the strength of the declaration.
	FunctionAttributes checkedAttributes() const {
		auto attributes = fnAttrs;
		attributes.noUnwind = false;
		return attributes;
	}

	FunctionAttributes fnAttrs;
	R (*fnptr)(FunctionArguments...);
};

namespace details {
/// The function a std::function holds. A call is recorded with an address, which a lambda or another functor in a
/// std::function does not have.
template <typename R, typename... Arguments>
auto wrappedFunction(const std::function<R(Arguments...)>& function) -> R (*)(Arguments...) {
	if (auto* const* pointer = function.template target<R (*)(Arguments...)>()) {
		return *pointer;
	}
	if (auto* const* pointer = function.template target<R (*)(Arguments...) noexcept>()) {
		return *pointer;
	}
	throw std::invalid_argument("invoke() calls a std::function only if it holds a function pointer; pass a lambda "
	                            "without captures as +[](...) {...}");
}
} // namespace details

/// `invoke<no_throw>(fn, args...)`, `invoke<pure, no_throw>(fn, args...)`: a call with declared effects
/// (nautilus/effects.hpp). The declarations take precedence over what is inferred, and a callee that is not
/// `noexcept` but declared `no_throw` is called without exception handling.
template <typename... Declarations, typename R, typename... FunctionArguments, typename... ValueArguments>
    requires(sizeof...(Declarations) > 0 && (detail::is_declaration_v<Declarations> && ...))
auto invoke(R (*fnptr)(FunctionArguments...), ValueArguments&&... args) {
	constexpr bool noThrow = (std::is_same_v<Declarations, no_throw> || ...);
	return CallableRuntimeFunction<R, noThrow, FunctionArguments...>(fnptr, declare<Declarations...>())(
	    std::forward<ValueArguments>(args)...);
}

template <typename... Declarations, typename R, typename... FunctionArguments, typename... ValueArguments>
    requires(sizeof...(Declarations) > 0 && (detail::is_declaration_v<Declarations> && ...))
auto invoke(R (*fnptr)(FunctionArguments...) noexcept, ValueArguments&&... args) {
	auto attributes = declare<Declarations...>();
	attributes.noUnwind = true;
	return CallableRuntimeFunction<R, true, FunctionArguments...>(fnptr,
	                                                              attributes)(std::forward<ValueArguments>(args)...);
}

/// Invoke calls without attributes
template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(R (*fnptr)(FunctionArguments...) noexcept, ValueArguments&&... args) {
	FunctionAttributes attrs;
	attrs.noUnwind = true;
	return CallableRuntimeFunction<R, true, FunctionArguments...>(fnptr, attrs)(std::forward<ValueArguments>(args)...);
}

template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(R (*fnptr)(FunctionArguments...), ValueArguments&&... args) {
	return CallableRuntimeFunction<R, false, FunctionArguments...>(fnptr)(std::forward<ValueArguments>(args)...);
}

template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(std::function<R(FunctionArguments...)> func, ValueArguments&&... args) {
	auto fnptr = details::wrappedFunction(func);
	return CallableRuntimeFunction<R, false, FunctionArguments...>(fnptr)(std::forward<ValueArguments>(args)...);
}

template <is_fundamental... FunctionArguments, typename... ValueArguments>
void invoke(void (*fnptr)(FunctionArguments...), ValueArguments&&... args) {
	auto func = CallableRuntimeFunction<void, false, FunctionArguments...>(fnptr);
	func(std::forward<ValueArguments>(args)...);
}

/// Invoke calls with attributes
template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(FunctionAttributes fnAttrs, R (*fnptr)(FunctionArguments...) noexcept, ValueArguments&&... args) {
	fnAttrs.noUnwind = true;
	return CallableRuntimeFunction<R, true, FunctionArguments...>(fnptr,
	                                                              fnAttrs)(std::forward<ValueArguments>(args)...);
}

template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(const FunctionAttributes fnAttrs, R (*fnptr)(FunctionArguments...), ValueArguments&&... args) {
	return CallableRuntimeFunction<R, false, FunctionArguments...>(fnptr,
	                                                               fnAttrs)(std::forward<ValueArguments>(args)...);
}

template <typename R, typename... FunctionArguments, typename... ValueArguments>
auto invoke(const FunctionAttributes fnAttrs, std::function<R(FunctionArguments...)> func, ValueArguments&&... args) {
	auto fnptr = details::wrappedFunction(func);
	return CallableRuntimeFunction<R, false, FunctionArguments...>(fnptr,
	                                                               fnAttrs)(std::forward<ValueArguments>(args)...);
}

template <is_fundamental... FunctionArguments, typename... ValueArguments>
void invoke(const FunctionAttributes fnAttrs, void (*fnptr)(FunctionArguments...), ValueArguments&&... args) {
	auto func = CallableRuntimeFunction<void, false, FunctionArguments...>(fnptr, fnAttrs);
	func(std::forward<ValueArguments>(args)...);
}

template <typename R, typename... FunctionArguments>
auto function(R (*fnptr)(FunctionArguments...) noexcept) {
	FunctionAttributes attrs;
	attrs.noUnwind = true;
	return CallableRuntimeFunction<R, true, FunctionArguments...>(fnptr, attrs);
}

template <typename R, typename... FunctionArguments>
auto function(R (*fnptr)(FunctionArguments...)) {
	return CallableRuntimeFunction<R, false, FunctionArguments...>(fnptr);
}

/// `function<pure, no_throw>(fn)`: the callable of `fn` with declared effects (see `invoke<...>`).
template <typename... Declarations, typename R, typename... FunctionArguments>
    requires(sizeof...(Declarations) > 0 && (detail::is_declaration_v<Declarations> && ...))
auto function(R (*fnptr)(FunctionArguments...)) {
	constexpr bool noThrow = (std::is_same_v<Declarations, no_throw> || ...);
	return CallableRuntimeFunction<R, noThrow, FunctionArguments...>(fnptr, declare<Declarations...>());
}

template <typename... Declarations, typename R, typename... FunctionArguments>
    requires(sizeof...(Declarations) > 0 && (detail::is_declaration_v<Declarations> && ...))
auto function(R (*fnptr)(FunctionArguments...) noexcept) {
	auto attributes = declare<Declarations...>();
	attributes.noUnwind = true;
	return CallableRuntimeFunction<R, true, FunctionArguments...>(fnptr, attributes);
}

class MemberFuncWrapper {};

/// Calls the member function @p T of @p Tp (a const class for a const member function) with the result @p Rp.
template <typename T, typename Rp, typename Tp, bool NoUnwind = false, typename... Args>
class MemberFuncWrapperImpl : public MemberFuncWrapper {
public:
	MemberFuncWrapperImpl(T func)
	    : func(func), callableRuntimeFunction(function(static_cast<Thunk>(
	                      [](MemberFuncWrapper* ptr, Tp* clazzPtr, Args... args) noexcept(NoUnwind) -> Rp {
		                      T func = static_cast<MemberFuncWrapperImpl*>(ptr)->func;
		                      return (clazzPtr->*func)(std::forward<Args>(args)...);
	                      }))) {
	}

	/// The object, a pointer to it, then the arguments of the member function.
	template <typename... FunctionArgumentsRaw>
	auto operator()(FunctionArgumentsRaw... args) {
		auto state = val<MemberFuncWrapper*>(this);
		return callableRuntimeFunction(state, args...);
	}

private:
	using Thunk = Rp (*)(MemberFuncWrapper*, Tp*, Args...) noexcept(NoUnwind);

public:
	T func;
	CallableRuntimeFunction<Rp, NoUnwind, MemberFuncWrapper*, Tp*, Args...> callableRuntimeFunction;
};

template <typename T>
struct member_function_traits;

template <typename C, typename R, bool IsNoexcept, typename... Args>
struct member_function_traits<R (C::*)(Args...) noexcept(IsNoexcept)> {
	using class_type = C;
	using return_type = R;
	using arg_types = std::tuple<Args...>;
	using wrapper_type = MemberFuncWrapperImpl<R (C::*)(Args...) noexcept(IsNoexcept), R, C, IsNoexcept, Args...>;
};

template <typename C, typename R, bool IsNoexcept, typename... Args>
struct member_function_traits<R (C::*)(Args...) const noexcept(IsNoexcept)> {
	using class_type = const C;
	using return_type = R;
	using arg_types = std::tuple<Args...>;
	using wrapper_type =
	    MemberFuncWrapperImpl<R (C::*)(Args...) const noexcept(IsNoexcept), R, const C, IsNoexcept, Args...>;
};

template <auto Func>
auto& memberFunc() {
	static auto* ptr = new typename member_function_traits<decltype(Func)>::wrapper_type(Func);
	return *ptr;
}

} // namespace nautilus
