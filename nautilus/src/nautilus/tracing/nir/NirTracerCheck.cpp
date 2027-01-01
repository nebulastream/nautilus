#include "nautilus/tracing/nir/NirTracerParts.hpp"
#include "nautilus/tracing/nir/PathPlan.hpp"

// `tracing.checkPaths`: runs a recorded function again on paths through its recording (`PathPlan`) and compares every
// step. The passes that record go on behind a construct or region with the C++ state that its last pass left; here its
// bodies run in the order that the program would run them, so the state is the one of the path.

namespace nautilus::tracing::nirtrace {

struct PathCheck {
	explicit PathCheck(FlatTrace& trace) : plan(trace) {
	}
	PathPlan plan;
	/// The value that the path gives to a constant which a merge made a variable.
	std::unordered_map<uint32_t, nir::Ref> constants;
	/// The entry of the construct or region that was entered last, until the next branch: a body that starts with
	/// another one is at the same place in the recording.
	uint32_t entered = nir::NONE;
	/// What the header of a loop came to.
	bool condition = false;
};

namespace {
struct CheckedLoopExit {
	bool isBreak;
};
} // namespace

void NirTracer::checkPaths(std::function<void()>& body) {
	auto& trace = state->trace;
	PathCheck check(trace);
	struct Active {
		NirTracer& tracer;
		FlatTrace& trace;
		Active(NirTracer& tracer, FlatTrace& trace, PathCheck& check) : tracer(tracer), trace(trace) {
			tracer.check_ = &check;
			trace.pathConstants = &check.constants;
		}
		~Active() {
			tracer.check_ = nullptr; // also if a check failed: the thread keeps the tracer
			trace.pathConstants = nullptr;
		}
	} active(*this, trace, check);
	state->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	// the statistics are those of the recording
	auto stats = session_->stats_;
	while (check.plan.startPath()) {
		++stats.checkedPaths;
		trace.setCurrentBlock(0);
		resume();
		check.constants.clear();
		check.entered = nir::NONE;
		state->explorer.followAll(2 * trace.recs.size());
		try {
			body();
		} catch (const PausedPass&) {
			// a path that the plan has no way on for, or a Return()
		}
		unwindThrown_ = false;
	}
	session_->stats_ = stats;
}

void NirTracer::runChecked(std::function<void()>& body, ScopeKind kind) {
	// a scope of its own as when it was recorded: the traced code can ask for the active tracer (SpeculationScope)
	auto& child = acquireChildScope();
	child.parent_ = this;
	child.session_ = session_;
	child.kind_ = kind;
	child.optimistic_ = false;
	child.paused_ = false;
	child.staticVars.clear();
	child.aliveVars.reset();
	child.activeDestructors = activeDestructors;
	child.check_ = check_;
	child.state.emplace(TraceScope {state->tagRecorder, state->trace, state->explorer, state->options});
	const auto leave = [&] {
		child.check_ = nullptr;
		child.state.reset();
		setActiveTracer(this);
		syncAlive();
	};
	setActiveTracer(&child);
	child.syncAlive();
	try {
		body();
	} catch (...) {
		leave();
		pause(); // what the destructors of this scope trace is not on the path
		throw;
	}
	leave();
	activeDestructors = std::move(child.activeDestructors);
}

bool NirTracer::checkedBranch(const TypedValueRef& condition) {
	auto& trace = state->trace;
	if (!trace.atBranch()) {
		leaveRecording("a branch");
	}
	const auto& branch = trace.currentRecord();
	if (!nir::isConstRef(condition.ref) && !nir::isConstRef(branch.a) && branch.a != condition.ref) {
		leaveRecording("a branch on another value");
	}
	const auto direction = check_->plan.decide(branch.c);
	if (direction == PathPlan::Direction::Stop) {
		throw finishPass();
	}
	const bool taken = direction == PathPlan::Direction::True;
	check_->entered = nir::NONE;
	state->explorer.followAll(2 * trace.recs.size());
	trace.setCurrentBlock(taken ? branch.b : trace.conds[branch.c].falseBlock);
	return taken;
}

void NirTracer::checkLoopCondition(const TypedValueRef& condition) {
	check_->condition = checkedBranch(condition);
}

uint32_t NirTracer::enterChecked(FlatBlock::Scope scope, const char* what) {
	auto& trace = state->trace;
	if (!trace.seekBlock(
	        [&](uint32_t block) { return trace.blocks[block].scope == scope && block != check_->entered; })) {
		leaveRecording(what);
	}
	return check_->entered = trace.currentBlock();
}

void NirTracer::arriveAt(uint32_t target, const char* what) {
	if (target == nir::NONE || !state->trace.seekBlock([&](uint32_t block) { return block == target; })) {
		leaveRecording(what);
	}
	check_->entered = target;
}

void NirTracer::checkIf(const TypedValueRef& condition, std::function<void()>& thenArm,
                        std::function<void()>& elseArm) {
	const auto entry = enterChecked(FlatBlock::Scope::If, "an If()");
	const auto exit = state->trace.blocks[entry].scopeExit;
	runChecked(checkedBranch(condition) ? thenArm : elseArm, ScopeKind::Arm);
	arriveAt(exit, "the end of an arm");
}

void NirTracer::checkRegion(std::function<void()>& body) {
	const auto entry = enterChecked(FlatBlock::Scope::Region, "a region()");
	const auto exit = state->trace.blocks[entry].scopeExit;
	runChecked(body, ScopeKind::Region);
	arriveAt(exit, "the end of a region()");
}

void NirTracer::checkLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step) {
	const auto entry = enterChecked(FlatBlock::Scope::Loop, "a loop");
	const auto exit = state->trace.blocks[entry].scopeExit;
	for (;;) {
		runChecked(header, ScopeKind::LoopHeader);
		if (!check_->condition) {
			arriveAt(exit, "the end of a loop");
			return;
		}
		try {
			runChecked(body, ScopeKind::LoopBody);
		} catch (const CheckedLoopExit& left) {
			paused_ = false;
			syncAlive();
			if (left.isBreak) {
				arriveAt(exit, "a Break()");
				return;
			}
		}
		if (step != nullptr) {
			enterChecked(FlatBlock::Scope::Step, "the step of a loop");
			runChecked(*step, ScopeKind::LoopStep);
		}
		arriveAt(entry, "the end of a loop body");
	}
}

void NirTracer::checkUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
                                  std::function<void()>& step) {
	const auto entry = enterChecked(FlatBlock::Scope::UnrolledLoop, "an unrolled loop");
	const auto exit = state->trace.blocks[entry].scopeExit;
	for (; condition(); step()) {
		try {
			runChecked(body, ScopeKind::LoopBody);
		} catch (const CheckedLoopExit& left) {
			paused_ = false;
			syncAlive();
			if (left.isBreak) {
				arriveAt(exit, "a Break()");
				return;
			}
		}
		enterChecked(FlatBlock::Scope::Step, "the next iteration of an unrolled loop");
	}
	arriveAt(exit, "the end of an unrolled loop");
}

void NirTracer::checkLoopExit(bool isBreak) {
	state->trace.passExitDestructors();
	pause();
	throw CheckedLoopExit {isBreak};
}

void NirTracer::checkReturn(const TypedValueRef& ref) {
	state->trace.passExitDestructors();
	const auto ahead = state->trace.recordAhead();
	if (ahead == nir::NONE || state->trace.recs[ahead].op != static_cast<uint16_t>(NOp::Ret)) {
		leaveRecording("the end of the function");
	}
	const auto recorded = state->trace.recs[ahead].a;
	if (ref.type != Type::v && recorded != nir::NONE && !nir::isConstRef(ref.ref) && !nir::isConstRef(recorded) &&
	    recorded != ref.ref) {
		leaveRecording("another result");
	}
}

} // namespace nautilus::tracing::nirtrace
