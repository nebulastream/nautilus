#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: destructors, regions and the explicit control flow.

namespace nautilus::tracing::nirtrace {

// ---- destructors, static and alive variables --------------------------------------------------------------------

void NirTracer::registerDestructor(const TypedValueRef& address, void* destructor) {
	activeDestructors.push_back(Destructor {address, destructor});
}

void NirTracer::unregisterDestructor(const TypedValueRef& address) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == address; });
	if (it != activeDestructors.rend()) {
		activeDestructors.erase(std::next(it).base());
	}
}

void NirTracer::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == from; });
	if (it != activeDestructors.rend()) {
		it->address = to;
	}
}

void NirTracer::allocateValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	aliveVars.increment(ref);
}

void NirTracer::freeValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	if (parent_ != nullptr && !aliveVars.isAlive(ref)) {
		// A value created outside this region and released inside it is counted by the scope that allocated it.
		for (auto* scope = parent_; scope != nullptr; scope = scope->parent_) {
			if (scope->aliveVars.isAlive(ref)) {
				scope->aliveVars.decrement(ref);
				return;
			}
		}
	}
	aliveVars.decrement(ref);
}

void NirTracer::pushStaticVal(void* valPtr, size_t size) {
	// the stack is kept in passive mode too: the destructors of static values pushed before it pop after
	staticVars.emplace_back(valPtr, size);
}

void NirTracer::popStaticVal() {
	staticVars.pop_back();
}

// ---- regions -----------------------------------------------------------------------------------------------------

std::string NirTracer::describeCurrentFunction() const {
	const auto& session = *session_->sessionState_;
	if (session.currentFunctionName.empty()) {
		return {};
	}
	std::string description = " in function '" + session.currentFunctionName + "'";
	if (session.currentFunctionLocation.isKnown()) {
		description += " (registered at " + session.currentFunctionLocation.toString() + ")";
	}
	return description;
}

NirTracer::RegionScopeState& NirTracer::regionState() {
	if (!regionState_) {
		regionState_ = std::make_unique<RegionScopeState>();
	}
	return *regionState_;
}

NirTracer& NirTracer::acquireChildScope() {
	auto& region = regionState();
	if (!region.childScope) {
		region.childScope = std::make_unique<NirTracer>();
	}
	return *region.childScope;
}

void NirTracer::initRegionScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
                                const RegionAttributes& attributes) {
	parent_ = &parent;
	session_ = parent.session_;
	entryBlock_ = entry;
	kind_ = ScopeKind::Region;
	optimistic_ = session_->requireExplicit_;
	lastBranchTag_ = nullptr; // of the scope before, maybe of another compilation, whose tags are gone
	paused_ = false;
	staticVars.clear();
	aliveVars.reset();
	auto& region = regionState();
	region.exitBlock = exit;
	region.attributes = attributes;
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	state.emplace(TraceScope {recorder, parent.state->trace, region.explorer, parent.state->options});
}

void NirTracer::traceScopeExit() {
	if (paused_ || isFollowing()) {
		return;
	}
	if (kind_ == ScopeKind::LoopHeader) {
		return; // the pass ended in the branch on the loop condition
	}
	auto& region = regionState();
	// only an error needs the name: building it costs more than the exit of a small region
	auto whatIsLeft = [&]() -> std::string {
		return kind_ == ScopeKind::Region ? "region() " + region.attributes.toString() : "construct";
	};
	// Nothing created inside a region may outlive it (docs/region.md); the arms and bodies of explicit constructs obey
	// the same rule.
	if (aliveVars.size() > 0) {
		std::string escaped;
		aliveVars.forEachAlive([&escaped](uint32_t ref, uint32_t) {
			escaped += (escaped.empty() ? "" : ", ") + std::string("$") + std::to_string(ref);
		});
		fail(makeDiagnostic("NAUT-T004", "value escapes " + whatIsLeft(),
		                    "a value created inside the body outlives it (" + escaped + ")",
		                    "carry the value out through a val<T> declared outside the body and assigned to inside it",
		                    kind_ == ScopeKind::Region ? &region.attributes.location : nullptr, session_->lastTag_));
	}
	auto& trace = state->trace;
	if (optimistic_) {
		// no snapshot: nothing in this scope can merge with another pass
		jumpTo(region.exitBlock);
		return;
	}
	auto snapshot = recordSnapshot();
	if (!region.exitSnapshot.has_value()) {
		region.exitSnapshot = snapshot;
	} else if (*region.exitSnapshot != snapshot) {
		fail(makeDiagnostic("NAUT-T004", "state differs at the end of " + whatIsLeft(),
		                    "the state alive at the end of the body differs between the paths through it, so what "
		                    "escapes the body would depend on which path was explored last",
		                    "build the escaping value on every path (assigning to a val<T> declared outside the body "
		                    "merges across branches)",
		                    kind_ == ScopeKind::Region ? &region.attributes.location : nullptr, session_->lastTag_));
	}
	if (!trace.checkTag(snapshot)) {
		// this pass's tail was merged with an earlier pass's exit: the pass is over
		pause();
		return;
	}
	trace.addPred(region.exitBlock, trace.currentBlock());
	trace.addJump(region.exitBlock, &snapshot);
}

bool NirTracer::skipRecordedScope(uint32_t operands) {
	// The region or construct is found by the entry block the recorded path enters here, not by a snapshot of the call
	// site: no frame walk (R2).
	auto& trace = state->trace;
	if (!trace.seekBlock([&](uint32_t block) { return trace.blocks[block].scopeExit != nir::NONE; })) {
		return false;
	}
	const auto& entry = trace.blocks[trace.currentBlock()];
	const bool continues = state->explorer.mode() == PathExplorer::Mode::Continue;
	if (continues && operands != 0) {
		checkOperands(entry.ops.back(), operands);
	}
	trace.setCurrentBlock(entry.scopeExit);
	if (continues && !state->explorer.spend()) {
		stopFollowing(); // it is an operation, too
	}
	return true;
}

void NirTracer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		countPaused();
		return;
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkRegion(regionFunction);
	}
	auto& trace = state->trace;

	Snapshot key;
	if (!isFollowing()) {
		// a region is an operation to its enclosing scope and a function to its own body: identified at its call site
		key = recordSnapshot(true);
		rejectImplicitLoop(key);
		// if it exists, the same region call site in the same state: a loop around the region; checkTag has merged
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return;
		}
	}
	if (isFollowing()) {
		// memoized replay: the body was fully explored when it was first reached, so it is skipped
		if (!skipRecordedScope()) {
			if (state->explorer.mode() == PathExplorer::Mode::Continue) {
				leaveRecording("a region()");
				return;
			}
			throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
			                       ": replaying a recorded path reached a region() call site that was not recorded "
			                       "there.");
		}
		return;
	}

	auto entry = trace.createBlock();
	auto exit = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.blocks[entry].scope = FlatBlock::Scope::Region;
	trace.setCurrentBlock(entry);

	auto& recorder = session_->regionState().tagRecorders.emplace_back(*session_->arena_, ++session_->lastRecorder_);
	auto& child = acquireChildScope();
	child.initRegionScope(*this, entry, exit, recorder, attributes);

	auto regionIndex = trace.addRegion(attributes, entry);
	auto enclosingRegion = trace.setCurrentRegion(regionIndex);
	setActiveTracer(&child);
	child.syncAlive();
	try {
		child.runScope(regionFunction);
	} catch (...) {
		setActiveTracer(this);
		syncAlive();
		trace.setCurrentRegion(enclosingRegion);
		throw;
	}
	setActiveTracer(this);
	syncAlive();
	trace.setCurrentRegion(enclosingRegion);

	// the body may have released or re-keyed destructors this scope registered; take the updated list back
	activeDestructors = std::move(child.activeDestructors);

	if (trace.blocks[exit].preds.empty()) {
		throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
		                       ": no path through the region body reached its end, so the enclosing function cannot "
		                       "continue after it.");
	}

	child.state.reset();
	trace.setCurrentBlock(exit);
	trace.blocks[entry].scopeExit = exit;
}

// ---- the control flow of the explicit constructs, recorded by the tracer and by `FunctionRecorder` ------------------

void NirTracer::emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock, uint32_t falseBlock,
                           const Snapshot* tag) {
	auto& trace = state->trace;
	const auto condIndex = static_cast<uint32_t>(trace.conds.size());
	trace.conds.push_back({probabilityWord(probability), falseBlock});
	const auto first = trace.nextId();
	emit(NOp::CondBr, TypeId::Void, 0, condition.ref, trueBlock, condIndex);
	trace.markOperation(first, tag, TypedValueRef(0, Type::v));
	trace.addPred(trueBlock, trace.currentBlock());
	trace.addPred(falseBlock, trace.currentBlock());
}

void NirTracer::jumpTo(uint32_t target) {
	auto& trace = state->trace;
	trace.addPred(target, trace.currentBlock());
	trace.addJump(target, nullptr);
}

// ---- explicit control flow (01 §5) ---------------------------------------------------------------------------------
//
// An `If` or a loop is memoized like a region: the scope that meets it records its entry block, and a replay that
// enters that block skips to the construct's exit. Its arms, header, body and step are scopes of their own that run
// once per explored path through them; they record optimistically (no snapshots, no tag-map entries) until an implicit
// branch restarts them.

void NirTracer::initConstructScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
                                   ScopeKind kind) {
	parent_ = &parent;
	session_ = parent.session_;
	entryBlock_ = entry;
	kind_ = kind;
	optimistic_ = true;
	restart_ = false;
	checkpoint_.reset();
	lastBranchTag_ = nullptr; // of the scope before, maybe of another compilation, whose tags are gone
	paused_ = false;
	staticVars.clear();
	aliveVars.reset();
	auto& region = regionState();
	region.exitBlock = exit;
	region.attributes = {};
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	state.emplace(TraceScope {recorder, parent.state->trace, region.explorer, parent.state->options});
}

void NirTracer::runConstructScope(std::function<void()>& scopeBody, uint32_t entry, uint32_t exit, ScopeKind kind) {
	auto& recorder = session_->regionState().tagRecorders.emplace_back(*session_->arena_, ++session_->lastRecorder_);
	auto& child = acquireChildScope();
	child.initConstructScope(*this, entry, exit, recorder, kind);
	setActiveTracer(&child);
	child.syncAlive();
	try {
		child.runScope(scopeBody);
	} catch (...) {
		setActiveTracer(this);
		syncAlive();
		throw;
	}
	setActiveTracer(this);
	syncAlive();
	// the scope may have released or re-keyed destructors this scope registered; take the updated list back
	activeDestructors = std::move(child.activeDestructors);
	child.state.reset();
}

void NirTracer::requestRestart() {
	restart_ = true;
	pauseAndUnwind();
}

void NirTracer::restartScope() {
	state->trace.rollback(*checkpoint_);
	checkpoint_.reset();
	optimistic_ = false;
	restart_ = false;
	auto& region = regionState();
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	// the restarting pass is paused, and not an explored path
	--session_->stats_.iterations;
	++session_->stats_.constructRestarts;
}

bool NirTracer::enterConstruct(Snapshot& key, const char* what, uint32_t operands) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		countPaused();
		return false;
	}
	if (!isFollowing()) {
		// the construct is an operation to its enclosing scope: the one snapshot it takes is the memo key
		key = recordSnapshot(true);
		rejectImplicitLoop(key);
		if (!state->trace.checkTag(key) && !continueAfterMerge()) {
			return false;
		}
	}
	if (isFollowing()) {
		if (!skipRecordedScope(operands)) {
			if (state->explorer.mode() == PathExplorer::Mode::Continue) {
				// every path through the construct left it, so the recording ends in it and the pass does too
				throw finishPass();
			}
			throw RuntimeException(fmt::format("Invalid {}{}: replaying a recorded path reached a construct that was "
			                                   "not recorded there.",
			                                   what, describeCurrentFunction()));
		}
		return false;
	}
	++session_->stats_.constructs;
	return true;
}

void NirTracer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                        std::function<void()>& elseArm) {
	if (check_ != nullptr && !paused_) [[unlikely]] {
		return checkIf(condition, thenArm, elseArm);
	}
	const auto operands = operandsOf(JMP, condition);
	Snapshot key;
	if (!enterConstruct(key, "If()", operands)) {
		return;
	}
	auto& trace = state->trace;
	const auto entry = trace.createBlock();
	const auto exit = trace.createBlock();
	const auto thenBlock = trace.createBlock();
	const auto elseBlock = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.blocks[entry].scope = FlatBlock::Scope::If;
	trace.setCurrentBlock(entry);
	emitBranch(condition, probability, thenBlock, elseBlock, nullptr);
	trace.meta[trace.blocks[entry].ops.back()].operands = operands;

	runConstructScope(thenArm, thenBlock, exit, ScopeKind::Arm);
	runConstructScope(elseArm, elseBlock, exit, ScopeKind::Arm);

	trace.setCurrentBlock(exit);
	if (trace.blocks[exit].preds.empty()) {
		// every path through the arms left non-locally: the code after the construct is unreachable
		throw finishPass();
	}
	trace.blocks[entry].scopeExit = exit;
}

// `LoopAttributes::word` is the encoding of the block record
static_assert(LoopAttributes {LoopAttributes::Vectorize::Enable, false, 0}.word() == nir::LOOP_VECTORIZE);
static_assert(LoopAttributes {LoopAttributes::Vectorize::Disable, false, 0}.word() == nir::LOOP_NO_VECTORIZE);
static_assert(LoopAttributes {LoopAttributes::Vectorize::Default, true, 0}.word() == nir::LOOP_NO_OVERLAP);
static_assert(nir::loopUnroll(LoopAttributes {LoopAttributes::Vectorize::Default, false, 7}.word()) == 7);
static_assert(nir::validLoopAttributes(LoopAttributes {LoopAttributes::Vectorize::Disable, true, 65535}.word()));

void NirTracer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
                          const LoopAttributes& attributes) {
	if (check_ != nullptr && !paused_) [[unlikely]] {
		return checkLoop(header, body, step);
	}
	Snapshot key;
	if (!enterConstruct(key, "loop")) {
		return;
	}
	auto& trace = state->trace;
	const auto headerBlock = trace.createBlock();
	const auto bodyBlock = trace.createBlock();
	const auto exitBlock = trace.createBlock();
	const auto stepBlock = step != nullptr ? trace.createBlock() : headerBlock;
	// with the block that the back edges enter; a scope that starts over keeps the blocks that were there before it
	trace.blocks[headerBlock].loop = attributes.word();
	trace.blocks[headerBlock].scope = FlatBlock::Scope::Loop;
	if (step != nullptr) {
		trace.blocks[stepBlock].scope = FlatBlock::Scope::Step;
	}
	trace.addPred(headerBlock, trace.currentBlock());
	trace.addJump(headerBlock, &key);

	auto& child = acquireChildScope();
	auto& frames = session_->loops_;
	frames.push_back(LoopFrame {exitBlock, stepBlock, bodyBlock, &child, activeDestructors.size(), true});
	const auto depth = frames.size();
	try {
		runConstructScope(header, headerBlock, nir::NONE, ScopeKind::LoopHeader);
		frames.back().inHeader = false;
		runConstructScope(body, bodyBlock, stepBlock, ScopeKind::LoopBody);
		if (step != nullptr && !trace.blocks[stepBlock].preds.empty()) {
			runConstructScope(*step, stepBlock, headerBlock, ScopeKind::LoopStep);
		}
	} catch (...) {
		frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(depth - 1), frames.end());
		throw;
	}
	frames.pop_back();

	trace.setCurrentBlock(exitBlock);
	if (trace.blocks[exitBlock].preds.empty()) {
		throw finishPass();
	}
	trace.blocks[headerBlock].scopeExit = exitBlock;
}

void NirTracer::traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
                                  std::function<void()>& step) {
	if (check_ != nullptr && !paused_) [[unlikely]] {
		return checkUnrolledLoop(condition, body, step);
	}
	Snapshot key;
	if (!enterConstruct(key, "unrolled loop")) {
		return;
	}
	auto& trace = state->trace;
	const auto entry = trace.createBlock();
	const auto exit = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.blocks[entry].scope = FlatBlock::Scope::UnrolledLoop;

	auto& child = acquireChildScope();
	auto& frames = session_->loops_;
	const auto depth = frames.size();
	// where the next iteration starts: an iteration is a scope of its own, so that two of them never share a snapshot
	auto current = entry;
	try {
		while (condition()) {
			const auto next = trace.createBlock();
			trace.blocks[next].scope = FlatBlock::Scope::Step;
			frames.push_back(LoopFrame {exit, next, current, &child, activeDestructors.size(), false});
			runConstructScope(body, current, next, ScopeKind::LoopBody);
			frames.pop_back();
			current = next;
			if (trace.blocks[current].preds.empty()) {
				break; // every path left the loop: there is no next iteration
			}
			step();
		}
	} catch (...) {
		frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(depth), frames.end());
		throw;
	}
	if (!trace.blocks[current].preds.empty()) {
		trace.setCurrentBlock(current);
		jumpTo(exit);
	}

	trace.setCurrentBlock(exit);
	if (trace.blocks[exit].preds.empty()) {
		throw finishPass();
	}
	trace.blocks[entry].scopeExit = exit;
}

void NirTracer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkLoopCondition(condition);
	}
	auto& frames = session_->loops_;
	if (kind_ != ScopeKind::LoopHeader || frames.empty() || !frames.back().inHeader) {
		throw RuntimeException("The condition of a loop was reported outside the loop's header" +
		                       describeCurrentFunction());
	}
	if (isFollowing()) {
		return; // only a pass that goes on after a merge gets here, and it ends with the header
	}
	const auto frame = frames.back();
	auto& trace = state->trace;
	auto tag = recordSnapshot();
	if (!trace.checkTag(tag)) {
		pauseAndUnwind();
		return;
	}
	emitBranch(condition, probability, frame.bodyBlock, frame.exitBlock, &tag);
}

uint32_t NirTracer::destructorCallee(void* destructor) {
	auto& module = state->trace.module();
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.target = pointerEntry(nir::PointerKind::Destructor, destructor, 0);
	nir::TypeWord param[] = {nir::makeTypeWord(TypeId::Ptr)};
	record.signature = module.internSignature(nir::makeTypeWord(TypeId::Void), param);
	record.attrs = nir::AttrNoUnwind;
	return module.internCallee(record);
}

void NirTracer::emitExitDestructors(size_t depth) {
	// the owned values above the target's depth die on the exit path, last registered first, as native control flow
	// destroys them; the list itself is not changed (01 §5.1)
	auto& module = state->trace.module();
	for (size_t i = activeDestructors.size(); i > depth; --i) {
		const auto& d = activeDestructors[i - 1];
		const uint32_t words[] = {1, d.address.ref, nir::NO_UNWIND, nir::NONE};
		emit(NOp::Call, TypeId::Void, 0, destructorCallee(d.ptr), 0, module.addExtra(words));
	}
}

void NirTracer::requireNoRegionBetween(const NirTracer* target, const char* what) const {
	for (const NirTracer* scope = this; scope != target; scope = scope->parent_) {
		if (scope == nullptr) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit", fmt::format("{} is not inside the loop it leaves", what),
			                    "Break and Continue need an enclosing explicit loop"));
		}
		if (scope->kind_ == ScopeKind::Region) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit",
			                    fmt::format("{} would leave a region() body, which keeps its single exit", what),
			                    "do the exit outside the region, or use a val<bool> flag",
			                    &scope->regionState_->attributes.location));
		}
	}
}

void NirTracer::recordLoopExit(bool isBreak) {
	const char* what = isBreak ? "Break()" : "Continue()";
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& frames = session_->loops_;
	if (frames.empty()) {
		fail(makeDiagnostic(
		    "NAUT-T005", "invalid exit", fmt::format("{} outside of an explicit loop", what),
		    "Break and Continue need an enclosing loop of nautilus/control_flow.hpp, such as While or For"));
	}
	const auto frame = frames.back();
	if (frame.inHeader) {
		fail(makeDiagnostic("NAUT-T005", "invalid exit", fmt::format("{} in the condition of a loop", what),
		                    "leave the loop from its body"));
	}
	if (isFollowing()) {
		return; // a pass that goes on after a merge: the exit is recorded
	}
	requireNoRegionBetween(frame.bodyScope, what);
	emitExitDestructors(frame.destructorDepth);
	jumpTo(isBreak ? frame.exitBlock : frame.continueBlock);
}

void NirTracer::traceBreak() {
	if (check_ != nullptr && !paused_) {
		checkLoopExit(true);
	}
	recordLoopExit(true);
	throw finishPass();
}

void NirTracer::traceContinue() {
	if (check_ != nullptr && !paused_) {
		checkLoopExit(false);
	}
	recordLoopExit(false);
	throw finishPass();
}

void NirTracer::recordReturn(Type resultType, const TypedValueRef& ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	for (const NirTracer* scope = this; scope != nullptr; scope = scope->parent_) {
		if (scope->kind_ == ScopeKind::Region) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit",
			                    "Return() would leave a region() body, which keeps its single exit",
			                    "return after the region, or use a val<bool> flag"));
		}
	}
	if (isFollowing()) {
		if (check_ != nullptr) {
			checkReturn(ref);
		}
		return;
	}
	auto& trace = state->trace;
	emitExitDestructors(0);
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	trace.markOperation(first, nullptr, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
}

void NirTracer::traceExplicitReturn(Type resultType, const TypedValueRef& ref) {
	recordReturn(resultType, ref);
	throw finishPass();
}

void NirTracer::invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
	fail(makeDiagnostic("NAUT-T005", "invalid exit", message, hint, &at));
}

} // namespace nautilus::tracing::nirtrace
