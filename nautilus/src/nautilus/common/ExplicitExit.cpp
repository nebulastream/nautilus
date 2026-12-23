#include "nautilus/common/ExplicitExit.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#ifdef ENABLE_TRACING
#include "nautilus/tracing/TracingInterface.hpp"
#endif

namespace nautilus::details {

namespace {

thread_local const ReturnTarget* currentTarget = nullptr;

const char* nameOf(ExitKind kind) {
	switch (kind) {
	case ExitKind::Break:
		return "Break()";
	case ExitKind::Continue:
		return "Continue()";
	case ExitKind::Return:
		return "Return()";
	}
	return "an exit";
}

std::string describe(Type type) {
	return type == Type::v ? "nothing" : std::string("an ") + toString(type);
}

} // namespace

ReturnTarget::ReturnTarget(Type type, bool supported) : type_(type), supported_(supported), outer_(currentTarget) {
	currentTarget = this;
}

ReturnTarget::~ReturnTarget() {
	currentTarget = outer_;
}

void ReturnTarget::check(Type type, const SourceLocation& at) {
	const auto* target = currentTarget;
	if (target == nullptr) {
		invalidExit("Return() outside of a function that the engine runs",
		            "register the function with the engine, or wrap it in a NautilusFunction", at);
	}
	if (!target->supported_) {
		invalidExit("Return() in a function whose result is not a val of a basic type", "use a native return", at);
	}
	if (target->type_ != type) {
		invalidExit("Return() of " + describe(type) + " in a function that returns " + describe(target->type_),
		            "convert the value to the val type the function returns", at);
	}
}

void invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
#ifdef ENABLE_TRACING
	if (tracing::detail::activeTracer != nullptr) {
		tracing::detail::activeTracer->invalidExit(message, hint, at);
	}
#endif
	const std::string location =
	    at.isKnown() ? std::string(at.file) + ":" + std::to_string(at.line) : "<unknown location>";
	throw RuntimeException("NAUT-T005 invalid exit at " + location + ": " + message + "; " + hint);
}

void exitThroughRegion(const ExitSignal& signal, const SourceLocation& region) {
	invalidExit(std::string(nameOf(signal.kind)) + " would leave a region() body, which keeps its single exit",
	            "do the exit outside the region, or use a val<bool> flag", region);
}

void requireReturn(const ExitSignal& signal) {
	if (signal.kind != ExitKind::Return) {
		invalidExit(std::string(nameOf(signal.kind)) + " outside of an explicit loop",
		            "Break and Continue need an enclosing While or For");
	}
}

#ifdef ENABLE_TRACING
tracing::TypedValueRef returnedState(const ExitSignal& signal) {
	requireReturn(signal);
	return static_cast<const ReturnSignal&>(signal).state.valueRef;
}
#endif

} // namespace nautilus::details
