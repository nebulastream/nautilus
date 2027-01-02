#pragma once

#include "nautilus/tracing/nir/ScopeTracer.hpp"

namespace nautilus::tracing::nirtrace {

/**
 * @brief The operations that both tracers trace alike: what an operation is, its operands and its records.
 *
 * Whether it is recorded is for @p Tracer to say, which derives from this class. Its member
 * `traceOperation(operands, onCreation, constants)` calls `onCreation(tag)` to record the operation, or hands back what
 * is recorded; `operands()` is the hash of the operands for that, and `constants` are those among them that are
 * constants. A template and not a virtual member, because it runs once per operation.
 *
 * The definitions are in TracedOperationsImpl.hpp, which the file of each tracer includes.
 */
template <class Tracer>
class TracedOperations : public ScopeTracer {
public:
	TypedValueRef& traceAlloca(size_t size, size_t align) override;
	TypedValueRef& traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) override;
	TypedValueRef& traceUnaryOp(Op op, Type resultType, TypedValueRef input) override;
	TypedValueRef& traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second,
	                              TypedValueRef third) override;
	TypedValueRef& traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
	                         FunctionAttributes fnAttrs) override;
	TypedValueRef& traceCallWithExceptionHandling(void* fptn, Type resultType,
	                                              const std::vector<TypedValueRef>& arguments,
	                                              FunctionAttributes fnAttrs, void* captureFunc = nullptr) override;
	TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) override;
	TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
	                                 void* captureFunc = nullptr) override;
	TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs,
	                                                      void* captureFunc = nullptr) override;
	TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition* definition,
	                                 const std::function<void()>& fwrapper, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) override;
	TypedValueRef& traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
	                                                      const std::function<void()>& fwrapper, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs) override;
	TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
	                                        const std::function<void()>& fwrapper) override;
	TypedValueRef& traceShortCircuit(TypedValueRef left) override;
	TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) override;
	TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
	                          std::span<const uint32_t> immediates, uint8_t flags) override;
	TypedValueRef& traceData(std::span<const std::byte> bytes, size_t align) override;
	TypedValueRef& traceBinding(std::string_view name, size_t size, size_t align) override;
	TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry& entry) override;
	void traceLoopAttributes(const LoopAttributes& attributes) override;

protected:
	TracedOperations() = default;

private:
	Tracer& tracer() {
		return static_cast<Tracer&>(*this);
	}
	/// What the traced calls share, by what they call. Inlined: a frame more would be in every tag.
	__attribute__((always_inline)) inline TypedValueRef& traceNativeCall(void* fptn, Type resultType,
	                                                                     const std::vector<TypedValueRef>& arguments,
	                                                                     FunctionAttributes fnAttrs,
	                                                                     const CallUnwinding& unwinding);
	__attribute__((always_inline)) inline TypedValueRef&
	traceNativePointerCall(const TypedValueRef& fnPtrRef, Type resultType, const std::vector<TypedValueRef>& arguments,
	                       FunctionAttributes fnAttrs, const CallUnwinding& unwinding);
	__attribute__((always_inline)) inline TypedValueRef& traceInternalCall(const NautilusFunctionDefinition* definition,
	                                                                       const std::function<void()>& fwrapper,
	                                                                       Type resultType,
	                                                                       const std::vector<TypedValueRef>& arguments,
	                                                                       FunctionAttributes fnAttrs, bool mayThrow);
};

} // namespace nautilus::tracing::nirtrace
