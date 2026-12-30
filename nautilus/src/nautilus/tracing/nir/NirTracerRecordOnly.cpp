#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer of a build that cannot trace C++ functions (`TRACES_CPP`), in place of NirTracerSession.cpp,
// NirTracerBranches.cpp, NirTracerScopes.cpp and TagRecorder.cpp. What only a traced C++ function reaches throws.

namespace nautilus::tracing::nirtrace {

void cannotTraceCpp() {
	throw RuntimeException("C++ functions cannot be traced in WebAssembly, which gives a program no access to its call "
	                       "stack. Build the function with the C API (docs/wasm-engine.md).");
}

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>&, const engine::Options&, common::Arena&) {
	cannotTraceCpp();
}

// ---- calls of functions that are traced too ----------------------------------------------------------------------

TypedValueRef& NirTracer::traceNautilusCall(const NautilusFunctionDefinition*, const std::function<void()>&, Type,
                                            const std::vector<TypedValueRef>&, FunctionAttributes) {
	cannotTraceCpp();
}
TypedValueRef& NirTracer::traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition*,
                                                                 const std::function<void()>&, Type,
                                                                 const std::vector<TypedValueRef>&,
                                                                 FunctionAttributes) {
	cannotTraceCpp();
}
TypedValueRef& NirTracer::traceNautilusFunctionPtr(const NautilusFunctionDefinition*, const std::function<void()>&) {
	cannotTraceCpp();
}

// ---- branches ----------------------------------------------------------------------------------------------------

bool NirTracer::traceBool(TypedValueRef, double) {
	cannotTraceCpp();
}
TypedValueRef& NirTracer::traceShortCircuit(TypedValueRef) {
	cannotTraceCpp();
}
TypedValueRef& NirTracer::traceShortCircuitEnd(Op, TypedValueRef, TypedValueRef, double) {
	cannotTraceCpp();
}

// ---- scopes ------------------------------------------------------------------------------------------------------

void NirTracer::traceRegion(std::function<void()>&, const RegionAttributes&) {
	cannotTraceCpp();
}
void NirTracer::traceIf(const TypedValueRef&, double, std::function<void()>&, std::function<void()>&) {
	cannotTraceCpp();
}
void NirTracer::traceLoop(std::function<void()>&, std::function<void()>&, std::function<void()>*,
                          const LoopAttributes&) {
	cannotTraceCpp();
}
void NirTracer::traceLoopCondition(const TypedValueRef&, double) {
	cannotTraceCpp();
}
void NirTracer::traceBreak() {
	cannotTraceCpp();
}
void NirTracer::traceContinue() {
	cannotTraceCpp();
}
void NirTracer::traceExplicitReturn(Type, const TypedValueRef&) {
	cannotTraceCpp();
}
void NirTracer::invalidExit(const std::string&, const std::string&, const SourceLocation&) {
	cannotTraceCpp();
}

// ---- the state of C++ variables ----------------------------------------------------------------------------------

void NirTracer::allocateValRef(ValueRef) {
	cannotTraceCpp();
}
void NirTracer::freeValRef(ValueRef) {
	cannotTraceCpp();
}
void NirTracer::pushStaticVal(void*, size_t) {
	cannotTraceCpp();
}
void NirTracer::popStaticVal() {
	cannotTraceCpp();
}
void NirTracer::registerDestructor(const TypedValueRef&, void*) {
	cannotTraceCpp();
}
void NirTracer::unregisterDestructor(const TypedValueRef&) {
	cannotTraceCpp();
}
void NirTracer::transferDestructor(const TypedValueRef&, const TypedValueRef&) {
	cannotTraceCpp();
}

} // namespace nautilus::tracing::nirtrace

namespace nautilus::tracing {

const Tag* TagRecorder::createTag() {
	nirtrace::cannotTraceCpp();
}

} // namespace nautilus::tracing
