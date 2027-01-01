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

/// The recording of one traced function (docs/plans/nautilus-0.4/01-tracing-frontend.md §6): NIR instructions at the
/// pre-SSA level in recording order, grouped into blocks that a control-flow merge splits and a region seam collapse
/// joins. The record index is the global id of an operation; a `val<T>` holds it as its value reference, and a tagged
/// operation is found again through the tag map by that id, which no split rewrites.

/// An operation was reached again in the block it was recorded in: with the same call stack and static state, the
/// tracer takes it for a loop whose condition never changes (NAUT-T001).
struct ConstantLoopError : RuntimeException {
	ConstantLoopError() : RuntimeException("Invalid trace. This is maybe caused by a constant loop.") {
	}
};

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
		// a key without a tag (an operation recorded optimistically) is never in the table: the probe ends at a free
		// slot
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
	/// Removes @p key (backward-shift deletion, which keeps the probe sequences of linear probing intact).
	void erase(const Snapshot& key);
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

/// What a replay needs to know about a record without decoding it.
struct RecordMeta {
	/// For the first record of an operation: the value the operation handed to the `val` (its ref and type).
	uint32_t result = 0;
	Type type = Type::v;
	uint8_t flags = 0;
	/// The block the record is in. Updated for the moved tail of a split.
	uint32_t block = 0;
	/// For the first record of an operation: a hash of its operands (NirTracer::checkOperands), 0 if it has none.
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
	/// the scope it re-enters by the block its recorded path enters, and goes on at its exit.
	uint32_t scopeExit = nir::NONE;
	/// For the header of an explicit loop: the attributes its author gave it, as the block record holds them
	/// (13 §4.3.1).
	uint32_t loop = 0;
	bool merge = false;
	/// What starts here: `NirTracer::checkPaths` finds a construct by it, also one that every path left. What follows
	/// an iteration of an unrolled loop is a `Step`.
	enum class Scope : uint8_t { None, If, Loop, UnrolledLoop, Step, Region };
	Scope scope = Scope::None;
};

struct FlatRegionSpec {
	RegionAttributes attributes;
	FlatRegion parent = NO_FLAT_REGION;
};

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
	/// @p type is void. @p operands is the hash of its operands, 0 if it is not known. A leaf function: every traced
	/// operation gets here.
	uint32_t recordOperation(const nir::Inst& inst, const Snapshot& snapshot, Type type, uint32_t operands);
	/// The same if a table has no room, a checkpoint is open or `find` was not asked for @p snapshot last.
	uint32_t recordOperationSlow(const nir::Inst& inst, const Snapshot& snapshot, Type type, uint32_t operands);

	// ---- blocks and the replay cursor -----------------------------------------------------------------------

	uint32_t createBlock();
	void setCurrentBlock(uint32_t index) {
		if (index >= blocks.size()) [[unlikely]] {
			blockOutOfBounds(index);
		}
		cursor_ = 0;
		currentBlock_ = index;
	}
	[[nodiscard]] uint32_t currentBlock() const {
		return currentBlock_;
	}
	/// The record the replay is at, passing through jumps.
	[[nodiscard]] const nir::Inst& currentRecord();
	[[nodiscard]] uint32_t currentRecordId();
	/// Moves the cursor through the jumps in front of it until it is at the start of a block for which
	/// `isWanted(block)` holds; false, with the cursor left where the search stopped, if a record that is not a jump is
	/// reached first. A replay uses it to find the region it re-enters by its entry block.
	template <class F>
	bool seekBlock(F&& isWanted) {
		for (;;) {
			const auto& ops = blocks[currentBlock_].ops;
			if (cursor_ == 0 && isWanted(currentBlock_)) {
				return true;
			}
			passConstants();
			if (cursor_ >= ops.size() || !isJump(ops[cursor_])) {
				return false;
			}
			setCurrentBlock(recs[ops[cursor_]].a);
		}
	}
	/// Whether the cursor is at an operation that `consumeOperation` can step over: not at the branch or return that
	/// ends the block. Passes through jumps.
	[[nodiscard]] bool atOperation() {
		return operationAhead() != nir::NONE;
	}
	/// The first record of that operation, `NONE` if the cursor is not at one.
	[[nodiscard]] uint32_t operationAhead();
	/// The record the cursor is at after it passed the jumps and the constants, `NONE` at the end of an unfinished
	/// block.
	[[nodiscard]] uint32_t recordAhead();
	/// Whether the cursor is at the `condbr` of a branch that native control flow made (not at the one of a `&&` or
	/// `||`, which no pass decides). Passes through jumps.
	[[nodiscard]] bool atBranch();
	/// What `findWay` looks for.
	enum class Goal : uint8_t {
		End,        ///< the end of the scope, which a paused pass can get to
		OpenBranch, ///< a branch whose false side is missing (`PathExplorer`)
		Any,        ///< one of them, or a construct that every path left, where a pass that follows ends
	};
	/// Searches the recording from the start of @p block for the goal that the fewest branches lead to, and leaves the
	/// decisions that lead there in `way`: the branch and its side (`cond << 1 | side`), the first one last. @p end is
	/// the block that the scope ends in, or `NONE` for a function. A way to the end is remembered in the branches on
	/// it, so that it is searched once: each of them leads to one that was on such a way before it, or to the end.
	[[nodiscard]] bool findWay(uint32_t block, uint32_t end, Goal goal);
	std::vector<uint32_t> way;
	/// The next branch of native control flow that a path from the start of @p block comes to; its block is stored in
	/// @p block. `NONE` if there is none.
	[[nodiscard]] uint32_t branchAhead(uint32_t& block, uint32_t end) const;
	/// Steps over the destructor calls that `Break()`, `Continue()` and `Return()` record, which are no operations.
	void passExitDestructors();
	/// The result of the operation under the cursor, then steps over it.
	TypedValueRef consumeOperation();

	/// A tagged snapshot that exists means the same operation was reached again: the tail of the other path merges
	/// with the current block and the recording returns false. True if the snapshot is new.
	/// @p constants are those of the operation on this path.
	bool checkTag(const Snapshot& snapshot, const OperandConstants& constants = {});
	/// The snapshot of the last operation that was reached again.
	[[nodiscard]] const Snapshot& lastMerge() const {
		return lastMerge_;
	}

	/// Appends a `br` to `target` (a jump a replay passes through) to the current block.
	uint32_t addJump(uint32_t target, const Snapshot* snapshot);

	/// Splits the block of record `op` there and joins the tail with the current block's path. An operand that is
	/// another constant on this path than on the recorded one becomes a variable that both write before they join.
	uint32_t processControlFlowMerge(uint32_t op, const OperandConstants& constants = {});

	// ---- `&&` and `||` whose right operand is skipped (NirTracer::traceShortCircuitEnd) -------------------------

	/// Puts what was recorded behind the record @p marker under a branch on it: the records that follow @p marker in
	/// its block move to a new block, which the block of @p marker enters if @p marker is true (@p isAnd) or false, and
	/// otherwise it goes to a second new block. Returns that one, where the two paths join; the path that was recorded
	/// has to be led there by the caller. The current block stays the one that is recorded into.
	uint32_t splitShortCircuit(uint32_t marker, bool isAnd, uint32_t probability);
	/// Whether the block of @p marker was split behind it.
	[[nodiscard]] bool isShortCircuit(uint32_t marker) const;
	/// A replay that stepped over the marker of such a branch enters the block of the right operand.
	void enterShortCircuit();
	/// The marker of a branch whose right operand makes a value that a record behind the join uses, 0 if there is none.
	/// Where the operand is skipped that value does not exist. For a finished trace.
	[[nodiscard]] uint32_t operandThatIsUsedLater();

	// ---- checkpoints (optimistic recording of explicit constructs, 01 §5.2) ------------------------------------

	/// The sizes of the tables when a scope started recording without tags, and the marks of the undo logs.
	struct Checkpoint {
		uint32_t records = 0, blocks = 0, conds = 0, allocas = 0, returns = 0, regions = 0, entryBlock = 0;
		size_t predLog = 0, tagLog = 0, regionLogSize = 0;
		FlatRegion currentRegion = NO_FLAT_REGION;
	};
	/// Opens a checkpoint. @p entryBlock is the block the scope records into, which exists before the checkpoint; every
	/// other block the scope appends records to is newer, or has its predecessor appends logged (`addPred`).
	Checkpoint checkpoint(uint32_t entryBlock);
	/// Truncates every table back to @p cp, undoes the logged appends to older blocks and the tag-map insertions, and
	/// closes the checkpoint. The constant pool, the pointers, callees, extra words and data objects stay: nothing
	/// refers to them any more, and the canonical form drops what is unused.
	void rollback(const Checkpoint& cp);
	/// Closes @p cp and keeps what was recorded.
	void release(const Checkpoint& cp);
	/// Adds @p pred to the predecessors of @p block, remembering it while a checkpoint is open.
	void addPred(uint32_t block, uint32_t pred);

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
		/// The exploration of a branch that native control flow made (`PathExplorer`): the decision before it, the arm
		/// it was recorded in and the arm its false side started, and the directions the pass `pass` took.
		uint32_t decidedBy = nir::NONE;
		uint32_t arm = 0;
		uint32_t falseArm = 0;
		uint32_t pass = 0;
		uint8_t taken = 0;
		bool falseExplored = false;
		/// Its true side led back to it.
		bool loops : 1 = false;
		/// Whether a way to the end of the scope is known from here (`findWay`), and on which side it starts.
		bool leadsOut : 1 = false;
		bool wayOut : 1 = false;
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

	/// By the variable that a merge made for a constant: the one it has on the path that the cursor took. Only kept
	/// while `pathConstants` is set (`NirTracer::checkPaths`).
	std::unordered_map<uint32_t, nir::Ref>* pathConstants = nullptr;

private:
	void passConstant(uint32_t id) {
		if (pathConstants != nullptr) [[unlikely]] {
			const auto& record = recs[id];
			const bool declares = record.op == static_cast<uint16_t>(nir::Op::Var);
			(*pathConstants)[declares ? id : record.a] = declares ? record.a : record.b;
		}
	}
	nir::Module* module_;
	/// The record vectors of blocks that a previous trace used, to be handed out again by `createBlock`.
	std::vector<RecordList> spareLists_;
	void recycleBlocks();
	enum class Stop : uint8_t { Branch, End, LeftConstruct, None };
	/// Follows the blocks from @p block, which it updates, to the first one that does not lead on by itself.
	Stop walk(uint32_t& block, uint32_t end) const;
	struct SearchNode {
		uint32_t block; ///< that the branch ends
		uint32_t parent;
		uint32_t link; ///< the decision at the parent that leads here
	};
	std::vector<SearchNode> search_;
	std::vector<uint32_t> searched_; ///< by branch: the last search that got to it
	uint32_t searchId_ = 0;
	void recycle(RecordList& ops);
	uint32_t currentBlock_ = 0;
	uint32_t cursor_ = 0;
	uint32_t openCheckpoints_ = 0;
	Snapshot lastMerge_;
	std::vector<uint32_t> predLog_; // blocks whose predecessor list got an entry while a checkpoint was open
	std::vector<Snapshot> tagLog_;  // the keys that got into the tag map while a checkpoint was open
	void passConstants() {
		const auto& ops = blocks[currentBlock_].ops;
		while (cursor_ < ops.size() && (meta[ops[cursor_]].flags & RecConstant) != 0) {
			passConstant(ops[cursor_]);
			++cursor_;
		}
	}
	[[noreturn]] __attribute__((noinline)) static void blockOutOfBounds(uint32_t index);
	uint32_t appendTo(uint32_t block, const nir::Inst& inst, uint8_t flags);
	/// `appendTo` if a table has no room for the record. Called last there, so that the common case is a leaf function.
	__attribute__((noinline)) uint32_t appendGrowing(uint32_t block, const nir::Inst& inst, uint8_t flags);
	/// Sets the capacity of the tables of the records, which are of one size.
	void setRecordCapacity(size_t capacity) {
		auto grownRecs = recs.copyWithCapacity(capacity);
		meta = meta.copyWithCapacity(capacity);
		recs = std::move(grownRecs); // neither changes if there is no memory
	}
	[[nodiscard]] bool isJump(uint32_t id) const {
		return (meta[id].flags & RecJump) != 0;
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
	const auto id = appendTo(currentBlock_, inst, flags);
	// the cursor of a recording is on the last record, where the branch of a traced condition reads its targets
	cursor_ = static_cast<uint32_t>(blocks[currentBlock_].ops.size() - 1);
	return id;
}

inline void FlatTrace::markOperation(uint32_t first, const Snapshot* snapshot, TypedValueRef result) {
	auto& record = meta[first];
	record.flags |= RecGroup;
	record.result = result.ref;
	record.type = result.type;
	// a snapshot without a tag is the one of an operation recorded optimistically: it has no entry
	if (snapshot != nullptr && snapshot->getTag() != nullptr) {
		if (openCheckpoints_ > 0) [[unlikely]] {
			tagLog_.push_back(*snapshot);
		}
		tags.set(*snapshot, first);
	}
}

inline uint32_t FlatTrace::recordOperation(const nir::Inst& inst, const Snapshot& snapshot, Type type,
                                           uint32_t operands) {
	auto& ops = blocks[currentBlock_].ops;
	const bool tagged = snapshot.getTag() != nullptr;
	if (recs.size() == recs.capacity() || ops.size() == ops.capacity() || openCheckpoints_ > 0 ||
	    (tagged && !tags.isFree(snapshot))) [[unlikely]] {
		return recordOperationSlow(inst, snapshot, type, operands);
	}
	const auto id = static_cast<uint32_t>(recs.size());
	recs.push_back(inst);
	meta.push_back(RecordMeta {type == Type::v ? 0 : id, type, RecGroup, currentBlock_, operands});
	cursor_ = static_cast<uint32_t>(ops.size());
	ops.push_back_unchecked(id);
	if (tagged) {
		tags.setFree(snapshot, id);
	}
	return id;
}

} // namespace nautilus::tracing::nirtrace
