#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: destructors, regions and the explicit control flow.

namespace nautilus::tracing::nirtrace {

// ---- destructors, static and alive variables --------------------------------------------------------------------

void NirTracer::registerDestructor(const TypedValueRef& address, void* destructor) {
	activeDestructors_.push_back(Destructor {address, destructor});
}

void NirTracer::unregisterDestructor(const TypedValueRef& address) {
	auto it = std::find_if(activeDestructors_.rbegin(), activeDestructors_.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == address; });
	if (it != activeDestructors_.rend()) {
		activeDestructors_.erase(std::next(it).base());
	}
}

void NirTracer::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	auto it = std::find_if(activeDestructors_.rbegin(), activeDestructors_.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == from; });
	if (it != activeDestructors_.rend()) {
		it->address = to;
	}
}

void NirTracer::allocateValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	aliveVars_.increment(ref);
}

void NirTracer::freeValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	if (parent_ != nullptr && !aliveVars_.isAlive(ref)) {
		// A value created outside this region and released inside it is counted by the scope that allocated it.
		for (auto* scope = parent_; scope != nullptr; scope = scope->parent_) {
			if (scope->aliveVars_.isAlive(ref)) {
				scope->aliveVars_.decrement(ref);
				return;
			}
		}
	}
	aliveVars_.decrement(ref);
}

void NirTracer::pushStaticVal(void* valPtr, size_t size) {
	// the stack is kept in passive mode too: the destructors of static values pushed before it pop after
	staticVars_.emplace_back(valPtr, size);
}

void NirTracer::popStaticVal() {
	staticVars_.pop_back();
}

// ---- regions -----------------------------------------------------------------------------------------------------

NirTracer& NirTracer::childTracer() {
	if (!child_) {
		child_ = std::make_unique<NirTracer>();
	}
	return *child_;
}

NirTracer::ChildScope::ChildScope(NirTracer& parent, const Scope& scope)
    : parent_(parent), child_(parent.childTracer()) {
	child_.parent_ = &parent;
	child_.session_ = parent.session_;
	child_.check_ = parent.check_;
	child_.scope_.emplace(scope);
	child_.lastBranchTag_ = nullptr;
	child_.paused_ = false;
	child_.staticVars_.clear();
	child_.aliveVars_.reset();
	setActiveTracer(&child_);
	child_.syncAlive();
}

NirTracer::ChildScope::~ChildScope() {
	child_.scope_.reset();
	child_.check_ = nullptr;
	setActiveTracer(&parent_);
	parent_.syncAlive();
}

void NirTracer::ChildScope::takeDestructors() {
	parent_.activeDestructors_ = std::move(child_.activeDestructors_);
}

void NirTracer::runChildScope(std::function<void()>& body, ScopeKind kind, uint32_t entry, uint32_t exit,
                              const RegionAttributes* region) {
	// the tags of the scope have its recorder's id, so that its operations are not taken for those of another one
	TagRecorder tagRecorder(*session_->arena, ++session_->lastRecorder);
	auto& explorer = childTracer().explorer_;
	explorer.reset(session_->options.continueAfterMerge, session_->options.checkOperands);
	ChildScope child(*this, Scope {kind, tagRecorder, scope_->trace, explorer, entry, exit, region});
	child->runScope(body);
	child.takeDestructors();
}

void NirTracer::requireNothingEscapes() {
	if (aliveVars_.size() == 0) {
		return;
	}
	std::string escaped;
	aliveVars_.forEachAlive([&escaped](uint32_t ref, uint32_t) {
		escaped += (escaped.empty() ? "" : ", ") + std::string("$") + std::to_string(ref);
	});
	const auto* region = scope_->region;
	fail("NAUT-T004", "value escapes " + (region != nullptr ? "region() " + region->toString() : "construct"),
	     "a value created inside the body outlives it (" + escaped + ")",
	     "carry the value out through a val<T> declared outside the body and assigned to inside it",
	     region != nullptr ? &region->location : nullptr);
}

void NirTracer::traceScopeExit() {
	if (paused_ || isFollowing() || scope_->kind == ScopeKind::LoopHeader) {
		return; // the pass ended before, that of a header in the branch on the condition
	}
	requireNothingEscapes();
	if (isExplicit()) {
		// no snapshot: there is no other pass that could merge
		jumpTo(scope_->exitBlock);
		return;
	}
	// a region: the constructs are explicit
	auto& trace = scope_->trace;
	const auto snapshot = recordSnapshot();
	if (!scope_->exitSnapshot) {
		scope_->exitSnapshot = snapshot;
	} else if (*scope_->exitSnapshot != snapshot) {
		fail("NAUT-T004", "state differs at the end of region() " + scope_->region->toString(),
		     "the state alive at the end of the body differs between the paths through it, so what escapes the body "
		     "would depend on which path was explored last",
		     "build the escaping value on every path (assigning to a val<T> declared outside the body merges across "
		     "branches)",
		     &scope_->region->location);
	}
	if (!trace.checkTag(snapshot)) {
		// this pass's tail was merged with an earlier pass's exit: the pass is over
		pause();
		return;
	}
	trace.addPred(scope_->exitBlock, trace.currentBlock());
	trace.addJump(scope_->exitBlock, &snapshot);
}

bool NirTracer::skipRecordedRegion() {
	// The region is found by the entry block the recorded path enters here, not by a snapshot of the call
	// site: no frame walk (R2).
	auto& trace = scope_->trace;
	if (!trace.seekBlock([&](uint32_t block) { return trace.blocks[block].scopeExit != nir::NONE; })) {
		return false;
	}
	trace.setCurrentBlock(trace.blocks[trace.currentBlock()].scopeExit);
	if (scope_->explorer.mode() == PathExplorer::Mode::Continue && !scope_->explorer.spend()) {
		stopFollowing(); // it is an operation, too
	}
	return true;
}

void NirTracer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		return skipPausedScope();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkRegion(regionFunction);
	}
	auto& trace = scope_->trace;

	Snapshot key;
	if (!isFollowing()) {
		// a region is an operation to its enclosing scope and a function to its own body: identified at its call site
		key = isExplicit() ? constructSnapshot() : recordSnapshot();
		// if it exists, the same region call site in the same state: a loop around the region; checkTag has merged
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return;
		}
	}
	if (isFollowing()) {
		// memoized replay: the body was fully explored when it was first reached, so it is skipped
		if (!skipRecordedRegion()) {
			if (scope_->explorer.mode() == PathExplorer::Mode::Continue) {
				leaveRecording("a region()");
				return;
			}
			throw RuntimeException("Invalid region() " + attributes.toString() + session_->describeCurrentFunction() +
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

	{
		const auto enclosing = trace.setCurrentRegion(trace.addRegion(attributes, entry));
		const OnExit closeRegion([&] { trace.setCurrentRegion(enclosing); });
		runChildScope(regionFunction, ScopeKind::Region, entry, exit, &attributes);
	}
	if (trace.blocks[exit].preds.empty()) {
		throw RuntimeException("Invalid region() " + attributes.toString() + session_->describeCurrentFunction() +
		                       ": no path through the region body reached its end, so the enclosing function cannot "
		                       "continue after it.");
	}

	trace.setCurrentBlock(exit);
	trace.blocks[entry].scopeExit = exit;
}

// ---- the control flow of the explicit constructs, recorded by the tracer and by `FunctionRecorder` ------------------

void NirTracer::emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock,
                           uint32_t falseBlock) {
	auto& trace = scope_->trace;
	const auto condIndex = static_cast<uint32_t>(trace.conds.size());
	trace.conds.push_back({probabilityWord(probability), falseBlock});
	const auto first = trace.nextId();
	emit(NOp::CondBr, TypeId::Void, 0, condition.ref, trueBlock, condIndex);
	trace.markOperation(first, nullptr, TypedValueRef(0, Type::v));
	trace.addPred(trueBlock, trace.currentBlock());
	trace.addPred(falseBlock, trace.currentBlock());
}

void NirTracer::jumpTo(uint32_t target) {
	auto& trace = scope_->trace;
	trace.addPred(target, trace.currentBlock());
	trace.addJump(target, nullptr);
}

// ---- explicit control flow (01 §5) ---------------------------------------------------------------------------------
//
// A function with a construct has no native branch (`enterExplicit`), so it runs once, and so do the arms, header, body
// and step of the construct, which are scopes of their own. Nothing is replayed and nothing merges: the operations have
// no snapshots, and a construct takes one only to notice a native loop around it (`constructSnapshot`).

void NirTracer::startConstruct(FlatBlock::Scope kind, uint32_t entry, const Snapshot& key) {
	auto& trace = scope_->trace;
	++session_->statistics.constructs;
	trace.blocks[entry].scope = kind;
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
}

void NirTracer::endConstruct(uint32_t entry, uint32_t exit) {
	auto& trace = scope_->trace;
	trace.setCurrentBlock(exit);
	if (trace.blocks[exit].preds.empty()) {
		// every path through the construct left it non-locally: the code after it is unreachable
		throw finishPass();
	}
	trace.blocks[entry].scopeExit = exit;
}

void NirTracer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                        std::function<void()>& elseArm) {
	if (paused_) {
		return skipPausedScope();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkIf(condition, thenArm, elseArm);
	}
	auto& trace = scope_->trace;
	enterExplicit();
	const Snapshot key = constructSnapshot();
	const auto entry = trace.createBlock();
	const auto exit = trace.createBlock();
	const auto thenBlock = trace.createBlock();
	const auto elseBlock = trace.createBlock();
	startConstruct(FlatBlock::Scope::If, entry, key);
	trace.setCurrentBlock(entry);
	emitBranch(condition, probability, thenBlock, elseBlock);

	runChildScope(thenArm, ScopeKind::Arm, thenBlock, exit);
	runChildScope(elseArm, ScopeKind::Arm, elseBlock, exit);
	endConstruct(entry, exit);
}

// `LoopAttributes::word` is the encoding of the block record
static_assert(LoopAttributes {LoopAttributes::Vectorize::Enable, false, 0}.word() == nir::LOOP_VECTORIZE);
static_assert(LoopAttributes {LoopAttributes::Vectorize::Disable, false, 0}.word() == nir::LOOP_NO_VECTORIZE);
static_assert(LoopAttributes {LoopAttributes::Vectorize::Default, true, 0}.word() == nir::LOOP_NO_OVERLAP);
static_assert(nir::loopUnroll(LoopAttributes {LoopAttributes::Vectorize::Default, false, 7}.word()) == 7);
static_assert(nir::validLoopAttributes(LoopAttributes {LoopAttributes::Vectorize::Disable, true, 65535}.word()));

void NirTracer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
                          const LoopAttributes& attributes) {
	if (paused_) {
		return skipPausedScope();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkLoop(header, body, step);
	}
	auto& trace = scope_->trace;
	enterExplicit();
	const Snapshot key = constructSnapshot();
	const auto headerBlock = trace.createBlock();
	const auto bodyBlock = trace.createBlock();
	const auto exitBlock = trace.createBlock();
	const auto stepBlock = step != nullptr ? trace.createBlock() : headerBlock;
	startConstruct(FlatBlock::Scope::Loop, headerBlock, key);
	trace.blocks[headerBlock].loop = attributes.word();
	if (step != nullptr) {
		trace.blocks[stepBlock].scope = FlatBlock::Scope::Step;
	}
	{
		auto& loops = session_->loops;
		loops.push_back({exitBlock, stepBlock, bodyBlock, &childTracer(), activeDestructors_.size(), true});
		const OnExit closeLoop([&] { loops.pop_back(); });
		runChildScope(header, ScopeKind::LoopHeader, headerBlock, nir::NONE);
		loops.back().inHeader = false;
		runChildScope(body, ScopeKind::LoopBody, bodyBlock, stepBlock);
		if (step != nullptr && !trace.blocks[stepBlock].preds.empty()) {
			runChildScope(*step, ScopeKind::LoopStep, stepBlock, headerBlock);
		}
	}
	endConstruct(headerBlock, exitBlock);
}

void NirTracer::traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
                                  std::function<void()>& step) {
	if (paused_) {
		return skipPausedScope();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkUnrolledLoop(condition, body, step);
	}
	auto& trace = scope_->trace;
	enterExplicit();
	const Snapshot key = constructSnapshot();
	const auto entry = trace.createBlock();
	const auto exit = trace.createBlock();
	startConstruct(FlatBlock::Scope::UnrolledLoop, entry, key);

	auto current = entry; // where the next iteration starts
	while (condition()) {
		const auto next = trace.createBlock();
		trace.blocks[next].scope = FlatBlock::Scope::Step;
		{
			auto& loops = session_->loops;
			loops.push_back({exit, next, current, &childTracer(), activeDestructors_.size(), false});
			const OnExit closeLoop([&] { loops.pop_back(); });
			runChildScope(body, ScopeKind::LoopBody, current, next);
		}
		current = next;
		if (trace.blocks[current].preds.empty()) {
			break; // every path left the loop: there is no next iteration
		}
		step();
	}
	if (!trace.blocks[current].preds.empty()) {
		trace.setCurrentBlock(current);
		jumpTo(exit);
	}
	endConstruct(entry, exit);
}

void NirTracer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	if (paused_) {
		skipPaused();
		return;
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkLoopCondition(condition);
	}
	auto& frames = session_->loops;
	if (scope_->kind != ScopeKind::LoopHeader || frames.empty() || !frames.back().inHeader) {
		throw RuntimeException("The condition of a loop was reported outside the loop's header" +
		                       session_->describeCurrentFunction());
	}
	emitBranch(condition, probability, frames.back().bodyBlock, frames.back().exitBlock);
}

uint32_t NirTracer::destructorCallee(void* destructor) {
	auto& module = scope_->trace.module();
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
	auto& module = scope_->trace.module();
	for (size_t i = activeDestructors_.size(); i > depth; --i) {
		const auto& d = activeDestructors_[i - 1];
		const uint32_t words[] = {1, d.address.ref, nir::NO_UNWIND, nir::NONE};
		emit(NOp::Call, TypeId::Void, 0, destructorCallee(d.ptr), 0, module.addExtra(words));
	}
}

void NirTracer::requireNoRegionBetween(const NirTracer* target, const char* what) {
	for (const NirTracer* scope = this; scope != target; scope = scope->parent_) {
		if (scope == nullptr) {
			fail("NAUT-T005", "invalid exit", fmt::format("{} is not inside the loop it leaves", what),
			     "Break and Continue need an enclosing explicit loop");
		}
		if (scope->scope_->kind == ScopeKind::Region) {
			fail("NAUT-T005", "invalid exit",
			     fmt::format("{} would leave a region() body, which keeps its single exit", what),
			     "do the exit outside the region, or use a val<bool> flag", &scope->scope_->region->location);
		}
	}
}

void NirTracer::recordLoopExit(bool isBreak) {
	const char* what = isBreak ? "Break()" : "Continue()";
	if (paused_) {
		skipPaused();
		return;
	}
	auto& frames = session_->loops;
	if (frames.empty()) {
		fail("NAUT-T005", "invalid exit", fmt::format("{} outside of an explicit loop", what),
		     "Break and Continue need an enclosing loop of nautilus/control_flow.hpp, such as While or For");
	}
	const auto frame = frames.back();
	if (frame.inHeader) {
		fail("NAUT-T005", "invalid exit", fmt::format("{} in the condition of a loop", what),
		     "leave the loop from its body");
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
		skipPaused();
		return;
	}
	for (const NirTracer* scope = this; scope != nullptr; scope = scope->parent_) {
		if (scope->scope_->kind == ScopeKind::Region) {
			fail("NAUT-T005", "invalid exit", "Return() would leave a region() body, which keeps its single exit",
			     "return after the region, or use a val<bool> flag");
		}
	}
	if (check_ != nullptr) {
		checkReturn(ref);
		return;
	}
	enterExplicit();
	auto& trace = scope_->trace;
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
	fail("NAUT-T005", "invalid exit", message, hint, &at);
}

} // namespace nautilus::tracing::nirtrace
