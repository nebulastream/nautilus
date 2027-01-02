#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include <cstdint>
#include <string>

namespace nautilus::tracing {

namespace {

/// The tracer of an operand that is skipped: it ignores everything. A `val` that an operation returns has the reference
/// 0, "no value", as every `val` outside a trace has.
class SkippingTracer final : public TracingInterface {
public:
	void begin() {
		decisions_ = 0;
		random_ = 0x9E3779B97F4A7C15ull;
	}

	TypedValueRef& registerFunctionArgument(Type type, size_t) override {
		return none(type);
	}
	TypedValueRef& traceConstant(Type type, const ConstantLiteral&) override {
		return none(type);
	}
	TypedValueRef constantOperand(Type type, uint64_t) override {
		return none(type);
	}
	TypedValueRef& traceAlloca(size_t, size_t) override {
		return none(Type::ptr);
	}
	TypedValueRef& traceCopy(TypedValueRef ref) override {
		return none(ref.type);
	}
	TypedValueRef& traceBinaryOp(Op, Type type, TypedValueRef, TypedValueRef) override {
		return none(type);
	}
	TypedValueRef& traceUnaryOp(Op, Type type, TypedValueRef) override {
		return none(type);
	}
	TypedValueRef& traceTernaryOp(Op, Type type, TypedValueRef, TypedValueRef, TypedValueRef) override {
		return none(type);
	}
	void traceReturnOperation(Type, TypedValueRef) override {
	}
	void traceAssignment(TypedValueRef, TypedValueRef, Type) override {
	}
	TypedValueRef& traceCall(void*, Type type, const std::vector<TypedValueRef>&, FunctionAttributes) override {
		return none(type);
	}
	TypedValueRef& traceCallWithExceptionHandling(void*, Type type, const std::vector<TypedValueRef>&,
	                                              FunctionAttributes, void*) override {
		return none(type);
	}
	TypedValueRef& traceImportedCall(std::string_view, std::string_view, Type type, const std::vector<TypedValueRef>&,
	                                 FunctionAttributes) override {
		return none(type);
	}
	void registerDestructor(const TypedValueRef&, void*) override {
	}
	void unregisterDestructor(const TypedValueRef&) override {
	}
	void transferDestructor(const TypedValueRef&, const TypedValueRef&) override {
	}
	TypedValueRef& traceIndirectCall(const TypedValueRef&, Type type, const std::vector<TypedValueRef>&,
	                                 FunctionAttributes, void*) override {
		return none(type);
	}
	TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef&, Type type,
	                                                      const std::vector<TypedValueRef>&, FunctionAttributes,
	                                                      void*) override {
		return none(type);
	}
	TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition*, const std::function<void()>&, Type type,
	                                 const std::vector<TypedValueRef>&, FunctionAttributes) override {
		return none(type);
	}
	TypedValueRef& traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition*,
	                                                      const std::function<void()>&, Type type,
	                                                      const std::vector<TypedValueRef>&,
	                                                      FunctionAttributes) override {
		return none(type);
	}
	TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition*, const std::function<void()>&) override {
		return none(Type::ptr);
	}
#ifdef ENABLE_IMPLICIT_TRACING
	/// Which way a native branch goes does not matter, but a native loop has to end: `while (c)` does with false, and
	/// `while (true) { if (c) break; }` with true. So it is false at first, and then either.
	bool traceBool(TypedValueRef, double) override {
		decide();
		if (decisions_ <= 64) {
			return false;
		}
		random_ ^= random_ << 13;
		random_ ^= random_ >> 7;
		random_ ^= random_ << 17;
		return (random_ & 1) != 0;
	}
#endif
	TypedValueRef& traceShortCircuit(TypedValueRef) override {
		return none(Type::b);
	}
	TypedValueRef& traceShortCircuitEnd(Op, TypedValueRef, TypedValueRef, double) override {
		return none(Type::b);
	}
	void traceRegion(std::function<void()>&, const RegionAttributes&) override {
		decide();
	}
	TypedValueRef& traceExtOp(uint16_t, uint8_t type, std::span<const TypedValueRef>, std::span<const uint32_t>,
	                          uint8_t) override {
		return none(extensionType(type));
	}
	TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte>) override {
		return none(extensionType(type));
	}
	[[nodiscard]] std::span<const std::byte> bytesOfConstant(const TypedValueRef&) const override {
		return {};
	}
	TypedValueRef& traceData(std::span<const std::byte>, size_t) override {
		return none(Type::ptr);
	}
	TypedValueRef& traceBinding(std::string_view, size_t, size_t) override {
		return none(Type::ptr);
	}
	TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry&) override {
		return none(Type::ptr);
	}
	void traceIf(const TypedValueRef&, double, std::function<void()>&, std::function<void()>&) override {
		decide();
	}
	void traceLoop(std::function<void()>&, std::function<void()>&, std::function<void()>*,
	               const LoopAttributes&) override {
		decide();
	}
	void traceUnrolledLoop(std::function<bool()>&, std::function<void()>&, std::function<void()>&) override {
		decide();
	}
	void traceLoopAttributes(const LoopAttributes&) override {
	}
	void traceLoopCondition(const TypedValueRef&, double) override {
	}
	[[noreturn]] void traceBreak() override {
		rejectExit("Break()");
	}
	[[noreturn]] void traceContinue() override {
		rejectExit("Continue()");
	}
	[[noreturn]] void traceExplicitReturn(Type, const TypedValueRef&) override {
		rejectExit("Return()");
	}
	[[noreturn]] void invalidExit(const std::string& message, const std::string& hint, const SourceLocation&) override {
		throw RuntimeException(message + ": " + hint);
	}
	void allocateValRef(ValueRef) override {
	}
	void freeValRef(ValueRef) override {
	}
	void pushStaticVal(void*, size_t) override {
	}
	void popStaticVal() override {
	}

private:
	TypedValueRef& none(Type type) {
		result_ = TypedValueRef(0, type);
		return result_;
	}
	/// Counts what a native loop that never ends would do again and again: `while (true) { If(c, [&] { Return(x); });
	/// }` ends by an exit in an arm, which does not run here.
	void decide() {
		if (++decisions_ > MAX_DECISIONS) {
			throw RuntimeException("the right operand of a && or || that is skipped (tracing.shortCircuit) runs a "
			                       "native loop that does not end; use While or For of nautilus/control_flow.hpp");
		}
	}
	/// An exit does not come back to the operand, and must not leave the construct around it: it is not reached.
	[[noreturn]] static void rejectExit(const char* exit) {
		throw RuntimeException(std::string(exit) +
		                       " in the right operand of a && or || that is skipped (tracing.shortCircuit); use If");
	}

	static constexpr uint64_t MAX_DECISIONS = 10'000'000;
	TypedValueRef result_;
	uint64_t decisions_ = 0;
	uint64_t random_ = 0;
};

} // namespace

void OperandSkip::begin() {
	static thread_local SkippingTracer tracer;
	tracer.begin();
	setActiveTracer(&tracer);
	detail::skippingOperand = true;
}

} // namespace nautilus::tracing
