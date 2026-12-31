
#pragma once

#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/tracing/Operations.hpp"
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include "nautilus/val_concepts.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iosfwd>
#include <span>
#include <utility>
#include <vector>

namespace nautilus {
class NautilusFunctionDefinition;
}
namespace nautilus::tracing {

inline bool inTracer() {
	return detail::activeTracer != nullptr;
}

namespace detail {
/// Whether `&&` and `||` skip their right operand in the function that is interpreted on this thread
/// (`tracing.shortCircuit` of its module).
inline constinit thread_local bool shortCircuitInterpreted = false;
/// Set while the active tracer is the one of an OperandSkip.
inline constinit thread_local bool skippingOperand = false;
} // namespace detail

/// Whether an interpreted function is in an operand of `&&` or `||` that is skipped (OperandSkip).
inline bool skipsOperand() {
	return detail::skippingOperand;
}

/// Get the active TracingInterface for the current thread, or nullptr if not tracing.
/// The returned pointer is valid for the lifetime of the current trace invocation.
inline TracingInterface* getActiveTracer() {
	return detail::activeTracer;
}

/// Set the active TracingInterface for the current thread.
/// Pass nullptr to indicate that tracing is no longer active.
inline void setActiveTracer(TracingInterface* tracer) {
	detail::activeTracer = tracer;
	// the new tracer publishes the reference counts of its scope itself (publishAliveVariables)
	detail::aliveFast = nullptr;
	detail::pausedFast = false;
}

/// Lets the reference counts of values be updated inline: @p alive is the hash of the active tracer's current scope, or
/// null if that scope must see every update. @p paused tells the holders that the scope runs a finished pass, whose
/// reference counts nobody reads: they skip the update altogether (a tracer that does this must also ignore
/// `allocateValRef`/`freeValRef` while paused).
inline void publishAliveVariables(AliveVariableHash* alive, bool paused = false) {
	detail::aliveFast = alive;
	detail::pausedFast = paused;
}

/// On the functions that record an operation. The tracer tells operations apart by the address of the call, but the
/// arms of `if (c) { r = a; } else { r = b; }` make the same call with another argument, and an optimizer may turn them
/// into one: two paths then reach one operation with different operands (NAUT-T006). GCC has no such attribute; it
/// keeps these calls apart as long as more than the call differs (see traceAssignment).
#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nomerge)
#define NAUTILUS_NOMERGE [[clang::nomerge]]
#endif
#endif
#ifndef NAUTILUS_NOMERGE
#define NAUTILUS_NOMERGE
#endif

namespace detail {
/// `engine.foldStaticConstants` of the function being traced on this thread.
inline constinit thread_local bool foldStaticConstants = true;

/// What traceAssignment, traceCopy, holdCopy and holdConstant do while a tracer is active.
NAUTILUS_NOMERGE void recordAssignment(TypedValueRef target, TypedValueRef source, Type resultType);
NAUTILUS_NOMERGE TypedValueRef recordCopy(TypedValueRef ref);
NAUTILUS_NOMERGE CountedRef recordHeldCopy(TypedValueRef ref);
NAUTILUS_NOMERGE CountedRef recordHeldConstant(Type type, const ConstantLiteral& value);
NAUTILUS_NOMERGE CountedRef recordShortCircuit(TypedValueRef left);
} // namespace detail

/// Whether the val<T> layer folds operations over values C++ already knows while tracing, e.g. the byte offset of
/// `ptr + 2` or the `* sizeof(T)` of a byte pointer (`engine.foldStaticConstants`, see docs/options.md).
/// Only meaningful while inTracer(); set per traced function by the tracer.
inline bool foldsStaticConstants() {
	return detail::foldStaticConstants;
}
inline void setFoldStaticConstants(bool fold) {
	detail::foldStaticConstants = fold;
}

/// RAII guard that clears the active tracer on scope exit. Use in tracing entry
/// points so an exception escaping the symbolic-execution loop (RuntimeException
/// from the recorded trace, TagCreationException, or any exception from the traced
/// function) still deregisters the thread-local tracer.
struct ActiveTracerGuard {
	ActiveTracerGuard() = default;
	~ActiveTracerGuard() noexcept {
		setActiveTracer(nullptr);
		setFoldStaticConstants(true);
	}
	ActiveTracerGuard(const ActiveTracerGuard&) = delete;
	ActiveTracerGuard& operator=(const ActiveTracerGuard&) = delete;
	ActiveTracerGuard(ActiveTracerGuard&&) = delete;
	ActiveTracerGuard& operator=(ActiveTracerGuard&&) = delete;
};

/// Skips the right operand of a `&&` or `||` of vals in a function that is interpreted with `tracing.shortCircuit`. The
/// operators are overloads, so C++ evaluates the operand; but a `val` that finds a tracer hands its operations to it
/// instead of doing them. While the operand is skipped the active tracer is one that ignores them: nothing is loaded,
/// stored, called or assigned. Native code runs, as it does while a function is traced.
///
/// Begun when the left operand is evaluated, ended by the operator, or by the destructor if the right operand throws.
/// Does nothing while a function is traced, or inside of an operand that is skipped already.
class OperandSkip {
public:
	explicit OperandSkip(bool skip) : active_(skip && detail::shortCircuitInterpreted && !inTracer()) {
		if (active_) [[unlikely]] {
			begin();
		}
	}
	~OperandSkip() {
		end();
	}
	OperandSkip(const OperandSkip&) = delete;
	OperandSkip& operator=(const OperandSkip&) = delete;

	/// Returns whether the operand was skipped.
	bool end() {
		if (!active_) {
			return false;
		}
		active_ = false;
		detail::skippingOperand = false;
		setActiveTracer(nullptr);
		return true;
	}

private:
	static void begin();
	bool active_;
};

/// While it lives, the function that is interpreted on this thread skips operands, or does not.
class InterpretedShortCircuit {
public:
	explicit InterpretedShortCircuit(bool skips) : outer_(std::exchange(detail::shortCircuitInterpreted, skips)) {
	}
	~InterpretedShortCircuit() {
		detail::shortCircuitInterpreted = outer_;
	}
	InterpretedShortCircuit(const InterpretedShortCircuit&) = delete;
	InterpretedShortCircuit& operator=(const InterpretedShortCircuit&) = delete;

private:
	const bool outer_;
};

NAUTILUS_NOMERGE TypedValueRef& traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right);
NAUTILUS_NOMERGE TypedValueRef& traceUnaryOp(Op op, Type resultType, TypedValueRef input);
NAUTILUS_NOMERGE TypedValueRef& traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second,
                                               TypedValueRef third);

NAUTILUS_NOMERGE TypedValueRef& traceAlloca(size_t size, size_t align);

/// Traces a boolean branch with an associated taken-probability hint.
NAUTILUS_NOMERGE bool traceBool(TypedValueRef value, double probability);
/// The left operand of a `&&` or `||` and the operator itself, see TracingInterface. The first is for a constructor
/// that also runs outside a trace, like holdCopy; the second is only called while a tracer is active.
inline CountedRef holdShortCircuit(TypedValueRef left) {
	return inTracer() ? detail::recordShortCircuit(left) : CountedRef {0};
}
NAUTILUS_NOMERGE TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
                                                     double probability);
NAUTILUS_NOMERGE TypedValueRef& traceConstant(Type type, const ConstantLiteral& value);
template <typename T>
TypedValueRef traceConstant(T&& value) {
	if (inTracer()) {
		return traceConstant(TypeResolver<T>::to_type(), createConstLiteral(value));
	}
	return {0, TypeResolver<T>::to_type()};
}
/// A constant operand of the binary operation that is traced next; see TracingInterface::constantOperand.
NAUTILUS_NOMERGE TypedValueRef constantOperand(Type type, uint64_t bits);
template <typename T>
TypedValueRef constantOperand(const T& value) {
	if constexpr (is_ptr<T>) {
		return traceConstant(value); // `ptr.const` is an instruction
	} else {
		return constantOperand(TypeResolver<T>::to_type(), constantBits(value));
	}
}

/// Extension operations, data objects and runtime bindings; see TracingInterface. They throw when no tracer is active.
NAUTILUS_NOMERGE TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                                           std::span<const uint32_t> immediates, uint8_t flags);
inline TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::initializer_list<TypedValueRef> inputs,
                                 std::initializer_list<uint32_t> immediates = {}, uint8_t flags = 0) {
	return traceExtOp(opcode, resultType, std::span(inputs.begin(), inputs.size()),
	                  std::span(immediates.begin(), immediates.size()), flags);
}
NAUTILUS_NOMERGE TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte> bytes);
NAUTILUS_NOMERGE TypedValueRef& traceData(std::span<const std::byte> bytes, size_t align);
NAUTILUS_NOMERGE TypedValueRef& traceBinding(std::string_view name, size_t size, size_t align);
/// The address of a runtime binding of the module being traced (`RuntimeBinding<T>::get`).
NAUTILUS_NOMERGE TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry& entry);

/// An assignment and a copy of a `val<T>`. Both also run outside a trace, where they only test for a tracer.
///
/// An assignment operator returns early in a skipped operand of `&&` or `||` (`skipsOperand()`), and otherwise writes
/// the value of the `val` after this call, traced or not. Do not make that write depend on whether the assignment was
/// traced: the arms of `if (c) { r = a; } else { r = b; }` are then the same call with another argument, GCC merges
/// them, and the tracer sees two paths reach one operation with different operands (NAUT-T006).
inline void traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) {
	if (inTracer()) {
		detail::recordAssignment(target, source, resultType);
	}
}
inline TypedValueRef traceCopy(TypedValueRef ref) {
	return inTracer() ? detail::recordCopy(ref) : TypedValueRef();
}
/// traceCopy and traceConstant for the `state` of a new `val<T>`: the reference they return is counted already, so
/// recording it is one call in the code of the user and not constructing it (outside a trace) is none.
inline CountedRef holdCopy(TypedValueRef ref) {
	return inTracer() ? detail::recordHeldCopy(ref) : CountedRef {0};
}
template <typename T>
CountedRef holdConstant(T&& value) {
	return inTracer() ? detail::recordHeldConstant(TypeResolver<T>::to_type(), createConstLiteral(value))
	                  : CountedRef {0};
}
/// The next traceCopy is a copy the library makes on purpose (`ptr + 0`); see TracingInterface::noteExplicitCopy.
void noteExplicitCopy();

NAUTILUS_NOMERGE TypedValueRef& traceCall(void* fptn, Type resultType,
                                          const std::vector<tracing::TypedValueRef>& arguments,
                                          FunctionAttributes fnAttrs);

NAUTILUS_NOMERGE TypedValueRef& traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                               const std::vector<tracing::TypedValueRef>& arguments,
                                                               FunctionAttributes fnAttrs, void* captureFunc = nullptr);

/// A call to an exported function of another module through its import slot (13-nir-spec.md §4.4); see
/// TracingInterface::traceImportedCall.
NAUTILUS_NOMERGE TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName,
                                                  Type resultType, const std::vector<tracing::TypedValueRef>& arguments,
                                                  FunctionAttributes fnAttrs);

void registerDestructor(const TypedValueRef& address, void* destructor);
void unregisterDestructor(const TypedValueRef& address);
void transferDestructor(const TypedValueRef& from, const TypedValueRef& to);

NAUTILUS_NOMERGE TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                                  const std::vector<tracing::TypedValueRef>& arguments,
                                                  FunctionAttributes fnAttrs, void* captureFunc = nullptr);

NAUTILUS_NOMERGE TypedValueRef&
traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                       const std::vector<tracing::TypedValueRef>& arguments, FunctionAttributes fnAttrs,
                                       void* captureFunc = nullptr);

NAUTILUS_NOMERGE TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition* definition,
                                                  const std::function<void()>& fwrapper, Type resultType,
                                                  const std::vector<tracing::TypedValueRef>& arguments,
                                                  FunctionAttributes fnAttrs);

NAUTILUS_NOMERGE TypedValueRef& traceNautilusCallWithExceptionHandling(
    const NautilusFunctionDefinition* definition, const std::function<void()>& fwrapper, Type resultType,
    const std::vector<tracing::TypedValueRef>& arguments, FunctionAttributes fnAttrs);

NAUTILUS_NOMERGE TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                         const std::function<void()>& fwrapper);

TypedValueRef& registerFunctionArgument(Type type, size_t index);

void traceReturnOperation(Type type, TypedValueRef ref);

/// Traces @p regionFunction as an isolated tracing region described by @p attributes;
/// see docs/region.md.
///
/// Forced inline so that this dispatch never
/// shows up as its own stack frame: NirTracer::traceRegion roots a new region scope's
/// tags at __builtin_return_address(0), which is only call-site-specific if its immediate
/// caller is region()'s own (per-lambda) instantiation. A real, out-of-line frame for this
/// forwarder sits at the exact same address for every region() call in the program regardless
/// of optimization level, since it is not templated on the region body -- and since whether
/// the compiler collapses that frame away is otherwise optimization-level-dependent, two
/// sibling region() calls opened directly inside another region's body could root their tags
/// at that one shared address and collide (issue #450), which only surfaced in unoptimized
/// builds.
[[gnu::always_inline]] inline void traceRegion(std::function<void()>& regionFunction,
                                               const RegionAttributes& attributes) {
	if (auto* tracer = getActiveTracer()) {
		tracer->traceRegion(regionFunction, attributes);
	} else {
		regionFunction();
	}
}

void pushStaticVal(void* ptr, size_t size);
void popStaticVal();
inline void allocateValRef(ValueRef ref) {
	if (auto* tracer = detail::activeTracer) {
		tracer->allocateValRef(ref);
	}
}
inline void freeValRef(ValueRef ref) {
	if (auto* tracer = detail::activeTracer) {
		tracer->freeValRef(ref);
	}
}

} // namespace nautilus::tracing
