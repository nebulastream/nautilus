#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: the session, and the passes over the native branches of a scope. The operations are in
// NirTracerOperations.cpp, NirTracerCalls.cpp and NirTracerShortCircuit.cpp.

namespace nautilus::tracing::nirtrace {

// Thread-local tracer object.
static thread_local NirTracer nirTracer;

// ---- the session ---------------------------------------------------------------------------------------------------

NirTracer::NirTracer() = default;
NirTracer::~NirTracer() = default;

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
                                common::Arena& arena) {
	return nirTracer.traceSession(functions, options, arena);
}

NirTraceResult NirTracer::traceSession(std::list<compiler::CompilableFunction>& functions,
                                       const engine::Options& options, common::Arena& arena) {
	log::debug("Initialize NIR tracing");
	ownedSession_ = std::make_unique<TracingSession>(options, arena);
	auto& session = *ownedSession_;
	session_ = &session;
	setActiveTracer(this);
	syncAlive();
	ActiveTracerGuard activeTracerGuard;
	// engine.checkDeclarations: declared callees are traced through the checking thunks of DeclarationChecks.hpp
	compiler::setDeclarationChecksActive(options.getOptionOrDefault("engine.checkDeclarations", false));
	const OnExit declarationChecksGuard([] { compiler::setDeclarationChecksActive(false); });
	setFoldStaticConstants(options.getOptionOrDefault("engine.foldStaticConstants", true));

	// The functions of the list have the first indices, the entry index 0; the others are numbered as they are met.
	for (const auto& function : functions) {
		session.indexOf(function.getName());
	}
	// Every function the caller registered is an export of the module (13 §4.5), not only the first: a saved image
	// keeps exactly its exports and what they reach. The functions traced on demand are internal.
	for (const auto& function : functions) {
		traceFunction(function, true);
	}
	while (!session.functionsToTrace.empty()) {
		traceFunction(session.functionsToTrace.front(), false); // which adds the functions it calls to the list
		session.functionsToTrace.pop_front();
	}
	session.finish();

	NirTraceResult result {
	    std::move(session.module), session.statistics, session.warnings(), {}, std::move(session.sourceStacks)};
	for (const Tag* tag : session.copyTags) {
		result.copySites.push_back(addressesOf(tag));
	}
	for (const auto& warning : result.diagnostics) {
		reportDiagnostic(warning, session.options.diagnostics);
	}
	session_ = nullptr;
	ownedSession_.reset();
	return result;
}

void NirTracer::traceFunction(const compiler::CompilableFunction& function, bool exported) {
	auto& session = *session_;
	const auto index = session.indexOf(function.getName());
	if (std::exchange(session.functionStates[index].traced, true)) {
		log::debug("Function '{}' already traced, skipping.", function.getName());
		return;
	}
	session.startFunction(function);

	// kept by the thread, as the tracer is: its tables survive from one function to the next
	static thread_local FlatTrace trace(session.module);
	trace.reset(session.module);
	explorer_.reset(session.options.continueAfterMerge, session.options.checkOperands);
	TagRecorder tagRecorder(*session.arena, ++session.lastRecorder);
	scope_.emplace(Scope {ScopeKind::Function, tagRecorder, trace, explorer_});
	const OnExit closeScope([&] { scope_.reset(); });
	lastBranchTag_ = nullptr;

	auto body = function.getFunction();
	try {
		runScope(body);
		if (session.options.checkPaths) {
			checkPaths(body);
		}
	} catch (const ConstantLoopError&) {
		failConstantLoop(trace.lastMerge().getTag());
	}
	if (const auto marker = trace.operandThatIsUsedLater(); marker != 0) [[unlikely]] {
		failUseAfterOperand(marker, trace);
	}
	if (session.options.sourceLocations) {
		session.noteSourceStacks(trace);
	}
	trace.collapseRegionSeams();
	session.statistics.operations += trace.recs.size() - 1;
	session.emitFunction(index, function.getName(), trace, exported);
}

// ---- passes, phases and statistics -------------------------------------------------------------------------------

void NirTracer::resume() {
	staticVars_.clear();
	aliveVars_.reset();
	if (parent_ != nullptr) {
		activeDestructors_ = parent_->activeDestructors_;
	} else {
		activeDestructors_.clear();
	}
	paused_ = false;
	wayOut_ = nir::NONE;
	pausedSteps_ = 0;
	if (walk_.used()) [[unlikely]] {
		walk_.reset(); // its tags go with the arena of the compilation
	}
	syncAlive();
}

// The tag of an operation is the chain of return addresses from the operation to this function, so it includes the
// address in this function the body is called from; peeling the loop below would give the first pass another
// call site than the later ones.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("no-peel-loops")
#endif
void NirTracer::runScope(std::function<void()>& body) {
	auto& explorer = scope_->explorer;
	auto& trace = scope_->trace;
	auto& statistics = session_->statistics;
	const bool isFunction = parent_ == nullptr;
	scope_->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	unwindEnabled_ = session_->options.unwindPausedPasses;
	unwindThrown_ = false;
	uint64_t passes = 0;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
	while (explorer.startPass(trace.conds)) {
		++passes;
		++statistics.iterations;
		trace.setCurrentBlock(scope_->entryBlock);
		resume();
		if (isFunction) {
			timer_.start(passes > 1);
		}
		try {
			body();
		} catch (const LeaveBody&) {
			unwindThrown_ = false;
		}
		if (unwindThrown_) {
			// The body returned although the tracer threw: user code swallowed the signal (`catch (...)`). The pass is
			// paused (R3), and this scope does not throw at a merge again.
			unwindThrown_ = false;
			unwindEnabled_ = false;
			++statistics.unwindFallbacks;
		}
		if (isFunction) {
			timer_.stop(statistics);
		} else {
			traceScopeExit();
		}
		assert(staticVars_.empty() && "static variable stack not empty after tracing iteration");
	}
	session_->noteScope(passes, lastBranchTag_);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

void NirTracer::pauseAndUnwind() {
	pause();
	if (unwindEnabled_ && std::uncaught_exceptions() == 0) {
		// R4: the rest of the pass records nothing, so leave the body instead of running it out
		unwindThrown_ = true;
		++session_->statistics.unwoundPasses;
		throw LeaveBody {};
	}
}

bool NirTracer::pauseOnWayOut() {
	const auto block = scope_->trace.currentBlock();
	if (!unwindEnabled_) {
		if (!scope_->trace.findWay(block, scope_->exitBlock, FlatTrace::Goal::End)) {
			return false;
		}
		wayOut_ = block;
	}
	pauseAndUnwind();
	return true;
}

__attribute__((noinline)) TypedValueRef& NirTracer::followNoFurther(uint32_t operation) {
	if (operation == nir::NONE) {
		leaveRecording("an operation");
		return dummyRef_;
	}
	if (stopFollowing()) {
		return dummyRef_;
	}
	++session_->statistics.replayedOperations;
	result_ = scope_->trace.consumeOperation();
	return result_;
}

bool NirTracer::stopFollowing() {
	if (check_ != nullptr) {
		throw finishPass(); // a cycle without a branch
	}
	if (pauseOnWayOut()) {
		return true;
	}
	// twice the recording: a way that visits no operation twice, and one round of a cycle before it
	if (!scope_->explorer.extend(2 * scope_->trace.recs.size())) {
		throw finishPass(); // every path from here is recorded and none ends the body: a loop that never ends
	}
	return false;
}

bool NirTracer::pausedBranch() {
	if (wayOut_ != nir::NONE) {
		auto& trace = scope_->trace;
		const auto cond = trace.branchAhead(wayOut_, scope_->exitBlock);
		if (cond != nir::NONE && trace.conds[cond].leadsOut) {
			const bool direction = trace.conds[cond].wayOut;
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

void NirTracer::countPaused() {
	constexpr uint32_t MAX_PAUSED_STEPS = 1u << 20;
	if (++pausedSteps_ == MAX_PAUSED_STEPS) {
		endPausedPass();
	}
}

void NirTracer::endPausedPass() {
	fail("NAUT-T007", "path leaves its recording",
	     "the traced function did something else than what was recorded for the same path, and then "
	     "did not end",
	     "track C++ state that a traced branch or a loop changes with a static_val, or keep it in a val", nullptr,
	     lastBranchTag_);
}

__attribute__((noinline)) void NirTracer::constantDiffers(uint32_t operation, bool isSecond) {
	const auto op = static_cast<NOp>(scope_->trace.recs[operation].op);
	// a conversion before the operation: its operand is not the one compared
	if (op != NOp::Cast && op != NOp::PtrConst && !(op == NOp::Var && isSecond)) {
		leaveRecording("an operation on another constant");
	}
}

void NirTracer::leaveRecording(const char* what) {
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

LeaveBody NirTracer::finishPass() {
	pause();
	// unlike the unwinding of a merged pass this does not depend on an option: the code after an exit must not run
	unwindThrown_ = true;
	return {};
}

Snapshot NirTracer::recordSnapshot() {
	if (isExplicit()) [[unlikely]] {
		if (scope_->trace.nextId() <= session_->untaggedEnd) [[likely]] {
			return {};
		}
		return operationWithoutSnapshot();
	}
	++session_->statistics.snapshots;
	return {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_) ^ aliveVars_.hash()};
}

__attribute__((noinline)) Snapshot NirTracer::operationWithoutSnapshot() {
	// So many operations that there may be a native loop without an end, which has no construct that would notice. An
	// operation that repeats is in it: nothing merges here.
	const Snapshot key {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_) ^ aliveVars_.hash()};
	if (scope_->trace.tags.find(key) != nir::NONE) {
		failConstantLoop(key.getTag());
	}
	return key;
}

__attribute__((noinline)) Snapshot NirTracer::constructSnapshot() {
	++session_->statistics.snapshots;
	// Nothing merges, so the condition that is alive here is a new value in every iteration of a native loop: with the
	// alive values the key would never repeat.
	const Snapshot key {scope_->tagRecorder.createTag(), hashStaticVector(staticVars_)};
	if (scope_->trace.tags.find(key) != nir::NONE) {
		failImplicitLoop(key.getTag());
	}
	return key;
}

void NirTracer::checkOperands(uint32_t operation, uint32_t operands) {
	const auto& recorded = scope_->trace.meta[operation];
	if (recorded.operands == operands || recorded.operands == 0 || operands == 0 || !session_->options.checkOperands) {
		return;
	}
	fail("NAUT-T006", "operands differ per path",
	     "two paths reach the same operation with different operands, and the trace has room for those of "
	     "one of them only",
	     "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or "
	     "a reference to it as an operand; do not let a traced branch change plain C++ state");
}

// ---- native branches ---------------------------------------------------------------------------------------------

__attribute__((noinline)) bool NirTracer::needsBranchSnapshot() {
	auto& trace = scope_->trace;
	const auto mode = scope_->explorer.mode();
	return mode == PathExplorer::Mode::Record || (mode == PathExplorer::Mode::Continue && trace.atBranch() &&
	                                              !trace.conds[trace.currentRecord().c].falseExplored);
}

__attribute__((noinline)) Snapshot NirTracer::branchSnapshot(bool needed) {
	return needed ? recordSnapshot() : Snapshot();
}

std::optional<bool> NirTracer::followBranch(const Snapshot& tag) {
	auto& trace = scope_->trace;
	auto& explorer = scope_->explorer;
	++session_->statistics.replayedOperations;
	if (explorer.mode() == PathExplorer::Mode::Continue) {
		return followBranchAfterMerge(tag);
	}
	const auto& branch = trace.currentRecord();
	assert(branch.op == static_cast<uint16_t>(NOp::CondBr));
	const bool direction = explorer.replay(trace.conds, branch.c);
	if (explorer.mode() == PathExplorer::Mode::Record) {
		enterPhase(Phase::Record);
	}
	return direction;
}

std::optional<bool> NirTracer::followBranchAfterMerge(const Snapshot& tag) {
	auto& trace = scope_->trace;
	if (!trace.atBranch()) {
		leaveRecording("a branch");
		return std::nullopt;
	}
	const auto cond = trace.currentRecord().c;
	if (trace.conds[cond].falseExplored) {
		const auto direction = scope_->explorer.pass(trace.conds, cond);
		return direction ? direction : followBranchAgain(cond);
	}
	// The false side is recorded from here on, so the state has to be the one the branch was recorded in. It is after a
	// merge, unless host state that no static_val tracks sent the body another way since: without the check the branch
	// then waits for its replay.
	if (trace.tags.find(tag) != trace.currentRecordId()) {
		leaveRecording("a branch in another state");
		return std::nullopt;
	}
	const bool direction = scope_->explorer.flip(trace.conds, cond);
	enterPhase(Phase::Record);
	return direction;
}

std::optional<bool> NirTracer::followBranchAgain(uint32_t cond) {
	using Goal = FlatTrace::Goal;
	auto& trace = scope_->trace;
	const auto block = trace.currentBlock();
	const auto end = scope_->exitBlock;
	// An open branch ahead is worth going on for: it saves the pass that would replay the path to it. Otherwise the
	// pass is over and has to bring the body to its end.
	if (!scope_->explorer.seeksOpenBranch() || !trace.findWay(block, end, Goal::OpenBranch)) {
		if (session_->options.checkOperands && !unwindEnabled_ && trace.findWay(block, end, Goal::End)) {
			// It takes the way out like a paused pass, but still compares what it does on it. Each side that it did not
			// take yet comes first, so this ends.
			return trace.conds[cond].wayOut != 0;
		}
		if (pauseOnWayOut()) {
			return std::nullopt;
		}
		if (!trace.findWay(block, end, Goal::Any)) {
			throw finishPass(); // every path from here is recorded and none ends the body: a loop that never ends
		}
	}
	scope_->explorer.setRoute(trace.way);
	return scope_->explorer.pass(trace.conds, cond);
}

bool NirTracer::traceBool(TypedValueRef value, double probability) {
	if (paused_) {
		++session_->statistics.pausedOperations;
		return pausedBranch();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkedBranch(value);
	}
	if (session_->controlFlow != ControlFlow::Implicit) [[unlikely]] {
		enterImplicit();
	}
	auto& trace = scope_->trace;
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
		scope_->explorer.recorded(trace.conds, condIndex);
		trace.setCurrentBlock(trueBlock);
		return true;
	}
	// a merge with a recorded branch, whose directions the pass may still flip, or a branch of the followed path
	if (recording && !continueAfterMerge()) {
		return pausedBranch();
	}
	if (scope_->explorer.mode() == PathExplorer::Mode::Continue && trace.atBranch()) {
		checkOperands(trace.currentRecordId(), operandsOf(JMP, value));
	}
	const auto direction = followBranch(tag);
	if (!direction) {
		return pausedBranch();
	}
	const auto& branch = trace.currentRecord();
	trace.setCurrentBlock(*direction ? branch.b : trace.conds[branch.c].falseBlock);
	return *direction;
}

} // namespace nautilus::tracing::nirtrace
