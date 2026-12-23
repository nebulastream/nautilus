// nautilus_function.hpp
#pragma once

#include "nautilus/Engine.hpp"                  // engine::details::createFunctionWrapper
#include "nautilus/common/ExplicitExit.hpp"     // details::callAsFunction
#include "nautilus/common/RegionAttributes.hpp" // SourceLocation
#include "nautilus/effects.hpp"                 // declare<...>
#include "nautilus/function.hpp"                // getArgumentReferences
#include "nautilus/val_func.hpp"                // val<R(*)(Args...)>
#include <functional>                           // std::invoke
#include <optional>
#include <source_location>
#include <string>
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

	template <class... Args>
	    requires std::invocable<F&, Args...>
	decltype(auto) operator()(Args&&... args) {
		if constexpr ((details::is_ref_val<Args> || ...)) {
			return (*this)(details::loadReference(std::forward<Args>(args))...);
		}
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto functionArgumentReferences = getArgumentReferences(std::forward<Args>(args)...);
			FunctionAttributes attrs = hasDeclaration_ ? declared_ : FunctionAttributes {};
			attrs.noUnwind = attrs.noUnwind || std::is_nothrow_invocable_v<F&, Args...>;

			if constexpr (std::is_void_v<std::invoke_result_t<F&, Args...>>) {
				if (attrs.noUnwind) {
					tracing::traceNautilusCall(&definition_, fwrapper, Type::v, functionArgumentReferences, attrs);
				} else {
					tracing::traceNautilusCallWithExceptionHandling(&definition_, fwrapper, Type::v,
					                                                functionArgumentReferences, attrs);
				}
				return;
			} else {
				using R = std::invoke_result_t<F&, Args...>;
				if (attrs.noUnwind) {
					auto resultRef = tracing::traceNautilusCall(&definition_, fwrapper,
					                                            tracing::TypeResolver<typename R::raw_type>::to_type(),
					                                            functionArgumentReferences, attrs);
					return R(resultRef);
				} else {
					auto resultRef = tracing::traceNautilusCallWithExceptionHandling(
					    &definition_, fwrapper, tracing::TypeResolver<typename R::raw_type>::to_type(),
					    functionArgumentReferences, attrs);
					return R(resultRef);
				}
			}
		}
#endif
		// Execute the actual function
		using Result = std::invoke_result_t<F&, Args...>;
		return details::callAsFunction(
		    [&]() -> Result { return static_cast<Result>(std::invoke(f_, std::forward<Args>(args)...)); });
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
