#pragma once

#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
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

	/// Forgets the branches; @p continueAfterMerge is `tracing.continueAfterMerge` and @p checkOperands
	/// `tracing.checkOperands`. A @p seed other than 0 (`tracing.exploreSeed`) picks the open branch a pass flips and
	/// the directions a pass takes after a merge at random, so that other seeds follow other paths.
	void reset(bool continueAfterMerge, bool checkOperands, uint64_t seed = 0, bool followAlways = false) {
		mode_ = Mode::Record;
		followAlways_ = followAlways;
		seed_ = seed;
		random_ = seed * 0x9E3779B97F4A7C15ull + 1;
		continueAfterMerge_ = continueAfterMerge;
		checkOperands_ = checkOperands;
		queue_.clear();
		next_ = 0;
		arms_.assign(1, Arm {nir::NONE, 0});
		arm_ = 0;
		pass_ = 0;
		last_ = nir::NONE;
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
		if (seed_ != 0) {
			// a random open branch flips next; the branches before `next_` stay closed
			std::vector<size_t> open;
			for (auto i = next_; i < queue_.size(); ++i) {
				if (!conds[queue_[i]].falseExplored) {
					open.push_back(i);
				}
			}
			std::swap(queue_[next_], queue_[open[nextRandom() % open.size()]]);
		}
		++pass_;
		path_.clear();
		target_ = queue_[next_++];
		for (auto link = conds[target_].decidedBy; link != nir::NONE; link = conds[link >> 1].decidedBy) {
			path_.push_back(link);
		}
		mode_ = Mode::Replay;
		return true;
	}

	/// The branch @p cond was just recorded: it goes to its true side.
	void recorded(std::vector<CondInfo>& conds, uint32_t cond) {
		conds[cond].decidedBy = last_;
		conds[cond].arm = arm_;
		queue_.push_back(cond);
		for (auto arm = arm_; arm != nir::NONE; arm = arms_[arm].parent) {
			++arms_[arm].open;
		}
		take(conds[cond], true);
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
		take(conds[cond], direction);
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
		take(info, false);
		last_ = link(cond, false);
		mode_ = Mode::Record;
		return false;
	}

	/// The pass reached a recorded operation. True if it goes on from there: to an open branch, or to compare the
	/// operands of what follows with the recorded ones.
	/// @p operations is the size of the recording: no more of it is followed before a branch flips, so that a cycle
	/// without a branch ends.
	bool continueAfterMerge(size_t operations) {
		if (!continueAfterMerge_ || (purposeless() && !followAlways_)) {
			return false;
		}
		mode_ = Mode::Continue;
		budget_ = operations;
		return true;
	}
	/// A pass that goes on after a merge has nothing to flip and nothing to compare: it only has to reach the end.
	[[nodiscard]] bool purposeless() const {
		return arms_.front().open == 0 && !checkOperands_;
	}
	/// Counts an operation that was followed in `Mode::Continue`; false if the pass followed enough.
	bool spend() {
		return budget_ != 0 && budget_-- != 0;
	}
	/// A pass that goes on reached the branch @p cond, both sides of which are recorded: a direction that this pass did
	/// not take yet. False if it took both. A loop runs its body once, then ends; any other branch goes to its false
	/// side if a branch is open in there, as the pass does not come back.
	/// @p preferred, if set, is the direction a branch that this pass did not take yet takes (`tracing.followSteering`).
	bool pass(std::vector<CondInfo>& conds, uint32_t cond, bool& direction, std::optional<bool> preferred = {}) {
		auto& info = conds[cond];
		const auto taken = info.pass == pass_ ? info.taken : 0;
		if (taken == (TOOK_TRUE | TOOK_FALSE)) {
			return false;
		}
		if (taken == 0 && preferred) {
			direction = *preferred;
		} else if (taken == 0 && seed_ != 0 && !info.loops) {
			direction = (nextRandom() & 1) != 0;
		} else {
			direction = taken == 0 ? info.loops || arms_[info.falseArm].open == 0 : taken == TOOK_FALSE;
		}
		take(info, direction);
		return true;
	}
	/// The direction a new branch takes first: true, or with a seed either one at random.
	bool firstDirection() {
		return seed_ == 0 || (nextRandom() & 1) != 0;
	}
	/// A pass that goes on reached the open branch @p cond. True if it follows the recorded true side instead of
	/// flipping the branch (only with a seed, at random); the branch then stays open for a later pass.
	bool followOpen(std::vector<CondInfo>& conds, uint32_t cond) {
		auto& info = conds[cond];
		if (seed_ == 0 || (info.pass == pass_ && info.taken != 0) || (nextRandom() & 1) == 0) {
			return false;
		}
		take(info, true);
		return true;
	}

private:
	static constexpr uint8_t TOOK_TRUE = 1, TOOK_FALSE = 2;

	struct Arm {
		uint32_t parent;
		uint32_t open; ///< the open branches in it and in the arms nested in it
	};

	/// A decision: the branch and its direction.
	static uint32_t link(uint32_t cond, bool direction) {
		return cond << 1 | static_cast<uint32_t>(direction);
	}
	void take(CondInfo& cond, bool direction) const {
		if (cond.pass != pass_) {
			cond.pass = pass_;
			cond.taken = 0;
		}
		cond.taken |= direction ? TOOK_TRUE : TOOK_FALSE;
	}

	uint64_t nextRandom() {
		random_ ^= random_ << 13;
		random_ ^= random_ >> 7;
		random_ ^= random_ << 17;
		return random_ >> 11;
	}

	uint64_t seed_ = 0;
	bool followAlways_ = false;
	uint64_t random_ = 1;
	Mode mode_ = Mode::Record;
	bool continueAfterMerge_ = false;
	bool checkOperands_ = false;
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
	size_t budget_ = 0;
};

} // namespace nautilus::tracing::nirtrace
