#pragma once

#include "nautilus/nir/Module.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

// The edges between the blocks of a NIR function by target, for the analysis of loop counters. The lowerings of asmjit
// and tbc keep a counter of a narrow type extended in its register if it cannot wrap, which needs to know where the
// next value is computed.

namespace nautilus::compiler {

struct ControlFlowEdge {
	uint32_t from, to;
	std::span<const uint32_t> args;
};

/// The edges of the branches of a function, ordered by the block they enter.
inline std::vector<ControlFlowEdge> collectEdges(const nir::Module& module, std::span<const nir::Inst> insts,
                                                 std::span<const nir::BlockRecord> blocks) {
	std::vector<ControlFlowEdge> edges;
	edges.reserve(blocks.size() + blocks.size() / 2);
	for (uint32_t b = 0; b < blocks.size(); ++b) {
		const auto& last = insts[blocks[b].first + blocks[b].count - 1];
		const uint32_t* list = module.extra.data() + last.c;
		if (static_cast<nir::Op>(last.op) == nir::Op::Br) {
			edges.push_back({b, last.a, {list + 1, list[0]}});
		} else if (static_cast<nir::Op>(last.op) == nir::Op::CondBr) {
			const uint32_t argc = list[1];
			edges.push_back({b, last.b, {list + 2, argc}});
			edges.push_back({b, nir::condBrList(list).falseBlock(), nir::condBrList(list).falseArgs()});
		}
	}
	std::stable_sort(edges.begin(), edges.end(),
	                 [](const ControlFlowEdge& a, const ControlFlowEdge& b) { return a.to < b.to; });
	return edges;
}

inline std::vector<ControlFlowEdge>::const_iterator firstEdgeTo(const std::vector<ControlFlowEdge>& edges,
                                                                uint32_t block) {
	return std::lower_bound(edges.begin(), edges.end(), block,
	                        [](const ControlFlowEdge& edge, uint32_t to) { return edge.to < to; });
}

/// Whether every path from block `header` to block `block` that does not pass the header again leaves it on the
/// edge to `trueBlock`; the header dominates the block. Gives up (false) on large loop bodies.
inline bool onlyThrough(const std::vector<ControlFlowEdge>& edges, uint32_t header, uint32_t trueBlock,
                        uint32_t block) {
	if (block == header) {
		return false; // it runs before the branch
	}
	constexpr size_t MAX_BLOCKS = 64;
	std::vector<uint32_t> seen {block};
	for (size_t i = 0; i < seen.size(); ++i) {
		const uint32_t to = seen[i];
		for (auto e = firstEdgeTo(edges, to); e != edges.end() && e->to == to; ++e) {
			if (e->from == header) {
				if (to != trueBlock) {
					return false;
				}
			} else if (std::find(seen.begin(), seen.end(), e->from) == seen.end()) {
				if (seen.size() == MAX_BLOCKS) {
					return false;
				}
				seen.push_back(e->from);
			}
		}
	}
	return true;
}

} // namespace nautilus::compiler
