#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: the branches of native control flow, and of `&&` and `||`.

namespace nautilus::tracing::nirtrace {

bool NirTracer::traceBool(TypedValueRef value, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		// in passive mode, return false to guarantee loop termination
		return false;
	}
	if (optimistic_) {
		// an implicit branch in a scope that records without snapshots: the scope starts over with them (01 §5.2)
		requestRestart();
		return false;
	}
	auto& trace = state->trace;
	const bool recording = !isFollowing();
	// The snapshot of an open branch that a pass reaches after a merge is compared with the one it was recorded with,
	// and a tag holds the address of this call, so both have to come from one place in the machine code too. A
	// condition around the call lets a compiler copy it per path (clang 22 does): it is unconditional.
	const Snapshot tag = branchSnapshot(needsBranchSnapshot());
	if (recording && trace.checkTag(tag)) {
		// two new blocks, one per direction, and the branch that ends the current one
		const auto trueBlock = trace.createBlock();
		trace.blocks[trueBlock].preds.push_back(trace.currentBlock());
		const auto falseBlock = trace.createBlock();
		trace.blocks[falseBlock].preds.push_back(trace.currentBlock());
		const auto condIndex = static_cast<uint32_t>(trace.conds.size());
		trace.conds.push_back({probabilityWord(probability), falseBlock});
		const auto first = trace.nextId();
		emit(NOp::CondBr, TypeId::Void, 0, value.ref, trueBlock, condIndex);
		trace.markOperation(first, &tag, TypedValueRef(0, Type::v));
		noteSource(first);
		trace.meta[first].operands = operandsOf(JMP, value);
		lastBranchTag_ = tag.getTag();
		state->explorer.recorded(trace.conds, condIndex);
		trace.setCurrentBlock(trueBlock);
		return true;
	}
	// a merge with a recorded branch, whose directions the pass may still flip, or a branch of the followed path
	if (recording && !continueAfterMerge()) {
		return false;
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue && trace.atBranch()) {
		checkOperands(trace.currentRecordId(), operandsOf(JMP, value));
	}
	const auto direction = followBranch(tag);
	if (!direction) {
		pauseAndUnwind();
		return false;
	}
	const auto& branch = trace.currentRecord();
	trace.setCurrentBlock(*direction ? branch.b : trace.conds[branch.c].falseBlock);
	return *direction;
}

// ---- `&&` and `||`
// ---------------------------------------------------------------------------------------------------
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

namespace {
/// The most records of a right operand that are evaluated without need. A longer one is worth a branch.
constexpr uint32_t MAX_SPECULATED_RECORDS = 8;
} // namespace

bool NirTracer::speculatesShortCircuit(uint32_t marker) const {
	const auto& trace = state->trace;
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
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (!session_->shortCircuit_) {
		// the operator is the `and` or `or` of both operands, and the left one needs no mark
		result_ = left;
		return result_;
	}
	// A snapshot, like any operation: a path that reaches the operator again merges here, in front of the branch.
	auto& result = traceOperation([&] { return operandsOf(ASSIGN, left); },
	                              [&](Snapshot& tag) -> TypedValueRef& {
		                              const auto first = state->trace.nextId();
		                              const auto id = emit(NOp::Var, TypeId::Bool, 0, left.ref);
		                              return finish(first, tag, id, Type::b);
	                              });
	if (!paused_ && isFollowing()) {
		state->trace.enterShortCircuit();
	}
	return result;
}

TypedValueRef& NirTracer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (!session_->shortCircuit_) {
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
	auto& trace = state->trace;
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
		++session_->stats_.shortCircuits;
		jumpTo(join);
		trace.setCurrentBlock(join);
	}
	return result_;
}

__attribute__((noinline)) bool NirTracer::needsBranchSnapshot() {
	auto& trace = state->trace;
	const auto mode = state->explorer.mode();
	return mode == PathExplorer::Mode::Record || (mode == PathExplorer::Mode::Continue && trace.atBranch() &&
	                                              !trace.conds[trace.currentRecord().c].falseExplored);
}

__attribute__((noinline)) Snapshot NirTracer::branchSnapshot(bool needed) {
	return needed ? recordSnapshot() : Snapshot();
}

std::optional<bool> NirTracer::followBranch(const Snapshot& tag) {
	auto& trace = state->trace;
	auto& explorer = state->explorer;
	++session_->stats_.replayedOperations;
	bool direction = false;
	if (explorer.mode() == PathExplorer::Mode::Replay) {
		const auto& branch = trace.currentRecord();
		assert(branch.op == static_cast<uint16_t>(NOp::CondBr));
		direction = explorer.replay(trace.conds, branch.c);
	} else {
		if (!trace.atBranch()) {
			return std::nullopt;
		}
		const auto cond = trace.currentRecord().c;
		if (trace.conds[cond].falseExplored) {
			if (!explorer.pass(trace.conds, cond, direction)) {
				return std::nullopt;
			}
		} else {
			// The false side is recorded from here on, so the state has to be the one the branch was recorded in. It is
			// after a merge, unless host state that no static_val tracks sent the body another way since: then the
			// branch waits for its replay.
			if (trace.tags.find(tag) != trace.currentRecordId()) {
				return std::nullopt;
			}
			direction = explorer.flip(trace.conds, cond);
		}
	}
	if (explorer.mode() == PathExplorer::Mode::Record) {
		enterPhase(Phase::Record);
	}
	return direction;
}

} // namespace nautilus::tracing::nirtrace
