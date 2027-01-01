#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: diagnostics.

namespace nautilus::tracing::nirtrace {

TracingDiagnostic NirTracer::makeDiagnostic(const char* code, std::string title, std::string message, std::string hint,
                                            const SourceLocation* at, const Tag* tag) const {
	TracingDiagnostic diagnostic {code, title, std::move(message), std::move(hint), {}, 0, {}};
	const auto& session = *session_->sessionState_;
	diagnostic.function = session.currentFunctionName;
	bool located = false;
	if (at != nullptr && at->isKnown()) {
		diagnostic.file = at->file;
		diagnostic.line = at->line;
		located = true;
	}
	if (!located && tag != nullptr) {
		SourceLocationResolver resolver;
		if (const auto* frame = findUserFrame(addressesOf(tag), resolver)) {
			diagnostic.file = frame->file;
			diagnostic.line = frame->line;
			located = true;
		}
	}
	if (!located && session.currentFunctionLocation.isKnown()) {
		diagnostic.file = session.currentFunctionLocation.file;
		diagnostic.line = session.currentFunctionLocation.line;
	}
	return diagnostic;
}

void NirTracer::locateHot(TracingDiagnostic& diagnostic) const {
	if (!hotFile_.empty()) {
		diagnostic.file = hotFile_;
		diagnostic.line = hotLine_;
	}
}

void NirTracer::failImplicitBranch() {
	// only for the location: an optimistic scope has no snapshots
	const Tag* tag = state->tagRecorder.createTag();
	fail(makeDiagnostic("NAUT-T010", "implicit branch",
	                    "a val was converted to bool, which is a native branch (`if`, `while`, `for`, `?:`), and "
	                    "tracing.requireExplicitControlFlow allows explicit control flow only",
	                    "use If, While or For of nautilus/control_flow.hpp, or select", nullptr, tag));
}

void NirTracer::failConstantLoop(const Tag* tag) const {
	fail(makeDiagnostic("NAUT-T001", "constant loop",
	                    "an operation was reached again with the same call stack and the same static values, so the "
	                    "loop it is in has a condition that does not depend on a val",
	                    "use a val loop variable, or static_val to unroll", nullptr, tag));
}

void NirTracer::failUseAfterOperand(uint32_t marker, const FlatTrace& trace) const {
	const Snapshot key = trace.tags.keyOf(marker);
	fail(makeDiagnostic(
	    "NAUT-T011", "value of a skipped operand",
	    "a value made in the right operand of a && or || is used after the operator, by the destructor of "
	    "a temporary object for example, but tracing.shortCircuit skips that operand where the left one "
	    "decides",
	    "make the object before the && or ||, or in an If on the left operand", nullptr, key.getTag()));
}

void NirTracer::rejectImplicitLoop(const Snapshot& key) const {
	if (!session_->requireExplicit_ || state->trace.tags.find(key) == nir::NONE) {
		return;
	}
	fail(makeDiagnostic("NAUT-T010", "implicit loop",
	                    "an explicit construct or a region() was reached again with the same call stack and the same "
	                    "static values, which is a native loop, and tracing.requireExplicitControlFlow allows explicit "
	                    "control flow only",
	                    "use While or For of nautilus/control_flow.hpp, or a static_val as the loop variable to unroll",
	                    nullptr, key.getTag()));
}

void NirTracer::fail(const TracingDiagnostic& diagnostic) const {
	reportDiagnostic(diagnostic, session_->diagnosticsMode_);
	// The exception unwinds the traced function and runs the destructors of its `val` objects, which trace. On a path
	// that has left the recording one of them fails again (NAUT-T006), and an exception out of a destructor ends the
	// process. The scopes are paused instead: nothing that runs until the compilation has failed is recorded.
	for (auto* scope = const_cast<NirTracer*>(this); scope != nullptr; scope = scope->parent_) {
		scope->paused_ = true;
	}
	const_cast<NirTracer*>(this)->syncAlive();
	throw RuntimeException(diagnostic.toText());
}

} // namespace nautilus::tracing::nirtrace
