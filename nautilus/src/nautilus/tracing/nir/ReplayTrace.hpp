#pragma once

#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>

// A build without ENABLE_IMPLICIT_TRACING does not use this file.

namespace nautilus::tracing::nirtrace {

/// An operation was reached again in the block it was recorded in: with the same call stack and static state, the
/// tracer takes it for a loop whose condition never changes (NAUT-T001).
struct ConstantLoopError : RuntimeException {
	ConstantLoopError() : RuntimeException("Invalid trace. This is maybe caused by a constant loop.") {
	}
};

/// How far a branch that native control flow made is explored. Kept by `PathExplorer`, and by `ReplayTrace::findWay`
/// for the way out.
struct BranchState {
	/// The decision before it, the arm it was recorded in and the arm its false side started.
	uint32_t decidedBy = nir::NONE;
	uint32_t arm = 0;
	uint32_t falseArm = 0;
	/// The directions the pass `pass` took.
	uint32_t pass = 0;
	uint8_t taken = 0;
	bool falseExplored = false;
	/// Its true side led back to it.
	bool loops : 1 = false;
	/// Whether a way to the end of the scope is known from here, and on which side it starts.
	bool leadsOut : 1 = false;
	bool wayOut : 1 = false;
};

/// A recording that a function with native branches makes in several passes: each follows what an earlier one recorded,
/// and its path merges where it reaches a recorded operation.
///
/// A pass that follows has a cursor. It is set to a place by `enterBlock`, which a merge does too; while a pass
/// records, it has no meaning.
class ReplayTrace : public FlatTrace {
public:
	using FlatTrace::FlatTrace;
	void reset(nir::Module& module);

	// ---- the cursor -----------------------------------------------------------------------------------------

	/// Makes @p block the current one, with the cursor at its start.
	void enterBlock(uint32_t block) {
		setCurrentBlock(block);
		cursor_ = 0;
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
			const auto& ops = blocks[currentBlock()].ops;
			if (cursor_ == 0 && isWanted(currentBlock())) {
				return true;
			}
			while (cursor_ < ops.size() && (meta[ops[cursor_]].flags & RecConstant) != 0) {
				passConstant(ops[cursor_++]);
			}
			if (cursor_ >= ops.size() || (meta[ops[cursor_]].flags & RecJump) == 0) {
				return false;
			}
			enterBlock(recs[ops[cursor_]].a);
		}
	}
	/// The first record of the operation the cursor is at, which `consumeOperation` can step over; `NONE` if it is at
	/// the branch or return that ends the block. Passes through jumps.
	[[nodiscard]] uint32_t operationAhead();
	/// The record the cursor is at after it passed the jumps and the constants, `NONE` at the end of an unfinished
	/// block.
	[[nodiscard]] uint32_t recordAhead();
	/// Whether the cursor is at the `condbr` of a branch that native control flow made (not at the one of a `&&` or
	/// `||`, which no pass decides). Passes through jumps.
	[[nodiscard]] bool atBranch();
	/// Steps over the destructor calls that `Break()`, `Continue()` and `Return()` record, which are no operations.
	void passExitDestructors();
	/// The result of the operation under the cursor, then steps over it.
	TypedValueRef consumeOperation();
	/// A replay that stepped over the marker of a `&&` or `||` with a branch enters the block of the right operand.
	void enterShortCircuit();

	/// By the variable that a merge made for a constant: the one it has on the path that the cursor took. Only kept
	/// while `pathConstants` is set (`ImplicitTracer::checkFunction`).
	std::unordered_map<uint32_t, nir::Ref>* pathConstants = nullptr;

	// ---- merges ---------------------------------------------------------------------------------------------

	/// A tagged snapshot that exists means the same operation was reached again: the tail of the other path merges
	/// with the current block and the recording returns false. True if the snapshot is new.
	/// @p constants are those of the operation on this path.
	bool checkTag(const Snapshot& snapshot, const OperandConstants& constants = {});
	/// The snapshot of the last operation that was reached again.
	[[nodiscard]] const Snapshot& lastMerge() const {
		return lastMerge_;
	}

	// ---- branches -------------------------------------------------------------------------------------------

	/// By the index of a branch in `conds`. Has no entry for the branch of a `&&` or `||` behind the last native one.
	std::vector<BranchState> branches;
	/// What `findWay` looks for.
	enum class Goal : uint8_t {
		End,        ///< the end of the scope, which a paused pass can get to
		OpenBranch, ///< a branch whose false side is missing (`PathExplorer`)
		Any,        ///< one of them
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

private:
	/// Splits the block of record @p op there and joins the tail with the current block's path. An operand that is
	/// another constant on this path than on the recorded one becomes a variable that both write before they join.
	void mergeAt(uint32_t op, const OperandConstants& constants);
	void passConstant(uint32_t id) {
		if (pathConstants != nullptr) [[unlikely]] {
			const auto& record = recs[id];
			const bool declares = record.op == static_cast<uint16_t>(nir::Op::Var);
			(*pathConstants)[declares ? id : record.a] = declares ? record.a : record.b;
		}
	}
	enum class Stop : uint8_t { Branch, End, None };
	/// Follows the blocks from @p block, which it updates, to the first one that does not lead on by itself.
	Stop walk(uint32_t& block, uint32_t end) const;

	uint32_t cursor_ = 0;
	Snapshot lastMerge_;
	struct SearchNode {
		uint32_t block; ///< that the branch ends
		uint32_t parent;
		uint32_t link; ///< the decision at the parent that leads here
	};
	std::vector<SearchNode> search_;
	std::vector<uint32_t> searched_; ///< by branch: the last search that got to it
	uint32_t searchId_ = 0;
};

} // namespace nautilus::tracing::nirtrace
