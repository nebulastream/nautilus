// The order in which the tracer takes the branches of a scope: `PathExplorer` alone, driven as `NirTracer` drives it
// (`runScope`, `traceBool`, `followBranch`), with the branches as plain entries of a vector.
#include "nautilus/tracing/nir/PathExplorer.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <utility>
#include <vector>

using namespace nautilus;
using namespace nautilus::tracing::nirtrace;

namespace {

using Mode = PathExplorer::Mode;

struct Scope {
	PathExplorer explorer;
	std::vector<PathExplorer::CondInfo> conds;

	explicit Scope(bool continueAfterMerge = false, bool checkOperands = false, bool careful = false) {
		explorer.reset(continueAfterMerge, checkOperands, careful);
	}

	/// A branch that the pass meets for the first time: it is recorded and goes to its true side.
	uint32_t record() {
		conds.push_back({0, 0});
		const auto cond = static_cast<uint32_t>(conds.size() - 1);
		explorer.recorded(conds, cond);
		return cond;
	}
	bool startPass() {
		return explorer.startPass(conds);
	}
	bool replay(uint32_t cond) {
		return explorer.replay(conds, cond);
	}
	bool flip(uint32_t cond) {
		return explorer.flip(conds, cond);
	}
};

} // namespace

TEST_CASE("PathExplorer: a scope without a branch takes one pass", "[path-explorer]") {
	Scope s;
	REQUIRE(s.startPass());
	REQUIRE(s.explorer.mode() == Mode::Record);
	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: a branch goes to its true side first and is flipped by the next pass", "[path-explorer]") {
	Scope s;
	REQUIRE(s.startPass());
	const auto a = s.record();
	REQUIRE(s.conds[a].decidedBy == nir::NONE);
	REQUIRE_FALSE(s.conds[a].falseExplored);

	REQUIRE(s.startPass());
	REQUIRE(s.explorer.mode() == Mode::Replay);
	REQUIRE_FALSE(s.replay(a)); // the false side
	REQUIRE(s.explorer.mode() == Mode::Record);
	REQUIRE(s.conds[a].falseExplored);
	REQUIRE_FALSE(s.conds[a].loops);

	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: branches in a row take one pass each if a pass ends at a merge", "[path-explorer]") {
	Scope s;
	REQUIRE(s.startPass());
	const auto a = s.record();
	const auto b = s.record();
	REQUIRE(s.conds[b].decidedBy == (a << 1 | 1u)); // reached by the true side of a

	// the branch that was recorded first flips first
	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	REQUIRE_FALSE(s.explorer.continueAfterMerge(10));

	// the path to b is replayed, then b flips
	REQUIRE(s.startPass());
	REQUIRE(s.replay(a));
	REQUIRE(s.explorer.mode() == Mode::Replay);
	REQUIRE_FALSE(s.replay(b));
	REQUIRE(s.explorer.mode() == Mode::Record);

	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: a pass that goes on after a merge flips the next open branch too", "[path-explorer]") {
	Scope s(true);
	REQUIRE(s.startPass());
	const auto a = s.record();
	const auto b = s.record();

	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	// the false side of a merges into what the first pass recorded, and b is still open
	REQUIRE(s.explorer.continueAfterMerge(10));
	REQUIRE(s.explorer.mode() == Mode::Continue);
	REQUIRE_FALSE(s.flip(b));
	REQUIRE(s.explorer.mode() == Mode::Record);
	// nothing is open any more
	REQUIRE_FALSE(s.explorer.continueAfterMerge(10));

	REQUIRE_FALSE(s.startPass()); // two passes for two branches
}

TEST_CASE("PathExplorer: a pass goes on without an open branch only to compare operands", "[path-explorer]") {
	Scope plain(true);
	REQUIRE(plain.startPass());
	const auto a = plain.record();
	REQUIRE(plain.startPass());
	REQUIRE_FALSE(plain.replay(a));
	REQUIRE_FALSE(plain.explorer.continueAfterMerge(10));

	Scope checking(true, true);
	REQUIRE(checking.startPass());
	const auto c = checking.record();
	REQUIRE(checking.startPass());
	REQUIRE_FALSE(checking.replay(c));
	// it follows no more operations than the recording has, so that a cycle without a branch ends
	REQUIRE(checking.explorer.continueAfterMerge(2));
	REQUIRE(checking.explorer.spend());
	REQUIRE(checking.explorer.spend());
	REQUIRE_FALSE(checking.explorer.spend());
}

TEST_CASE("PathExplorer: a branch in the false side is reached by replaying the false side", "[path-explorer]") {
	Scope s;
	REQUIRE(s.startPass());
	const auto a = s.record();
	const auto b = s.record(); // in the true side of a

	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	const auto c = s.record(); // in the false side of a
	REQUIRE(s.conds[c].decidedBy == (a << 1 | 0u));
	REQUIRE(s.conds[c].arm == s.conds[a].falseArm);

	REQUIRE(s.startPass()); // b was recorded before c
	REQUIRE(s.replay(a));
	REQUIRE_FALSE(s.replay(b));

	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	REQUIRE_FALSE(s.replay(c));

	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: a loop is recorded in one pass", "[path-explorer]") {
	Scope s(true);
	REQUIRE(s.startPass());
	const auto condition = s.record();
	// the body leads back to the condition, which is recorded: the pass goes on and leaves the loop
	REQUIRE(s.explorer.continueAfterMerge(10));
	REQUIRE_FALSE(s.flip(condition));
	REQUIRE(s.conds[condition].loops);
	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: a pass takes each side of a recorded branch once", "[path-explorer]") {
	SECTION("the true side first if nothing is open in the false side") {
		Scope s;
		REQUIRE(s.startPass());
		const auto a = s.record();
		s.record();
		REQUIRE(s.startPass());
		REQUIRE_FALSE(s.replay(a));
		REQUIRE(s.startPass());
		bool direction = false;
		REQUIRE(s.explorer.pass(s.conds, a, direction));
		REQUIRE(direction);
		REQUIRE(s.explorer.pass(s.conds, a, direction));
		REQUIRE_FALSE(direction);
		REQUIRE_FALSE(s.explorer.pass(s.conds, a, direction));
	}
	SECTION("the false side first if a branch is open in there: the pass does not come back") {
		Scope s;
		REQUIRE(s.startPass());
		const auto a = s.record();
		s.record();
		REQUIRE(s.startPass());
		REQUIRE_FALSE(s.replay(a));
		s.record(); // open, in the false side of a
		REQUIRE(s.startPass());
		bool direction = true;
		REQUIRE(s.explorer.pass(s.conds, a, direction));
		REQUIRE_FALSE(direction);
	}
	SECTION("a loop runs its body, then ends") {
		Scope s(true);
		REQUIRE(s.startPass());
		const auto condition = s.record();
		s.record(); // a branch in the body, so that there is another pass
		REQUIRE(s.explorer.continueAfterMerge(10));
		REQUIRE_FALSE(s.flip(condition));
		REQUIRE(s.startPass());
		bool direction = false;
		REQUIRE(s.explorer.pass(s.conds, condition, direction));
		REQUIRE(direction);
		REQUIRE(s.explorer.pass(s.conds, condition, direction));
		REQUIRE_FALSE(direction);
		REQUIRE_FALSE(s.explorer.pass(s.conds, condition, direction));
	}
}

TEST_CASE("PathExplorer: a careful trace flips one branch per pass, then compares every combination",
          "[path-explorer]") {
	Scope s(true, true, true);
	// two branches in a row, each with an operation behind it: the records 10 and 20
	REQUIRE(s.startPass());
	const auto a = s.record();
	s.explorer.recordsFrom(10);
	const auto b = s.record();
	s.explorer.recordsFrom(20);

	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	s.explorer.recordsFrom(30);
	REQUIRE(s.explorer.continueAfterMerge(10));
	REQUIRE(s.explorer.staysOnRecording(s.conds, b)); // it stays open
	REQUIRE(s.explorer.differences(s.conds, 20) == std::vector<uint32_t> {a});
	REQUIRE(s.explorer.separatingBranch(s.conds, 20, [](uint32_t) { return true; }) == a);

	REQUIRE(s.startPass());
	REQUIRE(s.replay(a));
	REQUIRE_FALSE(s.replay(b));
	s.explorer.recordsFrom(40);
	REQUIRE(s.explorer.differences(s.conds, 20) == std::vector<uint32_t> {b});
	REQUIRE(s.explorer.differences(s.conds, 40).empty());
	// without a direction that differs, the last branch
	REQUIRE(s.explorer.separatingBranch(s.conds, 40, [](uint32_t) { return true; }) == b);
	REQUIRE(s.explorer.separatingBranch(s.conds, 40, [&](uint32_t cond) { return cond != b; }) == a);

	std::vector<std::pair<bool, bool>> paths;
	while (s.startPass()) {
		REQUIRE(s.explorer.mode() == Mode::Continue);
		std::pair<bool, bool> path;
		REQUIRE(s.explorer.pass(s.conds, a, path.first));
		REQUIRE(s.explorer.pass(s.conds, b, path.second));
		paths.push_back(path);
	}
	REQUIRE(paths == std::vector<std::pair<bool, bool>> {{true, true}, {false, true}, {true, false}, {false, false}});
}

TEST_CASE("PathExplorer: after a hint, few passes send any two branches different ways", "[path-explorer]") {
	Scope s(true, true);
	REQUIRE(s.startPass());
	std::vector<uint32_t> branches;
	branches.reserve(20);
	for (int i = 0; i < 20; ++i) {
		branches.push_back(s.record());
	}
	REQUIRE(s.startPass());
	for (const auto branch : branches) {
		const bool direction = s.explorer.mode() == Mode::Replay ? s.replay(branch) : s.flip(branch);
		REQUIRE_FALSE(direction);
		REQUIRE(s.explorer.continueAfterMerge(10));
	}
	s.explorer.compareMore();
	std::vector<std::vector<bool>> passes;
	while (s.startPass()) {
		auto& pass = passes.emplace_back();
		for (const auto branch : branches) {
			bool direction = false;
			REQUIRE(s.explorer.pass(s.conds, branch, direction));
			pass.push_back(direction);
		}
	}
	REQUIRE(passes.size() == 6);
	for (size_t a = 0; a < branches.size(); ++a) {
		for (size_t b = 0; b < a; ++b) {
			REQUIRE(std::any_of(passes.begin(), passes.end(), [&](const auto& pass) { return pass[a] != pass[b]; }));
		}
	}
}
