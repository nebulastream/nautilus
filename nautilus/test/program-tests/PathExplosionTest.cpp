#include "PathExplosionFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("path-explosion-tests/pathExplosion_baseline_oneCall", pathExplosion_baseline_oneCall) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_baseline_threeCallsNoBranch",
             pathExplosion_baseline_threeCallsNoBranch) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_independentIfs_4", pathExplosion_independentIfs_4) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_postCallBranch_1", pathExplosion_postCallBranch_1) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_postCallBranch_2", pathExplosion_postCallBranch_2) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_postCallBranch_3", pathExplosion_postCallBranch_3) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("path-explosion-tests/pathExplosion_constraintBlind_dead", pathExplosion_constraintBlind_dead) {
	f.matchesInterpreter(someInts);
}

} // namespace nautilus::engine
