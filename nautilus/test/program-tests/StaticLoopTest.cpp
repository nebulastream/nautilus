#include "ProgramTest.hpp"
#include "StaticLoopFunctions.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {
// The traces of these programs depend on what the compiler makes of the loop, and are not the same on AArch64.
#ifdef __aarch64__
constexpr auto targetDump = ProgramOptions::Dump::No;
#else
constexpr auto targetDump = ProgramOptions::Dump::IfPresent;
#endif
} // namespace

PROGRAM_TEST_WITH("static-loop-tests/staticLoop", ({.referenceDump = targetDump}), staticLoop) {
	REQUIRE(f() == 101);
}

PROGRAM_TEST("static-loop-tests/staticSquareSum4000", staticSquareSum<4000>) {
	REQUIRE(f() == 21325334000LL);
}

PROGRAM_TEST("static-loop-tests/staticLoopWithIf", staticLoopWithIf) {
	REQUIRE(f(-100) == 0); // always <= 5: pure +10 each iter
	REQUIRE(f(0) == 109);  // first iter no bonus, then 9x +11
	REQUIRE(f(5) == 114);  // 5 not > 5: first iter +10, then 9x +11
	REQUIRE(f(6) == 116);  // always > 5: 10x +11
	REQUIRE(f(10) == 120); // always > 5: 10 + 10*11
}

PROGRAM_TEST_WITH("static-loop-tests/staticLoopWithDynamicLoop", ({.referenceDump = targetDump}),
                  staticLoopWithDynamicLoop) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 90);
	REQUIRE(f(10) == 312);
}

PROGRAM_TEST_WITH("static-loop-tests/staticLoopWithDynamicLoopPostIncrement", ({.referenceDump = targetDump}),
                  staticLoopWithDynamicLoopPostIncrement) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 90);
	REQUIRE(f(10) == 312);
}

PROGRAM_TEST_WITH("static-loop-tests/staticLoopWithDynamicLoopPreIncrement", ({.referenceDump = targetDump}),
                  staticLoopWithDynamicLoopPreIncrement) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 90);
	REQUIRE(f(10) == 312);
}

PROGRAM_TEST_WITH("static-loop-tests/staticLoopWithDynamicLoopNotEqual", ({.referenceDump = targetDump}),
                  staticLoopWithDynamicLoopNotEqual) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 90);
	REQUIRE(f(10) == 312);
}

PROGRAM_TEST("static-loop-tests/staticIterator", staticIterator) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 2);
	REQUIRE(f(6) == 5);
}

PROGRAM_TEST("static-loop-tests/staticConstIterator", staticConstIterator) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(3) == 2);
	REQUIRE(f(6) == 5);
}

PROGRAM_TEST("static-loop-tests/staticLoopIncrement", staticLoopIncrement) {
	REQUIRE(f() == 101);
}

PROGRAM_TEST("static-loop-tests/staticWhileLoopDecrement", staticWhileLoopDecrement) {
	REQUIRE(f() == 56);
}

PROGRAM_TEST("static-loop-tests/staticPreIncrement", staticPreIncrement) {
	REQUIRE(f() == 101);
}

PROGRAM_TEST("static-loop-tests/staticPreDecrement", staticPreDecrement) {
	REQUIRE(f() == 56);
}

PROGRAM_TEST("static-loop-tests/staticNestedLoop", staticNestedLoop) {
	REQUIRE(f() == 12);
}

PROGRAM_TEST("static-loop-tests/staticLoopMultipleAccumulators", staticLoopMultipleAccumulators) {
	REQUIRE(f() == 82);
}

PROGRAM_TEST("static-loop-tests/staticLoopSingleIteration", staticLoopSingleIteration) {
	REQUIRE(f() == 42);
}

PROGRAM_TEST("static-loop-tests/staticCountdown", staticCountdown) {
	REQUIRE(f() == 15);
}

PROGRAM_TEST("static-loop-tests/staticLoopWithArg", staticLoopWithArg) {
	REQUIRE(f(0) == 5);
	REQUIRE(f(10) == 15);
}

PROGRAM_TEST("static-loop-tests/staticSequentialLoops", staticSequentialLoops) {
	REQUIRE(f() == 230);
}

PROGRAM_TEST("static-loop-tests/staticLoopAccumulateCounter", staticLoopAccumulateCounter) {
	REQUIRE(f() == 15);
}

PROGRAM_TEST("static-loop-tests/staticIteratorSum", staticIteratorSum) {
	REQUIRE(f(0) == 360);
	REQUIRE(f(10) == 370);
}

// C-style array: rawArray = {2, 4, 6, 8, 10}
PROGRAM_TEST("static-loop-tests/staticRawArrayIterator", staticRawArrayIterator) {
	REQUIRE(f(0) == 5);  // all 5 elements > 0
	REQUIRE(f(5) == 3);  // {6, 8, 10} > 5
	REQUIRE(f(10) == 0); // none > 10
}

// std::array: stdArray = {3, 6, 9, 12, 15}
PROGRAM_TEST("static-loop-tests/staticStdArrayIterator", staticStdArrayIterator) {
	REQUIRE(f(0) == 5);  // all 5 elements > 0
	REQUIRE(f(9) == 2);  // {12, 15} > 9
	REQUIRE(f(15) == 0); // none > 15
}

// enumerate: enumVec = {10, 20, 30}, weighted sum = 10*0 + 20*1 + 30*2 = 80
PROGRAM_TEST("static-loop-tests/staticEnumerateWeightedSum", staticEnumerateWeightedSum) {
	REQUIRE(f() == 80);
}

// enumerate: element + index: (10+0) + (20+1) + (30+2) = 63
PROGRAM_TEST("static-loop-tests/staticEnumerateSum", staticEnumerateSum) {
	REQUIRE(f() == 63);
}

} // namespace nautilus::engine
