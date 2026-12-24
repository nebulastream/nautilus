#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/tracing/TracingDiagnostics.hpp"

namespace nautilus::tracing {

// The hooks of the NIR tracer (docs/plans/nautilus-0.4/01-tracing-frontend.md §6). The 0.3 tracer records into an
// ExecutionTrace that has no place for them.

TypedValueRef& TracingInterface::traceExtOp(uint16_t, uint8_t, const std::vector<TypedValueRef>&,
                                            const std::vector<uint32_t>&, uint8_t) {
	throw NotImplementedException("this tracer cannot record extension operations; they need the NIR pipeline "
	                              "(tracing.nirTracer=true)");
}

TypedValueRef TracingInterface::extensionConstant(uint8_t, std::span<const std::byte>) {
	throw NotImplementedException("this tracer cannot record values of extension types");
}

TypedValueRef& TracingInterface::traceData(std::span<const std::byte>, size_t) {
	throw NotImplementedException("this tracer cannot record data objects");
}

TypedValueRef& TracingInterface::traceBinding(std::string_view, size_t, size_t) {
	throw NotImplementedException("this tracer cannot record runtime bindings");
}

TypedValueRef& TracingInterface::traceRuntimeBinding(const runtime_binding::Entry&) {
	throw NotImplementedException("this tracer cannot record runtime bindings");
}

TypedValueRef& TracingInterface::traceImportedCall(std::string_view, std::string_view, Type,
                                                   const std::vector<TypedValueRef>&, FunctionAttributes) {
	throw NotImplementedException("this tracer cannot record imported calls; modules link on the NIR pipeline "
	                              "(tracing.nirTracer=true)");
}

// The explicit control-flow constructs (01 §5): a tracer that does not trace them says so with
// `tracesExplicitControlFlow`, and the constructs of `control_flow.hpp` never call these.

void TracingInterface::traceIf(const TypedValueRef&, double, std::function<void()>&, std::function<void()>&) {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::traceLoop(std::function<void()>&, std::function<void()>&, std::function<void()>*) {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::traceLoopCondition(const TypedValueRef&, double) {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::traceBreak() {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::traceContinue() {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::traceExplicitReturn(Type, const TypedValueRef&) {
	throw NotImplementedException("this tracer cannot record explicit control flow");
}

void TracingInterface::invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
	TracingDiagnostic diagnostic {"NAUT-T005", "invalid exit", message, hint, {}, 0, {}};
	if (at.isKnown()) {
		diagnostic.file = at.file;
		diagnostic.line = at.line;
	}
	throw RuntimeException(diagnostic.toText());
}

} // namespace nautilus::tracing
