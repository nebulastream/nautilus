// The order in which the tracer takes the branches of a scope: `PathExplorer` alone, driven as `NirTracer` drives it
// (`runScope`, `traceBool`, `followBranch`), with the branches as plain entries of a vector.
#include "nautilus/tracing/nir/PathExplorer.hpp"
#include <catch2/catch_all.hpp>
#include <vector>

using namespace nautilus;
using namespace nautilus::tracing::nirtrace;

namespace {

using Mode = PathExplorer::Mode;

struct Scope {
	PathExplorer explorer;
	std::vector<PathExplorer::CondInfo> conds;

	explicit Scope(bool continueAfterMerge = false) {
		explorer.reset(continueAfterMerge);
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

TEST_CASE("PathExplorer: branches in a row take one pass each if a pass flips none after a merge", "[path-explorer]") {
	Scope s;
	REQUIRE(s.startPass());
	const auto a = s.record();
	const auto b = s.record();
	REQUIRE(s.conds[b].decidedBy == (a << 1 | 1u)); // reached by the true side of a

	// the branch that was recorded first flips first
	s.explorer.reachedEnd(s.conds, 0);
	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	s.explorer.continueAfterMerge(10);
	REQUIRE(s.explorer.passesBy(s.conds[b])); // it knows the way out, and takes that
	bool direction = false;
	REQUIRE(s.explorer.pass(s.conds, b, direction));
	REQUIRE(direction);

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
	s.explorer.continueAfterMerge(10);
	REQUIRE(s.explorer.mode() == Mode::Continue);
	REQUIRE_FALSE(s.explorer.passesBy(s.conds[b]));
	REQUIRE_FALSE(s.flip(b));
	REQUIRE(s.explorer.mode() == Mode::Record);

	REQUIRE_FALSE(s.startPass()); // two passes for two branches
}

TEST_CASE("PathExplorer: a pass that followed the whole recording leaves by the shortest way", "[path-explorer]") {
	Scope s(true);
	REQUIRE(s.startPass());
	const auto a = s.record();
	const auto b = s.record();
	s.explorer.reachedEnd(s.conds, 5);
	REQUIRE(s.startPass());
	REQUIRE_FALSE(s.replay(a));
	s.explorer.continueAfterMerge(2);
	REQUIRE(s.explorer.spend());
	REQUIRE(s.explorer.spend());
	REQUIRE_FALSE(s.explorer.passesBy(s.conds[b]));
	// as many operations as there are, and no branch flipped: from now on it does not look for one
	REQUIRE(s.explorer.spend());
	REQUIRE(s.explorer.passesBy(s.conds[b]));
	// a cycle without a branch has no way out
	for (int i = 0; i < 3; ++i) {
		REQUIRE(s.explorer.spend());
	}
	REQUIRE_FALSE(s.explorer.spend());
}

TEST_CASE("PathExplorer: a branch remembers the shortest way to the end", "[path-explorer]") {
	Scope s(true);
	bool direction = false;
	REQUIRE(s.startPass());
	s.explorer.at(1);
	const auto a = s.record();
	s.explorer.at(2);
	const auto b = s.record();
	REQUIRE(s.conds[a].exitDistance == nir::NONE);
	s.explorer.reachedEnd(s.conds, 10);
	REQUIRE(s.conds[a].exitDistance == 9);
	REQUIRE(s.conds[a].exitSide);
	REQUIRE(s.conds[b].exitDistance == 8);

	// the false side of a is shorter
	REQUIRE(s.startPass());
	s.explorer.at(1);
	REQUIRE_FALSE(s.replay(a));
	s.explorer.reachedEnd(s.conds, 4);
	REQUIRE(s.conds[a].exitDistance == 3);
	REQUIRE_FALSE(s.conds[a].exitSide);

	// the false side of b is longer, and leads back to a, both sides of which the pass takes before it leaves
	REQUIRE(s.startPass());
	s.explorer.at(1);
	REQUIRE(s.replay(a));
	s.explorer.at(2);
	REQUIRE_FALSE(s.replay(b));
	s.explorer.continueAfterMerge(20);
	s.explorer.at(5);
	REQUIRE(s.explorer.pass(s.conds, a, direction));
	REQUIRE_FALSE(direction);
	for (int i = 0; i < 3; ++i) {
		s.explorer.at(6 + i);
		REQUIRE(s.explorer.pass(s.conds, a, direction));
		REQUIRE_FALSE(direction);
	}
	s.explorer.reachedEnd(s.conds, 12);
	REQUIRE(s.conds[a].exitDistance == 3);
	REQUIRE(s.conds[b].exitDistance == 8);
	REQUIRE(s.conds[b].exitSide);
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
	s.explorer.continueAfterMerge(10);
	REQUIRE_FALSE(s.flip(condition));
	REQUIRE(s.conds[condition].loops);
	REQUIRE_FALSE(s.startPass());
}

TEST_CASE("PathExplorer: a pass takes each side of a recorded branch, then the way out if it knows one",
          "[path-explorer]") {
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
		s.explorer.continueAfterMerge(10);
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
