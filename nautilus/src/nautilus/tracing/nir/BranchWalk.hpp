#pragma once

#include "nautilus/nir/Inst.hpp"
#include "nautilus/tracing/Snapshot.hpp"
#include <array>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// Answers the branches of a pass that has no recording to follow and still has to bring its body to an end: one that
/// is thrown away (`NirTracer::requestRestart`), or one that left its recording. It remembers which branch came after
/// each side of a branch, and goes to the nearest side that it did not take yet. So it takes every side that it can
/// get to, also the one that ends the body, after a number of branches that is polynomial in those of the body.
class BranchWalk {
public:
	void reset() {
		ids_.clear();
		nodes_.clear();
		last_ = nir::NONE;
		idle_ = 0;
	}

	/// The direction of the branch @p key.
	bool next(const Snapshot& key) {
		const auto [entry, isNew] = ids_.try_emplace(key, static_cast<uint32_t>(nodes_.size()));
		const auto node = entry->second;
		if (isNew) {
			nodes_.push_back({});
		}
		if (last_ != nir::NONE) {
			nodes_[last_ >> 1].next[last_ & 1] = node;
		}
		const auto side = nearestNewSide(node);
		if (side == nir::NONE) {
			++idle_;
		}
		const bool direction = side == 1;
		nodes_[node].taken[direction] = true;
		last_ = node << 1 | static_cast<uint32_t>(direction);
		return direction;
	}

	[[nodiscard]] bool used() const {
		return !nodes_.empty();
	}
	/// How often the walk had no new side to go to: no branch ends the body.
	[[nodiscard]] uint32_t idle() const {
		return idle_;
	}

private:
	struct Node {
		std::array<uint32_t, 2> next = {nir::NONE, nir::NONE}; ///< the branch behind each side
		std::array<bool, 2> taken = {false, false};
	};

	/// The side of @p node that is new or on the shortest way to a new one. The false side comes first: it ends
	/// `while (c)`.
	uint32_t nearestNewSide(uint32_t node) {
		search_.assign(1, {node, nir::NONE});
		seen_.assign(nodes_.size(), false);
		seen_[node] = true;
		for (size_t i = 0; i < search_.size(); ++i) {
			const auto [at, first] = search_[i];
			for (uint32_t side = 0; side < 2; ++side) {
				const auto from = first == nir::NONE ? side : first;
				if (!nodes_[at].taken[side]) {
					return from;
				}
				const auto next = nodes_[at].next[side];
				if (next != nir::NONE && !seen_[next]) {
					seen_[next] = true;
					search_.emplace_back(next, from);
				}
			}
		}
		return nir::NONE;
	}

	std::unordered_map<Snapshot, uint32_t> ids_;
	std::vector<Node> nodes_;
	uint32_t last_ = nir::NONE; ///< the last decision: node and side
	uint32_t idle_ = 0;
	std::vector<std::pair<uint32_t, uint32_t>> search_; ///< nodes, and the side of the first one that leads there
	std::vector<bool> seen_;
};

} // namespace nautilus::tracing::nirtrace
