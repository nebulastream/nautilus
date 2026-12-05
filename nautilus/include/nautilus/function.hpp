#pragma once

#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/effects.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <functional>
#include <type_traits>
#include <utility>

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
} // namespace details

template <typename... ValueArguments>
auto getArgumentReferences(const ValueArguments&... arguments) {
	return std::vector<tracing::TypedValueRef> {details::StateResolver<const ValueArguments&>::getState(arguments)...};
}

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

	template <typename... FunctionArgumentsRaw>
	    requires(!std::is_void_v<R>)
	auto operator()(FunctionArgumentsRaw&&... args) {
		if constexpr ((details::is_ref_val<FunctionArgumentsRaw> || ...)) {
			return (*this)(details::loadReference(std::forward<FunctionArgumentsRaw>(args))...);
		}
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto functionArgumentReferences = getArgumentReferences(std::forward<FunctionArgumentsRaw>(args)...);
			if (void* checkThunk = declarationCheckThunk()) {
				// engine.checkDeclarations: the declaration is verified on every call instead of relied on
				auto& resultRef = tracing::traceCallWithExceptionHandling(
				    reinterpret_cast<void*>(fnptr), tracing::TypeResolver<R>::to_type(), functionArgumentReferences,
				    checkedAttributes(), checkThunk);
				return val<R>(resultRef);
			}
			if constexpr (NoUnwind) {
				auto& resultRef =
				    tracing::traceCall(reinterpret_cast<void*>(fnptr), tracing::TypeResolver<R>::to_type(),
				                       functionArgumentReferences, fnAttrs);
				return val<R>(resultRef);
			} else {
				auto& resultRef =
				    fnAttrs.noUnwind
				        ? tracing::traceCall(reinterpret_cast<void*>(fnptr), tracing::TypeResolver<R>::to_type(),
				                             functionArgumentReferences, fnAttrs)
				        : tracing::traceCallWithExceptionHandling(
				              reinterpret_cast<void*>(fnptr), tracing::TypeResolver<R>::to_type(),
				              functionArgumentReferences, fnAttrs,
				              reinterpret_cast<void*>(&compiler::captureThrowingCall<R, FunctionArguments...>));
				return val<R>(resultRef);
			}
		}
#endif
		return val<R>(fnptr(
		    details::RawValueResolver<FunctionArguments>::getRawValue(std::forward<FunctionArgumentsRaw>(args))...));
	}

	template <typename... FunctionArgumentsRaw>
	    requires std::is_void_v<R>
	void operator()(FunctionArgumentsRaw&&... args) {
		if constexpr ((details::is_ref_val<FunctionArgumentsRaw> || ...)) {
			return (*this)(details::loadReference(std::forward<FunctionArgumentsRaw>(args))...);
		}
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto functionArgumentReferences = getArgumentReferences(std::forward<FunctionArgumentsRaw>(args)...);
			if (void* checkThunk = declarationCheckThunk()) {
				tracing::traceCallWithExceptionHandling(reinterpret_cast<void*>(fnptr), Type::v,
				                                        functionArgumentReferences, checkedAttributes(), checkThunk);
				return;
			}
			if constexpr (NoUnwind) {
				tracing::traceCall(reinterpret_cast<void*>(fnptr), Type::v, functionArgumentReferences, fnAttrs);
			} else {
				if (fnAttrs.noUnwind) {
					tracing::traceCall(reinterpret_cast<void*>(fnptr), Type::v, functionArgumentReferences, fnAttrs);
				} else {
					tracing::traceCallWithExceptionHandling(
					    reinterpret_cast<void*>(fnptr), Type::v, functionArgumentReferences, fnAttrs,
					    reinterpret_cast<void*>(&compiler::captureThrowingCall<void, FunctionArguments...>));
				}
			}
			return;
		}
#endif
		(fnptr(details::RawValueResolver<FunctionArguments>::getRawValue(std::forward<FunctionArgumentsRaw>(args))...));
	}

	template <is_integral... FunctionArgumentsRaw>
	auto invoke(FunctionArgumentsRaw&&... args) {
		return (*this)(std::forward<FunctionArgumentsRaw>(args)...);
	}

private:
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
	auto fnptr = func.template target<R(FunctionArguments...)>();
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
	auto fnptr = func.template target<R(FunctionArguments...)>();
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

template <typename T, typename Rp, typename Tp>
class MemberFuncWrapperImpl : public MemberFuncWrapper {
public:
	MemberFuncWrapperImpl(T func)
	    : func(func), callableRuntimeFunction(function(+[](MemberFuncWrapper* ptr, Tp* clazzPtr) -> auto {
		      auto p = static_cast<MemberFuncWrapperImpl<T, Rp, Tp>*>(ptr);
		      Rp (Tp::*func)() = p->func;
		      return (*clazzPtr.*func)();
	      })) {
	}

	template <typename... FunctionArgumentsRaw>
	auto operator()(FunctionArgumentsRaw... args) {
		auto state = val<MemberFuncWrapper*>(this);
		return callableRuntimeFunction(state, args...);
	}
	T func;
	CallableRuntimeFunction<Rp, false, MemberFuncWrapper*, Tp*> callableRuntimeFunction;
};

template <typename T>
struct member_function_traits;

template <typename C, typename R, typename... Args>
struct member_function_traits<R (C::*)(Args...)> {
	using class_type = C;
	using return_type = R;
	using arg_types = std::tuple<Args...>;
};

template <auto Func>
auto& memberFunc() {
	using T = decltype(Func);
	using traits = member_function_traits<T>;
	using ClassType = typename traits::class_type;
	using ReturnType = typename traits::return_type;
	static auto* ptr = new MemberFuncWrapperImpl<T, ReturnType, ClassType>(Func);
	return *ptr;
}

} // namespace nautilus
