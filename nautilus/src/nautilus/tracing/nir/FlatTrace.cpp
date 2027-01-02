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
