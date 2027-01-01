#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: diagnostics.

namespace nautilus::tracing::nirtrace {

namespace {

constexpr const char* MIXED_HINT =
    "write all control flow of a function one way: with If, While and For of nautilus/control_flow.hpp (or select), or "
    "with native C++; a part that needs the other way can be a NautilusFunction";

/// " at file:line" of the innermost user frame of @p tag, or nothing if it is not known.
std::string placeOf(const Tag* tag) {
	TracingDiagnostic place;
	SourceLocationResolver resolver;
	const auto* frame = tag != nullptr ? findUserFrame(addressesOf(tag), resolver) : nullptr;
	if (frame == nullptr) {
		return {};
	}
	place.file = frame->file;
	place.line = frame->line;
	return " at " + place.location();
}

} // namespace

void NirTracer::enterImplicit() {
	if (!isExplicit()) {
		session_->controlFlow = ControlFlow::Implicit;
		return;
	}
	// only for the location: an explicit function has no snapshots
	const Tag* tag = scope_->tagRecorder.createTag();
	if (session_->options.requireExplicit) {
		fail("NAUT-T010", "implicit branch",
		     "a val was converted to bool, which is a native branch (`if`, `while`, `for`, `?:`), and "
		     "tracing.requireExplicitControlFlow allows explicit control flow only",
		     "use If, While or For of nautilus/control_flow.hpp, or select", nullptr, tag);
	}
	fail("NAUT-T010", "mixed control flow",
	     "a val was converted to bool, which is a native branch (`if`, `while`, `for`, `?:`), in a "
	     "function that uses the explicit If, While, For, StaticFor or Return" +
	         placeOf(session_->firstConstruct),
	     MIXED_HINT, nullptr, tag);
}

void NirTracer::enterExplicit() {
	if (isExplicit()) {
		return;
	}
	const Tag* tag = scope_->tagRecorder.createTag();
	if (session_->controlFlow == ControlFlow::Undecided) {
		session_->controlFlow = ControlFlow::Explicit;
		session_->firstConstruct = tag;
		return;
	}
	// the first native branch: the tracer takes no note of it, so it is looked up
	const auto& trace = scope_->trace;
	const Tag* branch = nullptr;
	for (uint32_t id = 1; id < trace.nextId() && branch == nullptr; ++id) {
		const auto& record = trace.recs[id];
		if (record.op == static_cast<uint16_t>(NOp::CondBr) && trace.conds[record.c].shortCircuit == 0) {
			branch = trace.tags.keyOf(id).getTag();
		}
	}
	fail("NAUT-T010", "mixed control flow",
	     "an explicit If, While, For, StaticFor or Return in a function that has a native branch (`if`, `while`, "
	     "`for`, `?:` on a val)" +
	         placeOf(branch),
	     MIXED_HINT, nullptr, tag);
}

void NirTracer::failConstantLoop(const Tag* tag) {
	fail("NAUT-T001", "constant loop",
	     "an operation was reached again with the same call stack and the same static values, so the "
	     "loop it is in has a condition that does not depend on a val",
	     "use a val loop variable, or static_val to unroll", nullptr, tag);
}

void NirTracer::failUseAfterOperand(uint32_t marker, const FlatTrace& trace) {
	const Snapshot key = trace.tags.keyOf(marker);
	fail("NAUT-T011", "value of a skipped operand",
	     "a value made in the right operand of a && or || is used after the operator, by the destructor of "
	     "a temporary object for example, but tracing.shortCircuit skips that operand where the left one "
	     "decides",
	     "make the object before the && or ||, or in an If on the left operand", nullptr, key.getTag());
}

void NirTracer::failImplicitLoop(const Tag* tag) {
	fail("NAUT-T010", "implicit loop",
	     "an explicit construct or a region() was reached again with the same call stack and the same "
	     "static values, which is a native loop, in a function whose control flow is explicit",
	     "use While or For of nautilus/control_flow.hpp, or a static_val as the loop variable to unroll", nullptr, tag);
}

void NirTracer::fail(const char* code, std::string title, std::string message, std::string hint,
                     const SourceLocation* at, const Tag* tag) {
	const auto diagnostic =
	    session_->makeDiagnostic(code, std::move(title), std::move(message), std::move(hint), at, tag);
	reportDiagnostic(diagnostic, session_->options.diagnostics);
	// The exception unwinds the traced function and runs the destructors of its `val` objects, which trace. On a path
	// that has left the recording one of them fails again (NAUT-T006), and an exception out of a destructor ends the
	// process. The scopes are paused instead: nothing that runs until the compilation has failed is recorded.
	for (auto* scope = this; scope != nullptr; scope = scope->parent_) {
		scope->paused_ = true;
	}
	syncAlive();
	throw RuntimeException(diagnostic.toText());
}

} // namespace nautilus::tracing::nirtrace
