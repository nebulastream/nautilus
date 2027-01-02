
#pragma once

#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/common/LoopAttributes.hpp"
#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/tracing/Operations.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace nautilus {
class NautilusFunctionDefinition;
namespace runtime_binding {
struct Entry;
}
} // namespace nautilus

namespace nautilus::tracing {

/**
 * @brief Abstract interface for tracing operations.
 *
 * This interface decouples the val<T> tracing layer (TracingUtil) from any concrete
 * tracing implementation. The active implementation is set once per trace and stored
 * as a thread-local pointer, so all operations within a single trace go through the
 * same implementation while different traces can use different ones.
 *
 * The implementation (an `ExplicitTracer` or `ImplicitTracer`) is set via setActiveTracer() before
 * executing a traced function and cleared afterwards.
 */
class TracingInterface {
public:
	virtual ~TracingInterface() = default;

	/// Register a function argument at the given index.
	virtual TypedValueRef& registerFunctionArgument(Type type, size_t index) = 0;

	/// Trace a constant value of the given type.
	virtual TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) = 0;

	/// A constant that is an operand of the binary operation traced next and that no `val` holds: it is part of the
	/// operation, not a traced value of its own, and must not be assigned to, copied or held. @p type is not a
	/// pointer, and @p bits are the `constantBits` of the value.
	virtual TypedValueRef constantOperand(Type type, uint64_t bits) = 0;

	/// Trace a stack allocation of @p size bytes with @p align byte alignment.
	/// Each call appends a fresh entry to the function's alloca table on the
	/// execution trace; the returned ref points to that entry's index.
	virtual TypedValueRef& traceAlloca(size_t size, size_t align) = 0;

	/// Trace a copy of an existing traced value.
	virtual TypedValueRef& traceCopy(TypedValueRef ref) = 0;

	/// The next traceCopy is a copy the library makes on purpose (`ptr + 0`), not a `val` copy construction. Only the
	/// statistics tell the two apart.
	virtual void noteExplicitCopy() {
	}

	/// Trace a binary operation (e.g. ADD, MUL, EQ, ...).
	virtual TypedValueRef& traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) = 0;

	/// Trace a unary operation (e.g. NEGATE, CAST, ...).
	virtual TypedValueRef& traceUnaryOp(Op op, Type resultType, TypedValueRef input) = 0;

	/// Trace a ternary operation (e.g. SELECT).
	virtual TypedValueRef& traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second,
	                                      TypedValueRef third) = 0;

	/// Trace a return statement.
	virtual void traceReturnOperation(Type type, TypedValueRef ref) = 0;

	/// Trace a value assignment from source to target.
	virtual void traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) = 0;

	/// Trace a runtime function call.
	virtual TypedValueRef& traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
	                                 FunctionAttributes fnAttrs) = 0;

	/// Trace a potentially throwing runtime call together with the destructors
	/// that are live at this point in the traced function.
	/// @param captureFunc address of a `captureThrowingCall<R, Args...>`
	///                    instantiation for the call's signature, or nullptr for
	///                    `noUnwind` calls.
	virtual TypedValueRef& traceCallWithExceptionHandling(void* fptn, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs, void* captureFunc = nullptr) = 0;

	/// Trace a call to an exported function of another module (13-nir-spec.md §4.4): a call of an imported callee,
	/// made through the import slot the link step fills. @p fnAttrs are the guarantees the caller assumes of the
	/// exporter; a call that may throw records the destructors live at this point.
	virtual TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName,
	                                         Type resultType, const std::vector<TypedValueRef>& arguments,
	                                         FunctionAttributes fnAttrs) = 0;

	/// Maintain the host-side cleanup stack used to annotate throwing calls.
	virtual void registerDestructor(const TypedValueRef& address, void* destructor) = 0;
	virtual void unregisterDestructor(const TypedValueRef& address) = 0;
	/// Re-key the most recent cleanup registered for `from` to `to`, keeping its
	/// position in the cleanup stack. Used when ownership of a value moves to a
	/// different traced address without re-constructing it.
	virtual void transferDestructor(const TypedValueRef& from, const TypedValueRef& to) = 0;

	/// Trace a call through a runtime function pointer value (indirect call).
	/// @param captureFunc address of a `captureThrowingCall<R, Args...>`
	///                    instantiation for the call's signature, or nullptr for
	///                    `noUnwind` calls.
	virtual TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
	                                         const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
	                                         void* captureFunc = nullptr) = 0;

	/// Trace a potentially throwing indirect call together with the destructors
	/// that are live at this point in the traced function.
	/// @param captureFunc address of a `captureThrowingCall<R, Args...>`
	///                    instantiation for the call's signature, or nullptr for
	///                    `noUnwind` calls.
	virtual TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
	                                                              const std::vector<TypedValueRef>& arguments,
	                                                              FunctionAttributes fnAttrs,
	                                                              void* captureFunc = nullptr) = 0;

	/// Trace a call to a nested Nautilus function. Registers the function for later tracing.
	virtual TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition* definition,
	                                         const std::function<void()>& fwrapper, Type resultType,
	                                         const std::vector<TypedValueRef>& arguments,
	                                         FunctionAttributes fnAttrs) = 0;

	/// Trace a potentially throwing call to a nested Nautilus function together with
	/// the destructors that are live at this point in the traced function.
	virtual TypedValueRef& traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
	                                                              const std::function<void()>& fwrapper,
	                                                              Type resultType,
	                                                              const std::vector<TypedValueRef>& arguments,
	                                                              FunctionAttributes fnAttrs) = 0;

	/// Get the address of a Nautilus function as a function pointer value.
	/// Registers the function for later tracing and returns a ptr-typed value.
	virtual TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
	                                                const std::function<void()>& fwrapper) = 0;

#ifdef ENABLE_IMPLICIT_TRACING
	/// Trace a conditional branch. Returns the taken branch direction.
	virtual bool traceBool(TypedValueRef value, double probability) = 0;
#endif

	/// Trace the left operand @p left of a `&&` or `||` whose right operand is traced after it: a copy of it, the
	/// marker, behind which the operations of the right operand are recorded. Without `tracing.shortCircuit`, which is
	/// the default, the marker is @p left itself and the operator the `and` or `or` of both operands.
	virtual TypedValueRef& traceShortCircuit(TypedValueRef left) = 0;
	/// Trace the `&&` (@p op is `AND`) or `||` (`OR`) of the marker @p marker and the right operand @p right. If
	/// what was recorded since the marker can fault, has an effect or is long, it is put under a branch on the left
	/// operand, which is true with @p probability: the compiled code skips it as C++ skips the right operand. Otherwise
	/// the result is the `and` or `or` of the two. Either way one pass records it.
	virtual TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
	                                            double probability) = 0;

	/// Trace @p regionFunction as an isolated tracing region at the current call site,
	/// described by @p attributes. See docs/region.md.
	virtual void traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) = 0;

	/// Trace an extension operation (docs/plans/nautilus-0.4/04-extensions.md §4): @p opcode is the registry's opcode
	/// (256 and up), @p resultType the TypeId of the result (a core type or an extension type, 0 for none) and
	/// @p inputs the operands: values fill the value fields in order, then the value words of a list; a value of an
	/// extension type has `extensionType(id)` as its `Type`. @p immediates fills the immediate fields and words the
	/// same way, @p flags are those of the instruction.
	virtual TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
	                                  std::span<const uint32_t> immediates, uint8_t flags) = 0;

	/// The constant of the extension type @p type with the bytes @p bytes, as an operand of `traceExtOp`. It is not a
	/// value of its own: no instruction is recorded for it. `traceCopy` of it makes one.
	virtual TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte> bytes) = 0;
	/// The bytes of such a constant, until the next one is made; empty for a value of the running code.
	[[nodiscard]] virtual std::span<const std::byte> bytesOfConstant(const TypedValueRef& ref) const = 0;

	/// Trace a read-only data object (`constData`): a copy of @p bytes in the module's data section; the result is a
	/// pointer to it.
	virtual TypedValueRef& traceData(std::span<const std::byte> bytes, size_t align) = 0;

	/// Trace the address of the runtime binding @p name of @p size bytes and @p align alignment (`bind.addr`).
	virtual TypedValueRef& traceBinding(std::string_view name, size_t size, size_t align) = 0;

	/// Trace the address of the runtime binding @p entry of a `RuntimeBinding<T>` handle (07 §4). The registry snapshot
	/// of the module being traced must hold exactly this registration, else `std::invalid_argument` is thrown, also
	/// while the trace is paused.
	virtual TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry& entry) = 0;

	/// Trace an `If` (docs/plans/nautilus-0.4/01-tracing-frontend.md §5): @p thenArm and @p elseArm are scopes of their
	/// own, run once per explored path through them, and both end at the construct's exit. @p condition is the
	/// condition.
	virtual void traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
	                     std::function<void()>& elseArm) = 0;

	/// Trace a loop: @p header evaluates the condition and reports it with `traceLoopCondition`, @p body is the loop
	/// body, and the optional @p step runs after the body and on `Continue`. @p attributes are recorded with the
	/// header.
	virtual void traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
	                       const LoopAttributes& attributes) = 0;

	/// Trace a loop that is unrolled: the compiled code has the iterations one after the other. @p condition and
	/// @p step run while tracing, once per iteration, and must not trace anything. @p body is a scope of its own in
	/// every iteration, which `Continue` leaves for the next iteration and `Break` for the exit of the loop.
	virtual void traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
	                               std::function<void()>& step) = 0;

	/// What the body of a native loop says about that loop: @p attributes go to the innermost loop around the call,
	/// which is known when its back edge is recorded.
	virtual void traceLoopAttributes(const LoopAttributes& attributes) = 0;

	/// The condition of the loop whose header is being traced: branches to the body (true) or leaves the loop.
	virtual void traceLoopCondition(const TypedValueRef& condition, double probability) = 0;

	/// Leave the innermost explicit loop, or start its next iteration. Like every exit, they unwind to the scope of the
	/// calling lambda with an exception of the tracer.
	[[noreturn]] virtual void traceBreak() = 0;
	[[noreturn]] virtual void traceContinue() = 0;

	/// Return from the traced function with @p ref (void if @p type is `Type::v`) from inside an explicit construct.
	[[noreturn]] virtual void traceExplicitReturn(Type type, const TypedValueRef& ref) = 0;

	/// Fails the trace because of an exit at @p at that has no place to go (NAUT-T005).
	[[noreturn]] virtual void invalidExit(const std::string& message, const std::string& hint,
	                                      const SourceLocation& at) = 0;

	/// Increment the reference count of a value.
	virtual void allocateValRef(ValueRef ref) = 0;

	/// Decrement the reference count of a value.
	virtual void freeValRef(ValueRef ref) = 0;

	/// Push a static variable onto the static-variable stack used for snapshot hashing.
	/// @param ptr   Pointer to the raw value inside the static_val.
	/// @param size  sizeof(T) — only this many bytes are valid at ptr.
	virtual void pushStaticVal(void* ptr, size_t size) = 0;

	/// Pop the top static variable from the static-variable stack.
	virtual void popStaticVal() = 0;
};

} // namespace nautilus::tracing
