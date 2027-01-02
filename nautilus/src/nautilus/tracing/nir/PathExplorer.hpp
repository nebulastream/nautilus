#pragma once

#include "nautilus/tracing/nir/ReplayTrace.hpp"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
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
/// The state of a branch is in its `BranchState`. The path to a branch is a chain of links from each branch to
/// the decision before it, so it costs a word per branch, however long the path is.
class PathExplorer {
public:
	enum class Mode : uint8_t {
		Record,   ///< new operations are recorded
		Replay,   ///< the pass repeats the path to the branch it flips
		Continue, ///< the pass reached recorded operations and follows them
	};

	/// Forgets the branches; @p continueAfterMerge is `tracing.continueAfterMerge` and @p checkOperands
	/// `tracing.checkOperands`.
	void reset(bool continueAfterMerge, bool checkOperands) {
		mode_ = Mode::Record;
		continueAfterMerge_ = continueAfterMerge;
		checkOperands_ = checkOperands;
		queue_.clear();
		next_ = 0;
		arms_.assign(1, Arm {nir::NONE, 0});
		arm_ = 0;
		pass_ = 0;
		last_ = nir::NONE;
		route_.clear();
	}

	[[nodiscard]] Mode mode() const {
		return mode_;
	}

	/// Starts the next pass; false if every branch went both ways.
	bool startPass(const std::vector<BranchState>& branches) {
		if (pass_ == 0) {
			pass_ = 1;
			return true;
		}
		while (next_ < queue_.size() && branches[queue_[next_]].falseExplored) {
			++next_;
		}
		if (next_ == queue_.size()) {
			return false;
		}
		++pass_;
		route_.clear();
		path_.clear();
		target_ = queue_[next_++];
		for (auto link = branches[target_].decidedBy; link != nir::NONE; link = branches[link >> 1].decidedBy) {
			path_.push_back(link);
		}
		mode_ = Mode::Replay;
		return true;
	}

	/// The branch @p cond was just recorded: it goes to its true side.
	void recorded(std::vector<BranchState>& branches, uint32_t cond) {
		branches.resize(cond + 1);
		branches[cond].decidedBy = last_;
		branches[cond].arm = arm_;
		queue_.push_back(cond);
		for (auto arm = arm_; arm != nir::NONE; arm = arms_[arm].parent) {
			++arms_[arm].open;
		}
		take(branches[cond], true);
		last_ = link(cond, true);
	}

	/// A replay reached the branch @p cond: the direction to take. The last branch of the path flips, and the pass
	/// records from there on.
	bool replay(std::vector<BranchState>& branches, uint32_t cond) {
		assert(mode_ == Mode::Replay);
		if (path_.empty()) {
			assert(cond == target_);
			return flip(branches, cond);
		}
		assert(cond == path_.back() >> 1);
		const bool direction = (path_.back() & 1) != 0;
		path_.pop_back();
		return take(branches[cond], direction);
	}

	/// Takes the open branch @p cond to its false side, which nothing recorded yet.
	bool flip(std::vector<BranchState>& branches, uint32_t cond) {
		auto& info = branches[cond];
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

	/// The pass reached a recorded operation. True if it has a reason to go on from there: to get to an open branch, or
	/// to compare the operands of what follows with the recorded ones. If not, it is paused, unless there is no way to
	/// the end yet.
	/// @p operations is the size of the recording: no more of it is followed before a branch flips, so that a cycle
	/// without a branch ends.
	bool continueAfterMerge(size_t operations) {
		mode_ = Mode::Continue;
		budget_ = operations;
		extended_ = false;
		route_.clear();
		return continueAfterMerge_ && (arms_.front().open != 0 || checkOperands_);
	}
	/// Follows the finished recording, for at most @p operations until the next branch
	/// (`ImplicitTracer::checkFunction`).
	void followAll(size_t operations) {
		mode_ = Mode::Continue;
		budget_ = operations;
	}
	/// Counts an operation that was followed in `Mode::Continue`; false if the pass followed enough.
	bool spend() {
		return budget_ != 0 && budget_-- != 0;
	}
	/// Lets a pass that cannot be paused follow @p operations more, once; false if it did that already.
	bool extend(size_t operations) {
		budget_ = operations;
		return !std::exchange(extended_, true);
	}
	/// Whether a pass that took both sides of a branch looks for an open one.
	[[nodiscard]] bool seeksOpenBranch() const {
		return continueAfterMerge_ && arms_.front().open != 0;
	}
	/// The pass takes the decisions @p way (`ReplayTrace::findWay`) next.
	void setRoute(const std::vector<uint32_t>& way) {
		route_ = way;
	}
	/// A pass that goes on reached the branch @p cond, both sides of which are recorded: a direction that this pass did
	/// not take yet, none if it took both. A loop runs its body once, then ends; any other branch goes to its false
	/// side if a branch is open in there, as the pass does not come back. A pass on a route (`setRoute`) keeps to it.
	std::optional<bool> pass(std::vector<BranchState>& branches, uint32_t cond) {
		auto& info = branches[cond];
		if (!route_.empty()) {
			const auto decision = route_.back();
			if (decision >> 1 == cond) {
				route_.pop_back();
				return take(info, (decision & 1) != 0);
			}
			route_.clear();
		}
		const auto taken = info.pass == pass_ ? info.taken : 0;
		if (taken == (TOOK_TRUE | TOOK_FALSE)) {
			return std::nullopt;
		}
		return take(info, taken == 0 ? info.loops || arms_[info.falseArm].open == 0 : taken == TOOK_FALSE);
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
	/// Notes that the pass takes @p branch to the side @p direction, and returns that.
	bool take(BranchState& branch, bool direction) const {
		if (branch.pass != pass_) {
			branch.pass = pass_;
			branch.taken = 0;
		}
		branch.taken |= direction ? TOOK_TRUE : TOOK_FALSE;
		return direction;
	}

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
	bool extended_ = false;
	/// The decisions of the way that the pass is on, the next one last.
	std::vector<uint32_t> route_;
};

} // namespace nautilus::tracing::nirtrace
