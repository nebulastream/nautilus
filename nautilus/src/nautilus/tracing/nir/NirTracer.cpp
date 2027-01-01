#include "nautilus/tracing/nir/NirTracerParts.hpp"
#include <cstdlib>
#include <string_view>

namespace nautilus::tracing::nirtrace {

// Thread-local tracer object.
static thread_local NirTracer nirTracer;

// ---- construction and the session -------------------------------------------------------------------------------

NirTracer::NirTracer() = default;
NirTracer::~NirTracer() = default;

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
                                common::Arena& arena) {
	return nirTracer.traceSession(functions, options, arena);
}

NirTraceResult NirTracer::traceSession(std::list<compiler::CompilableFunction>& functions,
                                       const engine::Options& options, common::Arena& arena) {
	log::debug("Initialize NIR tracing");
	sessionState_ = std::make_unique<SessionState>();
	arena_ = &arena;
	auto& session = *sessionState_;
	session_ = this;
	parent_ = nullptr;
	stats_ = {};
	// the functions of the list get their indices up front, the entry first; the others are numbered as they are met
	for (const auto& f : functions) {
		session.indexOf(f.getName());
	}
	session.debugInfo = options.getOptionOrDefault("debug", false) || options.getOptionOrDefault("perf", false) ||
	                    options.getOptionOrDefault("perf.sample", false);
	session.sourceLocations = recordSources_ = options.getOptionOrDefault("tracing.sourceLocations", false);
	operationTags_.clear();
	// the names of the native addresses (07 §3): an engine without a namer and without `engine.pointers.buildId` leaves
	// every pointer entry process-local and pays nothing here
	const auto& symbols = options.symbolEnvironment();
	if (symbols && symbols->namer()) {
		session.namer = &symbols->namer();
	}
	session.buildId = session.namer != nullptr || options.getOptionOrDefault("engine.pointers.buildId", false);
	session.runtimeBindings = &options.getRuntimeBindings();
	setActiveTracer(this);
	syncAlive();
	ActiveTracerGuard activeTracerGuard;
	// engine.checkDeclarations: declared callees are traced through the checking thunks of DeclarationChecks.hpp
	struct DeclarationChecksGuard {
		explicit DeclarationChecksGuard(bool active) {
			compiler::setDeclarationChecksActive(active);
		}
		~DeclarationChecksGuard() {
			compiler::setDeclarationChecksActive(false);
		}
	} declarationChecksGuard(options.getOptionOrDefault("engine.checkDeclarations", false));
	setFoldStaticConstants(options.getOptionOrDefault("engine.foldStaticConstants", true));
	unwindPaused_ = options.getOptionOrDefault("tracing.unwindPausedPasses", false);
	continueAfterMerge_ = options.getOptionOrDefault("tracing.continueAfterMerge", true);
	recordCopySites_ = options.getOptionOrDefault("dump.copySites", false);
	copyTags_.clear();
	checkOperands_ = options.getOptionOrDefault("tracing.checkOperands", true);
	// the tests switch it on for every function, whose options may not mention it
	static const bool checkByDefault = [] {
		const char* value = std::getenv("NAUTILUS_CHECK_PATHS");
		return value != nullptr && std::string_view(value) == "1";
	}();
	checkPaths_ = checkOperands_ && options.getOptionOrDefault("tracing.checkPaths", checkByDefault);
	shortCircuit_ = options.getOptionOrDefault("tracing.shortCircuit", false);
	requireExplicit_ = options.getOptionOrDefault("tracing.requireExplicitControlFlow", false);
	forceRestarts_ = options.getOptionOrDefault("tracing.forceConstructRestarts", false);
	loops_.clear();
	diagnosticsMode_ = diagnosticsMode(options);
	hotTag_ = lastBranchTag_ = lastTag_ = nullptr;
	hotFile_.clear();
	hotLine_ = 0;
	maxPasses_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.maxPasses", 256));
	maxReplayed_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.replayedOperations", 100000));

	// Every function the caller registered is an export of the module (13 §4.5), not only the first: a saved image
	// keeps exactly its exports and what they reach. The functions traced on demand are internal.
	// They have the first indices.
	const auto rootCount = session.functionIndex.size();
	std::vector<std::vector<TagAddress>> copySites;
	auto nextRoot = functions.begin();
	std::list<compiler::CompilableFunction> taken; // the function being traced, if it was met while tracing
	while (nextRoot != functions.end() || !session.functionsToTrace.empty()) {
		const bool isRoot = nextRoot != functions.end();
		if (!isRoot) {
			taken.clear();
			taken.splice(taken.begin(), session.functionsToTrace, session.functionsToTrace.begin());
		}
		const auto& currentFunction = isRoot ? *nextRoot++ : taken.front();
		const auto index = session.indexOf(currentFunction.getName());
		if (session.functionStates[index].traced) {
			log::debug("Function '{}' already traced, skipping.", currentFunction.getName());
			continue;
		}
		session.functionStates[index].traced = true;
		const bool exported = index < rootCount;
		session.currentFunctionName = currentFunction.getName();
		session.currentFunctionLocation = currentFunction.getLocation();
		auto wrapperFunc = currentFunction.getFunction();

		static thread_local FlatTrace flatTrace(session.module);
		auto& trace = flatTrace;
		trace.reset(session.module);
		TagRecorder tr(arena, ++lastRecorder_);
		// kept by the thread: its tables survive from one function to the next
		static thread_local PathExplorer explorer;
		explorer.reset(continueAfterMerge_, checkOperands_);
		state.emplace(TraceScope {tr, trace, explorer, options});

		if (regionState_) {
			regionState_->tagRecorders.clear();
		}
		entryBlock_ = 0;
		parent_ = nullptr;
		kind_ = ScopeKind::Function;
		// without implicit branches no scope runs again, so none needs snapshots
		optimistic_ = requireExplicit_;
		loops_.clear();
		try {
			runScope(wrapperFunc);
			if (checkPaths_) {
				checkPaths(wrapperFunc);
			}
		} catch (const ConstantLoopError&) {
			state.reset();
			failConstantLoop(trace.lastMerge().getTag());
		}

		state.reset();
		if (hotTag_ != nullptr &&
		    (stats_.maxScopeIterations >= maxPasses_ || stats_.replayedOperations >= maxReplayed_)) {
			// the tags are in the arena of this iteration, which they do not outlive
			auto located = makeDiagnostic("", "", "", "", nullptr, hotTag_);
			hotFile_ = located.file;
			hotLine_ = located.line;
			hotTag_ = nullptr;
		}
		// the same holds for the tags of the copies
		for (const Tag* tag : copyTags_) {
			copySites.push_back(addressesOf(tag));
		}
		copyTags_.clear();
		if (recordSources_) {
			session.noteSourceStacks(trace, operationTags_);
			operationTags_.clear();
		}
		if (const auto marker = trace.operandThatIsUsedLater(); marker != 0) [[unlikely]] {
			failUseAfterOperand(marker, trace);
		}
		trace.collapseRegionSeams();
		stats_.operations += trace.recs.size() - 1;
		session.emitFunction(index, currentFunction.getName(), trace, exported);
	}
	session.finish();
	NirTraceResult result {
	    std::move(session.module), stats_, {}, std::move(copySites), std::move(session.sourceStacks)};
	{
		const auto maxPasses = maxPasses_;
		const auto maxReplayed = maxReplayed_;
		if (stats_.maxScopeIterations >= maxPasses) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T002", "path explosion",
			    "a scope of the traced code ran " + std::to_string(stats_.maxScopeIterations) +
			        " passes, one per explored path",
			    "wrap independent branches in region(), write them with If/While/For (nautilus/control_flow.hpp), or "
			    "use select",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		const double passTime = stats_.firstRunMs + stats_.rerunMs;
		if (stats_.replayedOperations >= maxReplayed && passTime > 0 && stats_.rerunMs / passTime > 0.5) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T003", "replay share",
			    "re-runs replayed " + std::to_string(stats_.replayedOperations) + " operations and took " +
			        std::to_string(static_cast<int>(100 * stats_.rerunMs / passTime)) + "% of the tracing time",
			    "bound the replay with region(), or write the control flow with If/While/For "
			    "(nautilus/control_flow.hpp)",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		for (const auto& diagnostic : result.diagnostics) {
			reportDiagnostic(diagnostic, diagnosticsMode_);
		}
	}
	sessionState_.reset();
	return result;
}

// ---- passes, phases and statistics -------------------------------------------------------------------------------

void NirTracer::resume() {
	staticVars.clear();
	aliveVars.reset();
	if (parent_ != nullptr) {
		activeDestructors = parent_->activeDestructors;
	} else {
		activeDestructors.clear();
	}
	paused_ = false;
	wayOut_ = nir::NONE;
	pausedSteps_ = 0;
	if (walk_.used()) [[unlikely]] {
		walk_.reset(); // its tags go with the arena of the compilation
	}
	syncAlive();
}

void NirTracer::beginPass(bool rerun) {
	rerunPass_ = rerun;
	phase_ = rerun ? Phase::Follow : Phase::Record;
	phaseStart_ = passStart_ = std::chrono::steady_clock::now();
}

void NirTracer::accountPhase(std::chrono::steady_clock::time_point now) {
	if (!rerunPass_) {
		return;
	}
	const double ms = std::chrono::duration<double, std::milli>(now - phaseStart_).count();
	auto& stats = session_->stats_;
	switch (phase_) {
	case Phase::Follow:
		stats.rerunFollowMs += ms;
		break;
	case Phase::Record:
		stats.rerunRecordMs += ms;
		break;
	case Phase::Paused:
		stats.rerunPausedMs += ms;
		break;
	case Phase::None:
		break;
	}
}

void NirTracer::enterPhase(Phase phase) {
	if (phase_ == Phase::None || phase_ == phase) {
		return;
	}
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	phase_ = phase;
	phaseStart_ = now;
}

void NirTracer::endPass() {
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	const double ms = std::chrono::duration<double, std::milli>(now - passStart_).count();
	(rerunPass_ ? session_->stats_.rerunMs : session_->stats_.firstRunMs) += ms;
	phase_ = Phase::None;
}

// The tag of an operation is the chain of return addresses from the operation to this function, so it includes the
// address in this function the body is called from; peeling the loop below would give the first pass another
// call site than the later ones.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("no-peel-loops")
#endif
void NirTracer::runScope(std::function<void()>& body) {
	auto& explorer = state->explorer;
	state->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	auto traceIteration = 0;
	unwindEnabled_ = session_->unwindPaused_;
	unwindThrown_ = false;
	restart_ = false;
	if (optimistic_ && !session_->requireExplicit_) {
		checkpoint_ = state->trace.checkpoint(entryBlock_);
	}
	untaggedEnd_ = (checkpoint_ ? checkpoint_->records : 0) + MAX_UNTAGGED;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
	while (explorer.startPass(state->trace.conds)) {
		traceIteration = traceIteration + 1;
		state->trace.setCurrentBlock(entryBlock_);
		resume();
		++session_->stats_.iterations;
		if (parent_ == nullptr) {
			beginPass(traceIteration > 1);
		}
		try {
			body();
		} catch (const PausedPass&) {
			// the pass was finished by a merge and unwound (R4); this scope's pass ends here
			unwindThrown_ = false;
		}
		if (unwindThrown_) {
			// the body returned although the pass was unwound: user code swallowed the signal (`catch (...)`). The pass
			// is paused as before (R3) and this scope does not throw again.
			unwindThrown_ = false;
			unwindEnabled_ = false;
			++session_->stats_.unwindFallbacks;
		}
		if (parent_ == nullptr) {
			endPass();
		}
		if (checkpoint_ && session_->forceRestarts_) {
			restart_ = true; // the test mode: every optimistic scope starts over once, to exercise the rollback
		}
		if (restart_) {
			restartScope();
			traceIteration = 0;
			continue;
		}
		if (parent_ != nullptr) {
			traceScopeExit();
		}
		assert(staticVars.empty() && "static variable stack not empty after tracing iteration");
	}
	if (checkpoint_) {
		state->trace.release(*checkpoint_);
		checkpoint_.reset();
	}
	optimistic_ = false;
	++session_->stats_.scopes;
	if (static_cast<uint64_t>(traceIteration) > session_->stats_.maxScopeIterations) {
		session_->hotTag_ = lastBranchTag_;
	}
	session_->stats_.maxScopeIterations = std::max<uint64_t>(session_->stats_.maxScopeIterations, traceIteration);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

void NirTracer::pauseAndUnwind() {
	pause();
	if (unwindEnabled_ && std::uncaught_exceptions() == 0) {
		// R4: the rest of the pass records nothing, so leave the body instead of running it out
		unwindThrown_ = true;
		++session_->stats_.unwoundPasses;
		throw PausedPass {};
	}
}

uint32_t NirTracer::endBlock() const {
	if (parent_ == nullptr) {
		return nir::NONE;
	}
	return kind_ == ScopeKind::LoopHeader ? session_->loops_.back().bodyBlock : regionState_->exitBlock;
}

bool NirTracer::pauseOnWayOut() {
	const auto block = state->trace.currentBlock();
	if (!unwindEnabled_) {
		if (!state->trace.findWay(block, endBlock(), FlatTrace::Goal::End)) {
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
	++session_->stats_.replayedOperations;
	result_ = state->trace.consumeOperation();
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
	if (!state->explorer.extend(2 * state->trace.recs.size())) {
		leaveEndlessLoop();
	}
	return false;
}

void NirTracer::leaveEndlessLoop() {
	throw finishPass();
}

bool NirTracer::pausedBranch() {
	if (wayOut_ != nir::NONE) {
		auto& trace = state->trace;
		const auto cond = trace.branchAhead(wayOut_, endBlock());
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
	return walk_.next({state->tagRecorder.createTag(), hashStaticVector(staticVars)});
}

void NirTracer::countPaused() {
	constexpr uint32_t MAX_PAUSED_STEPS = 1u << 20;
	if (++pausedSteps_ == MAX_PAUSED_STEPS) {
		endPausedPass();
	}
}

void NirTracer::endPausedPass() {
	if (restart_) {
		leaveEndlessLoop(); // the next pass of the scope records the loop
	}
	fail(makeDiagnostic("NAUT-T007", "path leaves its recording",
	                    "the traced function did something else than what was recorded for the same path, and then "
	                    "did not end",
	                    "track C++ state that a traced branch or a loop changes with a static_val, or keep it in a val",
	                    nullptr, lastBranchTag_));
}

__attribute__((noinline)) void NirTracer::constantDiffers(uint32_t operation, bool isSecond) {
	const auto op = static_cast<NOp>(state->trace.recs[operation].op);
	// a conversion before the operation: its operand is not the one compared
	if (op != NOp::Cast && op != NOp::PtrConst && !(op == NOp::Var && isSecond)) {
		leaveRecording("an operation on another constant");
	}
}

void NirTracer::leaveRecording(const char* what) {
	if (session_->checkOperands_) {
		fail(makeDiagnostic(
		    "NAUT-T007", "path leaves its recording",
		    std::string("two paths reached the same operation in the same state and merged, but this one "
		                "goes on with ") +
		        what +
		        " where the other one recorded something else, so the compiled code would do what the "
		        "other one did; plain C++ state that the trace does not see differs between them (a "
		        "bool, a counter, a container, ...)",
		    "keep the state in a val or a static_val, or read it before the next traced operation", nullptr,
		    state->tagRecorder.createTag()));
	}
	// without the check the pass ends here, as it would have at the merge
	pauseAndUnwind();
}

PausedPass NirTracer::finishPass() {
	pause();
	// unlike the unwinding of a merged pass this does not depend on an option: the code after an exit must not run
	unwindThrown_ = true;
	return {};
}

Snapshot NirTracer::recordSnapshot(bool force) {
	if (optimistic_) [[unlikely]] {
		if (!force && state->trace.nextId() <= untaggedEnd_) [[likely]] {
			return {};
		}
		return force ? constructSnapshot() : operationWithoutSnapshot();
	}
	++session_->stats_.snapshots;
	if (session_->requireExplicit_) {
		// the key of a construct, see `rejectImplicitLoop`. Nothing merges, so the condition that is alive here is a
		// new value in every iteration of a native loop: with the alive values the key would never repeat
		return {state->tagRecorder.createTag(), hashStaticVector(staticVars)};
	}
	return {state->tagRecorder.createTag(), hashStaticVector(staticVars) ^ aliveVars.hash()};
}

__attribute__((noinline)) Snapshot NirTracer::operationWithoutSnapshot() {
	if (checkpoint_) {
		recordAgainWithTags(); // a loop without a construct, which nothing else would notice
	}
	if (session_->requireExplicit_) {
		// The same loop where nothing is recorded again. An operation that repeats is in it: nothing merges here.
		const Snapshot key {state->tagRecorder.createTag(), hashStaticVector(staticVars) ^ aliveVars.hash()};
		if (state->trace.tags.find(key) != nir::NONE) {
			failConstantLoop(key.getTag());
		}
		return key;
	}
	return {};
}

__attribute__((noinline)) Snapshot NirTracer::constructSnapshot() {
	++session_->stats_.snapshots;
	// The values are no part of the key: without tags, each round of a native loop makes new ones. The same construct
	// in the same static state is such a loop, which only a recording with tags can close.
	const Snapshot key {state->tagRecorder.createTag(), hashStaticVector(staticVars)};
	if (checkpoint_ && state->trace.tags.find(key) != nir::NONE) {
		recordAgainWithTags();
	}
	return key;
}

void NirTracer::recordAgainWithTags() {
	restart_ = true;
	throw finishPass();
}

void NirTracer::checkOperands(uint32_t operation, uint32_t operands) {
	const auto& recorded = state->trace.meta[operation];
	if (recorded.operands == operands || recorded.operands == 0 || operands == 0 || !session_->checkOperands_) {
		return;
	}
	fail(makeDiagnostic(
	    "NAUT-T006", "operands differ per path",
	    "two paths reach the same operation with different operands, and the trace has room for those of "
	    "one of them only",
	    "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or "
	    "a reference to it as an operand; do not let a traced branch change plain C++ state"));
}

// ---- recording ---------------------------------------------------------------------------------------------------

nir::Ref NirTracer::emitConversion(const TypedValueRef& source, Type target) {
	auto from = typeInfo(source.type);
	auto to = typeInfo(target);
	const nir::Ref value = source.ref;
	enum : uint8_t { Sext, Zext, Trunc, SiToFp, UiToFp, FpToSi, FpToUi, FpExt, FpTrunc, Bitcast, PtrToInt, IntToPtr };
	auto isInt = [](TypeId t) {
		return nir::isInteger(t);
	};
	auto width = [](TypeId t) {
		return nir::sizeOf(t);
	};
	auto& module = state->trace.module();
	if (from.id == to.id) {
		// the same representation (int32 <-> uint32, ptr <-> ptr): a new variable with the same value
		return emit(NOp::Var, to.id, 0, value);
	}
	if (from.id == TypeId::Bool && isInt(to.id)) {
		return emitCast(value, Zext, to.id);
	}
	if ((isInt(from.id) || from.isFloat) && to.id == TypeId::Bool) {
		// C++ converts to bool by comparing with zero (a NaN is true); truncation to bool is not a NIR cast
		auto zero = module.consts.intern(from.id, nir::Provenance::Literal, 0);
		return emit(NOp::Cmp, TypeId::Bool, 1 /* ne */, value, zero);
	}
	if (from.id == TypeId::Bool && to.isFloat) {
		return emitCast(emitCast(value, Zext, TypeId::I32), UiToFp, to.id);
	}
	if (isInt(from.id) && isInt(to.id)) {
		if (width(to.id) > width(from.id)) {
			return emitCast(value, from.isSigned ? Sext : Zext, to.id);
		}
		return emitCast(value, Trunc, to.id);
	}
	if (isInt(from.id) && to.isFloat) {
		return emitCast(value, from.isSigned ? SiToFp : UiToFp, to.id);
	}
	if (from.isFloat && isInt(to.id)) {
		return emitCast(value, to.isSigned ? FpToSi : FpToUi, to.id);
	}
	if (from.id == TypeId::F32 && to.id == TypeId::F64) {
		return emitCast(value, FpExt, to.id);
	}
	if (from.id == TypeId::F64 && to.id == TypeId::F32) {
		return emitCast(value, FpTrunc, to.id);
	}
	if (from.id == TypeId::Ptr && isInt(to.id)) {
		auto asInt = emitCast(value, PtrToInt, TypeId::I64);
		return to.id == TypeId::I64 ? asInt : emitCast(asInt, Trunc, to.id);
	}
	if (from.id == TypeId::Ptr && to.isFloat) {
		return emitCast(emitCast(value, PtrToInt, TypeId::I64), UiToFp, to.id);
	}
	if (isInt(from.id) && to.id == TypeId::Ptr) {
		auto wide = from.id == TypeId::I64 ? value : emitCast(value, from.isSigned ? Sext : Zext, TypeId::I64);
		return emitCast(wide, IntToPtr, TypeId::Ptr);
	}
	throw RuntimeException(
	    fmt::format("NIR trace: no NIR cast from {} to {}", toString(source.type), toString(target)));
}

namespace {
nir::Inst instruction(NOp op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
	return {static_cast<uint16_t>(op), static_cast<uint8_t>(type), 0, a, b, c};
}
} // namespace

TypedValueRef& NirTracer::record(const Snapshot& tag, const nir::Inst& inst, Type type, uint32_t operands) {
	const auto id = state->trace.recordOperation(inst, tag, type, operands);
	noteSource(id);
	result_ = TypedValueRef(type == Type::v ? 0 : id, type);
	return result_;
}

// ---- the traced operations ---------------------------------------------------------------------------------------

TypedValueRef& NirTracer::registerFunctionArgument(Type type, size_t index) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body has no arguments of its own.");
	}
	auto& trace = state->trace;
	if (trace.parameters.size() <= index) {
		trace.parameters.resize(index + 1, 0);
	}
	if (trace.parameters[index] == 0) {
		nir::Inst inst {};
		inst.op = static_cast<uint16_t>(NOp::BlockArg);
		inst.type = static_cast<uint8_t>(typeInfo(type).id);
		inst.a = static_cast<uint32_t>(index);
		const auto id = trace.addParameter(inst, type);
		trace.parameters[index] = id;
	}
	result_ = TypedValueRef(trace.parameters[index], type);
	return result_;
}

TypedValueRef& NirTracer::traceConstant(Type type, const ConstantLiteral& value) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (isFollowing()) {
		if (state->explorer.mode() == PathExplorer::Mode::Continue && session_->checkOperands_) {
			const auto ahead = state->trace.operationAhead();
			if (ahead != nir::NONE && typeInfo(type).id != TypeId::Ptr) {
				// The first path that gets here declares a variable with its constant, and another one assigns its own
				// to it (`existing` below).
				const bool assigns = state->trace.recs[ahead].op == static_cast<uint16_t>(NOp::Assign);
				compareConstant(ahead, assigns, {literalBits(value), type});
			}
		}
		return follow();
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	auto& module = trace.module();
	const auto existing = trace.tags.find(tag);
	const auto first = trace.nextId();
	const auto info = typeInfo(type);

	nir::Ref created;
	if (info.id == TypeId::Ptr) {
		// a traced pointer is never a constant: it is a ptr.const of a pointers entry (01 §6)
		auto address = std::get<void*>(value);
		if (address == nullptr) {
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, nir::NONE);
		} else {
			const auto entry = pointerEntry(nir::PointerKind::TracedAddress, address,
			                                static_cast<uint8_t>(nir::Provenance::RawProcessValue));
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, entry);
		}
		if (existing != nir::NONE) {
			// the same call site reached on another path: a write onto the variable the first visit made (#95)
			const auto original = TypedValueRef(trace.meta[existing].result, type);
			emit(NOp::Assign, TypeId::Void, 0, original.ref, created);
			return finish(first, tag, original);
		}
		return finish(first, tag, created, type);
	}
	const auto constant = module.consts.intern(info.id, nir::Provenance::Literal, literalBits(value));
	if (existing != nir::NONE) {
		const auto original = TypedValueRef(trace.meta[existing].result, type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, constant);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, info.id, constant), type);
}

TypedValueRef NirTracer::constantOperand(Type type, uint64_t bits) {
	if (paused_ || isFollowing()) {
		// Some constant: the operation is recorded already. After a merge it compares the constant with the recorded
		// one
		// (`follow`), by the slot that the reference names.
		const uint32_t slot = constantSlot_ ^= 1;
		followedConstants_[slot] = {bits, type};
		return {nir::makeConstRef(slot), type};
	}
	return recordedConstant(type, bits);
}

// Out of line, so that a pass that follows the recording saves no registers for it.
__attribute__((noinline)) TypedValueRef NirTracer::recordedConstant(Type type, uint64_t bits) {
	return {state->trace.module().consts.intern(typeInfo(type).id, nir::Provenance::Literal, bits), type};
}

TypedValueRef& NirTracer::traceAlloca(size_t size, size_t align) {
	return traceOperation([&] { return mixOperand(mixOperand(static_cast<uint32_t>(NOp::Alloca), size), align); },
	                      [&, size, align](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      const auto first = trace.nextId();
		                      const auto index = static_cast<uint32_t>(trace.allocas.size());
		                      trace.allocas.push_back({static_cast<uint32_t>(size), static_cast<uint32_t>(align)});
		                      const auto id = emit(NOp::Alloca, TypeId::Ptr, 0, index);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceCopy(TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const bool explicitCopy = std::exchange(nextCopyExplicit_, false);
	if (isFollowing()) {
		return follow([&] { return operandsOf(ASSIGN, ref); });
	}
	++(explicitCopy ? session_->stats_.copiesExplicit : session_->stats_.copiesConstruct);
	if (session_->recordCopySites_) [[unlikely]] {
		session_->copyTags_.push_back(state->tagRecorder.createTag());
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	if (const auto existing = trace.tags.find(tag); existing != nir::NONE) {
		const auto first = trace.nextId();
		// This copy's call site was already reached by a different path (the other arm of a native `c ? a : b`): the
		// source differs per path, so this is no control-flow merge. It writes the new source onto the variable of the
		// first visit (#95), and the value of the copy stays that variable.
		const auto original = TypedValueRef(trace.meta[existing].result, ref.type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, ref.ref);
		trace.meta[first].operands = operandsOf(ASSIGN, ref);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type, operandsOf(ASSIGN, ref));
}

namespace {

/// How a binary operation of the tracing interface is written in NIR.
struct BinaryOperation {
	enum Kind : uint8_t {
		Special, ///< see `specialBinaryInst`
		Result,  ///< one instruction of the result type
		Fixed,   ///< one instruction of the type `type`
	};
	NOp op = NOp::Add;
	Kind kind = Special;
	TypeId type = TypeId::Void;
	uint8_t flags = 0;
};

constexpr auto binaryOperations = [] {
	std::array<BinaryOperation, static_cast<size_t>(FUNC_ADDR) + 1> table {};
	table[ADD] = {NOp::Add, BinaryOperation::Result};
	table[SUB] = {NOp::Sub, BinaryOperation::Result};
	table[MUL] = {NOp::Mul, BinaryOperation::Result};
	table[LSH] = {NOp::Shl, BinaryOperation::Result};
	table[RSH] = {NOp::Shr, BinaryOperation::Special};
	table[DIV] = {NOp::Div, BinaryOperation::Special};
	table[MOD] = {NOp::Rem, BinaryOperation::Special};
	table[BAND] = {NOp::BAnd, BinaryOperation::Special};
	table[BOR] = {NOp::BOr, BinaryOperation::Special};
	table[BXOR] = {NOp::BXor, BinaryOperation::Special};
	// the flags of a comparison are its predicate
	table[EQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 0};
	table[NEQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 1};
	table[LT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 2};
	table[LTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 3};
	table[GT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 4};
	table[GTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 5};
	table[AND] = {NOp::And, BinaryOperation::Fixed, TypeId::Bool};
	table[OR] = {NOp::Or, BinaryOperation::Fixed, TypeId::Bool};
	table[STORE] = {NOp::Store, BinaryOperation::Fixed, TypeId::Void};
	return table;
}();

} // namespace

inline nir::Inst NirTracer::binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto type = operation.kind == BinaryOperation::Fixed ? operation.type : typeInfo(resultType).id;
	if (operation.kind == BinaryOperation::Special || type == TypeId::Ptr) [[unlikely]] {
		return specialBinaryInst(op, resultType, left, right);
	}
	return {static_cast<uint16_t>(operation.op), static_cast<uint8_t>(type), operation.flags, left.ref, right.ref, 0};
}

nir::Inst NirTracer::specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto result = typeInfo(resultType);
	nir::Inst inst {
	    static_cast<uint16_t>(operation.op), static_cast<uint8_t>(result.id), operation.flags, left.ref, right.ref, 0};
	switch (op) {
	case LT:
	case LTE:
	case GT:
	case GTE: {
		inst.type = static_cast<uint8_t>(TypeId::Bool);
		const auto operand = typeInfo(left.type);
		inst.flags |= nir::isInteger(operand.id) && !operand.isSigned ? 8 : 0; // an order of unsigned values
		break;
	}
	case ADD:
	case SUB:
		// pointer arithmetic takes a 64-bit byte offset
		if (result.id == TypeId::Ptr) {
			if (const auto offset = typeInfo(right.type); offset.id != TypeId::I64) {
				inst.b = emitCast(right.ref, offset.isSigned ? 0 : 1, TypeId::I64);
			}
		}
		break;
	case RSH:
		inst.flags = result.isSigned ? 0 : 1; // 1: logical
		break;
	case DIV:
	case MOD:
		if (!result.isFloat) {
			// an integer division is checked until the conversion proves its divisor safe: it carries the cleanup list
			// of the destructors that are live here (13 §5.10)
			inst.flags = static_cast<uint8_t>((result.isSigned ? 0 : 1) | 2);
			inst.c = cleanupList();
		}
		break;
	case BAND:
	case BOR:
	case BXOR:
		// val<bool>'s `&`, `|` and `^` combine two values of a 0/1 domain: NIR has no bitwise operation on `bool`
		if (resultType == Type::b) {
			inst.op = static_cast<uint16_t>(op == BAND ? NOp::And : op == BOR ? NOp::Or : NOp::Cmp);
			inst.flags = op == BXOR ? 1 /* ne */ : 0;
		}
		break;
	default:
		if (operation.kind == BinaryOperation::Special) {
			throw RuntimeException(fmt::format("NIR trace: {} is not a binary operation", toString(op)));
		}
		break;
	}
	return inst;
}

TypedValueRef& NirTracer::traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const OperandConstants constants {nir::isConstRef(left.ref) ? left.ref : nir::NONE,
	                                  nir::isConstRef(right.ref) ? right.ref : nir::NONE};
	return traceOperation(
	    [&]() __attribute__((always_inline)) {
		    // paths may have different constants, which their merge takes care of
		    return operandsOf(op, constants.a == nir::NONE ? left : TypedValueRef(nir::CONST_BIT, left.type),
		                      constants.b == nir::NONE ? right : TypedValueRef(nir::CONST_BIT, right.type));
	    },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    const auto inst = binaryInst(op, resultType, left, right);
		    const auto type = op == STORE ? Type::v : resultType;
		    if (state->trace.nextId() != first) [[unlikely]] {
			    return finish(first, tag, state->trace.append(inst), type); // a conversion and the operation
		    }
		    return record(tag, inst, type);
	    },
	    constants);
}

TypedValueRef& NirTracer::traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, input); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    nir::Ref id = 0;
		    switch (op) {
		    case NOT:
			    return record(tag, instruction(NOp::Not, TypeId::Bool, input.ref), resultType);
		    case NEGATE: {
			    auto t = typeInfo(resultType);
			    id = emit(t.isFloat ? NOp::FNeg : NOp::BNot, t.id, 0, input.ref);
			    break;
		    }
		    case CAST:
			    id = emitConversion(input, resultType);
			    break;
		    case LOAD:
			    return record(tag, instruction(NOp::Load, typeInfo(resultType).id, input.ref), resultType);
		    default:
			    throw RuntimeException(fmt::format("NIR trace: {} is not a unary operation", toString(op)));
		    }
		    return finish(first, tag, id, resultType);
	    });
}

void NirTracer::traceLoopAttributes(const LoopAttributes& attributes) {
	const auto word = attributes.word();
	if (word == 0) {
		return; // nothing said
	}
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	// An operation like any other: a path that reaches it again merges here, and a replay finds it where it was
	// recorded. Which loop it is in is the conversion's to say (13 §4.3.1).
	traceOperation([&] { return mixOperand(static_cast<uint32_t>(NOp::LoopAttributes), word); },
	               [&](Snapshot& tag) -> TypedValueRef& {
		               return record(tag, instruction(NOp::LoopAttributes, TypeId::Void, word), Type::v);
	               });
}

TypedValueRef& NirTracer::traceTernaryOp(Op op, Type resultType, TypedValueRef a, TypedValueRef b, TypedValueRef c) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, a, b, c); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    if (op != SELECT) {
			    throw RuntimeException(fmt::format("NIR trace: {} is not a ternary operation", toString(op)));
		    }
		    return record(tag, instruction(NOp::Select, typeInfo(resultType).id, a.ref, b.ref, c.ref), resultType);
	    });
}

void NirTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body returns void and cannot return from the enclosing "
		                       "function; assign to a val<T> captured by reference instead.");
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue) {
		if (check_ != nullptr) {
			checkReturn(ref);
		}
		// a pass that went on after a merge reached the end of the function; the recorded path has to end here too
		if (const auto ahead = state->trace.recordAhead();
		    ahead != nir::NONE && state->trace.recs[ahead].op != static_cast<uint16_t>(NOp::Ret)) {
			leaveRecording("the end of the function");
		}
		pause();
		return;
	}
	if (isFollowing()) {
		follow();
		return;
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	// the type of what is returned is kept on the record, for the signature
	trace.markOperation(first, &tag, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	noteSource(first);
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
}

void NirTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	const auto operands = [&] {
		return operandsOf(ASSIGN, target, source);
	};
	if (isFollowing()) {
		follow(operands);
		return;
	}
	++session_->stats_.copiesAssign;
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	// A tag match does not by itself prove this assignment re-enters a loop or an if/else merge: the same call-stack
	// shape can be reached while assigning a different target (two sibling arguments of one call, two slots of an
	// array assigned in one loop, #382). Only an assignment of the same target at the same tag is a re-entry.
	if (const auto existing = trace.tags.find(tag); existing != nir::NONE) {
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
	noteSource(trace.recordOperation(instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), tag, Type::v,
	                                 operands()));
}

bool NirTracer::traceBool(TypedValueRef value, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return pausedBranch();
	}
	if (check_ != nullptr) [[unlikely]] {
		return checkedBranch(value);
	}
	if (session_->requireExplicit_) [[unlikely]] {
		failImplicitBranch();
	}
	if (optimistic_) {
		// an implicit branch in a scope that records without snapshots: the scope starts over with them (01 §5.2)
		requestRestart();
		return pausedBranch();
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
		return pausedBranch();
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue && trace.atBranch()) {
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
			leaveRecording("a branch");
			return std::nullopt;
		}
		const auto cond = trace.currentRecord().c;
		if (trace.conds[cond].falseExplored) {
			if (!explorer.pass(trace.conds, cond, direction)) {
				// The pass took both sides. It goes on if an open branch is ahead, which saves the pass that would
				// replay the path to it, and is over otherwise.
				using Goal = FlatTrace::Goal;
				const auto block = trace.currentBlock();
				const bool toOpenBranch =
				    explorer.seeksOpenBranch() && trace.findWay(block, endBlock(), Goal::OpenBranch);
				if (!toOpenBranch && session_->checkOperands_ && !unwindEnabled_ &&
				    trace.findWay(block, endBlock(), Goal::End)) {
					// It takes the way out like a paused pass, but still compares what it does on it. Each side that it
					// did not take yet comes first, so this ends.
					return trace.conds[cond].wayOut != 0;
				}
				if (!toOpenBranch) {
					if (pauseOnWayOut()) {
						return std::nullopt;
					}
					if (!trace.findWay(block, endBlock(), Goal::Any)) {
						leaveEndlessLoop();
					}
				}
				explorer.setRoute(trace.way);
				explorer.pass(trace.conds, cond, direction);
			}
		} else {
			// The false side is recorded from here on, so the state has to be the one the branch was recorded in. It is
			// after a merge, unless host state that no static_val tracks sent the body another way since: without the
			// check the branch then waits for its replay.
			if (trace.tags.find(tag) != trace.currentRecordId()) {
				leaveRecording("a branch in another state");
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

TypedValueRef& NirTracer::traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                                     std::span<const uint32_t> immediates, uint8_t flags) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().op(opcode);
	if (info == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: extension operation {} is not registered", opcode));
	}
	// the type of the `val` that receives the result
	const bool extensionResult = nir::isExtension(static_cast<TypeId>(resultType));
	if (extensionResult && ext::ExtensionRegistry::instance().type(resultType) == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: the result type of '{}' is not registered", info->name));
	}
	Type valType = extensionResult ? extensionType(resultType) : Type::v;
	bool known = extensionResult || resultType == static_cast<uint8_t>(TypeId::Void);
	for (auto t : {Type::b, Type::i8, Type::i16, Type::i32, Type::i64, Type::ui8, Type::ui16, Type::ui32, Type::ui64,
	               Type::f32, Type::f64, Type::ptr}) {
		if (known) {
			break;
		}
		if (static_cast<uint8_t>(typeInfo(t).id) == resultType) {
			valType = t;
			known = true;
			break; // signed before unsigned: the TypeId does not say, and the caller knows its C++ type
		}
	}
	if (!known) {
		throw RuntimeException(fmt::format("NIR trace: '{}' has no result type {}", info->name, resultType));
	}
	return traceOperation(
	    [&] {
		    auto hash = operandsOf(inputs, nullptr, opcode);
		    for (const auto word : immediates) {
			    hash = mixOperand(hash, word);
		    }
		    return hash;
	    },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    auto& trace = state->trace;
		    const auto first = trace.nextId();
		    // each field takes the next input or immediate, a list field all that are left as the words of its payload
		    size_t nextInput = 0, nextImmediate = 0;
		    const auto input = [&] {
			    if (nextInput >= inputs.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing operands", info->name));
			    }
			    return inputs[nextInput++].ref;
		    };
		    const auto immediate = [&] {
			    if (nextImmediate >= immediates.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing an immediate", info->name));
			    }
			    return immediates[nextImmediate++];
		    };
		    uint32_t fields[3] = {0, 0, 0};
		    const ext::FieldKind kinds[3] = {info->shape.a, info->shape.b, info->shape.c};
		    for (int f = 0; f < 3; ++f) {
			    switch (kinds[f]) {
			    case ext::FieldKind::Unused:
				    break;
			    case ext::FieldKind::Value:
			    case ext::FieldKind::Const:
				    fields[f] = input();
				    break;
			    case ext::FieldKind::Imm:
				    fields[f] = immediate();
				    break;
			    case ext::FieldKind::List: {
				    const auto& prefix = info->shape.prefix;
				    const auto& group = info->shape.group;
				    std::vector<uint32_t> words {0};
				    while (nextInput < inputs.size() || nextImmediate < immediates.size()) {
					    const size_t at = words.size() - 1;
					    const bool isImmediate =
					        at < prefix.size()
					            ? prefix[at] == ext::WordKind::Imm
					            : !group.empty() && group[(at - prefix.size()) % group.size()] == ext::WordKind::Imm;
					    words.push_back(isImmediate ? immediate() : input());
				    }
				    words[0] = static_cast<uint32_t>(words.size() - 1);
				    fields[f] = trace.module().addExtra(words);
				    break;
			    }
			    }
		    }
		    if (nextInput != inputs.size() || nextImmediate != immediates.size()) {
			    throw RuntimeException(fmt::format("NIR trace: '{}' got more operands than its shape has", info->name));
		    }
		    const auto id =
		        emit(static_cast<NOp>(opcode), static_cast<TypeId>(resultType), flags, fields[0], fields[1], fields[2]);
		    return finish(first, tag, id, valType);
	    });
}

TypedValueRef NirTracer::extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	if (paused_) {
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().type(type);
	if (info == nullptr || bytes.size() != info->size) {
		throw RuntimeException(
		    fmt::format("NIR trace: {} bytes are not a constant of the type {}", bytes.size(), type));
	}
	const auto ref = state->trace.module().consts.internBytes(static_cast<TypeId>(type), nir::Provenance::Literal,
	                                                          bytes, std::min<uint32_t>(info->align, 16));
	return {ref, extensionType(type)};
}

std::span<const std::byte> NirTracer::bytesOfConstant(const TypedValueRef& ref) const {
	if (paused_ || !nir::isConstRef(ref.ref)) {
		return {};
	}
	const auto& constants = state->trace.module().consts;
	const auto& constant = constants.at(nir::constIndexOf(ref.ref));
	const auto* info = ext::ExtensionRegistry::instance().type(constant.type);
	return info == nullptr ? std::span<const std::byte> {} : constants.wideBytes(constant, info->size);
}

TypedValueRef& NirTracer::traceData(std::span<const std::byte> bytes, size_t align) {
	return traceOperation(
	    [&] { return mixOperand(align, hashOf({reinterpret_cast<const char*>(bytes.data()), bytes.size()})); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    auto& trace = state->trace;
		    const auto first = trace.nextId();
		    const auto index = trace.module().internData(bytes, static_cast<uint32_t>(align));
		    const auto id = emit(NOp::DataAddr, TypeId::Ptr, 0, index);
		    return finish(first, tag, id, Type::ptr);
	    });
}

TypedValueRef& NirTracer::traceBinding(std::string_view name, size_t size, size_t align) {
	return traceOperation([&] { return mixOperand(static_cast<uint32_t>(NOp::BindAddr), hashOf(name)); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      auto& session = *session_->sessionState_;
		                      const auto first = trace.nextId();
		                      auto it = session.bindingIndex.find(std::string(name));
		                      if (it == session.bindingIndex.end()) {
			                      const auto index = trace.module().addBinding(
			                          trace.module().internName(name), TypeId::Void, static_cast<uint32_t>(size),
			                          static_cast<uint32_t>(align));
			                      it = session.bindingIndex.emplace(std::string(name), index).first;
		                      }
		                      const auto id = emit(NOp::BindAddr, TypeId::Ptr, 0, it->second);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceRuntimeBinding(const runtime_binding::Entry& entry) {
	// The handle must be the registration of this module's snapshot, not a registry that happens to use the same
	// name, type and address: the check runs even while the trace is paused, so a foreign handle fails on the first
	// pass.
	const auto* bindings = session_->sessionState_->runtimeBindings;
	const runtime_binding::Entry* found = nullptr;
	if (bindings != nullptr) {
		const auto it = bindings->entries().find(entry.identity);
		found = it == bindings->entries().end() ? nullptr : it->second.get();
	}
	if (found != &entry) {
		throw std::invalid_argument("The runtime binding '" + entry.identity +
		                            "' does not belong to the runtime bindings of the module being traced "
		                            "(ModuleOptions::setRuntimeBindings)");
	}
	return traceBinding(entry.identity, entry.size, entry.align);
}

} // namespace nautilus::tracing::nirtrace
