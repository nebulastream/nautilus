#pragma once

#include "RecordList.hpp"
#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/tracing/Snapshot.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::tracing::nirtrace {

using FlatRegion = uint32_t;
inline constexpr FlatRegion NO_FLAT_REGION = 0xFFFFFFFFu;

/// An open-addressing map from the snapshot of an operation to the id of its first record.
class TagMap {
public:
	explicit TagMap(size_t expected = 32);
	TagMap(const TagMap&) = delete;
	TagMap& operator=(const TagMap&) = delete;
	~TagMap();
	/// The record id, or `nir::NONE`.
	[[nodiscard]] uint32_t find(const Snapshot& key) const {
		// a key without a tag (an operation of a function with explicit control flow) is never in the table: the probe
		// ends at a free slot
		size_t slot = hashOf(key) & mask_;
		while (table_[slot].epoch == epoch_) {
			if (table_[slot].key == key) {
				return table_[slot].op;
			}
			slot = (slot + 1) & mask_;
		}
		freeKey_ = key;
		freeSlot_ = slot;
		return nir::NONE;
	}
	/// @p key must have a tag.
	void set(const Snapshot& key, uint32_t op);
	/// Whether `find` did not have @p key last and its free slot can take it: then `setFree` puts it there.
	[[nodiscard]] bool isFree(const Snapshot& key) const {
		return freeKey_ == key && size_ < limit_ && table_[freeSlot_].epoch != epoch_;
	}
	void setFree(const Snapshot& key, uint32_t op) {
		table_[freeSlot_] = {key, op, epoch_};
		++size_;
	}
	/// The key of the operation @p op, or an empty one. Searches the table: for the text of an error.
	[[nodiscard]] Snapshot keyOf(uint32_t op) const;
	/// Empties the map in constant time (the entries of an earlier epoch count as free); a table that grew beyond
	/// @p keepCapacity slots is replaced by a small one, so the next trace of a thread starts with the table the last
	/// one needed and does not grow it again.
	void clear(size_t keepCapacity = 65536);
	[[nodiscard]] size_t size() const {
		return size_;
	}

private:
	struct Entry {
		Snapshot key;
		uint32_t op;
		uint32_t epoch; // a slot is in use if this is the map's current epoch
	};
	static size_t hashOf(const Snapshot& key) {
		const uint64_t h = key.getHash(); // mixed, best in its upper half
		return static_cast<size_t>(h ^ (h >> 32));
	}
	void setSlow(const Snapshot& key, uint32_t op);
	void grow();
	/// The key `find` did not have last and the free slot its probe ended at, where `set` puts it: an operation is
	/// looked up right before it is recorded.
	mutable Snapshot freeKey_;
	mutable size_t freeSlot_ = 0;
	/// Zero-filled, which is a free slot (epoch 0): obtained from `calloc`, so that a table no function fills costs a
	/// page map instead of a constructor per entry.
	Entry* table_ = nullptr;
	size_t capacity_ = 0, mask_ = 0, size_ = 0;
	size_t limit_ = 0; // of the size: at most 5/8 full
	uint32_t epoch_ = 1;
};

enum RecordFlags : uint8_t {
	/// The first record of a traced operation. The operation may be several records (a cast chain, a copy and its
	/// reconciling assign); the cursor of a replay steps over all of them.
	RecGroup = 1,
	/// A `br` that the cursor passes through: the ones a merge or a region boundary adds.
	RecJump = 2,
	/// A `var` or `assign` that a merge adds for a constant that differs between the paths (`OperandConstants`). It is
	/// of no traced operation, so the cursor steps over it.
	RecConstant = 4,
};

/// What the tracers need to know about a record without decoding it.
struct RecordMeta {
	/// For the first record of an operation: the value the operation handed to the `val` (its ref and type).
	uint32_t result = 0;
	Type type = Type::v;
	uint8_t flags = 0;
	/// The block the record is in. Updated for the moved tail of a split.
	uint32_t block = 0;
	/// For the first record of an operation: a hash of its operands for `ImplicitTracer::checkOperands`, 0 if it is not
	/// known.
	uint32_t operands = 0;
};

/// The operands of a binary operation that are constants, `NONE` for one that is a value. A constant has no record that
/// a path could write its own value to, so the merge has to know them.
struct OperandConstants {
	nir::Ref a = nir::NONE, b = nir::NONE;
};

struct FlatBlock {
	/// Record ids in execution order; strictly increasing, which is what lets a split find a position by search.
	RecordList ops;
	RecordList preds;
	FlatRegion region = NO_FLAT_REGION;
	/// For the entry block of a region or construct that was recorded to its end: the block after it. A replay finds
	/// the region it re-enters by the block its recorded path enters, and goes on at its exit.
	uint32_t scopeExit = nir::NONE;
	/// For the header of an explicit loop: the attributes its author gave it, as the block record holds them
	/// (13 §4.3.1).
	uint32_t loop = 0;
	/// What starts here: `ImplicitTracer::checkFunction` finds a construct by it, also one that every path left. What
	/// follows an iteration of an unrolled loop is a `Step`.
	enum class Scope : uint8_t { None, If, Loop, UnrolledLoop, Step, Region };
	Scope scope = Scope::None;
};

struct FlatRegionSpec {
	RegionAttributes attributes;
	FlatRegion parent = NO_FLAT_REGION;
};

/// The recording of one traced function (docs/plans/nautilus-0.4/01-tracing-frontend.md §6): NIR instructions at the
/// pre-SSA level in recording order, grouped into blocks that a control-flow merge splits and a region seam collapse
/// joins. The record index is the global id of an operation; a `val<T>` holds it as its value reference, and a tagged
/// operation is found again through the tag map by that id, which no split rewrites.
///
/// What a pass needs that follows a recording or merges with it is in `ReplayTrace`.
class FlatTrace {
public:
	explicit FlatTrace(nir::Module& module);
	/// Starts a new function recording into @p module, keeping the capacity of the tables so that the next trace of a
	/// thread allocates only what it outgrows.
	void reset(nir::Module& module);

	// ---- the records ----------------------------------------------------------------------------------------

	RecordTable<nir::Inst> recs;
	RecordTable<RecordMeta> meta;
	/// Where the current region changed: the id of the first record made in it, and the region. The regions of the
	/// records follow from it (`regionOfRecord`), which costs nothing per record; a block can hold the code of several
	/// regions after a seam collapses, so the region of a block alone cannot name the region of its instructions (D14).
	std::vector<std::pair<uint32_t, FlatRegion>> regionLog;
	/// The region that was open when record `id` was made.
	[[nodiscard]] FlatRegion regionOfRecord(uint32_t id) const {
		auto after = std::upper_bound(regionLog.begin(), regionLog.end(), id,
		                              [](uint32_t value, const auto& entry) { return value < entry.first; });
		return after == regionLog.begin() ? NO_FLAT_REGION : std::prev(after)->second;
	}
	std::vector<FlatBlock> blocks;
	TagMap tags;

	/// Appends a record to the current block and returns its id. Record 0 is reserved: a value ref of 0 is "none".
	uint32_t append(const nir::Inst& inst, uint8_t flags = 0);
	/// Records a function parameter: a record of no block, which the function's entry block declares when it is written
	/// out.
	uint32_t addParameter(const nir::Inst& inst, Type type);
	/// The id the next record will get; the first record of an operation is marked by `markOperation`.
	[[nodiscard]] uint32_t nextId() const {
		return static_cast<uint32_t>(recs.size());
	}
	/// Declares the records from `first` on one traced operation that handed `result` to the `val`, and registers
	/// its snapshot. `snapshot` is null for an operation without one (the jumps a merge adds).
	void markOperation(uint32_t first, const Snapshot* snapshot, TypedValueRef result);
	/// `append` and `markOperation` for an operation that is the one record @p inst, which defines its result unless
	/// @p type is void. A leaf function: every traced operation gets here.
	uint32_t recordOperation(const nir::Inst& inst, const Snapshot& snapshot, Type type);
	/// The same if a table has no room or `find` was not asked for @p snapshot last.
	uint32_t recordOperationSlow(const nir::Inst& inst, const Snapshot& snapshot, Type type);

	// ---- blocks ---------------------------------------------------------------------------------------------

	uint32_t createBlock();
	/// Adds @p pred to the predecessors of @p block.
	void addPred(uint32_t block, uint32_t pred) {
		blocks[block].preds.push_back(pred);
	}
	void setCurrentBlock(uint32_t index) {
		if (index >= blocks.size()) [[unlikely]] {
			blockOutOfBounds(index);
		}
		currentBlock_ = index;
	}
	[[nodiscard]] uint32_t currentBlock() const {
		return currentBlock_;
	}

	/// Appends a `br` to `target` (a jump a replay passes through) to the current block.
	uint32_t addJump(uint32_t target, const Snapshot* snapshot);

	// ---- `&&` and `||` whose right operand is skipped (ScopeTracer::recordShortCircuitEnd) ----------------------

	/// Puts what was recorded behind the record @p marker under a branch on it: the records that follow @p marker in
	/// its block move to a new block, which the block of @p marker enters if @p marker is true (@p isAnd) or false, and
	/// otherwise it goes to a second new block. Returns that one, where the two paths join; the path that was recorded
	/// has to be led there by the caller. The current block stays the one that is recorded into.
	uint32_t splitShortCircuit(uint32_t marker, bool isAnd, uint32_t probability);
	/// Whether the block of @p marker was split behind it.
	[[nodiscard]] bool isShortCircuit(uint32_t marker) const;
	/// The marker of a branch whose right operand makes a value that a record behind the join uses, 0 if there is none.
	/// Where the operand is skipped that value does not exist. For a finished trace.
	[[nodiscard]] uint32_t operandThatIsUsedLater();

	// ---- regions ----------------------------------------------------------------------------------------------

	FlatRegion addRegion(const RegionAttributes& attributes, uint32_t entryBlock);
	FlatRegion setCurrentRegion(FlatRegion region);
	[[nodiscard]] FlatRegion commonRegionAncestor(FlatRegion first, FlatRegion second) const;
	/// Splices the blocks that only bounded region bodies out of the finished trace and renumbers the rest.
	void collapseRegionSeams();

	std::vector<FlatRegionSpec> regions;
	FlatRegion currentRegion = NO_FLAT_REGION;

	// ---- per function tables --------------------------------------------------------------------------------

	struct AllocaSpec {
		uint32_t size;
		uint32_t align;
	};
	std::vector<AllocaSpec> allocas;
	/// The records of the function's parameters, by position.
	std::vector<uint32_t> parameters;
	/// The `ret` records, in the order they were recorded: the function's result type is that of its returns.
	std::vector<uint32_t> returns;

	nir::Module& module() {
		return *module_;
	}

	/// The false target and the probability of a `condbr`; its record holds the index of one of these in `c` until the
	/// function is written out, when the extra list the instruction needs is made.
	struct CondInfo {
		uint32_t probability;
		uint32_t falseBlock;
		/// The branch of a `&&` (`SHORT_CIRCUIT_AND`) or `||` (`SHORT_CIRCUIT_OR`) that skips the right operand. Both
		/// of its sides are recorded by the pass that made it, so no pass decides it and `PathExplorer` never sees it.
		uint8_t shortCircuit = 0;
	};
	static constexpr uint8_t SHORT_CIRCUIT_AND = 1, SHORT_CIRCUIT_OR = 2;
	std::vector<CondInfo> conds;

	/// Calls `f(uint32_t& block)` for every block id a terminator record holds (`br`: the target; `condbr`: both).
	template <class F>
	void forEachTarget(nir::Inst& inst, F&& f) {
		if (inst.op == static_cast<uint16_t>(nir::Op::Br)) {
			f(inst.a);
		} else if (inst.op == static_cast<uint16_t>(nir::Op::CondBr)) {
			f(inst.b);
			f(conds[inst.c].falseBlock);
		}
	}

protected:
	/// Appends a record to the block @p block and returns its id.
	uint32_t appendTo(uint32_t block, const nir::Inst& inst, uint8_t flags);

private:
	nir::Module* module_;
	/// The record vectors of blocks that a previous trace used, to be handed out again by `createBlock`.
	std::vector<RecordList> spareLists_;
	void recycleBlocks();
	void recycle(RecordList& ops);
	uint32_t currentBlock_ = 0;
	[[noreturn]] __attribute__((noinline)) static void blockOutOfBounds(uint32_t index);
	/// `appendTo` if a table has no room for the record. Called last there, so that the common case is a leaf function.
	__attribute__((noinline)) uint32_t appendGrowing(uint32_t block, const nir::Inst& inst, uint8_t flags);
	/// Sets the capacity of the tables of the records, which are of one size.
	void setRecordCapacity(size_t capacity) {
		auto grownRecs = recs.copyWithCapacity(capacity);
		meta = meta.copyWithCapacity(capacity);
		recs = std::move(grownRecs); // neither changes if there is no memory
	}
};

// ---- what every recorded operation runs, inline in the tracer ----------------------------------------------------

inline void TagMap::set(const Snapshot& key, uint32_t op) {
	if (!isFree(key)) [[unlikely]] {
		return setSlow(key, op);
	}
	setFree(key, op);
}

inline uint32_t FlatTrace::appendTo(uint32_t block, const nir::Inst& inst, uint8_t flags) {
	auto& ops = blocks[block].ops;
	if (recs.size() == recs.capacity() || ops.size() == ops.capacity()) [[unlikely]] {
		return appendGrowing(block, inst, flags);
	}
	const auto id = static_cast<uint32_t>(recs.size());
	recs.push_back(inst);
	meta.push_back(RecordMeta {0, Type::v, flags, block});
	ops.push_back(id);
	return id;
}

inline uint32_t FlatTrace::append(const nir::Inst& inst, uint8_t flags) {
	return appendTo(currentBlock_, inst, flags);
}

inline void FlatTrace::markOperation(uint32_t first, const Snapshot* snapshot, TypedValueRef result) {
	auto& record = meta[first];
	record.flags |= RecGroup;
	record.result = result.ref;
	record.type = result.type;
	// a snapshot without a tag is one that no path can reach again: it has no entry
	if (snapshot != nullptr && snapshot->getTag() != nullptr) {
		tags.set(*snapshot, first);
	}
}

inline uint32_t FlatTrace::recordOperation(const nir::Inst& inst, const Snapshot& snapshot, Type type) {
	auto& ops = blocks[currentBlock_].ops;
	const bool tagged = snapshot.getTag() != nullptr;
	if (recs.size() == recs.capacity() || ops.size() == ops.capacity() || (tagged && !tags.isFree(snapshot)))
	    [[unlikely]] {
		return recordOperationSlow(inst, snapshot, type);
	}
	const auto id = static_cast<uint32_t>(recs.size());
	recs.push_back(inst);
	meta.push_back(RecordMeta {type == Type::v ? 0 : id, type, RecGroup, currentBlock_});
	ops.push_back_unchecked(id);
	if (tagged) {
		tags.setFree(snapshot, id);
	}
	return id;
}

} // namespace nautilus::tracing::nirtrace
