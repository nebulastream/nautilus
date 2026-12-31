#pragma once

#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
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
	/// `tracing.checkOperands`. A @p careful trace is for a function in which paths merged that must not
	/// (`NirTracer::conflict`): each pass flips one branch, so that a difference tells which branch it comes from, and
	/// when every branch went both ways, further passes compare what is recorded with other combinations of directions.
	void reset(bool continueAfterMerge, bool checkOperands, bool careful = false) {
		mode_ = Mode::Record;
		continueAfterMerge_ = continueAfterMerge;
		checkOperands_ = checkOperands;
		careful_ = careful;
		suspicious_ = false;
		recordedBehind_.clear();
		comparing_ = false;
		comparison_ = 0;
		mostDecisions_ = 0;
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

	/// Starts the next pass; false if every branch went both ways. @p operations is the size of the recording.
	bool startPass(const std::vector<CondInfo>& conds, size_t operations = 0) {
		if (pass_ == 0) {
			pass_ = 1;
			return true;
		}
		while (next_ < queue_.size() && conds[queue_[next_]].falseExplored) {
			++next_;
		}
		if (next_ == queue_.size()) {
			return (careful_ || suspicious_) && !queue_.empty() && startComparison(operations);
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
		if (!careful_ && !continueAfterMerge_) {
			return false;
		}
		if (arms_.front().open == 0 && !checkOperands_) {
			return false;
		}
		mode_ = Mode::Continue;
		budget_ = operations;
		return true;
	}
	/// Counts an operation that was followed in `Mode::Continue`; false if the pass followed enough.
	bool spend() {
		return budget_ != 0 && budget_-- != 0;
	}
	/// A pass that goes on reached the branch @p cond, both sides of which are recorded: a direction that this pass did
	/// not take yet. False if it took both. A loop runs its body once, then ends; any other branch goes to its false
	/// side if a branch is open in there, as the pass does not come back.
	bool pass(std::vector<CondInfo>& conds, uint32_t cond, bool& direction) {
		auto& info = conds[cond];
		const auto taken = info.pass == pass_ ? info.taken : 0;
		if (comparing_) {
			// a loop runs its body twice, as the second iteration may differ from the first
			info.visits = taken == 0 ? 1 : static_cast<uint8_t>(std::min(info.visits + 1, 3));
			direction = taken != 0 && info.loops ? info.visits < 3 && (taken & TOOK_FALSE) == 0
			                                     : comparedDirection(decision_++);
			mostDecisions_ = std::max(mostDecisions_, decision_);
			take(info, direction);
			return true;
		}
		if (taken == (TOOK_TRUE | TOOK_FALSE)) {
			return false;
		}
		direction = taken == 0 ? careful_ || info.loops || arms_[info.falseArm].open == 0 : taken == TOOK_FALSE;
		take(info, direction);
		return true;
	}

	/// In a careful trace: whether a pass that goes on takes the open branch @p cond to its true side, which is
	/// recorded, so that it differs from the recorded path in the branch it was started for only. A loop has to end,
	/// though.
	bool staysOnRecording(std::vector<CondInfo>& conds, uint32_t cond) const {
		if (!careful_ || conds[cond].pass == pass_) {
			return false;
		}
		take(conds[cond], true);
		return true;
	}
	/// A merge hints that the C++ state of the paths differs: when every branch went both ways, a few passes compare
	/// what is recorded with other combinations of directions.
	void compareMore() {
		suspicious_ = true;
	}
	/// The records from @p id on are those behind the decision that the pass just took.
	void recordsFrom(uint32_t id) {
		recordedBehind_.emplace_back(id, last_);
	}

	/// The branches of which this pass took other directions than the path that recorded @p operation, the last one
	/// first: one of them made the C++ state of the two different. `NONE` stands for an operation of no path.
	[[nodiscard]] std::vector<uint32_t> differences(const std::vector<CondInfo>& conds, uint32_t operation) const {
		std::vector<uint8_t> recorded(conds.size(), 0); // the directions on the path to the operation
		const auto behind = std::upper_bound(recordedBehind_.begin(), recordedBehind_.end(), operation,
		                                     [](uint32_t id, const auto& entry) { return id < entry.first; });
		if (operation != nir::NONE && behind != recordedBehind_.begin()) {
			for (auto link = std::prev(behind)->second; link != nir::NONE; link = conds[link >> 1].decidedBy) {
				recorded[link >> 1] |= (link & 1) != 0 ? TOOK_TRUE : TOOK_FALSE;
			}
		}
		std::vector<uint32_t> result;
		for (auto cond = queue_.rbegin(); cond != queue_.rend(); ++cond) {
			if (conds[*cond].pass == pass_ && conds[*cond].taken != recorded[*cond]) {
				result.push_back(*cond);
			}
		}
		return result;
	}

	/// The branch that separated this pass from the path that recorded @p operation, of those for which
	/// @p isCandidate(cond) holds; `NONE` if there is none. If no direction differs (a loop that differs from its own
	/// last iteration), the last branch of this pass.
	template <typename F>
	[[nodiscard]] uint32_t separatingBranch(const std::vector<CondInfo>& conds, uint32_t operation,
	                                        F&& isCandidate) const {
		for (const auto cond : differences(conds, operation)) {
			if (isCandidate(cond)) {
				return cond;
			}
		}
		const auto last = std::find_if(queue_.rbegin(), queue_.rend(),
		                               [&](uint32_t cond) { return conds[cond].pass == pass_ && isCandidate(cond); });
		return last != queue_.rend() ? *last : nir::NONE;
	}

private:
	static constexpr uint8_t TOOK_TRUE = 1, TOOK_FALSE = 2;

	struct Arm {
		uint32_t parent;
		uint32_t open; ///< the open branches in it and in the arms nested in it
	};

	/// Starts a pass that compares a combination of directions. The first one takes the true sides and tells how many
	/// decisions there are. If there are few, the others are all combinations. Otherwise a careful trace compares the
	/// false sides and random combinations, the same ones in every trace. One that is only suspicious compares a
	/// combination per bit of the number of a decision, so that any two decisions go different ways in one of them.
	bool startComparison(size_t operations) {
		if (comparing_) {
			const uint32_t few = careful_ ? 6 : 3;
			const uint32_t passes = mostDecisions_ <= few ? 1U << mostDecisions_
			                        : careful_            ? 1U << few
			                                              : 1 + std::bit_width(mostDecisions_ - 1);
			allCombinations_ = mostDecisions_ <= few;
			if (++comparison_ >= passes) {
				return false;
			}
		}
		comparing_ = true;
		decision_ = 0;
		++pass_;
		mode_ = Mode::Continue;
		budget_ = operations * 4; // a few iterations of its loops
		return true;
	}
	[[nodiscard]] bool comparedDirection(uint32_t decision) const {
		if (comparison_ == 0) {
			return true;
		}
		if (allCombinations_) {
			return decision >= 32 || ((comparison_ >> decision) & 1) == 0;
		}
		if (!careful_) {
			return ((decision >> (comparison_ - 1)) & 1) == 0;
		}
		if (comparison_ == 1) {
			return false;
		}
		uint64_t bits = ((static_cast<uint64_t>(comparison_) << 32) + decision + 1) * 0x9E3779B97F4A7C15ull;
		bits = (bits ^ (bits >> 30)) * 0xBF58476D1CE4E5B9ull;
		return (bits >> 63) != 0;
	}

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

	bool careful_ = false;
	bool suspicious_ = false;
	/// The first record behind each decision, and the decision.
	std::vector<std::pair<uint32_t, uint32_t>> recordedBehind_;
	/// The pass is one of those that only compare, the number `comparison_`, and took `decision_` decisions so far.
	bool comparing_ = false;
	uint32_t comparison_ = 0;
	bool allCombinations_ = false;
	uint32_t decision_ = 0;
	uint32_t mostDecisions_ = 0;
};

} // namespace nautilus::tracing::nirtrace
