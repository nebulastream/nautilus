#pragma once

#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// Decides which way the branches of one scope (a function, a region, an arm of a construct) go, so that every
/// direction of every branch is recorded once.
///
/// A new branch goes to its true side and stays *open* until some pass takes its false side. A pass starts by
/// replaying the decisions that lead to the open branch that was recorded first, flips it, and records. When it
/// reaches an operation that is recorded already, its state is the one that operation was recorded in (that is what an
/// equal snapshot says), so everything that follows is recorded too. The pass can then go on through the recording as a
/// replay does, up to the next open branch, and flip that as well (`Mode::Continue`): N branches in a row take two
/// passes instead of N + 1, and a loop takes one.
///
/// On its way through the recording, a pass prefers the side of a branch that has open branches inside. For this, what
/// is recorded between a flip and the next merge is an *arm*, nested in the arm of the branch that flipped, and counts
/// its open branches.
///
/// A pass goes on until its body ends, also when it has nothing left to flip: the body is C++ code that only ends if
/// its branches go the right way (`while (true) { if (c) break; }`). So every branch remembers the shortest way to the
/// end that a pass took from it. The distance decreases from branch to branch on that way, whatever pass each part of
/// it is from, so a pass that keeps to it arrives.
///
/// The state of a branch is in its `FlatTrace::CondInfo`. The path to a branch is a chain of links from each branch to
/// the decision before it, so it costs a word per branch, however long the path is.
class PathExplorer {
public:
	using CondInfo = FlatTrace::CondInfo;
	enum class Mode : uint8_t {
		Record,   ///< new operations are recorded
		Replay,   ///< the pass repeats the path to the branch it flips
		Continue, ///< the pass reached recorded operations and follows them
	};

	/// Forgets the branches; @p continueAfterMerge is `tracing.continueAfterMerge`.
	void reset(bool continueAfterMerge) {
		mode_ = Mode::Record;
		continueAfterMerge_ = continueAfterMerge;
		queue_.clear();
		next_ = 0;
		arms_.assign(1, Arm {nir::NONE, 0});
		arm_ = 0;
		pass_ = 0;
		last_ = nir::NONE;
		beginPath();
	}

	[[nodiscard]] Mode mode() const {
		return mode_;
	}

	/// Starts the next pass; false if every branch went both ways.
	bool startPass(const std::vector<CondInfo>& conds) {
		if (pass_ == 0) {
			pass_ = 1;
			return true;
		}
		while (next_ < queue_.size() && conds[queue_[next_]].falseExplored) {
			++next_;
		}
		if (next_ == queue_.size()) {
			return false;
		}
		++pass_;
		beginPath();
		path_.clear();
		target_ = queue_[next_++];
		for (auto link = conds[target_].decidedBy; link != nir::NONE; link = conds[link >> 1].decidedBy) {
			path_.push_back(link);
		}
		mode_ = Mode::Replay;
		return true;
	}

	/// The pass took @p operations operations so far: said before each decision.
	void at(uint64_t operations) {
		position_ = operations;
	}
	/// The body ran to its end after @p operations operations: that is a way out for every branch on the path.
	void reachedEnd(std::vector<CondInfo>& conds, uint64_t operations) {
		for (const auto& decision : decisions_) {
			auto& cond = conds[decision.link >> 1];
			const auto distance = static_cast<uint32_t>(operations - decision.position);
			if (distance < cond.exitDistance) {
				cond.exitDistance = distance;
				cond.exitSide = (decision.link & 1) != 0;
			}
		}
	}

	/// The branch @p cond was just recorded: it goes to its true side.
	void recorded(std::vector<CondInfo>& conds, uint32_t cond) {
		conds[cond].decidedBy = last_;
		conds[cond].arm = arm_;
		queue_.push_back(cond);
		for (auto arm = arm_; arm != nir::NONE; arm = arms_[arm].parent) {
			++arms_[arm].open;
		}
		take(conds, cond, true);
		last_ = link(cond, true);
	}

	/// A replay reached the branch @p cond: the direction to take. The last branch of the path flips, and the pass
	/// records from there on.
	bool replay(std::vector<CondInfo>& conds, uint32_t cond) {
		assert(mode_ == Mode::Replay);
		if (path_.empty()) {
			assert(cond == target_);
			return flip(conds, cond);
		}
		assert(cond == path_.back() >> 1);
		const bool direction = (path_.back() & 1) != 0;
		path_.pop_back();
		take(conds, cond, direction);
		return direction;
	}

	/// Takes the open branch @p cond to its false side, which nothing recorded yet.
	bool flip(std::vector<CondInfo>& conds, uint32_t cond) {
		auto& info = conds[cond];
		info.falseExplored = true;
		info.loops = info.pass == pass_ && (info.taken & TOOK_TRUE) != 0;
		for (auto arm = info.arm; arm != nir::NONE; arm = arms_[arm].parent) {
			--arms_[arm].open;
		}
		arm_ = info.falseArm = static_cast<uint32_t>(arms_.size());
		arms_.push_back({info.arm, 0});
		take(conds, cond, false);
		last_ = link(cond, false);
		mode_ = Mode::Record;
		return false;
	}

	/// The pass reached a recorded operation and follows the recording from there. @p operations is the size of the
	/// recording: after as many the pass stops looking for open branches and leaves.
	void continueAfterMerge(size_t operations) {
		mode_ = Mode::Continue;
		operations_ = operations;
		leaving_ = leaving_ || !continueAfterMerge_;
		budget_ = leaving_ ? 2 * operations : operations;
	}
	/// Counts an operation that was followed in `Mode::Continue`; false if the pass is in a cycle without a way out.
	/// The way out visits no block twice, and neither does the search for one (`FlatTrace::shortestWayOut`).
	bool spend() {
		if (budget_ == 0) {
			if (leaving_) {
				return false;
			}
			leaving_ = true;
			budget_ = 2 * operations_;
		}
		--budget_;
		return true;
	}
	/// Whether the pass goes by the open branch @p cond without flipping it: it is leaving, and knows the way.
	[[nodiscard]] bool passesBy(const CondInfo& cond) const {
		return leaving_ && cond.exitDistance != nir::NONE;
	}
	/// A pass that goes on reached the branch @p cond, which it does not flip: the direction to take. First one that
	/// this pass did not take yet: a loop runs its body once, then ends; any other branch goes to its false side if a
	/// branch is open in there, as the pass does not come back. After both, or if the pass is leaving, the shortest way
	/// to the end. False if no pass has got there from here.
	bool pass(std::vector<CondInfo>& conds, uint32_t cond, bool& direction) {
		const auto& info = conds[cond];
		const auto taken = info.pass == pass_ ? info.taken : 0;
		if (leaving_ || taken == (TOOK_TRUE | TOOK_FALSE)) {
			if (info.exitDistance == nir::NONE) {
				return false;
			}
			direction = info.exitSide;
		} else {
			direction = taken == 0 ? info.loops || arms_[info.falseArm].open == 0 : taken == TOOK_FALSE;
		}
		take(conds, cond, direction);
		return true;
	}
	/// The pass takes the side @p direction of @p cond, which is recorded.
	void take(std::vector<CondInfo>& conds, uint32_t cond, bool direction) {
		auto& info = conds[cond];
		if (info.pass != pass_) {
			info.pass = pass_;
			info.taken = 0;
		}
		info.taken |= direction ? TOOK_TRUE : TOOK_FALSE;
		decisions_.push_back({link(cond, direction), position_});
	}

private:
	static constexpr uint8_t TOOK_TRUE = 1, TOOK_FALSE = 2;

	struct Arm {
		uint32_t parent;
		uint32_t open; ///< the open branches in it and in the arms nested in it
	};
	struct Decision {
		uint32_t link;
		uint64_t position; ///< the operations of the pass before it
	};

	/// A decision: the branch and its direction.
	static uint32_t link(uint32_t cond, bool direction) {
		return cond << 1 | static_cast<uint32_t>(direction);
	}
	void beginPath() {
		decisions_.clear();
		position_ = 0;
		leaving_ = false;
	}

	Mode mode_ = Mode::Record;
	bool continueAfterMerge_ = false;
	uint32_t pass_ = 0;
	/// The decision after which the pass records: the path to the next new branch.
	uint32_t last_ = nir::NONE;
	/// The branches in the order they were recorded; those before `next_` are not open.
	std::vector<uint32_t> queue_;
	size_t next_ = 0;
	std::vector<Arm> arms_ {Arm {nir::NONE, 0}};
	uint32_t arm_ = 0;
	/// The decisions left to replay, the next one last, and the branch that flips after them.
	std::vector<uint32_t> path_;
	uint32_t target_ = nir::NONE;
	/// The size of the recording at the last merge, and the operations the pass may still follow.
	size_t operations_ = 0;
	size_t budget_ = 0;
	/// The decisions of this pass, and its operations up to the next one.
	std::vector<Decision> decisions_;
	uint64_t position_ = 0;
	/// The pass takes the shortest way to the end from now on.
	bool leaving_ = false;
};

} // namespace nautilus::tracing::nirtrace
