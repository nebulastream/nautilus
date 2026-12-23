#pragma once

#include "nautilus/common/ExceptionTransport.hpp"
#include <cstdint>
#include <cstring>
#include <type_traits>

/// The debug-mode checks of declared effects (`engine.checkDeclarations`, docs/plans/nautilus-0.4/06-semantics.md
/// §3.3). With the option on, a call of a callee that was declared `no_throw`, `pure` or `readonly` is traced as a call
/// that may throw through a checking thunk instead of as the call the declaration promises, so that the compiled code
/// and the interpreter verify the promise on every call:
///
/// - a `no_throw` callee that throws is a violation;
/// - a `pure` or `readonly` callee with a result is called twice and must return the same bytes (a shadow check: a
///   callee that returns something else the second time reads state that changes, or writes it, which it declared it
///   does not).
///
/// A violation goes to the handler, which terminates the process by default. A handler that returns (tests) lets the
/// call continue as it would without the check: an exception that was thrown is passed on.
namespace nautilus::compiler {

enum class DeclarationViolationKind : uint8_t {
	/// A callee declared `no_throw` threw.
	ThrewFromNoThrow,
	/// A callee declared `pure` or `readonly` returned different results for the same arguments.
	ResultChanged,
};

struct DeclarationViolation {
	DeclarationViolationKind kind;
	/// The address of the callee.
	const void* callee;
	/// The text of the exception for `ThrewFromNoThrow`; empty otherwise.
	const char* what;
};

using DeclarationViolationHandler = void (*)(const DeclarationViolation&);

/// Installs the handler (null: the default) and returns the previous one. The default prints the violation to
/// standard error and calls `std::terminate`.
DeclarationViolationHandler setDeclarationViolationHandler(DeclarationViolationHandler handler) noexcept;
/// Reports a violation to the installed handler.
void reportDeclarationViolation(const DeclarationViolation& violation) noexcept;
/// The text of the exception in flight, valid until the thread reports the next violation; call from a catch block.
const char* describeCurrentExceptionText() noexcept;

/// Whether the tracer that runs on this thread has `engine.checkDeclarations` set.
bool declarationChecksActive() noexcept;
/// Sets the flag for the thread; the tracer sets it around a trace.
void setDeclarationChecksActive(bool active) noexcept;

enum DeclarationCheck : unsigned {
	CheckNoThrow = 1,
	CheckResultStable = 2,
};

/// The checking thunk for a call of `target`, with the signature of `captureThrowingCall`: it never throws (generated
/// code without unwind tables calls it) and leaves an exception in the exception frame of the thread.
template <unsigned Checks, typename R, typename... Args>
R checkedDeclaredCall(R (*target)(Args...), Args... args) noexcept {
	try {
		if constexpr (!std::is_void_v<R> && (Checks & CheckResultStable) != 0 && std::is_trivially_copyable_v<R>) {
			R first = target(args...);
			R second = target(args...);
			if (std::memcmp(&first, &second, sizeof(R)) != 0) {
				reportDeclarationViolation(
				    {DeclarationViolationKind::ResultChanged, reinterpret_cast<const void*>(target), ""});
			}
			return first;
		} else {
			return target(args...);
		}
	} catch (...) {
		if ((Checks & CheckNoThrow) != 0) {
			reportDeclarationViolation({DeclarationViolationKind::ThrewFromNoThrow,
			                            reinterpret_cast<const void*>(target), describeCurrentExceptionText()});
		}
		[[maybe_unused]] const bool captured = captureCurrentException();
		if constexpr (!std::is_void_v<R>) {
			return R {};
		}
	}
}

/// The thunk for `checks` (a mix of `DeclarationCheck`s) and the signature, or null if there is nothing to check or
/// the result cannot be made without a value.
template <typename R, typename... Args>
void* declarationCheckThunk(unsigned checks) {
	if constexpr (std::is_void_v<R> || std::is_default_constructible_v<R>) {
		switch (checks) {
		case CheckNoThrow:
			return reinterpret_cast<void*>(&checkedDeclaredCall<CheckNoThrow, R, Args...>);
		case CheckResultStable:
			return reinterpret_cast<void*>(&checkedDeclaredCall<CheckResultStable, R, Args...>);
		case CheckNoThrow | CheckResultStable:
			return reinterpret_cast<void*>(&checkedDeclaredCall<CheckNoThrow | CheckResultStable, R, Args...>);
		default:
			break;
		}
	}
	return nullptr;
}

} // namespace nautilus::compiler
