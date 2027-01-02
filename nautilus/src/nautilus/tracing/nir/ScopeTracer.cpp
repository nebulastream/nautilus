#include "nautilus/tracing/nir/ScopeTracer.hpp"
#include "nautilus/tracing/nir/ScopeTracerParts.hpp"

// What the two tracers share: scopes, regions, the explicit control flow, and the end of a pass.

namespace nautilus::tracing::nirtrace {

ScopeTracer::ScopeTracer() = default;
ScopeTracer::~ScopeTracer() = default;

// ---- destructors, static and alive variables --------------------------------------------------------------------

void ScopeTracer::registerDestructor(const TypedValueRef& address, void* destructor) {
	activeDestructors_.push_back(Destructor {address, destructor});
}

void ScopeTracer::unregisterDestructor(const TypedValueRef& address) {
	auto it = std::find_if(activeDestructors_.rbegin(), activeDestructors_.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == address; });
	if (it != activeDestructors_.rend()) {
		activeDestructors_.erase(std::next(it).base());
	}
}

void ScopeTracer::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	auto it = std::find_if(activeDestructors_.rbegin(), activeDestructors_.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == from; });
	if (it != activeDestructors_.rend()) {
		it->address = to;
	}
}

void ScopeTracer::allocateValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	aliveVars_.increment(ref);
}

void ScopeTracer::freeValRef(ValueRef ref) {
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

void ScopeTracer::pushStaticVal(void* valPtr, size_t size) {
	// the stack is kept in passive mode too: the destructors of static values pushed before it pop after
	staticVars_.emplace_back(valPtr, size);
}

void ScopeTracer::popStaticVal() {
	staticVars_.pop_back();
}

void ScopeTracer::requireFunctionScope() {
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + session_->describeCurrentFunction() +
		                       ": a region body returns void and cannot return from the enclosing "
		                       "function; assign to a val<T> captured by reference instead.");
	}
}

// ---- regions -----------------------------------------------------------------------------------------------------

ExplicitTracer& ScopeTracer::childTracer() {
	if (!child_) {
		child_ = std::make_unique<ExplicitTracer>();
	}
	return *child_;
}

ScopeTracer::FunctionScope::FunctionScope(ScopeTracer& tracer, TracingSession& session, FlatTrace& trace)
    : tracer_(tracer), tagRecorder_(*session.arena, ++session.lastRecorder) {
	tracer_.session_ = &session;
	tracer_.scope_.emplace(Scope {ScopeKind::Function, tagRecorder_, trace});
	setActiveTracer(&tracer_);
}

ScopeTracer::FunctionScope::~FunctionScope() {
	tracer_.scope_.reset(); // also after an exception: the thread keeps the tracer
}

ScopeTracer::ChildScope::ChildScope(ScopeTracer& parent, ScopeTracer& child, const Scope& scope)
    : parent_(parent), child_(child) {
	child_.parent_ = &parent;
	child_.session_ = parent.session_;
	child_.scope_.emplace(scope);
	child_.paused_ = false;
	child_.staticVars_.clear();
	child_.aliveVars_.reset();
	setActiveTracer(&child_);
	child_.syncAlive();
}

ScopeTracer::ChildScope::~ChildScope() {
	child_.scope_.reset();
	setActiveTracer(&parent_);
	parent_.syncAlive();
}

void ScopeTracer::ChildScope::takeDestructors() {
	parent_.activeDestructors_ = std::move(child_.activeDestructors_);
}

void ScopeTracer::runChildScope(std::function<void()>& body, ScopeKind kind, uint32_t entry, uint32_t exit,
                                const RegionAttributes* region) {
	// the tags of the scope have its recorder's id, so that its operations are not taken for those of another one
	TagRecorder tagRecorder(*session_->arena, ++session_->lastRecorder);
	auto& tracer = childTracer();
	ChildScope child(*this, tracer, Scope {kind, tagRecorder, scope_->trace, entry, exit, region});
	tracer.runScope(body);
	child.takeDestructors();
}

void ScopeTracer::runRegion(std::function<void()>& body, uint32_t entry, uint32_t exit,
                            const RegionAttributes& attributes) {
	runChildScope(body, ScopeKind::Region, entry, exit, &attributes);
}

void ScopeTracer::resume() {
	staticVars_.clear();
	aliveVars_.reset();
	if (parent_ != nullptr) {
		activeDestructors_ = parent_->activeDestructors_;
	} else {
		activeDestructors_.clear();
	}
	paused_ = false;
	unwindThrown_ = false;
	pausedSteps_ = 0;
	syncAlive();
}

void ScopeTracer::requireNothingEscapes() {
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

void ScopeTracer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		return skipPausedScope();
	}
	recordRegion(regionFunction, attributes, constructSnapshot());
}

void ScopeTracer::recordRegion(std::function<void()>& body, const RegionAttributes& attributes, const Snapshot& key) {
	auto& trace = scope_->trace;
	auto entry = trace.createBlock();
	auto exit = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.blocks[entry].scope = FlatBlock::Scope::Region;
	trace.setCurrentBlock(entry);

	{
		const auto enclosing = trace.setCurrentRegion(trace.addRegion(attributes, entry));
		const OnExit closeRegion([&] { trace.setCurrentRegion(enclosing); });
		runRegion(body, entry, exit, attributes);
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

void ScopeTracer::emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock,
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

void ScopeTracer::jumpTo(uint32_t target) {
	auto& trace = scope_->trace;
	trace.addPred(target, trace.currentBlock());
	trace.addJump(target, nullptr);
}

// ---- explicit control flow (01 §5) ---------------------------------------------------------------------------------
//
// A function with a construct has no native branch, so it runs once, and so do the arms, header, body and step of the
// construct, which are scopes of their own. Nothing is replayed and nothing merges: the operations have
// no snapshots, and a construct takes one only to notice a native loop around it (`constructSnapshot`).

void ScopeTracer::startConstruct(FlatBlock::Scope kind, uint32_t entry, const Snapshot& key) {
	auto& trace = scope_->trace;
	++session_->statistics.constructs;
	trace.blocks[entry].scope = kind;
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
}

void ScopeTracer::endConstruct(uint32_t entry, uint32_t exit) {
	auto& trace = scope_->trace;
	trace.setCurrentBlock(exit);
	if (trace.blocks[exit].preds.empty()) {
		// every path through the construct left it non-locally: the code after it is unreachable
		throw finishPass();
	}
	trace.blocks[entry].scopeExit = exit;
}

void ScopeTracer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                          std::function<void()>& elseArm) {
	if (paused_) {
		return skipPausedScope();
	}
	auto& trace = scope_->trace;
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

void ScopeTracer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
                            const LoopAttributes& attributes) {
	if (paused_) {
		return skipPausedScope();
	}
	auto& trace = scope_->trace;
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

void ScopeTracer::traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
                                    std::function<void()>& step) {
	if (paused_) {
		return skipPausedScope();
	}
	auto& trace = scope_->trace;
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

void ScopeTracer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	if (paused_) {
		skipPaused();
		return;
	}
	auto& frames = session_->loops;
	if (scope_->kind != ScopeKind::LoopHeader || frames.empty() || !frames.back().inHeader) {
		throw RuntimeException("The condition of a loop was reported outside the loop's header" +
		                       session_->describeCurrentFunction());
	}
	emitBranch(condition, probability, frames.back().bodyBlock, frames.back().exitBlock);
}

uint32_t ScopeTracer::destructorCallee(void* destructor) {
	auto& module = scope_->trace.module();
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.target = pointerEntry(nir::PointerKind::Destructor, destructor, 0);
	nir::TypeWord param[] = {nir::makeTypeWord(TypeId::Ptr)};
	record.signature = module.internSignature(nir::makeTypeWord(TypeId::Void), param);
	record.attrs = nir::AttrNoUnwind;
	return module.internCallee(record);
}

void ScopeTracer::emitExitDestructors(size_t depth) {
	// the owned values above the target's depth die on the exit path, last registered first, as native control flow
	// destroys them; the list itself is not changed (01 §5.1)
	auto& module = scope_->trace.module();
	for (size_t i = activeDestructors_.size(); i > depth; --i) {
		const auto& d = activeDestructors_[i - 1];
		const uint32_t words[] = {1, d.address.ref, nir::NO_UNWIND, nir::NONE};
		emit(NOp::Call, TypeId::Void, 0, destructorCallee(d.ptr), 0, module.addExtra(words));
	}
}

void ScopeTracer::requireNoRegionBetween(const ScopeTracer* target, const char* what) {
	for (const ScopeTracer* scope = this; scope != target; scope = scope->parent_) {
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

void ScopeTracer::recordLoopExit(bool isBreak) {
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

void ScopeTracer::traceBreak() {
	recordLoopExit(true);
	throw finishPass();
}

void ScopeTracer::traceContinue() {
	recordLoopExit(false);
	throw finishPass();
}

void ScopeTracer::requireNoRegionAround() {
	for (const ScopeTracer* scope = this; scope != nullptr; scope = scope->parent_) {
		if (scope->scope_->kind == ScopeKind::Region) {
			fail("NAUT-T005", "invalid exit", "Return() would leave a region() body, which keeps its single exit",
			     "return after the region, or use a val<bool> flag");
		}
	}
}

void ScopeTracer::traceExplicitReturn(Type resultType, const TypedValueRef& ref) {
	if (paused_) {
		skipPaused();
		throw finishPass();
	}
	requireNoRegionAround();
	emitExitDestructors(0);
	recordReturnOperation({}, resultType, ref);
	throw finishPass();
}

void ScopeTracer::invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
	fail("NAUT-T005", "invalid exit", message, hint, &at);
}

// ---- snapshots ---------------------------------------------------------------------------------------------------

__attribute__((noinline)) Snapshot ScopeTracer::operationWithoutSnapshot() {
	// So many operations that there may be a native loop without an end, which has no construct that would notice. An
	// operation that repeats is in it: nothing merges here.
	const Snapshot key {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_) ^ aliveVars_.hash()};
	if (scope_->trace.tags.find(key) != nir::NONE) {
		failConstantLoop(key.getTag());
	}
	return key;
}

__attribute__((noinline)) Snapshot ScopeTracer::constructSnapshot() {
	++session_->statistics.snapshots;
	// Nothing merges, so the condition that is alive here is a new value in every iteration of a native loop: with the
	// alive values the key would never repeat.
	const Snapshot key {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_)};
	if (scope_->trace.tags.find(key) != nir::NONE) {
		failImplicitLoop(key.getTag());
	}
	return key;
}

// ---- the end of a pass -------------------------------------------------------------------------------------------

void ScopeTracer::countPaused() {
	constexpr uint32_t MAX_PAUSED_STEPS = 1u << 20;
	if (++pausedSteps_ == MAX_PAUSED_STEPS) {
		endPausedPass();
	}
}

void ScopeTracer::endPausedPass() {
	fail(
	    "NAUT-T007", "path leaves its recording",
	    "the traced function goes on for ever where its path is over: it did something else than what was recorded for "
	    "the same path, or a catch (...) kept it from leaving at a Break, Continue or Return",
	    "track C++ state that a traced branch or a loop changes with a static_val, or keep it in a val", nullptr,
	    scope_->tagRecorder.createTag());
}

LeaveBody ScopeTracer::finishPass() {
	pause();
	// unlike the unwinding of a merged pass this does not depend on an option: the code after an exit must not run
	unwindThrown_ = true;
	return {};
}

bool ScopeTracer::swallowedLeaveBody() {
	if (!std::exchange(unwindThrown_, false)) {
		return false;
	}
	++session_->statistics.unwindFallbacks;
	return true;
}

// ---- diagnostics -------------------------------------------------------------------------------------------------

void ScopeTracer::failConstantLoop(const Tag* tag) {
	fail("NAUT-T001", "constant loop",
	     "an operation was reached again with the same call stack and the same static values, so the "
	     "loop it is in has a condition that does not depend on a val",
	     "use a val loop variable, or static_val to unroll", nullptr, tag);
}

void ScopeTracer::failImplicitLoop(const Tag* tag) {
	fail("NAUT-T010", "implicit loop",
	     "an explicit construct or a region() was reached again with the same call stack and the same "
	     "static values, which is a native loop, in a function whose control flow is explicit",
	     "use While or For of nautilus/control_flow.hpp, or a static_val as the loop variable to unroll", nullptr, tag);
}

void ScopeTracer::fail(const char* code, std::string title, std::string message, std::string hint,
                       const SourceLocation* at, const Tag* tag) {
	// The exception unwinds the traced function and runs the destructors of its `val` objects, which trace. On a path
	// that has left the recording one of them fails again (NAUT-T006), and an exception out of a destructor ends the
	// process. The scopes are paused instead: nothing that runs until the compilation has failed is recorded.
	for (auto* scope = this; scope != nullptr; scope = scope->parent_) {
		scope->paused_ = true;
	}
	syncAlive();
	session_->fail(code, std::move(title), std::move(message), std::move(hint), at, tag);
}

} // namespace nautilus::tracing::nirtrace
