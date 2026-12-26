// nautilus_function.hpp
#pragma once

#include "nautilus/Engine.hpp"                  // engine::details::createFunctionWrapper
#include "nautilus/common/ExplicitExit.hpp"     // details::callAsFunction
#include "nautilus/common/RegionAttributes.hpp" // SourceLocation
#include "nautilus/effects.hpp"                 // declare<...>
#include "nautilus/function.hpp"                // getArgumentReferences
#include "nautilus/val_func.hpp"                // val<R(*)(Args...)>
#include <functional> // std::invoke
#include <optional>
#include <source_location>
#include <string>
#include <tuple>
#include <type_traits> // std::is_void_v, std::invoke_result_t
#include <unordered_map>
#include <utility> // std::forward, std::move

namespace nautilus {

// Type trait: extracts the raw function pointer type from a callable F that
// operates on val<T> types.  E.g. for F with signature val<int>(val<int>, val<int>)
// this produces raw_func_ptr_t = int(*)(int, int).
namespace detail {

// Primary template — unspecialised
template <typename F, typename = void>
struct nautilus_function_traits;

// Specialisation for std::function<R(Args...)>
template <typename R, typename... Args>
struct nautilus_function_traits<std::function<R(Args...)>> {
	using raw_func_ptr_t = typename R::raw_type (*)(typename Args::raw_type...);
};

// Specialisation for std::function<void(Args...)>
template <typename... Args>
struct nautilus_function_traits<std::function<void(Args...)>> {
	using raw_func_ptr_t = void (*)(typename Args::raw_type...);
};

// Specialisation for raw function pointers R(*)(Args...)
template <typename R, typename... Args>
struct nautilus_function_traits<R (*)(Args...), void> {
	using raw_func_ptr_t = typename R::raw_type (*)(typename Args::raw_type...);
};

// Specialisation for void(*)(Args...)
template <typename... Args>
struct nautilus_function_traits<void (*)(Args...), void> {
	using raw_func_ptr_t = void (*)(typename Args::raw_type...);
};

// For general callables (lambdas, functors): deduce via std::function
template <typename F>
struct nautilus_function_traits<F, std::void_t<decltype(std::function(std::declval<F>()))>>
    : nautilus_function_traits<decltype(std::function(std::declval<F>()))> {};

/// The parameter types of a callable, deduced as those of the function that is compiled for it.
template <typename F>
struct nautilus_parameters : nautilus_parameters<decltype(std::function(std::declval<F>()))> {};
template <typename R, typename... Parameters>
struct nautilus_parameters<std::function<R(Parameters...)>> {
	using type = std::type_identity<std::tuple<Parameters...>>;
};

/// An argument of a call of a traced function that takes a @p Parameter: a val of the type of the parameter, or the
/// argument itself if it has that type.
template <typename Parameter, typename Argument>
decltype(auto) nautilusArgument(Argument&& argument) {
	if constexpr (std::is_same_v<Parameter, std::remove_cvref_t<Argument>>) {
		return std::forward<Argument>(argument);
	} else if constexpr (is_val_type<Parameter>) {
		return details::callArgument<details::wrapped_type_t<Parameter>>(std::forward<Argument>(argument));
	} else {
		return static_cast<Parameter>(std::forward<Argument>(argument));
	}
}

} // namespace detail

template <typename F>
using nautilus_raw_func_ptr_t = typename detail::nautilus_function_traits<std::decay_t<F>>::raw_func_ptr_t;

class NautilusFunctionDefinition {
public:
	/// @param location Where this function was registered. Defaulted so ordinary callers
	/// get it for free; note this is where the NautilusFunctionDefinition was *constructed*,
	/// which for `engine.registerFunction(myKernel)` is the call site in setup code, not
	/// `myKernel`'s own definition -- see docs/engine.md.
	NautilusFunctionDefinition(std::string name, std::source_location location = std::source_location::current())
	    : name_(std::move(name)), location_(SourceLocation::from(location)) {
	}

	const std::string& name() const noexcept {
		return name_;
	}

	/// Where this function was registered (see the constructor).
	const SourceLocation& location() const noexcept {
		return location_;
	}

	void setAttribute(const std::string& key, const std::string& value) {
		attributes_[key] = value;
	}

	bool hasAttribute(const std::string& key) const {
		return attributes_.contains(key);
	}

	std::optional<std::string> getAttribute(const std::string& key) const {
		auto it = attributes_.find(key);
		if (it != attributes_.end()) {
			return it->second;
		}
		return std::nullopt;
	}

	const std::unordered_map<std::string, std::string>& attributes() const noexcept {
		return attributes_;
	}

private:
	std::string name_;
	SourceLocation location_;
	std::unordered_map<std::string, std::string> attributes_;
};

// -----------------------------
// NautilusFunction
// Generic callable wrapper that intercepts calls.
// Works with:
//  - free functions
//  - lambdas / functors
//  - member functions bound to a specific instance (via helper below)
// -----------------------------
template <class F>
class NautilusFunction {
public:
	NautilusFunction(std::string name, F f, std::source_location location = std::source_location::current())
	    : definition_(std::move(name), location), f_(std::move(f))
#ifdef ENABLE_TRACING
	      ,
	      fwrapper(engine::details::createFunctionWrapper(f_))
#endif
	{
	}

	// NautilusFunction is non-copyable because fwrapper captures a copy of f_ at
	// construction time. Copying would create a second fwrapper still pointing at the
	// original f_'s copy, which is confusing. All uses are static, so this is fine.
	NautilusFunction(const NautilusFunction&) = delete;
	NautilusFunction& operator=(const NautilusFunction&) = delete;
	NautilusFunction(NautilusFunction&&) = delete;
	NautilusFunction& operator=(NautilusFunction&&) = delete;

public:
	/// Declares what every call of this function does (nautilus/effects.hpp): `fn.declare<pure, no_throw>()`. A
	/// declaration takes precedence over what the conversion infers from the body (a wrong one is undefined,
	/// docs/plans/nautilus-0.4/06-semantics.md §3.3). Declare before the first call is traced.
	template <typename... Declarations>
	NautilusFunction& declare() {
		declared_ = nautilus::declare<Declarations...>();
		hasDeclaration_ = true;
		return *this;
	}

	/// The arguments are vals or literals and convert to the parameter types as in C++.
	template <class... Args>
	    requires std::invocable<F&, details::loaded_t<Args>...>
	decltype(auto) operator()(Args&&... args) {
		if constexpr ((details::is_ref_val<Args> || ...)) {
			return (*this)(details::loadReference(std::forward<Args>(args))...);
		} else {
			return call(std::forward<Args>(args)...);
		}
	}

	const std::string& name() const noexcept {
		return definition_.name();
	}

	/// Returns a val wrapping the compiled function pointer for this NautilusFunction.
	/// During tracing: emits a FUNC_ADDR operation that registers the function for compilation.
	/// Outside tracing: JIT-compiles the function on demand and returns the compiled pointer.
	auto getFuncPtr() {
		using RawFuncPtr = nautilus_raw_func_ptr_t<F>;
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& resultRef = tracing::traceNautilusFunctionPtr(&definition_, fwrapper);
			return val<RawFuncPtr>(resultRef);
		}
#endif
		// Non-tracing path: JIT-compile on demand and cache.
		if (!compiledFuncPtr_) {
			// Without tracing, create a trampoline that forwards to f_ directly.
			// NautilusFunction is non-copyable/non-movable, so the address is stable.
			TrampolineHelper<RawFuncPtr>::fn = &f_;
			compiledFuncPtr_ = reinterpret_cast<void*>(&TrampolineHelper<RawFuncPtr>::call);
		}
		return val<RawFuncPtr>(reinterpret_cast<RawFuncPtr>(compiledFuncPtr_));
	}

private:
	/// Calls with arguments that are no element references.
	template <typename... Args>
	decltype(auto) call(Args&&... args) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			using Result = std::invoke_result_t<F&, Args...>;
			FunctionAttributes attrs = hasDeclaration_ ? declared_ : FunctionAttributes {};
			attrs.noUnwind = attrs.noUnwind || std::is_nothrow_invocable_v<F&, Args...>;
			return [&]<typename... Parameters>(std::type_identity<std::tuple<Parameters...>>) -> Result {
				return traceCall<Result>(attrs, detail::nautilusArgument<Parameters>(std::forward<Args>(args))...);
			}(typename detail::nautilus_parameters<F>::type {});
		}
#endif
		// Execute the actual function
		using Result = std::invoke_result_t<F&, Args...>;
		return details::callAsFunction(
		    [&]() -> Result { return static_cast<Result>(std::invoke(f_, std::forward<Args>(args)...)); });
	}

#ifdef ENABLE_TRACING
	/// Records the call with arguments that have the types of the parameters.
	template <typename Result, typename... Args>
	Result traceCall(const FunctionAttributes& attrs, const Args&... args) {
		const auto references = getArgumentReferences(args...);
		const auto trace = [&](Type type) -> tracing::TypedValueRef& {
			return attrs.noUnwind ? tracing::traceNautilusCall(&definition_, fwrapper, type, references, attrs)
			                      : tracing::traceNautilusCallWithExceptionHandling(&definition_, fwrapper, type,
			                                                                        references, attrs);
		};
		if constexpr (std::is_void_v<Result>) {
			trace(Type::v);
		} else {
			tracing::TypedValueRef result = trace(tracing::TypeResolver<typename Result::raw_type>::to_type());
			return Result(result);
		}
	}
#endif

	// Trampoline for non-tracing mode: a static function pointer that forwards
	// raw arguments to f_ via val<T> implicit conversions.
	template <typename RawFP>
	struct TrampolineHelper;

	template <typename Ret, typename... RawArgs>
	struct TrampolineHelper<Ret (*)(RawArgs...)> {
		static inline F* fn = nullptr;
		static Ret call(RawArgs... args) {
			if constexpr (std::is_void_v<Ret>) {
				details::callAsFunction([&]() { std::invoke(*fn, make_value(args)...); });
			} else {
				return details::RawValueResolver<Ret>::getRawValue(
				    details::callAsFunction([&]() { return std::invoke(*fn, make_value(args)...); }));
			}
		}
	};

protected:
	NautilusFunctionDefinition definition_;

private:
	F f_;
	FunctionAttributes declared_;
	bool hasDeclaration_ = false;
#ifdef ENABLE_TRACING
	std::function<void()> fwrapper;
#endif
	void* compiledFuncPtr_ = nullptr;
};

// CTAD helper (so you can write NautilusFunction{"name", callable};)
template <class F>
NautilusFunction(std::string, F) -> NautilusFunction<std::decay_t<F>>;

// Bind a member function to a specific instance.
// Returns a std::function with the concrete signature deduced from the method pointer.
// Usage: bind_instance<&Calculator::mul>(calc)
namespace detail {

template <typename R, typename C, typename... Args, typename F>
std::function<R(Args...)> make_bound_function(R (C::*)(Args...), F&& f) {
	return std::forward<F>(f);
}

template <typename R, typename C, typename... Args, typename F>
std::function<R(Args...)> make_bound_function(R (C::*)(Args...) const, F&& f) {
	return std::forward<F>(f);
}

} // namespace detail

template <auto Method, class Obj>
auto bind_instance(Obj& obj) {
	return detail::make_bound_function(Method, [&obj](auto&&... args) -> decltype(auto) {
		return (obj.*Method)(std::forward<decltype(args)>(args)...);
	});
}

} // namespace nautilus
