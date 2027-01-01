#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: `&&` and `||`.
//
// The operators of `val<T>` are overloads, so C++ evaluates both operands while it traces; what must not happen is that
// the compiled code does. The left operand tells the tracer when it is done (`traceShortCircuit`, a copy of it: the
// marker), the operator tells it when the right one is (`traceShortCircuitEnd`), and everything recorded in between
// belongs to the right operand. The tracer puts that under a branch on the marker, by splitting the block behind the
// marker. Both sides of that branch exist after the one pass that recorded the right operand, so it costs no pass,
// unlike a branch that native control flow makes (`traceBool`).
//
// Most right operands are a comparison or two. Those are evaluated whatever the left operand is, and the operator is
// the `and` or `or` it was before: a branch would cost more than it skips, here and in the compiled code.

namespace nautilus::tracing::nirtrace {

namespace {
/// The most records of a right operand that are evaluated without need. A longer one is worth a branch.
constexpr uint32_t MAX_SPECULATED_RECORDS = 8;
} // namespace

bool NirTracer::speculatesShortCircuit(uint32_t marker) const {
	const auto& trace = scope_->trace;
	const auto next = trace.nextId();
	if (marker == 0 || marker >= next || trace.recs[marker].op != static_cast<uint16_t>(NOp::Var)) {
		// no marker to split at: a pass that left the recording (host state that no static_val tracks)
		return true;
	}
	const auto block = trace.currentBlock();
	if (trace.meta[marker].block != block || next - marker - 1 > MAX_SPECULATED_RECORDS) {
		return false; // control flow in the right operand, or a long one
	}
	for (auto id = marker + 1; id < next; ++id) {
		const auto& record = trace.recs[id];
		if (trace.meta[id].block != block) {
			return false;
		}
		if (record.op == static_cast<uint16_t>(NOp::Var)) {
			continue;
		}
		if (record.op == static_cast<uint16_t>(NOp::Assign)) {
			// a variable of the right operand itself; one that is older is seen by the code after the operator
			if (record.a <= marker) {
				return false;
			}
			continue;
		}
		// NIR defines every pure operation for all operands (06 §4): none faults, none is undefined
		const auto* info = nir::coreOpInfo(record.op);
		if (info == nullptr || (info->flags & nir::OpPure) == 0) {
			return false;
		}
	}
	return true;
}

TypedValueRef& NirTracer::traceShortCircuit(TypedValueRef left) {
	if (paused_) {
		return skipPaused();
	}
	if (!session_->options.shortCircuit) {
		// the operator is the `and` or `or` of both operands, and the left one needs no mark
		result_ = left;
		return result_;
	}
	// A snapshot, like any operation: a path that reaches the operator again merges here, in front of the branch.
	auto& result = traceOperation([&] { return operandsOf(ASSIGN, left); },
	                              [&](Snapshot& tag) -> TypedValueRef& {
		                              const auto first = scope_->trace.nextId();
		                              const auto id = emit(NOp::Var, TypeId::Bool, 0, left.ref);
		                              return finish(first, tag, id, Type::b);
	                              });
	if (!paused_ && isFollowing()) {
		scope_->trace.enterShortCircuit();
	}
	return result;
}

TypedValueRef& NirTracer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) {
	if (paused_) {
		return skipPaused();
	}
	if (!session_->options.shortCircuit) {
		return traceBinaryOp(op, Type::b, marker, right);
	}
	const auto operands = [&] {
		return operandsOf(op, marker, right);
	};
	if (isFollowing()) {
		return follow(operands);
	}
	// No snapshot: the marker has one. A path that records here came past the marker without a merge, so this is
	// either the first time the operator is recorded or another path through a right operand with a native branch, and
	// neither could merge here. That leaves the operator at one snapshot, which is what an `and` costs.
	const Snapshot untagged;
	auto& trace = scope_->trace;
	if (speculatesShortCircuit(marker.ref)) {
		const auto first = trace.nextId();
		// the left operand itself, which nothing assigned since the marker copied it
		const auto left =
		    marker.ref != 0 && marker.ref < first && trace.recs[marker.ref].op == static_cast<uint16_t>(NOp::Var)
		        ? trace.recs[marker.ref].a
		        : marker.ref;
		const auto id = emit(op == AND ? NOp::And : NOp::Or, TypeId::Bool, 0, left, right.ref);
		trace.meta[id].operands = operands();
		return finish(first, untagged, id, Type::b);
	}
	// The marker is the variable of the result: the left operand where the right one is skipped. A right operand with
	// a native branch gets here once per path through it; the first one splits. The others record on, and merge where
	// their state is the recorded one again, like any two paths.
	const bool split = !trace.isShortCircuit(marker.ref);
	const auto join = split ? trace.splitShortCircuit(marker.ref, op == AND, probabilityWord(probability)) : 0;
	const auto first = trace.nextId();
	emit(NOp::Assign, TypeId::Void, 0, marker.ref, right.ref);
	trace.meta[first].operands = operands();
	finish(first, untagged, TypedValueRef(marker.ref, Type::b));
	if (split) {
		++session_->statistics.shortCircuits;
		jumpTo(join);
		trace.setCurrentBlock(join);
	}
	return result_;
}

} // namespace nautilus::tracing::nirtrace
