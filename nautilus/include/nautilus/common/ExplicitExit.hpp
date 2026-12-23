#pragma once

#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/config.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include <cstring>
#include <string>
#include <type_traits>
#include <utility>

/**
 * @file ExplicitExit.hpp
 * @brief How `Break()`, `Continue()` and `Return(v)` (nautilus/control_flow.hpp) leave the lambdas they are called in.
 *
 * With the NIR tracer an exit records a terminator and unwinds to the scope of the lambda, inside the tracer. Without a
 * tracer that records the constructs (interpreter, 0.3 tracer) it throws one of the signals below, which passes through
 * the lambdas to the loop, or to the function, that it leaves.
 */

namespace nautilus::details {

enum class ExitKind : uint8_t { Break, Continue, Return };

struct ExitSignal {
	explicit ExitSignal(ExitKind kind) : kind(kind) {
	}
	ExitKind kind;
};

struct BreakSignal : ExitSignal {
	BreakSignal() : ExitSignal(ExitKind::Break) {
	}
};

struct ContinueSignal : ExitSignal {
	ContinueSignal() : ExitSignal(ExitKind::Continue) {
	}
};

/// Carries the value of a `Return(v)` to the function's wrapper, which rebuilds the `val` of its own return type.
/// `ReturnTarget` has checked that both have the same representation.
struct ReturnSignal : ExitSignal {
	ReturnSignal() : ExitSignal(ExitKind::Return) {
	}
	template <typename T>
	explicit ReturnSignal(const val<T>& value)
	    : ExitSignal(ExitKind::Return)
#ifdef ENABLE_TRACING
	      ,
	      state(StateResolver<const val<T>&>::getState(value))
#endif
	{
		const T plain = RawValueResolver<T>::getRawValue(value);
		static_assert(sizeof(T) <= sizeof(raw) && std::is_trivially_copyable_v<T>);
		std::memcpy(raw, &plain, sizeof(T));
	}

	template <typename T>
	[[nodiscard]] val<T> value() const {
		T plain;
		std::memcpy(&plain, raw, sizeof(T));
		return val<T>(plain);
	}

#ifdef ENABLE_TRACING
	tracing::TypedValueRefHolder state {tracing::TypedValueRef()};
#endif
	alignas(8) unsigned char raw[8] = {};
};

/// The function a `Return` leaves: the engine's wrappers put one around every function they run or trace.
class ReturnTarget {
public:
	/// @p supported is false for a function whose result a `Return` cannot carry.
	explicit ReturnTarget(Type type, bool supported = true);
	~ReturnTarget();
	ReturnTarget(const ReturnTarget&) = delete;
	ReturnTarget& operator=(const ReturnTarget&) = delete;

	/// Fails (NAUT-T005) if the current function cannot return a value of @p type.
	static void check(Type type, const SourceLocation& at);

private:
	Type type_;
	bool supported_;
	const ReturnTarget* outer_;
};

/// Reports an exit that has no place to go (NAUT-T005, docs/diagnostics.md).
[[noreturn]] void invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at = {});

/// Reports @p signal, which reached the end of the `region()` body at @p region.
[[noreturn]] void exitThroughRegion(const ExitSignal& signal, const SourceLocation& region);

/// Reports @p signal, which reached the end of the function, unless it is a `Return`.
void requireReturn(const ExitSignal& signal);

#ifdef ENABLE_TRACING
/// What the function returns if @p signal ended it, for a tracer that sees the exit as the function's end.
[[nodiscard]] tracing::TypedValueRef returnedState(const ExitSignal& signal);
#endif

/// The result of a function as `Return` sees it: nothing, or a `val` of a value that fits a register.
template <typename Result>
struct ReturnedResult {
	static constexpr bool supported = std::is_void_v<Result>;
	static constexpr Type type = Type::v;
};

template <typename T>
    requires(std::is_trivially_copyable_v<T> && sizeof(T) <= 8 &&
             requires(T value) {
	             typename val<T>::raw_type;
	             val<T>(value);
             })
struct ReturnedResult<val<T>> {
	using raw = T;
	static constexpr bool supported = true;
	static constexpr Type type = tracing::TypeResolver<typename val<T>::raw_type>::to_type();
};

/// Runs @p function natively, as a function that `Return` can leave.
template <typename Function>
auto callAsFunction(Function&& function) -> std::invoke_result_t<Function&> {
	using Result = std::invoke_result_t<Function&>;
	using Returned = ReturnedResult<Result>;
	const ReturnTarget target(Returned::type, Returned::supported);
	if constexpr (Returned::supported) {
		try {
			return function();
		} catch (const ExitSignal& signal) {
			requireReturn(signal);
			if constexpr (!std::is_void_v<Result>) {
				return static_cast<const ReturnSignal&>(signal).template value<typename Returned::raw>();
			}
		}
	} else {
		return function();
	}
}

} // namespace nautilus::details
