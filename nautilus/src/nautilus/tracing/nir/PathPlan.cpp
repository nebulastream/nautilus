#include "nautilus/tracing/nir/PathPlan.hpp"

namespace nautilus::tracing::nirtrace {

PathPlan::PathPlan(FlatTrace& trace)
    : trace_(trace), first_(next(0)), edges_(static_cast<uint32_t>(2 * trace.conds.size())), next_(edges_, DEAD),
      reach_(edges_, Bits((edges_ + 63) / 64)), pairs_(edges_ + 1, Bits((edges_ + 63) / 64)),
      onPath_((edges_ + 63) / 64) {
	for (const auto& block : trace.blocks) {
		if (block.ops.size() == 0) {
			continue;
		}
		const auto& last = trace.recs[block.ops.back()];
		if (last.op == static_cast<uint16_t>(nir::Op::CondBr) && trace.conds[last.c].shortCircuit == 0) {
			next_[last.c << 1 | 1] = next(last.b);
			next_[last.c << 1] = next(trace.conds[last.c].falseBlock);
		}
	}
	if (first_ >= DEAD) {
		return;
	}
	workOfStep_ += trace.recs.size() / trace.conds.size();
	const bool enumerated = enumerate();
	std::vector<uint32_t> work;
	for (uint32_t edge = 0; edge < edges_; ++edge) {
		work.assign(1, edge);
		while (!work.empty()) {
			const auto cond = next_[work.back()];
			work.pop_back();
			if (cond >= DEAD || has(reach_[edge], cond << 1)) {
				continue;
			}
			add(reach_[edge], cond << 1);
			add(reach_[edge], cond << 1 | 1);
			work.push_back(cond << 1);
			work.push_back(cond << 1 | 1);
		}
	}
	exhaustive_ = enumerated;
	for (uint32_t edge = 0; edge < edges_ && exhaustive_; ++edge) {
		exhaustive_ = !has(reach_[edge], edge); // no loop
	}
}

bool PathPlan::enumerate() {
	std::vector<uint8_t> visits(edges_ / 2); // of each branch on the path
	visits[first_] = 1;
	std::vector<uint32_t> path {first_ << 1 | 1};
	for (size_t steps = 0; !path.empty(); ++steps) {
		if (steps > 64 * MAX_PATHS) {
			all_.clear();
			return false;
		}
		const auto edge = path.back();
		const auto after = next_[edge];
		if (after == END) {
			if (all_.size() == MAX_PATHS) {
				all_.clear();
				return false;
			}
			all_.emplace_back(path.rbegin(), path.rend());
		} else if (after != DEAD && visits[after] < 3) {
			++visits[after];
			path.push_back(after << 1 | 1);
			continue;
		}
		// the other side of the last decision that has one left
		while (!path.empty() && (path.back() & 1) == 0) {
			--visits[path.back() >> 1];
			path.pop_back();
		}
		if (!path.empty()) {
			path.back() &= ~1u;
		}
	}
	return true;
}

uint32_t PathPlan::next(uint32_t block) const {
	for (auto steps = trace_.blocks.size() + 1; steps != 0; --steps) {
		const auto& at = trace_.blocks[block];
		if (at.ops.size() == 0) {
			return DEAD;
		}
		const auto& last = trace_.recs[at.ops.back()];
		if (last.op == static_cast<uint16_t>(nir::Op::Br)) {
			block = last.a;
		} else if (last.op == static_cast<uint16_t>(nir::Op::CondBr)) {
			const auto& cond = trace_.conds[last.c];
			if (cond.shortCircuit == 0) {
				return last.c;
			}
			block = cond.shortCircuit == FlatTrace::SHORT_CIRCUIT_AND ? last.b : cond.falseBlock;
		} else {
			return last.op == static_cast<uint16_t>(nir::Op::Ret) ? END : DEAD;
		}
	}
	return DEAD;
}

template <class F>
bool PathPlan::route(uint32_t cond, F&& wanted) {
	route_.clear();
	from_.assign(edges_, DEAD);
	std::vector<uint32_t> queue {cond << 1, cond << 1 | 1};
	from_[queue[0]] = from_[queue[1]] = END;
	for (size_t i = 0; i < queue.size(); ++i) {
		const auto edge = queue[i];
		++work_;
		if (wanted(edge)) {
			for (auto at = edge; at != END; at = from_[at]) {
				route_.push_back(at);
			}
			return true;
		}
		if (next_[edge] >= DEAD) {
			continue;
		}
		for (const auto side : {0u, 1u}) {
			const auto after = next_[edge] << 1 | side;
			if (from_[after] == DEAD) {
				from_[after] = edge;
				queue.push_back(after);
			}
		}
	}
	return false;
}

bool PathPlan::shortestWith(uint32_t edge, uint32_t times) {
	std::vector<uint32_t> path;
	const auto go = [&](uint32_t from, auto&& wanted) {
		if (from >= DEAD || !route(from, wanted)) {
			return false;
		}
		path.insert(path.end(), route_.rbegin(), route_.rend());
		return true;
	};
	const auto isEdge = [&](uint32_t e) {
		return e == edge;
	};
	const auto ends = [&](uint32_t e) {
		return next_[e] == END;
	};
	const bool found =
	    go(first_, isEdge) && (times == 1 || go(next_[edge], isEdge)) && (next_[edge] == END || go(next_[edge], ends));
	route_.assign(path.rbegin(), path.rend());
	return found;
}

bool PathPlan::startPath() {
	if (first_ >= DEAD) {
		return false;
	}
	path_.clear();
	std::fill(onPath_.begin(), onPath_.end(), 0);
	paired_ = pairs_[edges_];
	steps_ = 0;
	isRandom_ = false;
	if (!all_.empty()) {
		route_ = std::move(all_.back());
		all_.pop_back();
		return true;
	}
	if (exhaustive_) {
		return false;
	}
	while (shortest_ < 2 * edges_ && work_ < MAX_WORK_ALL) {
		const auto path = shortest_++;
		if (shortestWith(path >> 1, 1 + (path & 1))) {
			return true;
		}
	}
	if (workBeforePairs_ == 0) {
		workBeforePairs_ = work_;
	}
	// to the nearest decision that some other one still has to follow
	if (seeksPairs() && route(first_, [&](uint32_t edge) {
		    if (!has(pairs_[edges_], edge)) {
			    return true;
		    }
		    for (size_t i = 0; i < onPath_.size(); ++i) {
			    if ((reach_[edge][i] & ~pairs_[edge][i]) != 0) {
				    return true;
			    }
		    }
		    return false;
	    })) {
		return true;
	}
	route_.clear();
	isRandom_ = true;
	return randomPaths_++ < RANDOM_PATHS;
}

void PathPlan::take(uint32_t edge) {
	add(pairs_[edges_], edge);
	for (const auto before : path_) {
		add(pairs_[before], edge);
	}
	add(paired_, edge);
	work_ += path_.size() / 8;
	if (!has(onPath_, edge)) {
		add(onPath_, edge);
		path_.push_back(edge);
		for (size_t i = 0; i < paired_.size(); ++i) {
			paired_[i] &= pairs_[edge][i];
		}
	}
}

PathPlan::Direction PathPlan::decide(uint32_t cond) {
	++steps_;
	work_ += workOfStep_;
	uint32_t edge;
	if (!route_.empty() && route_.back() >> 1 == cond) {
		edge = route_.back();
		route_.pop_back();
	} else if (isRandom_ && steps_ < 4 * trace_.conds.size() + 16) {
		random_ ^= random_ << 13;
		random_ ^= random_ >> 7;
		random_ ^= random_ << 17;
		edge = cond << 1 | static_cast<uint32_t>(random_ >> 20 & 1);
	} else if ((seeksPairs() && route(cond, [&](uint32_t e) { return !has(paired_, e); })) ||
	           route(cond, [&](uint32_t e) { return next_[e] == END; })) {
		edge = route_.back();
		route_.pop_back();
	} else {
		return Direction::Stop;
	}
	take(edge);
	return (edge & 1) != 0 ? Direction::True : Direction::False;
}

} // namespace nautilus::tracing::nirtrace
