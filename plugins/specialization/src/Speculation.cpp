#include "nautilus/specialization/speculation.hpp"
#ifdef ENABLE_TRACING
#include "nautilus/tracing/TracingUtil.hpp"
#endif

namespace nautilus {

namespace {

thread_local SpecializationContext* currentContext = nullptr;
thread_local SpeculationScope* currentScope = nullptr;

const void* activeTracer() noexcept {
#ifdef ENABLE_TRACING
	return tracing::getActiveTracer();
#else
	return nullptr;
#endif
}

} // namespace

SpecializationContext::SpecializationContext(SpecializationMode mode, Deoptimizations* deoptimizations)
    : mode_(mode), deoptimizations_(deoptimizations), outer_(currentContext) {
	currentContext = this;
}

SpecializationContext::~SpecializationContext() {
	currentContext = outer_;
}

SpecializationContext* SpecializationContext::current() noexcept {
	return currentContext;
}

SpeculationScope::SpeculationScope() : tracer_(activeTracer()), outer_(currentScope) {
	currentScope = this;
}

SpeculationScope::~SpeculationScope() {
	currentScope = outer_;
}

bool SpeculationScope::speculating() noexcept {
	const auto* context = currentContext;
	return context != nullptr && context->mode() == SpecializationMode::Speculate &&
	       (currentScope == nullptr || !currentScope->deoptimized_);
}

void SpeculationScope::deoptimize() noexcept {
	// A region or an arm is a scope of the tracer of its own, and is not run again when the enclosing function is: if
	// it changed the state of the enclosing scope, a later pass would not see the change and trace other code.
	if (currentScope != nullptr && currentScope->tracer_ == activeTracer()) {
		currentScope->deoptimized_ = true;
	}
}

} // namespace nautilus
