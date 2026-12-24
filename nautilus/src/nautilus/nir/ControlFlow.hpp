#pragma once

#include "nautilus/nir/Inst.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

/// The analyses of a control-flow graph that the conversion, the passes and the verifier share. The graphs have the
/// dense block ids [0, n) and the entry block 0. The objects keep their arrays between computations.
namespace nautilus::nir {

/// Lists of block ids, one per block, in one array.
struct BlockLists {
	std::vector<uint32_t> start, items;

	std::span<const uint32_t> operator[](uint32_t b) const {
		return {items.data() + start[b], start[b + 1] - start[b]};
	}
	/// Empties the lists; then the items of block 0 are appended to `items`, `endList` closes its list, and so on.
	void clear() {
		start.assign(1, 0);
		items.clear();
	}
	void endList() {
		start.push_back(static_cast<uint32_t>(items.size()));
	}
	/// Makes this the predecessors of the graph of `n` blocks with these successors, in the order of the blocks that
	/// name them.
	void invert(uint32_t n, const BlockLists& successors) {
		// counted two places late, so that filling the lists moves the starts to where they belong
		start.assign(n + 2, 0);
		for (const uint32_t to : successors.items) {
			++start[to + 2];
		}
		for (uint32_t b = 0; b < n; ++b) {
			start[b + 2] += start[b + 1];
		}
		items.resize(successors.items.size());
		for (uint32_t b = 0; b < n; ++b) {
			for (const uint32_t to : successors[b]) {
				items[start[to + 1]++] = b;
			}
		}
		start.pop_back();
	}
	size_t capacityBytes() const {
		return (start.capacity() + items.capacity()) * sizeof(uint32_t);
	}
};

/// The blocks reachable from the entry block in reverse postorder of a depth-first search that takes the successors in
/// their order.
class ReversePostorder {
public:
	std::vector<uint32_t> blocks;
	std::vector<uint32_t> index; ///< per block its position in `blocks`, `NONE` for an unreachable one

	void compute(uint32_t n, const BlockLists& successors) {
		index.assign(n, NONE);
		blocks.clear();
		if (n == 0) {
			return;
		}
		stack_.clear();
		stack_.push_back({0, 0});
		index[0] = 0;
		while (!stack_.empty()) {
			auto& [b, next] = stack_.back();
			const auto out = successors[b];
			if (next < out.size()) {
				const uint32_t to = out[next++];
				if (index[to] == NONE) {
					index[to] = 0; // seen
					stack_.push_back({to, 0});
				}
			} else {
				blocks.push_back(b);
				stack_.pop_back();
			}
		}
		std::reverse(blocks.begin(), blocks.end());
		for (uint32_t i = 0; i < blocks.size(); ++i) {
			index[blocks[i]] = i;
		}
	}
	size_t capacityBytes() const {
		return (blocks.capacity() + index.capacity()) * sizeof(uint32_t) + stack_.capacity() * sizeof(stack_[0]);
	}

private:
	std::vector<std::pair<uint32_t, uint32_t>> stack_;
};

/// The dominator tree. `dominates` takes constant time: the blocks are numbered in a preorder of the tree, in which
/// the blocks that `a` dominates are the `size` numbers from `a` on.
class DominatorTree {
public:
	/// The predecessors include unreachable blocks, which do not count.
	void compute(const ReversePostorder& order, const BlockLists& predecessors) {
		const auto& rpo = order.blocks;
		const auto& rpoIndex = order.index;
		const auto n = static_cast<uint32_t>(rpoIndex.size());
		idom_.assign(n, NONE);
		first_.assign(n, NONE);
		size_.assign(n, 0);
		if (n == 0) {
			return;
		}
		// Cooper, Harvey and Kennedy: the nearest common dominator of the predecessors, until nothing changes
		idom_[0] = 0;
		bool retreating = false; // an edge from a block that was not visited yet: without one, one pass is enough
		for (bool changed = true; changed;) {
			changed = false;
			for (size_t i = 1; i < rpo.size(); ++i) {
				const uint32_t b = rpo[i];
				uint32_t candidate = NONE;
				for (const uint32_t p : predecessors[b]) {
					if (rpoIndex[p] == NONE) {
						continue;
					}
					if (idom_[p] == NONE) {
						retreating = true;
						continue;
					}
					if (candidate == NONE) {
						candidate = p;
						continue;
					}
					uint32_t x = p;
					while (x != candidate) {
						while (rpoIndex[x] > rpoIndex[candidate]) {
							x = idom_[x];
						}
						while (rpoIndex[candidate] > rpoIndex[x]) {
							candidate = idom_[candidate];
						}
					}
				}
				if (candidate != idom_[b]) {
					idom_[b] = candidate;
					changed = true;
				}
			}
			changed = changed && retreating;
		}
		// the preorder numbers: a dominator precedes what it dominates in reverse postorder, so two scans do
		for (size_t i = rpo.size(); i-- > 1;) {
			size_[idom_[rpo[i]]] += ++size_[rpo[i]];
		}
		++size_[0];
		next_.resize(n);
		first_[0] = 0;
		next_[0] = 1;
		for (size_t i = 1; i < rpo.size(); ++i) {
			const uint32_t b = rpo[i];
			auto& next = next_[idom_[b]];
			first_[b] = next;
			next += size_[b];
			next_[b] = first_[b] + 1;
		}
	}

	/// The immediate dominator of a block: itself for the entry block, `NONE` for an unreachable one.
	uint32_t idom(uint32_t b) const {
		return idom_[b];
	}
	/// Whether `a` dominates `b`; a reachable block dominates itself, and an unreachable one neither dominates nor is
	/// dominated.
	bool dominates(uint32_t a, uint32_t b) const {
		return first_[b] - first_[a] < size_[a];
	}
	size_t capacityBytes() const {
		return (idom_.capacity() + first_.capacity() + size_.capacity() + next_.capacity()) * sizeof(uint32_t);
	}

private:
	std::vector<uint32_t> idom_, first_, size_, next_;
};

} // namespace nautilus::nir
