#pragma once

#include "nautilus/nir/Inst.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace nautilus::nir {

/// The dominator tree of a control-flow graph over the dense block ids [0, n) with entry block 0, shared by the
/// conversion, the passes and the verifier. `dominates` takes constant time: the blocks are numbered in a preorder of
/// the tree, in which the blocks that `a` dominates are the `size` numbers from `a` on. The object keeps its arrays
/// between computations.
class DominatorTree {
public:
	/// `rpo` holds the reachable blocks in reverse postorder and `rpoIndex` the position of each block in it (`NONE`
	/// for an unreachable one); `preds(b)` gives a range of the predecessors of `b`, unreachable ones included.
	template <class Preds>
	void compute(uint32_t n, std::span<const uint32_t> rpo, std::span<const uint32_t> rpoIndex, Preds&& preds) {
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
				for (const uint32_t p : preds(b)) {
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
