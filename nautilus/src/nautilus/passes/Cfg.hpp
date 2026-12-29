#pragma once

#include "nautilus/nir/ControlFlow.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace nautilus::passes {

/// The control-flow graph of a function over its normal edges (`br`, `condbr`), by block index in layout order. Landing
/// pads are not nodes: they are entered only by unwind entries and end the flow, so they change no dominance among the
/// other blocks.
struct Cfg {
	explicit Cfg(const MutableFunction& fn);

	uint32_t size() const {
		return static_cast<uint32_t>(rpoNumber.size());
	}
	/// `a` dominates `b` (both reachable). A block dominates itself.
	bool dominates(uint32_t a, uint32_t b) const {
		return dominators_.dominates(a, b);
	}
	/// The immediate dominator; the entry's is itself, an unreachable block's `NONE`.
	uint32_t idom(uint32_t b) const {
		return dominators_.idom(b);
	}
	bool reachable(uint32_t b) const {
		return rpoNumber[b] != nir::NONE;
	}

	nir::BlockLists succs, preds;

private:
	nir::ReversePostorder order_;
	nir::DominatorTree dominators_;

public:
	const std::vector<uint32_t>& rpo = order_.blocks;      ///< reverse post-order of the reachable blocks
	const std::vector<uint32_t>& rpoNumber = order_.index; ///< position in `rpo`, or NONE

	Cfg(const Cfg&) = delete;
	Cfg& operator=(const Cfg&) = delete;
};

/// A natural loop: the blocks that reach a latch without passing the header, plus the header. The back edges to one
/// header make one loop.
struct Loop {
	uint32_t header = nir::NONE;
	uint32_t parent = nir::NONE;       ///< the innermost loop around this one
	std::span<const uint32_t> latches; ///< the sources of the back edges (as `body`, a view of an array of the nest)
	/// The blocks of the loop, header included: first the ones of the loop itself in ascending (layout) order, then
	/// those of the loops in it, loop by loop. A view of an array of the `LoopNest`, which holds every block once.
	std::span<const uint32_t> body;
	std::span<const uint32_t> outsidePreds; ///< predecessors of the header outside the loop
};

/// The natural loops of a function and how they nest (two of them are disjoint, or one contains the other).
struct LoopNest {
	explicit LoopNest(const Cfg& cfg);

	/// The loops by index, a loop before every loop that contains it.
	std::vector<Loop> loops;
	/// Per block the innermost loop it is in, or `NONE`.
	std::vector<uint32_t> loopOf;

	/// Whether `loop` is `inner` or contains it; no loop (`NONE`) is in none.
	bool containsLoop(uint32_t loop, uint32_t inner) const {
		return inner != nir::NONE && first_[inner] - first_[loop] < size_[loop];
	}
	bool contains(uint32_t loop, uint32_t block) const {
		return containsLoop(loop, loopOf[block]);
	}

	/// The innermost loop among `loop` and the loops around it for which `holds(loop)` is true, or `NONE`. `holds` has
	/// to be true for every loop around one it is true for. It is called O(log depth) times, not once per loop on
	/// the way out, so that a pass that asks for every instruction stays linear in a deep nest.
	template <class Holds>
	uint32_t innermostAround(uint32_t loop, Holds&& holds) const {
		while (loop != nir::NONE && !holds(loop)) {
			const uint32_t far = jump_[loop];
			loop = far != nir::NONE && !holds(far) ? far : loops[loop].parent;
		}
		return loop;
	}

	LoopNest(const LoopNest&) = delete;
	LoopNest& operator=(const LoopNest&) = delete;

private:
	std::vector<uint32_t> first_, size_; // of a loop: the numbers of it and the loops in it, consecutive
	std::vector<uint32_t> jump_;         // of a loop: a loop further out, see `innermostAround`
	std::vector<uint32_t> blocks_;       // the blocks in loops, by the number of their innermost loop
	std::vector<uint32_t> edges_;        // the latches of every loop, then the outside predecessors of every loop
};

/// Puts the blocks of the function in the order of 13 §6.3: reverse post-order, with every natural loop placed
/// contiguously where its header is. The first block stays the entry block; landing pads and unreachable blocks go
/// last.
/// Drops the blocks that no path from the entry block reaches, by `br`, `condbr` or an unwind entry. For a pass that
/// folded a branch and goes on working on the function: `MutableFunction::finish` drops them too.
void removeUnreachableBlocks(MutableFunction& fn);

/// Appends a block to its only predecessor if that ends in a jump to it and passes no arguments.
void mergeStraightLines(MutableFunction& fn);

void layoutBlocks(MutableFunction& fn);

/// Gives the loops of a function preheaders to put code in. A block index of the function keeps its meaning while
/// they are made: the new blocks are appended to `fn.blocks` (which may move the blocks in memory), and `place` puts
/// them where they belong in the layout at the end.
class Preheaders {
public:
	Preheaders(MutableFunction& fn, const LoopNest& nest);

	/// Whether the loop has a preheader or can get one: not if the header is the entry block or an outside predecessor
	/// lies after it in layout order.
	bool possible(uint32_t loop) const;
	/// The index of the preheader of the loop: the one outside predecessor of the header if it ends in an unconditional
	/// `br`, else a new block that every outside edge enters and that jumps to the header. It ends in a `br` to the
	/// header with the header's arguments. The loop must be `possible`.
	uint32_t of(uint32_t loop);
	/// Moves the new blocks before their headers. Invalidates every block index, `Cfg` and `LoopNest`.
	void place();

private:
	MutableFunction& fn_;
	const LoopNest& nest_;
	std::vector<uint32_t> block_;   // per loop, NONE while it was not asked for
	std::vector<uint32_t> newLoop_; // per new block, the loop
	uint32_t firstNew_;
};

} // namespace nautilus::passes
