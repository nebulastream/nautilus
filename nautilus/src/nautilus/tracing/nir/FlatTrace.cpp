#include "nautilus/tracing/nir/FlatTrace.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/nir/ControlFlow.hpp"
#include "nautilus/nir/Operands.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>

namespace nautilus::tracing::nirtrace {

namespace {

/// The capacity of the tables of the records of a thread's first trace.
constexpr size_t INITIAL_RECORDS = 256;

constexpr size_t roundUpToPowerOfTwo(size_t n) {
	size_t p = 16;
	while (p < n) {
		p *= 2;
	}
	return p;
}

} // namespace

// ---- TagMap ------------------------------------------------------------------------------------------------------

TagMap::TagMap(size_t expected) {
	capacity_ = roundUpToPowerOfTwo(expected * 2);
	table_ = static_cast<Entry*>(std::calloc(capacity_, sizeof(Entry)));
	if (table_ == nullptr) {
		throw std::bad_alloc();
	}
	mask_ = capacity_ - 1;
	limit_ = capacity_ / 8 * 5;
}

TagMap::~TagMap() {
	std::free(table_);
}

Snapshot TagMap::keyOf(uint32_t op) const {
	for (size_t i = 0; i < capacity_; ++i) {
		if (table_[i].epoch == epoch_ && table_[i].op == op) {
			return table_[i].key;
		}
	}
	return {};
}

void TagMap::erase(const Snapshot& key) {
	size_t hole = hashOf(key) & mask_;
	while (table_[hole].epoch == epoch_) {
		if (table_[hole].key == key) {
			break;
		}
		hole = (hole + 1) & mask_;
	}
	if (table_[hole].epoch != epoch_) {
		return;
	}
	--size_;
	freeKey_ = {};
	// shift back the entries of the probe sequence that would not be found past the hole
	size_t next = hole;
	for (;;) {
		next = (next + 1) & mask_;
		if (table_[next].epoch != epoch_) {
			break;
		}
		const size_t home = hashOf(table_[next].key) & mask_;
		// the entry may move into the hole if its home is not in the cyclic range (hole, next]
		const bool between = hole <= next ? (hole < home && home <= next) : (hole < home || home <= next);
		if (!between) {
			table_[hole] = table_[next];
			hole = next;
		}
	}
	table_[hole].epoch = 0;
}

void TagMap::grow() {
	Entry* old = table_;
	const size_t oldCapacity = capacity_;
	freeKey_ = {}; // its slot is one of the old table
	// fewer rehashes of the entries a long trace adds: four times up to 64 K slots, then twice
	capacity_ *= capacity_ < 65536 ? 4 : 2;
	table_ = static_cast<Entry*>(std::calloc(capacity_, sizeof(Entry)));
	if (table_ == nullptr) {
		table_ = old;
		capacity_ = oldCapacity;
		throw std::bad_alloc();
	}
	mask_ = capacity_ - 1;
	limit_ = capacity_ / 8 * 5;
	for (size_t i = 0; i < oldCapacity; ++i) {
		if (old[i].epoch == epoch_) {
			size_t slot = hashOf(old[i].key) & mask_;
			while (table_[slot].epoch == epoch_) {
				slot = (slot + 1) & mask_;
			}
			table_[slot] = old[i];
		}
	}
	std::free(old);
}

void TagMap::clear(size_t keepCapacity) {
	size_ = 0;
	freeKey_ = {};
	if (capacity_ > keepCapacity) {
		// one very large trace must not leave every later small one a table it never fills
		std::free(table_);
		capacity_ = 64;
		table_ = static_cast<Entry*>(std::calloc(capacity_, sizeof(Entry)));
		if (table_ == nullptr) {
			throw std::bad_alloc();
		}
		mask_ = capacity_ - 1;
		limit_ = capacity_ / 8 * 5;
		epoch_ = 1;
		return;
	}
	if (++epoch_ == 0) {
		// the epoch wrapped: stale entries could look current again
		std::memset(static_cast<void*>(table_), 0, capacity_ * sizeof(Entry));
		epoch_ = 1;
	}
}

void TagMap::setSlow(const Snapshot& key, uint32_t op) {
	if (size_ >= limit_) {
		grow();
	}
	size_t slot = hashOf(key) & mask_;
	while (table_[slot].epoch == epoch_ && table_[slot].key != key) {
		slot = (slot + 1) & mask_;
	}
	size_ += table_[slot].epoch != epoch_ ? 1 : 0;
	table_[slot] = Entry {key, op, epoch_};
}

// ---- FlatTrace ---------------------------------------------------------------------------------------------------

FlatTrace::FlatTrace(nir::Module& module) : module_(&module) {
	setRecordCapacity(INITIAL_RECORDS);
	blocks.reserve(8);
	// record 0 is "no value"
	recs.push_back(nir::Inst {});
	meta.push_back({});
	createBlock();
}

void FlatTrace::recycle(RecordList& ops) {
	// only the memory of a list that outgrew its place in the block; one that grew very large is not worth keeping
	if (!ops.isInline() && ops.capacity() <= 4096 && spareLists_.size() < 1024) {
		ops.clear();
		spareLists_.push_back(std::move(ops));
	}
}

uint32_t FlatTrace::appendGrowing(uint32_t block, const nir::Inst& inst, uint8_t flags) {
	const auto copy = inst; // may be a record
	if (recs.size() == recs.capacity()) {
		setRecordCapacity(recs.capacity() * 2);
	}
	auto& ops = blocks[block].ops;
	if (ops.isInline() && !spareLists_.empty()) {
		// the memory of a list that an earlier trace used
		RecordList spare = std::move(spareLists_.back());
		spareLists_.pop_back();
		spare.append(ops.begin(), ops.end());
		ops = std::move(spare);
	} else {
		ops.makeRoom();
	}
	return appendTo(block, copy, flags);
}

void FlatTrace::recycleBlocks() {
	for (auto& block : blocks) {
		recycle(block.ops);
	}
	blocks.clear();
}

void FlatTrace::reset(nir::Module& module) {
	module_ = &module;
	recycleBlocks();
	// a trace that outgrew the usual size does not keep its tables
	recs.truncate(0);
	meta.truncate(0);
	if (recs.capacity() > (1u << 20)) {
		setRecordCapacity(INITIAL_RECORDS);
	}
	regionLog.clear();
	conds.clear();
	allocas.clear();
	parameters.clear();
	returns.clear();
	regions.clear();
	currentRegion = NO_FLAT_REGION;
	currentBlock_ = 0;
	cursor_ = 0;
	openCheckpoints_ = 0;
	predLog_.clear();
	tagLog_.clear();
	tags.clear();
	recs.push_back(nir::Inst {});
	meta.push_back({});
	createBlock();
}

uint32_t FlatTrace::addParameter(const nir::Inst& inst, Type type) {
	if (recs.size() == recs.capacity()) {
		setRecordCapacity(recs.capacity() * 2);
	}
	const auto id = static_cast<uint32_t>(recs.size());
	recs.push_back(inst);
	meta.push_back(RecordMeta {id, type, 0});
	return id;
}

uint32_t FlatTrace::createBlock() {
	const auto id = static_cast<uint32_t>(blocks.size());
	blocks.emplace_back();
	// a block belongs to the region that was open when it was made; a region's entry block is re-stamped by addRegion
	blocks.back().region = currentRegion;
	return id;
}

void FlatTrace::blockOutOfBounds(uint32_t index) {
	throw RuntimeException("Cannot set current block to out of bounds index: " + std::to_string(index));
}

namespace {
/// Out of line, so that a replay does not save registers for the message.
[[noreturn]] __attribute__((noinline)) void outOfBounds(uint32_t cursor) {
	throw RuntimeException("Current operation index out of bounds: " + std::to_string(cursor));
}
} // namespace

uint32_t FlatTrace::recordAhead() {
	for (;;) {
		const auto& ops = blocks[currentBlock_].ops;
		if (cursor_ >= ops.size()) {
			return nir::NONE;
		}
		const auto id = ops[cursor_];
		const auto flags = meta[id].flags;
		if ((flags & (RecJump | RecConstant)) == 0) [[likely]] {
			return id;
		}
		if ((flags & RecConstant) != 0) {
			passConstant(id);
			++cursor_;
		} else {
			setCurrentBlock(recs[id].a);
		}
	}
}

void FlatTrace::passExitDestructors() {
	for (;;) {
		const auto block = currentBlock_;
		const auto cursor = cursor_;
		const auto id = recordAhead();
		if (id == nir::NONE || (meta[id].flags & RecGroup) != 0 ||
		    recs[id].op != static_cast<uint16_t>(nir::Op::Call)) {
			// back in front of the jumps, one of which may be the exit
			currentBlock_ = block;
			cursor_ = cursor;
			return;
		}
		++cursor_;
	}
}

uint32_t FlatTrace::operationAhead() {
	const auto id = recordAhead();
	if (id == nir::NONE || recs[id].op == static_cast<uint16_t>(nir::Op::CondBr) ||
	    recs[id].op == static_cast<uint16_t>(nir::Op::Ret)) {
		return nir::NONE;
	}
	return id;
}

bool FlatTrace::atBranch() {
	const auto id = recordAhead();
	return id != nir::NONE && recs[id].op == static_cast<uint16_t>(nir::Op::CondBr) &&
	       conds[recs[id].c].shortCircuit == 0;
}

FlatTrace::Stop FlatTrace::walk(uint32_t& block, uint32_t end) const {
	// a cycle without a branch does not stop
	for (auto steps = blocks.size(); steps != 0; --steps) {
		const auto& at = blocks[block];
		if (block == end || at.ops.size() == 0) {
			// a block that is not recorded yet is where `Break()` or `Continue()` goes
			return Stop::End;
		}
		if (at.scopeExit != nir::NONE) {
			block = at.scopeExit; // the branches in between are those of another scope
			continue;
		}
		const auto& last = recs[at.ops.back()];
		if (last.op == static_cast<uint16_t>(nir::Op::Br)) {
			block = last.a;
			continue;
		}
		if (last.op == static_cast<uint16_t>(nir::Op::Ret)) {
			return Stop::End;
		}
		if (last.op != static_cast<uint16_t>(nir::Op::CondBr)) {
			return Stop::None; // the block that is being recorded
		}
		const auto& cond = conds[last.c];
		if (cond.shortCircuit != 0) {
			// C++ evaluates both operands
			block = cond.shortCircuit == SHORT_CIRCUIT_AND ? last.b : cond.falseBlock;
			continue;
		}
		if (cond.pass != 0) {
			return Stop::Branch;
		}
		// no pass decided it: the end of a loop header, or a construct that every path left
		return last.b == end ? Stop::End : Stop::LeftConstruct;
	}
	return Stop::None;
}

uint32_t FlatTrace::branchAhead(uint32_t& block, uint32_t end) const {
	return walk(block, end) == Stop::Branch ? recs[blocks[block].ops.back()].c : nir::NONE;
}

bool FlatTrace::findWay(uint32_t block, uint32_t end, Goal goal) {
	way.clear();
	search_.clear();
	searched_.resize(std::max(searched_.size(), conds.size()), 0);
	if (++searchId_ == 0) {
		std::fill(searched_.begin(), searched_.end(), 0);
		searchId_ = 1;
	}
	// true if the goal is where the decision `link` leads; otherwise the search goes on from there
	const auto reach = [&](uint32_t at, uint32_t parent, uint32_t link) {
		const auto stop = walk(at, end);
		if (stop != Stop::Branch) {
			return stop == Stop::End ? goal != Goal::OpenBranch : stop == Stop::LeftConstruct && goal == Goal::Any;
		}
		const auto cond = recs[blocks[at].ops.back()].c;
		if (goal == Goal::End ? conds[cond].leadsOut : !conds[cond].falseExplored) {
			return true;
		}
		if (searched_[cond] != searchId_) {
			searched_[cond] = searchId_;
			search_.push_back({at, parent, link});
		}
		return false;
	};
	if (reach(block, nir::NONE, nir::NONE)) {
		return true;
	}
	for (uint32_t i = 0; i < search_.size(); ++i) {
		const auto branch = recs[blocks[search_[i].block].ops.back()];
		const auto cond = branch.c;
		// the false side first: it is the exit of a loop, and skips the body of an `if`
		for (const bool side : {false, true}) {
			if (!side && !conds[cond].falseExplored) {
				continue;
			}
			const auto target = side ? branch.b : conds[cond].falseBlock;
			auto link = cond << 1 | static_cast<uint32_t>(side);
			if (!reach(target, i, link)) {
				continue;
			}
			for (auto node = i;; node = search_[node].parent) {
				way.push_back(link);
				if (goal == Goal::End) {
					conds[link >> 1].leadsOut = true;
					conds[link >> 1].wayOut = (link & 1) != 0;
				}
				link = search_[node].link;
				if (link == nir::NONE) {
					return true;
				}
			}
		}
	}
	return false;
}

const nir::Inst& FlatTrace::currentRecord() {
	// not by currentRecordId(): this runs several times for every branch that a pass follows
	const auto id = recordAhead();
	if (id == nir::NONE) [[unlikely]] {
		outOfBounds(cursor_);
	}
	return recs[id];
}

uint32_t FlatTrace::currentRecordId() {
	const auto id = recordAhead();
	if (id == nir::NONE) [[unlikely]] {
		outOfBounds(cursor_);
	}
	return id;
}

TypedValueRef FlatTrace::consumeOperation() {
	// the replay's hot path: look through the jumps a merge or a region boundary added, take the operation's result,
	// and step over its records
	const FlatBlock* block = &blocks[currentBlock_];
	const uint32_t* ids = block->ops.begin();
	uint32_t cursor = cursor_;
	uint32_t first;
	for (;;) {
		if (cursor >= block->ops.size()) [[unlikely]] {
			outOfBounds(cursor);
		}
		first = ids[cursor];
		const auto flags = meta[first].flags;
		if ((flags & (RecJump | RecConstant)) == 0) [[likely]] {
			break;
		}
		if ((flags & RecConstant) != 0) {
			++cursor;
			continue;
		}
		setCurrentBlock(recs[first].a);
		cursor = cursor_;
		block = &blocks[currentBlock_];
		ids = block->ops.begin();
	}
	const TypedValueRef result(meta[first].result, meta[first].type);
	// the operation is the record and those after it that are not the start of another
	const auto count = static_cast<uint32_t>(block->ops.size());
	uint8_t flags;
	for (;;) {
		if (++cursor >= count) [[unlikely]] {
			outOfBounds(cursor);
		}
		flags = meta[ids[cursor]].flags;
		if ((flags & (RecGroup | RecJump)) != 0) {
			break;
		}
		if ((flags & RecConstant) != 0) [[unlikely]] {
			passConstant(ids[cursor]);
		}
	}
	cursor_ = cursor;
	if ((flags & RecJump) != 0) {
		setCurrentBlock(recs[ids[cursor]].a);
	}
	return result;
}

bool FlatTrace::checkTag(const Snapshot& snapshot, const OperandConstants& constants) {
	// the operation exists: it is reached again, which is a control-flow merge
	const auto op = tags.find(snapshot);
	if (op != nir::NONE) {
		lastMerge_ = snapshot; // for the diagnostic of a constant loop, which this merge may turn out to be
		processControlFlowMerge(op, constants);
		return false;
	}
	return true;
}

uint32_t FlatTrace::addJump(uint32_t target, const Snapshot* snapshot) {
	nir::Inst inst {};
	inst.op = static_cast<uint16_t>(nir::Op::Br);
	inst.a = target;
	const auto id = append(inst, RecJump);
	if (snapshot != nullptr) {
		markOperation(id, snapshot, TypedValueRef(0, Type::v));
	}
	return id;
}

uint32_t FlatTrace::processControlFlowMerge(uint32_t op, const OperandConstants& constants) {
	const uint32_t referenceIndex = meta[op].block;
	if (referenceIndex == currentBlock_) {
		throw ConstantLoopError();
	}
	const uint32_t merged = createBlock();
	blocks[merged].merge = true;
	// the tail of the reference block from the operation on moves to the merge block; the ids of a block increase
	auto& reference = blocks[referenceIndex];
	const auto position =
	    static_cast<size_t>(std::lower_bound(reference.ops.begin(), reference.ops.end(), op) - reference.ops.begin());
	auto& mergeBlock = blocks[merged];
	mergeBlock.ops.append(reference.ops.begin() + position, reference.ops.end());
	for (auto id : mergeBlock.ops) {
		meta[id].block = merged;
	}
	reference.ops.truncate(position);

	const auto mergeConstant = [&](nir::Ref nir::Inst::* operand, nir::Ref constant) {
		const nir::Ref recorded = recs[op].*operand;
		if (constant == nir::NONE || recorded == constant) {
			return;
		}
		nir::Ref variable = recorded;
		if (nir::isConstRef(recorded)) {
			// every path that reached the operation so far passes the end of the reference block
			nir::Inst declaration {};
			declaration.op = static_cast<uint16_t>(nir::Op::Var);
			declaration.type = module_->consts.record(recorded).type;
			declaration.a = recorded;
			variable = appendTo(referenceIndex, declaration, RecConstant);
			recs[op].*operand = variable;
		} else if ((meta[recorded].flags & RecConstant) == 0) {
			return; // a value: the paths differ in more than a constant (NAUT-T006)
		}
		nir::Inst assignment {};
		assignment.op = static_cast<uint16_t>(nir::Op::Assign);
		assignment.type = static_cast<uint8_t>(nir::TypeId::Void);
		assignment.a = variable;
		assignment.b = constant;
		appendTo(currentBlock_, assignment, RecConstant);
	};
	mergeConstant(&nir::Inst::a, constants.a);
	mergeConstant(&nir::Inst::b, constants.b);

	nir::Inst jump {};
	jump.op = static_cast<uint16_t>(nir::Op::Br);
	jump.a = merged;
	appendTo(referenceIndex, jump, RecJump);
	appendTo(currentBlock_, jump, RecJump);

	mergeBlock.preds.push_back(referenceIndex);
	mergeBlock.preds.push_back(currentBlock_);
	const auto previousCurrent = currentBlock_;
	setCurrentBlock(merged);

	// the successors of the moved tail now have the merge block as their predecessor
	nir::Inst last = recs[blocks[merged].ops.back()];
	forEachTarget(last, [&](uint32_t& target) {
		auto& preds = blocks[target].preds;
		std::replace(preds.begin(), preds.end(), referenceIndex, merged);
		std::replace(preds.begin(), preds.end(), previousCurrent, merged);
	});
	return merged;
}

uint32_t FlatTrace::splitShortCircuit(uint32_t marker, bool isAnd, uint32_t probability) {
	const uint32_t head = meta[marker].block;
	const uint32_t rhs = createBlock();
	const uint32_t join = createBlock();
	blocks[rhs].region = blocks[head].region;
	// the ids of a block increase, and so do those of the two halves: the branch that ends the head is a new record
	auto& headOps = blocks[head].ops;
	const auto position =
	    static_cast<size_t>(std::upper_bound(headOps.begin(), headOps.end(), marker) - headOps.begin());
	auto& rhsOps = blocks[rhs].ops;
	rhsOps.append(headOps.begin() + position, headOps.end());
	for (auto id : rhsOps) {
		meta[id].block = rhs;
	}
	headOps.truncate(position);
	if (!rhsOps.empty()) {
		// the successors of the moved records have the new block as their predecessor
		nir::Inst last = recs[rhsOps.back()];
		forEachTarget(last, [&](uint32_t& target) {
			auto& preds = blocks[target].preds;
			std::replace(preds.begin(), preds.end(), head, rhs);
		});
	}
	const auto condIndex = static_cast<uint32_t>(conds.size());
	conds.push_back({probability, isAnd ? join : rhs});
	conds.back().falseExplored = true;
	conds.back().shortCircuit = isAnd ? SHORT_CIRCUIT_AND : SHORT_CIRCUIT_OR;
	nir::Inst branch {};
	branch.op = static_cast<uint16_t>(nir::Op::CondBr);
	branch.a = marker;
	branch.b = isAnd ? rhs : join;
	branch.c = condIndex;
	// an operation of its own: a replay steps over the marker and then enters the block of the right operand
	appendTo(head, branch, RecGroup);
	addPred(rhs, head);
	addPred(join, head);
	if (currentBlock_ == head) {
		currentBlock_ = rhs;
		cursor_ = blocks[rhs].ops.empty() ? 0 : static_cast<uint32_t>(blocks[rhs].ops.size() - 1);
	}
	return join;
}

bool FlatTrace::isShortCircuit(uint32_t marker) const {
	const auto& ops = blocks[meta[marker].block].ops;
	const auto next = std::upper_bound(ops.begin(), ops.end(), marker);
	return next != ops.end() && recs[*next].op == static_cast<uint16_t>(nir::Op::CondBr) &&
	       conds[recs[*next].c].shortCircuit != 0;
}

void FlatTrace::enterShortCircuit() {
	const auto& ops = blocks[currentBlock_].ops;
	if (cursor_ >= ops.size()) {
		return;
	}
	const auto& record = recs[ops[cursor_]];
	if (record.op != static_cast<uint16_t>(nir::Op::CondBr)) {
		return;
	}
	const auto& cond = conds[record.c];
	if (cond.shortCircuit != 0) {
		setCurrentBlock(cond.shortCircuit == SHORT_CIRCUIT_AND ? record.b : cond.falseBlock);
	}
}

uint32_t FlatTrace::operandThatIsUsedLater() {
	struct Operand {
		uint32_t entry, marker;
	};
	std::vector<Operand> operands;
	const auto count = static_cast<uint32_t>(blocks.size());
	nir::BlockLists successors, predecessors;
	successors.clear();
	if (std::any_of(conds.begin(), conds.end(), [](const auto& cond) { return cond.shortCircuit != 0; })) {
		for (const auto& block : blocks) {
			if (!block.ops.empty()) {
				auto& last = recs[block.ops.back()];
				forEachTarget(last, [&](uint32_t& target) { successors.items.push_back(target); });
				if (last.op == static_cast<uint16_t>(nir::Op::CondBr) && conds[last.c].shortCircuit != 0) {
					const auto& cond = conds[last.c];
					operands.push_back({cond.shortCircuit == SHORT_CIRCUIT_AND ? last.b : cond.falseBlock, last.a});
				}
			}
			successors.endList();
		}
	}
	if (operands.empty()) {
		return 0;
	}
	predecessors.invert(count, successors);
	nir::ReversePostorder order;
	order.compute(count, successors);
	nir::DominatorTree dominators;
	dominators.compute(order, predecessors);

	uint32_t marker = 0;
	for (const auto block : order.blocks) {
		for (const auto id : blocks[block].ops) {
			const auto& record = recs[id];
			const auto visit = [&](const uint32_t& ref) {
				if (marker != 0 || !nir::isValueRef(ref) || ref == 0 || meta[ref].block == block) {
					return;
				}
				const auto definition = meta[ref].block;
				if (dominators.dominates(definition, block)) {
					return; // nearly always
				}
				for (const auto& operand : operands) {
					if (dominators.dominates(operand.entry, definition) &&
					    !dominators.dominates(operand.entry, block)) {
						marker = operand.marker;
						return;
					}
				}
			};
			// a branch has no lists before the function is written out
			if (record.op == static_cast<uint16_t>(nir::Op::CondBr)) {
				visit(record.a);
			} else if (record.op != static_cast<uint16_t>(nir::Op::Br)) {
				nir::forEachRef(record, module_->extra.data(), nir::Level::PreSSA, visit);
			}
			if (marker != 0) {
				return marker;
			}
		}
	}
	return 0;
}

FlatTrace::Checkpoint FlatTrace::checkpoint(uint32_t entryBlock) {
	Checkpoint cp;
	cp.records = static_cast<uint32_t>(recs.size());
	cp.blocks = static_cast<uint32_t>(blocks.size());
	cp.conds = static_cast<uint32_t>(conds.size());
	cp.allocas = static_cast<uint32_t>(allocas.size());
	cp.returns = static_cast<uint32_t>(returns.size());
	cp.regions = static_cast<uint32_t>(regions.size());
	cp.entryBlock = entryBlock;
	cp.currentRegion = currentRegion;
	cp.predLog = predLog_.size();
	cp.tagLog = tagLog_.size();
	cp.regionLogSize = regionLog.size();
	++openCheckpoints_;
	return cp;
}

void FlatTrace::addPred(uint32_t block, uint32_t pred) {
	blocks[block].preds.push_back(pred);
	if (openCheckpoints_ > 0) {
		predLog_.push_back(block);
	}
}

void FlatTrace::release(const Checkpoint&) {
	--openCheckpoints_;
	if (openCheckpoints_ == 0) {
		predLog_.clear();
		tagLog_.clear();
	}
}

void FlatTrace::rollback(const Checkpoint& cp) {
	// only the tag-map entries the scope added: an arm that restarts at a native branch usually added none, and a walk
	// of the table per restart would make a chain of such arms quadratic
	while (tagLog_.size() > cp.tagLog) {
		tags.erase(tagLog_.back());
		tagLog_.pop_back();
	}
	// the predecessors added to blocks that existed before the checkpoint (the others are dropped below)
	while (predLog_.size() > cp.predLog) {
		const auto block = predLog_.back();
		predLog_.pop_back();
		if (block < cp.blocks) {
			blocks[block].preds.pop_back();
		}
	}
	// the entry block of the scope keeps the records it had; every other older block got none
	auto& entry = blocks[cp.entryBlock].ops;
	entry.truncate(static_cast<size_t>(std::lower_bound(entry.begin(), entry.end(), cp.records) - entry.begin()));
	while (blocks.size() > cp.blocks) {
		recycle(blocks.back().ops);
		blocks.pop_back();
	}
	recs.truncate(cp.records);
	meta.truncate(cp.records);
	conds.resize(cp.conds);
	allocas.resize(cp.allocas);
	returns.resize(cp.returns);
	regions.resize(cp.regions);
	regionLog.resize(cp.regionLogSize);
	currentRegion = cp.currentRegion;
	cursor_ = 0;
	release(cp);
}

FlatRegion FlatTrace::addRegion(const RegionAttributes& attributes, uint32_t entryBlock) {
	const auto index = static_cast<FlatRegion>(regions.size());
	regions.push_back(FlatRegionSpec {attributes, currentRegion});
	blocks[entryBlock].region = index;
	return index;
}

FlatRegion FlatTrace::setCurrentRegion(FlatRegion region) {
	const auto previous = currentRegion;
	currentRegion = region;
	regionLog.emplace_back(static_cast<uint32_t>(recs.size()), region);
	return previous;
}

FlatRegion FlatTrace::commonRegionAncestor(FlatRegion first, FlatRegion second) const {
	for (auto outer = first; outer != NO_FLAT_REGION && outer < regions.size(); outer = regions[outer].parent) {
		for (auto inner = second; inner != NO_FLAT_REGION && inner < regions.size(); inner = regions[inner].parent) {
			if (inner == outer) {
				return outer;
			}
		}
	}
	return NO_FLAT_REGION;
}

void FlatTrace::collapseRegionSeams() {
	if (regions.empty()) {
		return;
	}
	const auto blockCount = static_cast<uint32_t>(blocks.size());
	std::vector<uint32_t> renumbering(blockCount, 0); // NONE for a block that is part of its predecessor now
	bool anyMerged = false;
	// One pass in index order is enough: along a chain of seams every link is absorbed by whichever block its
	// predecessor has become.
	for (uint32_t index = 1; index < blockCount; ++index) {
		auto& block = blocks[index];
		if (block.preds.size() != 1) {
			continue;
		}
		const auto predecessorIndex = block.preds.front();
		if (predecessorIndex == index || predecessorIndex >= blockCount || renumbering[predecessorIndex] == nir::NONE) {
			continue;
		}
		auto& predecessor = blocks[predecessorIndex];
		if (predecessor.ops.empty()) {
			continue;
		}
		const auto jumpId = predecessor.ops.back();
		const auto& jump = recs[jumpId];
		if (jump.op != static_cast<uint16_t>(nir::Op::Br) || jump.a != index) {
			continue;
		}
		predecessor.ops.pop_back();
		for (auto id : block.ops) {
			meta[id].block = predecessorIndex;
		}
		predecessor.ops.append(block.ops.begin(), block.ops.end());
		if (!block.ops.empty()) {
			forEachTarget(recs[block.ops.back()], [&](uint32_t& successor) {
				auto& preds = blocks[successor].preds;
				std::replace(preds.begin(), preds.end(), index, predecessorIndex);
			});
		}
		// the block now holds code of two regions, so it names the innermost one that contains both
		predecessor.region = commonRegionAncestor(predecessor.region, block.region);
		block.ops.clear();
		block.preds.clear();
		renumbering[index] = nir::NONE;
		anyMerged = true;
	}
	if (!anyMerged) {
		return;
	}
	// renumber the survivors densely, and everything that names a block with them
	uint32_t next = 0;
	for (auto& number : renumbering) {
		if (number != nir::NONE) {
			number = next++;
		}
	}
	for (uint32_t index = 0; index < blockCount; ++index) {
		const auto number = renumbering[index];
		if (number == nir::NONE) {
			continue;
		}
		auto& block = blocks[index];
		for (auto& pred : block.preds) {
			pred = renumbering[pred];
		}
		if (!block.ops.empty()) {
			forEachTarget(recs[block.ops.back()], [&](uint32_t& target) { target = renumbering[target]; });
		}
		if (number != index) {
			for (auto id : block.ops) {
				meta[id].block = number;
			}
			blocks[number] = std::move(block); // a smaller index: one that was moved or is part of its predecessor
		}
	}
	blocks.erase(blocks.begin() + next, blocks.end());
	// the tag map names records, which stay valid, but no scope replays this trace any more
	tags.clear();
	currentBlock_ = 0;
	cursor_ = 0;
}

uint32_t FlatTrace::recordOperationSlow(const nir::Inst& inst, const Snapshot& snapshot, Type type, uint32_t operands) {
	const auto id = append(inst);
	markOperation(id, &snapshot, TypedValueRef(type == Type::v ? 0 : id, type));
	meta[id].operands = operands;
	return id;
}

} // namespace nautilus::tracing::nirtrace
