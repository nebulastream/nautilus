#include "nautilus/tracing/nir/TraceSanitizer.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/tracing/nir/NirTracerParts.hpp"
#include <stdexcept>

// The checks of `tracing.sanitize`. While the function is explored, they read the state of `NirTracer` (the recording,
// the mode of the pass, whether it is paused) and do not change it, except that a problem pauses the pass.

namespace nautilus::tracing::nirtrace {

namespace {

uint64_t mixDetail(uint64_t hash, uint64_t value) {
	hash = (hash ^ value) * 0xFF51AFD7ED558CCDull;
	return hash ^ (hash >> 33);
}

uint64_t detailOf(std::initializer_list<uint64_t> values) {
	uint64_t hash = 0x2545F4914F6CDD1Dull;
	for (const auto value : values) {
		hash = mixDetail(hash, value);
	}
	return hash;
}

uint64_t detailOf(std::string_view text) {
	return std::hash<std::string_view> {}(text);
}

uint64_t detailOf(std::span<const std::byte> bytes) {
	return detailOf(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

uint64_t addressOf(const void* pointer) {
	return reinterpret_cast<uintptr_t>(pointer);
}

/// A definition may be a local variable of the traced code, whose address is another one in the repetition.
uint64_t identityOf(const NautilusFunctionDefinition& definition) {
	const auto& location = definition.location();
	return detailOf({detailOf(std::string_view(definition.name())), addressOf(location.file),
	                 addressOf(location.function), location.line, location.column});
}

/// What one reference to @p ref adds to the hash of the references. Not the function of `AliveVariableHash`, whose
/// collisions it has to notice.
uint64_t mixReference(ValueRef ref) {
	uint64_t h = (ref + 0x9E37ull) * 0xFF51AFD7ED558CCDull;
	h ^= h >> 31;
	h *= 0xC4CEB9FE1A85EC53ull;
	return h ^ (h >> 33);
}

std::string placeOf(const Tag* tag) {
	SourceLocationResolver resolver;
	const auto* frame = tag == nullptr ? nullptr : findUserFrame(addressesOf(tag), resolver);
	return frame == nullptr ? std::string() : " at " + frame->file + ":" + std::to_string(frame->line);
}

/// Walks the frame-pointer chain from the caller to the frame @p root (as `TagRecorder::createTag`), until @p visit
/// returns true for the address of a frame and its return address. False if it never did.
template <typename Visit>
__attribute__((always_inline)) inline bool visitFrames(const void* root, Visit&& visit) {
	for (const void* frame = __builtin_frame_address(0); frame != nullptr;) {
		const auto* words = static_cast<const void* const*>(frame); // the frame of the caller, the return address
		if (visit(frame, words[1])) {
			return true;
		}
		if (frame == root) {
			break;
		}
		frame = words[0];
	}
	return false;
}

/// A pass of the repetition that follows a path goes round a loop up to this many times.
constexpr uint32_t MAX_VISITS = 3;
/// When the repetition of a function starts no further path. A huge trace would take minutes otherwise.
constexpr uint64_t MAX_REPEATED_OPERATIONS = 2'000'000;

constexpr auto REPEAT_HINT =
    "a traced function has to do the same whenever it runs: track C++ state that a traced branch, a loop or a region "
    "changes with a static_val or keep it in a val, and do not depend on a counter, a global or a container that the "
    "function changes";
constexpr auto STATIC_HINT = "make a static_val a local variable of the traced code, and do not return or move it";

} // namespace

TraceSanitizer::TraceSanitizer(NirTracer& tracer) : tracer_(tracer), shared_(std::make_shared<Shared>()) {
}
TraceSanitizer::TraceSanitizer(NirTracer& tracer, const TraceSanitizer& parent)
    : tracer_(tracer), shared_(parent.shared_), destructors_(parent.destructors_) {
}
TraceSanitizer::~TraceSanitizer() = default;

// ---- what the tracer tells -----------------------------------------------------------------------------------------

void TraceSanitizer::beginFunction() {
	const auto passes = shared_->passes;
	*shared_ = {};
	shared_->passes = passes;
}

void TraceSanitizer::endFunction() {
	for (uint32_t block = 0; block < trace().blocks.size(); ++block) {
		checkBlock(block);
	}
	reportFailure();
}

void TraceSanitizer::activate() {
	auto& open = shared_->open;
	const auto self = std::find(open.begin(), open.end(), this);
	if (self == open.end()) {
		open.push_back(this);
		return;
	}
	if (const auto inner = std::next(self); inner != open.end()) {
		// an inner scope may have released or re-keyed destructors that this one registered
		destructors_ = std::move((*inner)->destructors_);
		open.erase(inner, open.end());
	}
}

void TraceSanitizer::beginPass() {
	auto& shared = *shared_;
	pass_ = ++shared.passes;
	shared.block = tracer_.entryBlock_;
	shared.after = 0;
	shared.constants.clear();
	references_.clear();
	alive_ = 0;
	staticVals_.clear();
	unbalancedStaticVal_ = false;
	const auto outer = std::find(shared.open.begin(), shared.open.end(), this);
	if (outer == shared.open.begin()) {
		destructors_.clear();
	} else {
		destructors_ = (*std::prev(outer))->destructors_;
	}
	pending_ = nullptr;
	skipped_ = false;
}

void TraceSanitizer::reportFailure() const {
	if (shared_->failure) {
		std::rethrow_exception(shared_->failure);
	}
}

void TraceSanitizer::endPass() {
	checkEnd();
	reportFailure();
}

void TraceSanitizer::rolledBack() {
	auto& index = shared_->stepIndex;
	index.resize(std::min(index.size(), trace().recs.size()));
}

void TraceSanitizer::merged(uint32_t operation) {
	if (pending_ == nullptr) {
		return;
	}
	auto& pending = *pending_;
	enter(trace().meta[operation].block);
	if (pending.step.mergesConstants) {
		// a constant that differs is written to a variable at the end of this path, which the tracer just did
		const auto& record = trace().recs[operation];
		const nir::Ref fields[] = {record.a, record.b};
		for (size_t i = 0; i < 2; ++i) {
			if (nir::isConstRef(pending.step.operands[i].ref) && isMergedConstant(fields[i])) {
				shared_->constants[fields[i]] = pending.step.operands[i].ref;
			}
		}
	}
	pending.recorded = operation;
	checkBlock(shared_->block);
	for (const auto pred : trace().blocks[shared_->block].preds) {
		checkBlock(pred);
	}
	if (const auto* recorded = stepOf(operation);
	    recorded != nullptr &&
	    (pending.state.statics != recorded->state.statics || pending.state.alive != recorded->state.alive)) {
		failInternal(std::string("two states with different ") + differenceOf(pending.state, recorded->state) +
		             " have one hash");
	}
	compare(pending, operation);
}

// ---- a step --------------------------------------------------------------------------------------------------------

inline bool TraceSanitizer::isPaused() const {
	return shared_->repeating ? shared_->over || shared_->exit != ExitKind::None : tracer_.paused_;
}

inline bool TraceSanitizer::isFollowing() const {
	return shared_->repeating || tracer_.state->explorer.mode() != PathExplorer::Mode::Record;
}

inline FlatTrace& TraceSanitizer::trace() const {
	return tracer_.state->trace;
}

template <typename Forward>
std::invoke_result_t<Forward&, NirTracer&> TraceSanitizer::traced(Step step, Forward&& forward) {
	using Result = std::invoke_result_t<Forward&, NirTracer&>;
	if (shared_->repeating) {
		if constexpr (std::is_same_v<Result, TypedValueRef&>) {
			return repeat(std::move(step));
		} else if constexpr (std::is_same_v<Result, bool>) {
			return repeatBranch(std::move(step));
		} else {
			repeat(std::move(step));
			return;
		}
	}
	if (tracer_.paused_) {
		return forward(tracer_);
	}
	Pending pending {std::move(step), {}};
	begin(pending);
	try {
		if constexpr (std::is_void_v<Result>) {
			forward(tracer_);
			end(pending, nullptr);
		} else if constexpr (std::is_same_v<Result, bool>) {
			const bool direction = forward(tracer_);
			endBranch(pending, direction);
			return direction;
		} else {
			auto& result = forward(tracer_);
			end(pending, &result);
			return result;
		}
	} catch (const PausedPass&) {
		// the way an exit, and with `tracing.unwindPausedPasses` a merge, ends the pass
		end(pending, nullptr);
		throw;
	}
}

__attribute__((noinline)) void TraceSanitizer::begin(Pending& pending) {
	++tracer_.session_->stats_.sanitizedOperations;
	pending.first = trace().nextId();
	pending_ = &pending;
	if (!shared_->repeating) {
		pending.state.tag = shared_->lastTag = tracer_.state->tagRecorder.createTag();
	}
	checkStaticVals(pending.state.tag); // before their values are read
	if (isPaused()) {
		return;
	}
	captureState(pending.state);
	checkOperands(pending);
	if (!isFollowing() || isPaused()) {
		return;
	}
	uint32_t id = nir::NONE;
	const auto place = advance(id);
	if (place == Place::Lost) {
		failInternal("the recording that a pass follows has no operation for " + describe(pending.step));
		return;
	}
	if (place == Place::ScopeEnd) {
		fail("NAUT-T007", "path leaves its recording",
		     "this path goes on with " + describe(pending.step) + ", but an earlier pass ended the scope here",
		     REPEAT_HINT, pending.state.tag);
		return;
	}
	pending.recorded = id;
	if (!compare(pending, id) || shared_->repeating) {
		return;
	}
	// the tracer finds the same operation on its own
	auto& recording = trace();
	bool agrees = true;
	switch (pending.step.kind) {
	case StepKind::Plain:
	case StepKind::Constant:
		agrees = recording.operationAhead() == id;
		break;
	case StepKind::Branch:
		agrees = recording.atBranch() && recording.currentRecordId() == id;
		break;
	case StepKind::Return:
		agrees = recording.currentRecordId() == id;
		break;
	case StepKind::Construct:
	case StepKind::Exit:
		break;
	}
	if (!agrees) {
		failInternal("the cursor of the tracer is not at " + describe(pending.step));
	}
}

void TraceSanitizer::end(Pending& pending, const TypedValueRef* result) {
	pending_ = nullptr;
	auto& shared = *shared_;
	auto& recording = trace();
	if (pending.recorded != nir::NONE) {
		if (tracer_.paused_) {
			return; // the pass is over
		}
		if (result != nullptr && recording.meta[pending.recorded].result != result->ref) {
			failInternal("the tracer returned " + describe(*result) + " for " + describe(pending.step));
		}
		if (pending.step.kind == StepKind::Construct) {
			enter(recording.blocks[recording.recs[pending.recorded].a].scopeExit);
			skipped_ = true;
			if (recording.currentBlock() != shared.block) {
				failInternal("the tracer did not skip " + describe(pending.step));
			}
		} else if (pending.step.kind != StepKind::Branch) {
			shared.block = recording.meta[pending.recorded].block;
			shared.after = pending.recorded;
		}
	} else {
		// the operation is new: find its record behind those that a conversion of an operand made
		const auto next = recording.nextId();
		uint32_t id = nir::NONE;
		if (pending.step.kind == StepKind::Construct || pending.step.kind == StepKind::Exit) {
			if (next > pending.first) {
				id = pending.step.kind == StepKind::Construct ? pending.first : next - 1;
			}
		} else {
			for (auto candidate = pending.first; candidate < next && id == nir::NONE; ++candidate) {
				const auto& record = recording.recs[candidate];
				const bool skips =
				    record.op == static_cast<uint16_t>(NOp::CondBr) && recording.conds[record.c].shortCircuit != 0;
				if ((recording.meta[candidate].flags & RecGroup) != 0 && !skips) {
					id = candidate;
				}
			}
		}
		if (id == nir::NONE) {
			if (!tracer_.paused_) {
				failInternal("nothing was recorded for " + describe(pending.step));
			}
			return;
		}
		if (shared.stepIndex.size() <= id) {
			shared.stepIndex.resize(id + 1, 0);
		}
		shared.steps.push_back({std::move(pending.step), std::move(pending.state)});
		shared.stepIndex[id] = static_cast<uint32_t>(shared.steps.size());
	}
	if (result != nullptr && !tracer_.paused_) {
		define(*result);
	}
}

void TraceSanitizer::endBranch(Pending& pending, bool direction) {
	const auto recorded = pending.recorded;
	end(pending, nullptr);
	if (recorded != nir::NONE && !tracer_.paused_) {
		const auto& branch = trace().recs[recorded];
		enter(direction ? branch.b : trace().conds[branch.c].falseBlock);
		if (shared_->block != trace().currentBlock()) {
			failInternal("the tracer took the other side of a branch");
		}
	}
}

// ---- the repetition of the finished recording ----------------------------------------------------------------------
//
// The recording is a program, and the traced function has to be one that does what it says, on every path. So the
// function runs again, against the recording instead of the tracer: a step has to be the operation that the recording
// has next, and gets its value from there. A branch goes to a side that no pass took yet, or towards one.

void TraceSanitizer::repeatFunction(std::function<void()>& body) {
	auto& shared = *shared_;
	auto& recorder = tracer_.state->tagRecorder;
	recorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	tracer_.resume(); // it still makes the constants of extension types
	shared.repeating = true;
	shared.branches.assign(trace().conds.size(), {});
	shared.toEnd = distancesTo([&](uint32_t block) {
		const auto& ops = trace().blocks[block].ops;
		return !ops.empty() && trace().recs[ops.back()].op == static_cast<uint16_t>(NOp::Ret);
	});
	const auto isUntaken = [&](uint32_t block) {
		const auto* branch = branchOf(block);
		return branch != nullptr && trace().conds[branch->c].shortCircuit == 0 &&
		       shared.branches[branch->c].taken != (Branch::TRUE_SIDE | Branch::FALSE_SIDE);
	};
	shared.search = Search::Sides;
	do {
		repeatPass(body);
		shared.toUntaken = distancesTo(isUntaken);
		shared.untakenIsOld = false;
	} while (shared.progress && shared.toUntaken[tracer_.entryBlock_] != nir::NONE);

	// Every operation was reached from both sides of every branch before it, but not with every combination of them.
	auto& stats = tracer_.session_->stats_;
	const auto paths = tracer_.session_->sanitizedPaths_;
	const auto lastOperation = stats.sanitizedOperations + MAX_REPEATED_OPERATIONS;
	const auto isAffordable = [&] {
		return stats.sanitizedOperations < lastOperation;
	};
	bool complete = false;
	shared.search = Search::Paths;
	shared.path.clear();
	for (uint64_t pass = 0; pass < (paths + 1) / 2 && !complete && isAffordable(); ++pass) {
		repeatPass(body);
		// the next path is the same up to the last true side, and takes the false one there
		auto& path = shared.path;
		path.resize(shared.onPath);
		while (!path.empty() && !path.back()) {
			path.pop_back();
		}
		complete = path.empty();
		if (!complete) {
			path.back() = false;
		}
	}
	shared.search = Search::Random;
	shared.random = 0x9E3779B97F4A7C15ull; // the same paths in every compilation
	for (uint64_t pass = 0; pass < paths / 2 && !complete && isAffordable(); ++pass) {
		repeatPass(body);
	}
	stats.sanitizerIncomplete += complete ? 0 : 1;
	shared.repeating = false;
}

void TraceSanitizer::repeatPass(std::function<void()>& body) {
	auto& shared = *shared_;
	shared.over = shared.progress = false;
	shared.exit = ExitKind::None;
	shared.onPath = 0;
	// A path goes through a block a few times at most. Without a bound, a recording with a cycle that no branch leaves
	// would never end.
	shared.budget = 16 * trace().recs.size() + 1000;
	shared.pass = ++tracer_.session_->stats_.sanitizerPasses;
	activate();
	beginPass();
	setActiveTracer(this); // which publishes no reference counts, so that every one gets here
	try {
		body();
	} catch (const PausedPass&) {
		// `Return`
	}
	shared.exit = ExitKind::None;
	checkEnd();
	reportFailure();
}

uint32_t TraceSanitizer::repeatStep(Step step) {
	if (isPaused()) {
		return nir::NONE;
	}
	if (shared_->budget-- == 0) {
		shared_->over = true;
		return nir::NONE;
	}
	Pending pending {std::move(step), {}};
	begin(pending);
	pending_ = nullptr;
	if (isPaused()) {
		return nir::NONE;
	}
	checkRecord(pending.step, pending.recorded);
	return isPaused() ? nir::NONE : pending.recorded;
}

TypedValueRef& TraceSanitizer::repeat(Step step) {
	const bool returns = step.kind == StepKind::Return;
	const auto id = repeatStep(step);
	result_ = {0, Type::v};
	if (id != nir::NONE) {
		checkPointers(step);
		followPointers(step, trace().meta[id].result);
		const auto& record = trace().meta[id];
		result_ = {record.result, record.type};
		define(result_);
		shared_->block = record.block;
		shared_->after = id;
		shared_->over = returns;
	}
	return result_;
}

const TraceSanitizer::Pointer* TraceSanitizer::pointerOf(const TypedValueRef& operand) const {
	const auto& pointers = shared_->pointers;
	const auto known = operand.type == Type::ptr ? pointers.find(operand.ref) : pointers.end();
	return known != pointers.end() && known->second.pass == shared_->pass && known->second.slot != 0 ? &known->second
	                                                                                                 : nullptr;
}

void TraceSanitizer::followPointers(const Step& step, ValueRef result) {
	const std::string_view name = step.name;
	auto& pointers = shared_->pointers;
	if (name == "alloca") {
		auto& slot = pointers[result];
		slot = {shared_->pass, result, slot.pass == shared_->pass ? slot.object + 1 : 0};
		return;
	}
	const bool assigns = name == "assign";
	if (step.type != Type::ptr) {
		return;
	}
	Pointer pointer {shared_->pass, 0, 0};
	if (assigns || name == "copy") {
		if (const auto* source = pointerOf(step.operands.back())) {
			pointer = *source;
		}
	} else if (name == toString(ADD) || name == toString(SUB) || name == toString(CAST)) {
		if (const auto* base = pointerOf(step.operands.front())) {
			pointer = *base;
		}
	}
	pointers[assigns ? step.operands.front().ref : result] = pointer;
}

void TraceSanitizer::checkPointers(const Step& step) {
	const std::string_view name = step.name;
	if (name != toString(LOAD) && name != toString(STORE) && !name.ends_with("call") && name != "extension operation") {
		return;
	}
	for (const auto& operand : step.operands) {
		const auto* pointer = pointerOf(operand);
		if (pointer != nullptr && pointer->object != shared_->pointers[pointer->slot].object) {
			fail("NAUT-T008", "invalid operand",
			     "an operand of " + describe(step) +
			         " points to an object of an earlier iteration of a loop, and this iteration made its own one in "
			         "the same storage",
			     "do not keep a pointer to an object that is declared in the body of a loop, or move from it: declare "
			     "the object before the loop, or copy it",
			     nullptr);
			return;
		}
	}
}

bool TraceSanitizer::repeatBranch(Step step) {
	const auto id = repeatStep(std::move(step));
	return id != nir::NONE && takeBranch(id);
}

bool TraceSanitizer::takeBranch(uint32_t record) {
	auto& shared = *shared_;
	const auto& inst = trace().recs[record];
	const auto falseBlock = trace().conds[inst.c].falseBlock;
	auto& branch = shared.branches[inst.c];
	if (branch.pass != shared.pass) {
		branch.visits = 0;
	}
	++branch.visits;
	bool direction = false;
	if (shared.search != Search::Sides) {
		direction = sideOnPath(branch, inst.b, falseBlock);
	} else if (branch.pass == shared.pass && !branch.iterated) {
		// It led back to itself: a loop. What was recorded is one iteration. Another one shows whether they are the
		// same.
		direction = branch.last;
		branch.iterated = true;
	} else if (branch.taken != (Branch::TRUE_SIDE | Branch::FALSE_SIDE)) {
		direction = (branch.taken & Branch::TRUE_SIDE) == 0;
	} else {
		if (shared.untakenIsOld) {
			shared.toUntaken = distancesTo([&](uint32_t block) {
				const auto* other = branchOf(block);
				return other != nullptr && trace().conds[other->c].shortCircuit == 0 &&
				       shared.branches[other->c].taken != (Branch::TRUE_SIDE | Branch::FALSE_SIDE);
			});
			shared.untakenIsOld = false;
		}
		const auto& untaken = shared.toUntaken;
		const auto& distances = std::min(untaken[inst.b], untaken[falseBlock]) != nir::NONE ? untaken : shared.toEnd;
		direction = distances[inst.b] < distances[falseBlock];
	}
	const auto side = direction ? Branch::TRUE_SIDE : Branch::FALSE_SIDE;
	if ((branch.taken & side) == 0) {
		branch.taken |= side;
		shared.progress = shared.untakenIsOld = true;
	}
	branch.pass = shared.pass;
	branch.last = direction;
	enter(direction ? inst.b : falseBlock);
	return direction;
}

bool TraceSanitizer::sideOnPath(Branch& branch, uint32_t trueBlock, uint32_t falseBlock) {
	auto& shared = *shared_;
	if (branch.visits > MAX_VISITS) {
		return shared.toEnd[trueBlock] < shared.toEnd[falseBlock]; // out of the loop
	}
	if (shared.search == Search::Random) {
		shared.random ^= shared.random << 13;
		shared.random ^= shared.random >> 7;
		shared.random ^= shared.random << 17;
		return (shared.random >> 32 & 1) != 0;
	}
	if (shared.onPath == shared.path.size()) {
		shared.path.push_back(true);
	}
	return shared.path[shared.onPath++];
}

void TraceSanitizer::repeatExit(Step step, ExitKind kind) {
	const auto id = repeatStep(std::move(step));
	if (id != nir::NONE) {
		shared_->exit = kind;
		if (kind == ExitKind::Return) {
			shared_->over = true;
		} else {
			enter(trace().recs[id].a);
		}
	}
	throw PausedPass {};
}

void TraceSanitizer::repeatScope(std::function<void()>& body, Kind kind, uint32_t entry, uint32_t exit) {
	TraceSanitizer inner(tracer_, *this);
	inner.kind_ = kind;
	inner.exit_ = exit;
	inner.pass_ = ++shared_->passes;
	enter(entry);
	inner.activate();
	setActiveTracer(&inner);
	struct Leave {
		TraceSanitizer& outer;
		~Leave() {
			outer.activate();
			setActiveTracer(&outer);
		}
	} leave {*this};
	body();
	inner.checkEnd();
	if (!isPaused() && exit != nir::NONE) {
		enter(exit);
	}
}

template <typename Goal>
std::vector<uint32_t> TraceSanitizer::distancesTo(Goal&& isGoal) const {
	const auto& recording = trace();
	std::vector<uint32_t> distances(recording.blocks.size(), nir::NONE), queue;
	for (uint32_t block = 0; block < distances.size(); ++block) {
		if (isGoal(block)) {
			distances[block] = 0;
			queue.push_back(block);
		}
	}
	for (size_t i = 0; i < queue.size(); ++i) {
		const auto block = queue[i];
		for (const auto pred : recording.blocks[block].preds) {
			const auto* branch = branchOf(pred);
			// C++ evaluates the right operand of a `&&` and `||` always
			const auto skips = branch != nullptr ? recording.conds[branch->c].shortCircuit : 0;
			if ((skips == FlatTrace::SHORT_CIRCUIT_AND && branch->b != block) ||
			    (skips == FlatTrace::SHORT_CIRCUIT_OR && branch->b == block)) {
				continue;
			}
			if (distances[pred] == nir::NONE) {
				distances[pred] = distances[block] + 1;
				queue.push_back(pred);
			}
		}
	}
	return distances;
}

const nir::Inst* TraceSanitizer::branchOf(uint32_t block) const {
	const auto& ops = trace().blocks[block].ops;
	const auto* last = ops.empty() ? nullptr : &trace().recs[ops.back()];
	return last != nullptr && last->op == static_cast<uint16_t>(NOp::CondBr) ? last : nullptr;
}

// ---- the place of a pass in the recording --------------------------------------------------------------------------

void TraceSanitizer::enter(uint32_t block) {
	shared_->block = block;
	shared_->after = 0;
}

TraceSanitizer::Place TraceSanitizer::advance(uint32_t& id) {
	auto& shared = *shared_;
	auto& recording = trace();
	const auto exit = shared.repeating                  ? exit_
	                  : tracer_.kind_ == Kind::Function ? nir::NONE
	                                                    : tracer_.regionState().exitBlock;
	// a path passes a block at most once before it is at an operation, or it never is
	for (size_t blocks = 0; blocks <= recording.blocks.size();) {
		if (shared.block == exit) {
			return Place::ScopeEnd;
		}
		const auto& ops = recording.blocks[shared.block].ops;
		const auto* next = std::upper_bound(ops.begin(), ops.end(), shared.after);
		if (next == ops.end()) {
			return Place::Lost;
		}
		id = *next;
		if (stepOf(id) != nullptr) {
			return Place::Step;
		}
		const auto flags = recording.meta[id].flags;
		const auto& record = recording.recs[id];
		if ((flags & RecConstant) != 0) {
			passConstant(id);
			shared.after = id;
		} else if ((flags & RecJump) != 0) {
			enter(record.a);
			++blocks;
		} else if (record.op == static_cast<uint16_t>(NOp::CondBr) && recording.conds[record.c].shortCircuit != 0) {
			const auto& cond = recording.conds[record.c];
			enter(cond.shortCircuit == FlatTrace::SHORT_CIRCUIT_AND ? record.b : cond.falseBlock);
			++blocks;
		} else if ((flags & RecGroup) != 0) {
			return Place::Step; // of an operation that the sanitizer did not see, which `compare` reports
		} else {
			shared.after = id; // one more record of the operation before, or of the exit that follows
		}
	}
	return Place::Lost;
}

void TraceSanitizer::passConstant(uint32_t id) {
	const auto& record = trace().recs[id];
	if (record.op == static_cast<uint16_t>(NOp::Var)) {
		shared_->constants[id] = record.a;
	} else {
		shared_->constants[record.a] = record.b;
	}
}

void TraceSanitizer::checkEnd() {
	pending_ = nullptr;
	if (!shared_->failure && (!staticVals_.empty() || unbalancedStaticVal_)) {
		fail("NAUT-T009", "invalid static_val",
		     staticVals_.empty() ? "a static_val that was made outside of the traced code is destroyed in it"
		                         : "a static_val is still there at the end of the code that made it",
		     STATIC_HINT, shared_->lastTag);
	}
	const auto kind = shared_->repeating ? kind_ : tracer_.kind_;
	const bool hasExit = kind != Kind::LoopHeader && (kind != Kind::Function || shared_->repeating);
	if (!hasExit || isPaused() || !isFollowing()) {
		return;
	}
	uint32_t next = nir::NONE;
	const auto place = advance(next);
	if (place == Place::Step) {
		const auto* recorded = stepOf(next);
		fail("NAUT-T007", "path leaves its recording",
		     "this path ends here, but an earlier pass went on with " +
		         (recorded != nullptr ? describe(*recorded) : std::string("another operation")),
		     REPEAT_HINT, shared_->lastTag);
	} else if (place == Place::Lost) {
		failInternal("a path ends in a block that has no end");
	}
}

// ---- the checks ----------------------------------------------------------------------------------------------------

void TraceSanitizer::captureState(State& state) const {
	state.statics.reserve(staticVals_.size());
	for (const auto& [address, size, frame, caller] : staticVals_) {
		state.statics.push_back(bytesOfStaticVar(address, size));
	}
	state.alive = alive_;
	for (const auto& [address, destructor] : destructors_) {
		// in any order: `std::swap` of two values that a loop repeats changes it, and says nothing about the path
		state.destructors += detailOf({address.ref, addressOf(destructor)});
	}
}

const char* TraceSanitizer::differenceOf(const State& state, const State& recorded) {
	if (state.statics != recorded.statics) {
		return "values of the static_vals";
	}
	if (state.alive != recorded.alive) {
		return "live vals";
	}
	if (state.destructors != recorded.destructors) {
		return "objects to destroy";
	}
	return nullptr;
}

void TraceSanitizer::checkOperands(const Pending& pending) {
	const auto& recording = trace();
	for (const auto& operand : pending.step.operands) {
		if (operand.type == Type::v) {
			continue; // a `return` without a value
		}
		if (nir::isConstRef(operand.ref)) {
			if (nir::constIndexOf(operand.ref) >= trace().module().consts.size()) {
				failInternal("an operand of " + describe(pending.step) + " is a constant that does not exist");
			}
			continue;
		}
		const auto invalid = [&](const std::string& what, const char* hint) {
			fail("NAUT-T008", "invalid operand", "an operand of " + describe(pending.step) + " is " + what, hint,
			     pending.state.tag);
		};
		if (operand.ref == 0) {
			invalid("a val that was made outside of the traced function",
			        "pass it as an argument, or make the val from the C++ value in the traced function");
		} else if (operand.ref >= recording.recs.size() || !isOfOpenPass(value(operand.ref).definedIn)) {
			invalid("a val that this path did not compute: it was kept from another path, or from another trace",
			        "do not keep a val in a global, a static or a captured variable; carry a value from one path to "
			        "another by assigning to a val that is declared before the branch");
		} else if (isOfOpenPass(value(operand.ref).destroyedIn) &&
		           recording.recs[operand.ref].op != static_cast<uint16_t>(NOp::Alloca)) { // a slot has no lifetime
			invalid("a val that was destroyed", "the traced code uses a reference to a val that is gone");
		} else if (!skipped_ && recording.recs[operand.ref].type != static_cast<uint8_t>(typeInfo(operand.type).id)) {
			failInternal("an operand of " + describe(pending.step) + " was recorded with another type");
		}
	}
}

__attribute__((noinline)) void TraceSanitizer::checkStaticVals(const Tag* tag) {
	for (const auto& val : staticVals_) {
		if (val.frame != nullptr &&
		    !visitFrames(tracer_.state->tagRecorder.root(), [&](const void* frame, const void* caller) {
			    return frame == val.frame && caller == val.caller;
		    })) {
			fail("NAUT-T009", "invalid static_val",
			     "the function that made a static_val returned, but the static_val was not destroyed, so the tracer "
			     "reads its value from memory that is not in use: it was moved",
			     STATIC_HINT, tag);
			return;
		}
	}
}

bool TraceSanitizer::isMergedConstant(nir::Ref operand) const {
	const auto& meta = trace().meta;
	return !nir::isConstRef(operand) && operand < meta.size() && (meta[operand].flags & RecConstant) != 0;
}

nir::Ref TraceSanitizer::expectedOperand(uint32_t id, size_t index) const {
	const auto& step = stepOf(id)->step;
	const auto recorded = step.operands[index].ref;
	if (!step.mergesConstants || !nir::isConstRef(recorded)) {
		return recorded;
	}
	const auto& record = trace().recs[id];
	const auto field = index == 0 ? record.a : record.b;
	const auto& constants = shared_->constants;
	const auto constant = isMergedConstant(field) ? constants.find(field) : constants.end();
	return constant == constants.end() ? recorded : constant->second;
}

bool TraceSanitizer::compare(const Pending& pending, uint32_t id) {
	const auto* recorded = stepOf(id);
	if (recorded == nullptr) {
		failInternal("an operation was recorded that the sanitizer did not see, where the path has " +
		             describe(pending.step));
		return false;
	}
	const auto& step = pending.step;
	const auto& other = recorded->step;
	const auto leaves = [&](const std::string& message) {
		fail("NAUT-T007", "path leaves its recording", message, REPEAT_HINT, pending.state.tag);
		return false;
	};
	if (skipped_ && step.kind == other.kind) {
		return true;
	}
	if (step.kind != other.kind || std::string_view(step.name) != other.name || step.type != other.type ||
	    step.detail != other.detail || step.operands.size() != other.operands.size()) {
		const auto here = describe(step), there = describe(*recorded);
		return leaves("this path does " + here + " where an earlier pass did " + there +
		              (there.starts_with(here) ? " of another callee, type, size or address" : ""));
	}
	for (size_t i = 0; i < step.operands.size(); ++i) {
		if (step.operands[i].ref != expectedOperand(id, i)) {
			fail("NAUT-T006", "operands differ per path",
			     "two paths reach the same operation with different operands, and the trace has room for those of one "
			     "of them only: this path does " +
			         describe(step) + ", and an earlier pass did " + describe(*recorded),
			     "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or a "
			     "reference to it as an operand; track C++ state that a traced branch, a loop or a region changes with "
			     "a static_val or keep it in a val",
			     pending.state.tag);
			return false;
		}
	}
	// The call stack may be another one: a compiler that sees C++ state which differs per path copies the code behind a
	// merge, and what counts is that the copies do the same.
	if (const char* difference = differenceOf(pending.state, recorded->state)) {
		return leaves("this path reaches " + describe(*recorded) + " with other " + difference +
		              " than the pass that recorded it");
	}
	return true;
}

namespace {
/// The instruction of a unary, binary or ternary operation, `NOp::Var` if it depends on the types.
NOp instructionOf(Op op) {
	switch (op) {
	case ADD:
		return NOp::Add;
	case SUB:
		return NOp::Sub;
	case MUL:
		return NOp::Mul;
	case DIV:
		return NOp::Div;
	case MOD:
		return NOp::Rem;
	case LSH:
		return NOp::Shl;
	case RSH:
		return NOp::Shr;
	case EQ:
	case NEQ:
	case LT:
	case LTE:
	case GT:
	case GTE:
		return NOp::Cmp;
	case NOT:
		return NOp::Not;
	case LOAD:
		return NOp::Load;
	case STORE:
		return NOp::Store;
	case SELECT:
		return NOp::Select;
	default:
		return NOp::Var;
	}
}

/// The predicate of a comparison, or -1.
int predicateOf(Op op) {
	return op == EQ ? 0 : op == NEQ ? 1 : op == LT ? 2 : op == LTE ? 3 : op == GT ? 4 : op == GTE ? 5 : -1;
}
} // namespace

void TraceSanitizer::checkRecord(const Step& step, uint32_t id) {
	auto& recording = trace();
	const auto wrong = [&](const std::string& what) {
		failInternal(fmt::format("{} is recorded as ${} with {}", describe(step), id, what));
	};
	if (step.kind == StepKind::Construct || step.kind == StepKind::Exit) {
		// A jump, whose target the next step sees to. The condition of an `If` is that of the branch it goes to, and
		// `Return` is a `ret`.
		const auto* record = &recording.recs[id];
		if (step.kind == StepKind::Construct && !step.operands.empty()) {
			record = branchOf(record->a);
		}
		if (!step.operands.empty() && step.operands[0].type != Type::v &&
		    (record == nullptr || record->a != step.operands[0].ref)) {
			wrong("another operand");
		}
		return;
	}
	// Conversions of the operands are in front of the operation, which makes the result. What follows it is of another
	// step: an exit destroys the values that it leaves.
	const auto last = std::max(id, recording.meta[id].result);
	std::vector<nir::Ref> operands;
	for (auto record = id; record <= last; ++record) {
		auto inst = recording.recs[record];
		if (inst.op == static_cast<uint16_t>(NOp::CondBr)) {
			operands.push_back(inst.a);
			break; // its targets are not in the form of NIR yet
		}
		nir::forEachRef(inst, recording.module().extra.data(), nir::Level::PreSSA, [&](nir::Ref ref) {
			if (nir::isConstRef(ref) || ref < id || ref > last) { // else it is an intermediate result
				operands.push_back(ref);
			}
		});
	}
	const auto& inst = recording.recs[last];
	if (step.kind == StepKind::Constant && step.type != Type::ptr) {
		if (operands.empty() || !nir::isConstRef(operands.back()) ||
		    recording.module().consts.record(operands.back()).bits != step.detail) {
			wrong("another value");
		}
		return;
	}
	if (inst.op == static_cast<uint16_t>(NOp::Assign) && std::string_view(step.name) != "assign" && !operands.empty()) {
		operands.erase(operands.begin()); // a further path writes to the variable of the first one
	}
	const auto count = step.kind == StepKind::Return && step.type == Type::v ? 0 : step.operands.size();
	const auto op = static_cast<Op>(step.detail);
	const bool isOperation =
	    step.kind == StepKind::Plain && step.detail <= FUNC_ADDR && std::string_view(step.name) == toString(op);
	if (isOperation && (op == AND || op == OR) && tracer_.session_->shortCircuit_) {
		// it has the left operand itself or none, not the marker
		if (operands.empty() || operands.back() != step.operands.back().ref) {
			wrong("another operand");
		}
		return;
	}
	if (operands.size() < count) {
		return wrong("too few operands");
	}
	for (size_t i = 0; i < count; ++i) {
		const auto operand = step.operands[i].ref;
		if (operands[i] != operand && !(nir::isConstRef(operand) && isMergedConstant(operands[i]))) {
			return wrong("another operand");
		}
	}
	if (!isOperation) {
		return;
	}
	const auto expected = instructionOf(op);
	if (expected != NOp::Var &&
	    (inst.op != static_cast<uint16_t>(expected) || (predicateOf(op) >= 0 && (inst.flags & 7) != predicateOf(op)))) {
		wrong("another instruction");
	}
}

std::string TraceSanitizer::problemOf(uint32_t index) const {
	auto& recording = trace();
	const auto count = recording.blocks.size();
	const auto& block = recording.blocks[index];
	const auto successorsOf = [&](uint32_t from, auto&& visit) {
		const auto& ops = recording.blocks[from].ops;
		if (!ops.empty() && ops.back() < recording.recs.size()) {
			auto last = recording.recs[ops.back()];
			recording.forEachTarget(last, [&](uint32_t target) { visit(target); });
		}
	};
	uint32_t before = 0;
	for (size_t i = 0; i < block.ops.size(); ++i) {
		const auto id = block.ops[i];
		if (id <= before || id >= recording.recs.size()) {
			return fmt::format("the records of the block are not in order at ${}", id);
		}
		before = id;
		if (recording.meta[id].block != index) {
			return fmt::format("${} is in the block, and says it is in block {}", id, recording.meta[id].block);
		}
		const auto op = recording.recs[id].op;
		const bool ends = op == static_cast<uint16_t>(NOp::Br) || op == static_cast<uint16_t>(NOp::CondBr) ||
		                  op == static_cast<uint16_t>(NOp::Ret);
		if (ends && i + 1 != block.ops.size()) {
			return fmt::format("${} ends the block, and is not its last record", id);
		}
	}
	std::string problem;
	successorsOf(index, [&](uint32_t target) {
		if (target >= count) {
			problem = fmt::format("it goes to block {}, which does not exist", target);
			return;
		}
		const auto& preds = recording.blocks[target].preds;
		if (std::find(preds.begin(), preds.end(), index) == preds.end()) {
			problem = fmt::format("it goes to block {}, which does not have it as a predecessor", target);
		}
	});
	for (const auto pred : block.preds) {
		bool found = false;
		if (pred < count) {
			successorsOf(pred, [&](uint32_t target) { found |= target == index; });
		}
		if (!found) {
			problem = fmt::format("its predecessor {} does not go to it", pred);
		}
	}
	return problem;
}

void TraceSanitizer::checkBlock(uint32_t block) {
	if (const auto problem = problemOf(block); !problem.empty()) {
		failInternal(fmt::format("block {} of the recording is broken: {}", block, problem));
	}
}

// ---- values --------------------------------------------------------------------------------------------------------

TraceSanitizer::Value& TraceSanitizer::value(ValueRef ref) {
	if (shared_->values.size() <= ref) {
		shared_->values.resize(ref + 1);
	}
	return shared_->values[ref];
}

bool TraceSanitizer::isOfOpenPass(uint64_t pass) const {
	const auto& open = shared_->open;
	return pass != 0 && std::any_of(open.begin(), open.end(), [&](const auto* scope) { return scope->pass_ == pass; });
}

void TraceSanitizer::define(const TypedValueRef& result) {
	if (result.ref == 0 || nir::isConstRef(result.ref)) {
		return;
	}
	auto& v = value(result.ref);
	// a value of an enclosing scope stays one of it
	if (!isOfOpenPass(v.definedIn)) {
		v.definedIn = pass_;
	}
	v.destroyedIn = 0;
}

const TraceSanitizer::RecordedStep* TraceSanitizer::stepOf(uint32_t id) const {
	const auto& index = shared_->stepIndex;
	return id < index.size() && index[id] != 0 ? &shared_->steps[index[id] - 1] : nullptr;
}

// ---- messages ------------------------------------------------------------------------------------------------------

namespace {
std::string constantText(Type type, uint64_t bits) {
	switch (type) {
	case Type::i8:
		return std::to_string(static_cast<int8_t>(bits));
	case Type::i16:
		return std::to_string(static_cast<int16_t>(bits));
	case Type::i32:
		return std::to_string(static_cast<int32_t>(bits));
	case Type::i64:
		return std::to_string(static_cast<int64_t>(bits));
	case Type::f32:
		return fmt::format("{}", std::bit_cast<float>(static_cast<uint32_t>(bits)));
	case Type::f64:
		return fmt::format("{}", std::bit_cast<double>(bits));
	case Type::ptr:
		return fmt::format("{:#x}", bits);
	default:
		return std::to_string(bits);
	}
}
} // namespace

std::string TraceSanitizer::describe(const TypedValueRef& operand) const {
	if (!nir::isConstRef(operand.ref)) {
		return "$" + std::to_string(operand.ref);
	}
	const auto& constants = trace().module().consts;
	return nir::constIndexOf(operand.ref) < constants.size()
	           ? constantText(operand.type, constants.record(operand.ref).bits)
	           : "?";
}

std::string TraceSanitizer::describe(const Step& step) const {
	std::string text = "`" + std::string(step.name);
	if (step.kind == StepKind::Constant) {
		text += " " + constantText(step.type, step.detail);
	}
	const char* separator = " ";
	for (const auto& operand : step.operands) {
		text += separator + describe(operand);
		separator = ", ";
	}
	return text + "`";
}

std::string TraceSanitizer::describe(const RecordedStep& recorded) const {
	return describe(recorded.step) + placeOf(recorded.state.tag);
}

void TraceSanitizer::fail(const char* code, const char* title, const std::string& message, const std::string& hint,
                          const Tag* tag) {
	if (shared_->failure) {
		return;
	}
	if (tag == nullptr && shared_->repeating) {
		try {
			tag = tracer_.state->tagRecorder.createTag();
		} catch (const std::exception&) {
			// too deep: the scopes of a repetition have one stack
		}
	}
	const auto diagnostic = tracer_.makeDiagnostic(code, title, message, hint, nullptr, tag);
	reportDiagnostic(diagnostic, tracer_.session_->diagnosticsMode_);
	try {
		throw RuntimeException(diagnostic.toText()); // `make_exception_ptr` needs a copy constructor
	} catch (...) {
		shared_->failure = std::current_exception();
	}
	stop();
}

void TraceSanitizer::failInternal(const std::string& message) {
	if (shared_->failure) {
		return;
	}
	shared_->failure = std::make_exception_ptr(std::logic_error(
	    "Error in the tracer" + tracer_.describeCurrentFunction() + placeOf(shared_->lastTag) + ": " + message));
	stop();
}

void TraceSanitizer::stop() {
	if (shared_->repeating) {
		shared_->over = true;
	} else {
		tracer_.pauseAll();
	}
}

// ---- the tracing interface -----------------------------------------------------------------------------------------

TypedValueRef& TraceSanitizer::registerFunctionArgument(Type type, size_t index) {
	if (isPaused()) {
		result_ = {0, Type::v};
		return result_;
	}
	const auto& parameters = trace().parameters;
	const auto known = index < parameters.size() ? parameters[index] : 0;
	auto& result = shared_->repeating ? (result_ = {known, type}) : tracer_.registerFunctionArgument(type, index);
	if (result.ref == 0 || trace().meta[result.ref].type != type) {
		fail("NAUT-T007", "path leaves its recording",
		     "the parameters of the traced function are other ones than in an earlier pass", REPEAT_HINT, nullptr);
	}
	define(result);
	return result;
}

TypedValueRef& TraceSanitizer::traceConstant(Type type, const ConstantLiteral& value) {
	return traced({StepKind::Constant, "constant", type, literalBits(value), {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceConstant(type, value); });
}

TypedValueRef TraceSanitizer::constantOperand(Type type, uint64_t bits) {
	if (isPaused()) {
		return {nir::CONST_BIT, type};
	}
	// The tracer has a placeholder for it in a pass that follows the recording. The constant itself is in the pool
	// then, unless it is another one than the recorded one.
	return {trace().module().consts.intern(typeInfo(type).id, nir::Provenance::Literal, bits), type};
}

TypedValueRef& TraceSanitizer::traceAlloca(size_t size, size_t align) {
	return traced({StepKind::Plain, "alloca", Type::ptr, detailOf({size, align}), {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceAlloca(size, align); });
}

TypedValueRef& TraceSanitizer::traceCopy(TypedValueRef ref) {
	return traced({StepKind::Plain, "copy", ref.type, 0, {ref}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceCopy(ref); });
}

void TraceSanitizer::noteExplicitCopy() {
	tracer_.noteExplicitCopy();
}

TypedValueRef& TraceSanitizer::traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	return traced({StepKind::Plain, toString(op), resultType, op, {left, right}, true},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceBinaryOp(op, resultType, left, right); });
}

TypedValueRef& TraceSanitizer::traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	return traced({StepKind::Plain, toString(op), resultType, op, {input}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceUnaryOp(op, resultType, input); });
}

TypedValueRef& TraceSanitizer::traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second,
                                              TypedValueRef third) {
	return traced(
	    {StepKind::Plain, toString(op), resultType, op, {first, second, third}},
	    [&](NirTracer& t) -> TypedValueRef& { return t.traceTernaryOp(op, resultType, first, second, third); });
}

void TraceSanitizer::traceReturnOperation(Type type, TypedValueRef ref) {
	traced({StepKind::Return, "return", type, 0, {ref}}, [&](NirTracer& t) { t.traceReturnOperation(type, ref); });
}

void TraceSanitizer::traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) {
	traced({StepKind::Plain, "assign", resultType, 0, {target, source}},
	       [&](NirTracer& t) { t.traceAssignment(target, source, resultType); });
}

TypedValueRef& TraceSanitizer::traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                         FunctionAttributes fnAttrs) {
	return traced({StepKind::Plain, "call", resultType, detailOf({addressOf(fptn), attrBits(fnAttrs)}), arguments},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceCall(fptn, resultType, arguments, fnAttrs); });
}

TypedValueRef& TraceSanitizer::traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                              const std::vector<TypedValueRef>& arguments,
                                                              FunctionAttributes fnAttrs, void* captureFunc) {
	return traced({StepKind::Plain, "call", resultType,
	               detailOf({addressOf(fptn), attrBits(fnAttrs), addressOf(captureFunc)}), arguments},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceCallWithExceptionHandling(fptn, resultType, arguments, fnAttrs, captureFunc);
	              });
}

TypedValueRef& TraceSanitizer::traceImportedCall(std::string_view moduleName, std::string_view functionName,
                                                 Type resultType, const std::vector<TypedValueRef>& arguments,
                                                 FunctionAttributes fnAttrs) {
	return traced({StepKind::Plain, "imported call", resultType,
	               detailOf({detailOf(moduleName), detailOf(functionName), attrBits(fnAttrs)}), arguments},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceImportedCall(moduleName, functionName, resultType, arguments, fnAttrs);
	              });
}

void TraceSanitizer::registerDestructor(const TypedValueRef& address, void* destructor) {
	destructors_.emplace_back(address, destructor);
	if (!shared_->repeating) {
		tracer_.registerDestructor(address, destructor);
	}
}

void TraceSanitizer::unregisterDestructor(const TypedValueRef& address) {
	const auto it = std::find_if(destructors_.rbegin(), destructors_.rend(),
	                             [&](const auto& destructor) { return destructor.first == address; });
	if (it != destructors_.rend()) {
		destructors_.erase(std::next(it).base());
	}
	if (!shared_->repeating) {
		tracer_.unregisterDestructor(address);
	}
}

void TraceSanitizer::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	const auto it = std::find_if(destructors_.rbegin(), destructors_.rend(),
	                             [&](const auto& destructor) { return destructor.first == from; });
	if (it != destructors_.rend()) {
		it->first = to;
	}
	if (!shared_->repeating) {
		tracer_.transferDestructor(from, to);
	}
}

namespace {
/// The operands of an indirect call: the function pointer, then the arguments.
std::vector<TypedValueRef> withCallee(const TypedValueRef& callee, const std::vector<TypedValueRef>& arguments) {
	std::vector<TypedValueRef> operands {callee};
	operands.insert(operands.end(), arguments.begin(), arguments.end());
	return operands;
}
} // namespace

TypedValueRef& TraceSanitizer::traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                                 const std::vector<TypedValueRef>& arguments,
                                                 FunctionAttributes fnAttrs, void* captureFunc) {
	return traced({StepKind::Plain, "indirect call", resultType, detailOf({attrBits(fnAttrs), addressOf(captureFunc)}),
	               withCallee(fnPtrRef, arguments)},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceIndirectCall(fnPtrRef, resultType, arguments, fnAttrs, captureFunc);
	              });
}

TypedValueRef& TraceSanitizer::traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                                      const std::vector<TypedValueRef>& arguments,
                                                                      FunctionAttributes fnAttrs, void* captureFunc) {
	return traced({StepKind::Plain, "indirect call", resultType,
	               detailOf({attrBits(fnAttrs), addressOf(captureFunc), 1}), withCallee(fnPtrRef, arguments)},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceIndirectCallWithExceptionHandling(fnPtrRef, resultType, arguments, fnAttrs,
		                                                              captureFunc);
	              });
}

TypedValueRef& TraceSanitizer::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                                 const std::function<void()>& fwrapper, Type resultType,
                                                 const std::vector<TypedValueRef>& arguments,
                                                 FunctionAttributes fnAttrs) {
	return traced({StepKind::Plain, "nautilus call", resultType, detailOf({identityOf(*definition), attrBits(fnAttrs)}),
	               arguments},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceNautilusCall(definition, fwrapper, resultType, arguments, fnAttrs);
	              });
}

TypedValueRef& TraceSanitizer::traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
                                                                      const std::function<void()>& fwrapper,
                                                                      Type resultType,
                                                                      const std::vector<TypedValueRef>& arguments,
                                                                      FunctionAttributes fnAttrs) {
	return traced({StepKind::Plain, "nautilus call", resultType,
	               detailOf({identityOf(*definition), attrBits(fnAttrs), 1}), arguments},
	              [&](NirTracer& t) -> TypedValueRef& {
		              return t.traceNautilusCallWithExceptionHandling(definition, fwrapper, resultType, arguments,
		                                                              fnAttrs);
	              });
}

TypedValueRef& TraceSanitizer::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                        const std::function<void()>& fwrapper) {
	return traced({StepKind::Plain, "function address", Type::ptr, identityOf(*definition), {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceNautilusFunctionPtr(definition, fwrapper); });
}

bool TraceSanitizer::traceBool(TypedValueRef value, double probability) {
	return traced({StepKind::Branch, "if", Type::v, 0, {value}},
	              [&](NirTracer& t) -> bool { return t.traceBool(value, probability); });
}

TypedValueRef& TraceSanitizer::traceShortCircuit(TypedValueRef left) {
	if (!tracer_.session_->shortCircuit_) {
		result_ = left; // nothing is recorded
		return result_;
	}
	return traced({StepKind::Plain, "left operand", Type::b, 0, {left}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceShortCircuit(left); });
}

TypedValueRef& TraceSanitizer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
                                                    double probability) {
	return traced(
	    {StepKind::Plain, toString(op), Type::b, op, {marker, right}, !tracer_.session_->shortCircuit_},
	    [&](NirTracer& t) -> TypedValueRef& { return t.traceShortCircuitEnd(op, marker, right, probability); });
}

void TraceSanitizer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	const uint64_t name = attributes.name == nullptr ? 0 : detailOf(std::string_view(attributes.name));
	Step step {StepKind::Construct, "region", Type::v, name, {}};
	if (!shared_->repeating) {
		return traced(std::move(step), [&](NirTracer& t) { t.traceRegion(regionFunction, attributes); });
	}
	if (const auto id = repeatStep(std::move(step)); id != nir::NONE) {
		const auto entry = trace().recs[id].a;
		repeatScope(regionFunction, Kind::Region, entry, trace().blocks[entry].scopeExit);
	}
}

TypedValueRef& TraceSanitizer::traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                                          std::span<const uint32_t> immediates, uint8_t flags) {
	return traced(
	    {StepKind::Plain, "extension operation", Type::v,
	     detailOf({opcode, resultType, flags, detailOf(std::as_bytes(immediates))}),
	     std::vector<TypedValueRef>(inputs.begin(), inputs.end())},
	    [&](NirTracer& t) -> TypedValueRef& { return t.traceExtOp(opcode, resultType, inputs, immediates, flags); });
}

TypedValueRef TraceSanitizer::extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	return tracer_.extensionConstant(type, bytes);
}

std::span<const std::byte> TraceSanitizer::bytesOfConstant(const TypedValueRef& ref) const {
	return tracer_.bytesOfConstant(ref);
}

TypedValueRef& TraceSanitizer::traceData(std::span<const std::byte> bytes, size_t align) {
	return traced({StepKind::Plain, "constant data", Type::ptr, detailOf({detailOf(bytes), align}), {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceData(bytes, align); });
}

TypedValueRef& TraceSanitizer::traceBinding(std::string_view name, size_t size, size_t align) {
	return traced({StepKind::Plain, "binding", Type::ptr, detailOf({detailOf(name), size, align}), {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceBinding(name, size, align); });
}

TypedValueRef& TraceSanitizer::traceRuntimeBinding(const runtime_binding::Entry& entry) {
	return traced({StepKind::Plain,
	               "binding",
	               Type::ptr,
	               detailOf({detailOf(std::string_view(entry.identity)), entry.size, entry.align}),
	               {}},
	              [&](NirTracer& t) -> TypedValueRef& { return t.traceRuntimeBinding(entry); });
}

void TraceSanitizer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                             std::function<void()>& elseArm) {
	Step step {StepKind::Construct, "If", Type::v, 0, {condition}};
	if (!shared_->repeating) {
		return traced(std::move(step), [&](NirTracer& t) { t.traceIf(condition, probability, thenArm, elseArm); });
	}
	if (const auto id = repeatStep(std::move(step)); id != nir::NONE) {
		const auto entry = trace().recs[id].a, exit = entry + 1; // as `NirTracer::traceIf` makes them
		const bool direction = takeBranch(trace().blocks[entry].ops.back());
		repeatScope(direction ? thenArm : elseArm, Kind::Arm, shared_->block, exit);
	}
}

void TraceSanitizer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
                               const LoopAttributes& attributes) {
	Step loop {StepKind::Construct, "loop", Type::v, detailOf({attributes.word(), step != nullptr ? 1u : 0u}), {}};
	if (!shared_->repeating) {
		return traced(std::move(loop), [&](NirTracer& t) { t.traceLoop(header, body, step, attributes); });
	}
	const auto id = repeatStep(std::move(loop));
	if (id == nir::NONE) {
		return;
	}
	const auto headerBlock = trace().recs[id].a; // and the others as `NirTracer::traceLoop` makes them
	const auto bodyBlock = headerBlock + 1;
	const auto stepBlock = step != nullptr ? headerBlock + 3 : headerBlock;
	for (;;) {
		shared_->loopDirection = false;
		repeatScope(header, Kind::LoopHeader, headerBlock, nir::NONE);
		if (!shared_->loopDirection || isPaused()) {
			return;
		}
		try {
			repeatScope(body, Kind::LoopBody, bodyBlock, stepBlock);
		} catch (const PausedPass&) {
			if (shared_->exit != ExitKind::Break && shared_->exit != ExitKind::Continue) {
				throw;
			}
		}
		if (shared_->exit == ExitKind::Break || shared_->exit == ExitKind::Continue) {
			if (std::exchange(shared_->exit, ExitKind::None) == ExitKind::Break) {
				return;
			}
		}
		if (step != nullptr && !isPaused()) {
			repeatScope(*step, Kind::LoopStep, stepBlock, headerBlock);
		}
	}
}

void TraceSanitizer::traceLoopAttributes(const LoopAttributes& attributes) {
	if (attributes.word() == 0) {
		return; // nothing said, and nothing recorded
	}
	traced({StepKind::Plain, "loop attributes", Type::v, attributes.word(), {}},
	       [&](NirTracer& t) { t.traceLoopAttributes(attributes); });
}

void TraceSanitizer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	Step step {StepKind::Branch, "loop condition", Type::v, 0, {condition}};
	if (shared_->repeating) {
		shared_->loopDirection = repeatBranch(std::move(step));
		return;
	}
	traced(std::move(step), [&](NirTracer& t) { t.traceLoopCondition(condition, probability); });
}

void TraceSanitizer::traceBreak() {
	Step step {StepKind::Exit, "Break", Type::v, 0, {}};
	if (shared_->repeating) {
		repeatExit(std::move(step), ExitKind::Break);
	}
	traced(std::move(step), [](NirTracer& t) { t.traceBreak(); });
	__builtin_unreachable();
}

void TraceSanitizer::traceContinue() {
	Step step {StepKind::Exit, "Continue", Type::v, 0, {}};
	if (shared_->repeating) {
		repeatExit(std::move(step), ExitKind::Continue);
	}
	traced(std::move(step), [](NirTracer& t) { t.traceContinue(); });
	__builtin_unreachable();
}

void TraceSanitizer::traceExplicitReturn(Type type, const TypedValueRef& ref) {
	Step step {StepKind::Exit, "Return", type, 0, {ref}};
	if (shared_->repeating) {
		repeatExit(std::move(step), ExitKind::Return);
	}
	traced(std::move(step), [&](NirTracer& t) { t.traceExplicitReturn(type, ref); });
	__builtin_unreachable();
}

void TraceSanitizer::invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
	tracer_.invalidExit(message, hint, at);
}

void TraceSanitizer::allocateValRef(ValueRef ref) {
	if (!shared_->repeating) {
		if (tracer_.paused_) {
			return;
		}
		tracer_.allocateValRef(ref);
	}
	if (ref != 0) {
		++references_[ref];
		alive_ += mixReference(ref);
	}
}

void TraceSanitizer::freeValRef(ValueRef ref) {
	if (!shared_->repeating) {
		if (tracer_.paused_) {
			return;
		}
		tracer_.freeValRef(ref);
	}
	// a value that was made outside of a scope and is released in it is counted by the scope that took it
	const auto& open = shared_->open;
	for (auto it = open.rbegin(); it != open.rend(); ++it) {
		auto& scope = **it;
		const auto references = scope.references_.find(ref);
		if (references == scope.references_.end()) {
			continue;
		}
		scope.alive_ -= mixReference(ref);
		if (--references->second == 0) {
			scope.references_.erase(references);
			if (std::none_of(open.begin(), open.end(), [&](const auto* s) { return s->references_.contains(ref); })) {
				value(ref).destroyedIn = scope.pass_;
			}
		}
		return;
	}
}

__attribute__((noinline)) void TraceSanitizer::pushStaticVal(void* ptr, size_t size) {
	StaticVal val {ptr, size, nullptr, nullptr};
	const void* const here = __builtin_frame_address(0);
	const void* const root = tracer_.state ? tracer_.state->tagRecorder.root() : nullptr;
	if (root != nullptr && ptr > here && ptr < root) {
		// a local variable is below the frame address of its function, and above the one of what that calls
		visitFrames(root, [&](const void* frame, const void* caller) {
			val.frame = frame;
			val.caller = caller;
			return frame > ptr;
		});
	}
	staticVals_.push_back(val);
	if (!shared_->repeating) {
		tracer_.pushStaticVal(ptr, size);
	}
}

void TraceSanitizer::popStaticVal() {
	if (staticVals_.empty()) {
		unbalancedStaticVal_ = true; // `checkEnd` reports it
		return;
	}
	staticVals_.pop_back();
	if (!shared_->repeating) {
		tracer_.popStaticVal();
	}
}

} // namespace nautilus::tracing::nirtrace
