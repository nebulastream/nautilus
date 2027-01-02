#include "nautilus/tracing/nir/ImplicitTracer.hpp"
#include "nautilus/tracing/nir/TracedOperationsImpl.hpp"

// Native branches (`if`, `while`, `for` and `?:` on a `val`), which are explored by running the function again, and how
// a pass follows the recording and merges with it. A build without ENABLE_IMPLICIT_TRACING does not have this file.

namespace nautilus::tracing::nirtrace {

ImplicitTracer::ImplicitTracer() = default;
ImplicitTracer::~ImplicitTracer() = default;

// ---- the members that run once per traced operation ----------------------------------------------------------------

inline bool ImplicitTracer::isFollowing() {
	return explorer_->mode() != PathExplorer::Mode::Record;
}

inline bool ImplicitTracer::continueAfterMerge() {
	if (session_->controlFlow != ControlFlow::Implicit) [[unlikely]] {
		// no branch was recorded, so the one path there is came back to itself
		throw ConstantLoopError();
	}
	if (!explorer_->continueAfterMerge(recording().recs.size()) && pauseOnWayOut()) {
		return false;
	}
	enterPhase(Phase::Follow);
	return true;
}

inline void ImplicitTracer::compareConstant(uint32_t operation, bool isSecond, const FollowedConstant& current) {
	const auto& record = recording().recs[operation];
	auto ref = isSecond ? record.b : record.a;
	if (const auto* onPath = recording().pathConstants; onPath != nullptr) [[unlikely]] {
		if (const auto it = onPath->find(ref); it != onPath->end()) {
			ref = it->second;
		}
	}
	const auto& constants = recording().module().consts;
	if (ref != nir::NONE && nir::isConstRef(ref) && nir::constIndexOf(ref) < constants.size()) {
		const auto& recorded = constants.record(ref);
		if (recorded.bits != current.bits || recorded.type != static_cast<uint8_t>(typeInfo(current.type).id))
		    [[unlikely]] {
			constantDiffers(operation, isSecond);
		}
	}
}

template <typename Operands>
inline TypedValueRef& ImplicitTracer::follow(Operands&& operands, const OperandConstants& constants) {
	if (explorer_->mode() != PathExplorer::Mode::Continue) {
		return follow();
	}
	const auto id = recording().operationAhead();
	if (id != nir::NONE && session_->options.checkOperands) {
		if (constants.a != nir::NONE) {
			compareConstant(id, false, followedConstants_[nir::constIndexOf(constants.a) & 1]);
		}
		if (constants.b != nir::NONE) {
			compareConstant(id, true, followedConstants_[nir::constIndexOf(constants.b) & 1]);
		}
		const auto recorded = recording().meta[id].operands;
		if (recorded != 0 && recorded != operands()) [[unlikely]] {
			checkOperands(id, operands());
		}
	}
	return followTo(id);
}

inline TypedValueRef& ImplicitTracer::follow() {
	if (explorer_->mode() == PathExplorer::Mode::Continue) {
		return followTo(recording().operationAhead());
	}
	++session_->statistics.replayedOperations;
	result_ = recording().consumeOperation();
	return result_;
}

inline TypedValueRef& ImplicitTracer::followTo(uint32_t operation) {
	if (!explorer_->spend() || operation == nir::NONE) [[unlikely]] {
		return followNoFurther(operation);
	}
	++session_->statistics.replayedOperations;
	result_ = recording().consumeOperation();
	return result_;
}

template <typename Operands, typename OnCreation>
inline TypedValueRef& ImplicitTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                                     const OperandConstants& constants) {
	if (paused_) {
		return skipPaused();
	}
	if (isFollowing()) {
		return follow(operands, constants);
	}
	auto tag = recordSnapshot();
	auto& trace = recording();
	const auto existing = recordedBefore(tag);
	if (existing == nir::NONE) {
		const auto first = trace.nextId();
		auto& result = onCreation(tag);
		// without a snapshot no path gets here again
		if (session_->options.checkOperands && (tag.getTag() != nullptr || session_->options.checkPaths) &&
		    first < trace.meta.size()) {
			trace.meta[first].operands = operands();
		}
		return result;
	}
	// in its own block the operation is reached by a loop that never ends, which checkTag reports
	if (session_->options.checkOperands && trace.meta[existing].block != trace.currentBlock()) {
		checkOperands(existing, operands());
	}
	trace.checkTag(tag, constants); // merges
	// already explored from here
	return continueAfterMerge() ? follow(operands) : dummyRef_;
}

// Out of line, so that the tag of an operation does not depend on how a compiler arranges the code around it.
__attribute__((noinline)) Snapshot ImplicitTracer::recordSnapshot() {
	if (isExplicit()) [[unlikely]] {
		return untaggedSnapshot();
	}
	++session_->statistics.snapshots;
	return {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_) ^ aliveVars_.hash()};
}

void ImplicitTracer::enteredShortCircuit() {
	if (!paused_ && isFollowing()) {
		recording().enterShortCircuit();
	}
}

// ---- the kind of control flow ------------------------------------------------------------------------------------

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

bool ScopeTracer::traceBool(TypedValueRef, double) {
	if (paused_) {
		skipPaused();
		countPaused();
		return false; // ends `while (c)`, and most bodies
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

void ImplicitTracer::decideExplicit() {
	const Tag* tag = scope_->tagRecorder.createTag();
	if (session_->controlFlow == ControlFlow::Undecided) {
		session_->controlFlow = ControlFlow::Explicit;
		session_->firstConstruct = tag;
		return;
	}
	// the first native branch: the tracer takes no note of it, so it is looked up
	const auto& trace = recording();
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

// ---- functions and scopes ----------------------------------------------------------------------------------------

void ImplicitTracer::recordFunction(TracingSession& session, ReplayTrace& trace, std::function<void()>& body) {
	const FunctionScope function(*this, session, trace);
	startScope(nullptr);
	try {
		runScope(body);
	} catch (const ConstantLoopError&) {
		failConstantLoop(trace.lastMerge().getTag());
	}
}

void ImplicitTracer::startScope(PathExplorer* explorer) {
	if (explorer == nullptr) {
		ownExplorer_.reset(session_->options.continueAfterMerge, session_->options.checkOperands);
		explorer = &ownExplorer_;
	}
	explorer_ = explorer;
	exitSnapshot_.reset();
	lastBranchTag_ = nullptr;
}

void ImplicitTracer::startPass(uint32_t entry) {
	recording().enterBlock(entry);
	resume();
	wayOut_ = nir::NONE;
	if (walk_.used()) [[unlikely]] {
		walk_.reset(); // its tags go with the arena of the compilation
	}
}

ImplicitTracer& ImplicitTracer::implicitChild() {
	if (!implicitChild_) {
		implicitChild_ = std::make_unique<ImplicitTracer>();
	}
	return *implicitChild_;
}

// The tag of an operation is the chain of return addresses from the operation to this function, so it includes the
// address in this function the body is called from; peeling the loop below would give the first pass another
// call site than the later ones.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("no-peel-loops")
#endif
void ImplicitTracer::runScope(std::function<void()>& body) {
	auto& statistics = session_->statistics;
	const bool isFunction = parent_ == nullptr;
	scope_->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	unwindEnabled_ = session_->options.unwindPausedPasses;
	uint64_t passes = 0;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
	while (explorer_->startPass(recording().branches)) {
		++passes;
		++statistics.iterations;
		startPass(scope_->entryBlock);
		if (isFunction) {
			timer_.start(passes > 1);
		}
		try {
			body();
		} catch (const LeaveBody&) {
			unwindThrown_ = false;
		}
		if (swallowedLeaveBody()) {
			unwindEnabled_ = false; // this scope does not throw at a merge again
		}
		if (isFunction) {
			timer_.stop(statistics);
		} else {
			leaveScope();
		}
		assert(staticVars_.empty() && "static variable stack not empty after tracing iteration");
	}
	session_->noteScope(passes, lastBranchTag_);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

void ImplicitTracer::runRegion(std::function<void()>& body, uint32_t entry, uint32_t exit,
                               const RegionAttributes& attributes) {
	if (isExplicit()) {
		return ScopeTracer::runRegion(body, entry, exit, attributes);
	}
	TagRecorder tagRecorder(*session_->arena, ++session_->lastRecorder);
	auto& tracer = implicitChild();
	ChildScope child(*this, tracer, Scope {ScopeKind::Region, tagRecorder, recording(), entry, exit, &attributes});
	tracer.startScope(nullptr);
	tracer.runScope(body);
	child.takeDestructors();
}

void ImplicitTracer::leaveScope() {
	if (paused_ || isFollowing()) {
		return; // the pass ended before
	}
	requireNothingEscapes();
	if (isExplicit()) {
		jumpTo(scope_->exitBlock); // no snapshot: there is no other pass that could merge
	} else {
		leaveRegion();
	}
}

// ---- operations that can be recorded more than once --------------------------------------------------------------

TypedValueRef& ImplicitTracer::traceConstant(Type type, const ConstantLiteral& value) {
	if (paused_) {
		return skipPaused();
	}
	if (isFollowing()) {
		if (explorer_->mode() == PathExplorer::Mode::Continue && session_->options.checkOperands) {
			const auto ahead = recording().operationAhead();
			if (ahead != nir::NONE && typeInfo(type).id != TypeId::Ptr) {
				// The first path that gets here declares a variable with its constant, and another one assigns its own
				// to it (`existing` below).
				const bool assigns = recording().recs[ahead].op == static_cast<uint16_t>(NOp::Assign);
				compareConstant(ahead, assigns, {literalBits(value), type});
			}
		}
		return follow();
	}
	auto tag = recordSnapshot();
	auto& trace = recording();
	const auto existing = recordedBefore(tag);
	if (existing == nir::NONE) {
		return recordConstant(tag, type, value);
	}
	// the same call site reached on another path: a write onto the variable the first visit made (#95)
	const auto first = trace.nextId();
	const auto original = TypedValueRef(trace.meta[existing].result, type);
	const auto created =
	    typeInfo(type).id == TypeId::Ptr ? emitPointer(value) : internConstant(type, literalBits(value)).ref;
	emit(NOp::Assign, TypeId::Void, 0, original.ref, created);
	return finish(first, tag, original);
}

TypedValueRef ImplicitTracer::constantOperand(Type type, uint64_t bits) {
	if (paused_ || isFollowing()) {
		// Some constant: the operation is recorded already. After a merge it compares the constant with the recorded
		// one (`follow`), by the slot that the reference names.
		const uint32_t slot = constantSlot_ ^= 1;
		followedConstants_[slot] = {bits, type};
		return {nir::makeConstRef(slot), type};
	}
	return internConstant(type, bits);
}

TypedValueRef& ImplicitTracer::traceCopy(TypedValueRef ref) {
	if (paused_) {
		return skipPaused();
	}
	const bool explicitCopy = std::exchange(nextCopyExplicit_, false);
	if (isFollowing()) {
		return follow([&] { return operandsOf(ASSIGN, ref); });
	}
	noteCopy(explicitCopy);
	auto tag = recordSnapshot();
	auto& trace = recording();
	if (const auto existing = recordedBefore(tag); existing != nir::NONE) {
		const auto first = trace.nextId();
		// This copy's call site was already reached by a different path (the other arm of a native `c ? a : b`): the
		// source differs per path, so this is no control-flow merge. It writes the new source onto the variable of the
		// first visit (#95), and the value of the copy stays that variable.
		const auto original = TypedValueRef(trace.meta[existing].result, ref.type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, ref.ref);
		trace.meta[first].operands = operandsOf(ASSIGN, ref);
		return finish(first, tag, original);
	}
	const auto first = trace.nextId();
	auto& copy = record(tag, instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type);
	trace.meta[first].operands = operandsOf(ASSIGN, ref);
	return copy;
}

void ImplicitTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		skipPaused();
		return;
	}
	requireFunctionScope();
	if (explorer_->mode() == PathExplorer::Mode::Continue) {
		if (check_ != nullptr) {
			checkReturn(ref);
		}
		// a pass that went on after a merge reached the end of the function; the recorded path has to end here too
		if (const auto ahead = recording().recordAhead();
		    ahead != nir::NONE && recording().recs[ahead].op != static_cast<uint16_t>(NOp::Ret)) {
			leaveRecording("the end of the function");
		}
		pausePass();
		return;
	}
	if (isFollowing()) {
		follow();
		return;
	}
	noteSource(recordReturnOperation(recordSnapshot(), resultType, ref));
}

void ImplicitTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	if (paused_) {
		skipPaused();
		return;
	}
	const auto operands = [&] {
		return operandsOf(ASSIGN, target, source);
	};
	if (isFollowing()) {
		follow(operands);
		return;
	}
	++session_->statistics.copiesAssign;
	auto tag = recordSnapshot();
	auto& trace = recording();
	// A tag match does not by itself prove this assignment re-enters a loop or an if/else merge: the same call-stack
	// shape can be reached while assigning a different target (two sibling arguments of one call, two slots of an
	// array assigned in one loop, #382). Only an assignment of the same target at the same tag is a re-entry.
	if (const auto existing = recordedBefore(tag); existing != nir::NONE) {
		const auto& record = trace.recs[existing];
		if (record.op != static_cast<uint16_t>(NOp::Assign) || record.a != target.ref) {
			const auto first = trace.nextId();
			emit(NOp::Assign, TypeId::Void, 0, target.ref, source.ref);
			trace.markOperation(first, &tag, TypedValueRef(0, Type::v));
			noteSource(first);
			return;
		}
		if (trace.meta[existing].block != trace.currentBlock()) {
			checkOperands(existing, operands());
		}
		trace.checkTag(tag); // merges
		if (continueAfterMerge()) {
			follow(operands);
		}
		return;
	}
	const auto first =
	    trace.recordOperation(instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), tag, Type::v);
	trace.meta[first].operands = operands();
	noteSource(first);
}

TypedValueRef& ImplicitTracer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
                                                    double probability) {
	if (!paused_ && session_->options.shortCircuit && isFollowing()) {
		return follow([&] { return operandsOf(op, marker, right); });
	}
	return TracedOperations::traceShortCircuitEnd(op, marker, right, probability);
}

// ---- passes on the recording -------------------------------------------------------------------------------------

void ImplicitTracer::pauseAndUnwind() {
	pausePass();
	if (unwindEnabled_ && std::uncaught_exceptions() == 0) {
		// R4: the rest of the pass records nothing, so leave the body instead of running it out
		unwindThrown_ = true;
		++session_->statistics.unwoundPasses;
		throw LeaveBody {};
	}
}

bool ImplicitTracer::pauseOnWayOut() {
	const auto block = recording().currentBlock();
	if (!unwindEnabled_) {
		if (!recording().findWay(block, scope_->exitBlock, ReplayTrace::Goal::End)) {
			return false;
		}
		wayOut_ = block;
	}
	pauseAndUnwind();
	return true;
}

__attribute__((noinline)) TypedValueRef& ImplicitTracer::followNoFurther(uint32_t operation) {
	if (operation == nir::NONE) {
		leaveRecording("an operation");
		return dummyRef_;
	}
	if (stopFollowing()) {
		return dummyRef_;
	}
	++session_->statistics.replayedOperations;
	result_ = recording().consumeOperation();
	return result_;
}

bool ImplicitTracer::stopFollowing() {
	if (check_ != nullptr) {
		throw finishPass(); // a cycle without a branch
	}
	if (pauseOnWayOut()) {
		return true;
	}
	// twice the recording: a way that visits no operation twice, and one round of a cycle before it
	if (!explorer_->extend(2 * recording().recs.size())) {
		throw finishPass(); // every path from here is recorded and none ends the body: a loop that never ends
	}
	return false;
}

bool ImplicitTracer::pausedBranch() {
	if (wayOut_ != nir::NONE) {
		auto& trace = recording();
		const auto cond = trace.branchAhead(wayOut_, scope_->exitBlock);
		if (cond != nir::NONE && trace.branches[cond].leadsOut) {
			const bool direction = trace.branches[cond].wayOut;
			wayOut_ = direction ? trace.recs[trace.blocks[wayOut_].ops.back()].b : trace.conds[cond].falseBlock;
			return direction;
		}
		wayOut_ = nir::NONE; // past the end of the recording: a destructor, or host state that no static_val tracks
	}
	countPaused();
	// False ends `while (c)`, and most bodies: it costs nothing. The walk takes a snapshot per branch.
	constexpr uint32_t PATIENCE = 16, MAX_IDLE = 1024;
	if (pausedSteps_ <= PATIENCE) {
		return false;
	}
	if (walk_.idle() > MAX_IDLE) {
		endPausedPass();
	}
	// without the values alive, which a paused pass does not count
	return walk_.next({scope_->tagRecorder.createTag(), hashStaticVector(staticVars_)});
}

__attribute__((noinline)) void ImplicitTracer::constantDiffers(uint32_t operation, bool isSecond) {
	const auto op = static_cast<NOp>(recording().recs[operation].op);
	// a conversion before the operation: its operand is not the one compared
	if (op != NOp::Cast && op != NOp::PtrConst && !(op == NOp::Var && isSecond)) {
		leaveRecording("an operation on another constant");
	}
}

void ImplicitTracer::leaveRecording(const char* what) {
	if (session_->options.checkOperands) {
		fail("NAUT-T007", "path leaves its recording",
		     std::string("two paths reached the same operation in the same state and merged, but this one "
		                 "goes on with ") +
		         what +
		         " where the other one recorded something else, so the compiled code would do what the "
		         "other one did; plain C++ state that the trace does not see differs between them (a "
		         "bool, a counter, a container, ...)",
		     "keep the state in a val or a static_val, or read it before the next traced operation", nullptr,
		     scope_->tagRecorder.createTag());
	}
	// without the check the pass ends here, as it would have at the merge
	pauseAndUnwind();
}

void ImplicitTracer::checkOperands(uint32_t operation, uint32_t operands) {
	const auto& recorded = recording().meta[operation];
	if (recorded.operands == operands || recorded.operands == 0 || operands == 0 || !session_->options.checkOperands) {
		return;
	}
	fail("NAUT-T006", "operands differ per path",
	     "two paths reach the same operation with different operands, and the trace has room for those of "
	     "one of them only",
	     "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or "
	     "a reference to it as an operand; do not let a traced branch change plain C++ state");
}

bool ImplicitTracer::skipRecordedRegion() {
	// The region is found by the entry block the recorded path enters here, not by a snapshot of the call
	// site: no frame walk (R2).
	auto& trace = recording();
	if (!trace.seekBlock([&](uint32_t block) { return trace.blocks[block].scopeExit != nir::NONE; })) {
		return false;
	}
	trace.enterBlock(trace.blocks[trace.currentBlock()].scopeExit);
	if (explorer_->mode() == PathExplorer::Mode::Continue && !explorer_->spend()) {
		stopFollowing(); // it is an operation, too
	}
	return true;
}

// ---- regions in a function with native branches ------------------------------------------------------------------

bool ImplicitTracer::reachRegion(Snapshot& key, const RegionAttributes& attributes) {
	auto& trace = recording();
	if (!isFollowing()) {
		// a region is an operation to its enclosing scope and a function to its own body: identified at its call site
		key = recordSnapshot();
		// if it exists, the same region call site in the same state: a loop around the region; checkTag has merged
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return false;
		}
	}
	if (!isFollowing()) {
		return true;
	}
	// memoized replay: the body was fully explored when it was first reached, so it is skipped
	if (!skipRecordedRegion()) {
		if (explorer_->mode() == PathExplorer::Mode::Continue) {
			leaveRecording("a region()");
			return false;
		}
		throw RuntimeException("Invalid region() " + attributes.toString() + session_->describeCurrentFunction() +
		                       ": replaying a recorded path reached a region() call site that was not recorded there.");
	}
	return false;
}

void ImplicitTracer::leaveRegion() {
	auto& trace = recording();
	const auto snapshot = recordSnapshot();
	if (!exitSnapshot_) {
		exitSnapshot_ = snapshot;
	} else if (*exitSnapshot_ != snapshot) {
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

void ImplicitTracer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		return skipPausedScope();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkRegion(regionFunction);
	}
	Snapshot key;
	if (isExplicit()) {
		key = constructSnapshot();
	} else if (!reachRegion(key, attributes)) {
		return;
	}
	recordRegion(regionFunction, attributes, key);
}

// ---- explicit constructs: the first one decides, and `tracing.checkPaths` runs them differently ------------------

void ImplicitTracer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                             std::function<void()>& elseArm) {
	if (!paused_) {
		if (check_ != nullptr) [[unlikely]] {
			return checkIf(condition, thenArm, elseArm);
		}
		enterExplicit();
	}
	ScopeTracer::traceIf(condition, probability, thenArm, elseArm);
}

void ImplicitTracer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
                               const LoopAttributes& attributes) {
	if (!paused_) {
		if (check_ != nullptr) [[unlikely]] {
			return checkLoop(header, body, step);
		}
		enterExplicit();
	}
	ScopeTracer::traceLoop(header, body, step, attributes);
}

void ImplicitTracer::traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
                                       std::function<void()>& step) {
	if (!paused_) {
		if (check_ != nullptr) [[unlikely]] {
			return checkUnrolledLoop(condition, body, step);
		}
		enterExplicit();
	}
	ScopeTracer::traceUnrolledLoop(condition, body, step);
}

void ImplicitTracer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	if (!paused_ && check_ != nullptr) [[unlikely]] {
		return checkLoopCondition(condition);
	}
	ScopeTracer::traceLoopCondition(condition, probability);
}

void ImplicitTracer::traceBreak() {
	if (check_ != nullptr && !paused_) {
		checkLoopExit(true);
	}
	ScopeTracer::traceBreak();
}

void ImplicitTracer::traceContinue() {
	if (check_ != nullptr && !paused_) {
		checkLoopExit(false);
	}
	ScopeTracer::traceContinue();
}

void ImplicitTracer::traceExplicitReturn(Type resultType, const TypedValueRef& ref) {
	if (!paused_) {
		requireNoRegionAround();
		if (check_ != nullptr) {
			checkReturn(ref);
			throw finishPass();
		}
		enterExplicit();
	}
	ScopeTracer::traceExplicitReturn(resultType, ref);
}

// ---- native branches ---------------------------------------------------------------------------------------------

__attribute__((noinline)) bool ImplicitTracer::needsBranchSnapshot() {
	auto& trace = recording();
	const auto mode = explorer_->mode();
	return mode == PathExplorer::Mode::Record || (mode == PathExplorer::Mode::Continue && trace.atBranch() &&
	                                              !trace.branches[trace.currentRecord().c].falseExplored);
}

__attribute__((noinline)) Snapshot ImplicitTracer::branchSnapshot(bool needed) {
	return needed ? recordSnapshot() : Snapshot();
}

std::optional<bool> ImplicitTracer::followBranch(const Snapshot& tag) {
	auto& trace = recording();
	auto& explorer = *explorer_;
	++session_->statistics.replayedOperations;
	if (explorer.mode() == PathExplorer::Mode::Continue) {
		return followBranchAfterMerge(tag);
	}
	const auto& branch = trace.currentRecord();
	assert(branch.op == static_cast<uint16_t>(NOp::CondBr));
	const bool direction = explorer.replay(trace.branches, branch.c);
	if (explorer.mode() == PathExplorer::Mode::Record) {
		enterPhase(Phase::Record);
	}
	return direction;
}

std::optional<bool> ImplicitTracer::followBranchAfterMerge(const Snapshot& tag) {
	auto& trace = recording();
	if (!trace.atBranch()) {
		leaveRecording("a branch");
		return std::nullopt;
	}
	const auto cond = trace.currentRecord().c;
	if (trace.branches[cond].falseExplored) {
		const auto direction = explorer_->pass(trace.branches, cond);
		return direction ? direction : followBranchAgain(cond);
	}
	// The false side is recorded from here on, so the state has to be the one the branch was recorded in. It is after a
	// merge, unless host state that no static_val tracks sent the body another way since: without the check the branch
	// then waits for its replay.
	if (trace.tags.find(tag) != trace.currentRecordId()) {
		leaveRecording("a branch in another state");
		return std::nullopt;
	}
	const bool direction = explorer_->flip(trace.branches, cond);
	enterPhase(Phase::Record);
	return direction;
}

std::optional<bool> ImplicitTracer::followBranchAgain(uint32_t cond) {
	using Goal = ReplayTrace::Goal;
	auto& trace = recording();
	const auto block = trace.currentBlock();
	const auto end = scope_->exitBlock;
	// An open branch ahead is worth going on for: it saves the pass that would replay the path to it. Otherwise the
	// pass is over and has to bring the body to its end.
	if (!explorer_->seeksOpenBranch() || !trace.findWay(block, end, Goal::OpenBranch)) {
		if (session_->options.checkOperands && !unwindEnabled_ && trace.findWay(block, end, Goal::End)) {
			// It takes the way out like a paused pass, but still compares what it does on it. Each side that it did not
			// take yet comes first, so this ends.
			return trace.branches[cond].wayOut != 0;
		}
		if (pauseOnWayOut()) {
			return std::nullopt;
		}
		if (!trace.findWay(block, end, Goal::Any)) {
			throw finishPass(); // every path from here is recorded and none ends the body: a loop that never ends
		}
	}
	explorer_->setRoute(trace.way);
	return explorer_->pass(trace.branches, cond);
}

bool ImplicitTracer::traceBool(TypedValueRef value, double probability) {
	if (paused_) {
		++session_->statistics.pausedOperations;
		return pausedBranch();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkedBranch(value);
	}
	if (session_->controlFlow != ControlFlow::Implicit) [[unlikely]] {
		if (isExplicit()) {
			return ScopeTracer::traceBool(value, probability);
		}
		session_->controlFlow = ControlFlow::Implicit;
	}
	auto& trace = recording();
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
		explorer_->recorded(trace.branches, condIndex);
		trace.enterBlock(trueBlock);
		return true;
	}
	// a merge with a recorded branch, whose directions the pass may still flip, or a branch of the followed path
	if (recording && !continueAfterMerge()) {
		return pausedBranch();
	}
	if (explorer_->mode() == PathExplorer::Mode::Continue && trace.atBranch()) {
		checkOperands(trace.currentRecordId(), operandsOf(JMP, value));
	}
	const auto direction = followBranch(tag);
	if (!direction) {
		return pausedBranch();
	}
	const auto& branch = trace.currentRecord();
	trace.enterBlock(*direction ? branch.b : trace.conds[branch.c].falseBlock);
	return *direction;
}

template class TracedOperations<ImplicitTracer>;

} // namespace nautilus::tracing::nirtrace
