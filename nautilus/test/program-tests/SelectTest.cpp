#include "ProgramTest.hpp"
#include "SelectOperations.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("expression-tests/selectInt32True", selectInt32True) {
	REQUIRE(f(true, 42, 100) == 42);
	REQUIRE(f(false, 42, 100) == 100);
	f.matchesInterpreter({{true, 1, 2}, {false, 1, 2}});
}

PROGRAM_TEST("expression-tests/selectInt64True", selectInt64True) {
	REQUIRE(f(true, 1234567890123LL, 9876543210987LL) == 1234567890123LL);
	REQUIRE(f(false, 1234567890123LL, 9876543210987LL) == 9876543210987LL);
}

PROGRAM_TEST("expression-tests/selectUInt32", selectUInt32) {
	REQUIRE(f(true, 42u, 100u) == 42u);
	REQUIRE(f(false, 42u, 100u) == 100u);
}

PROGRAM_TEST("expression-tests/selectUInt64", selectUInt64) {
	REQUIRE(f(true, 1234567890123ULL, 9876543210987ULL) == 1234567890123ULL);
	REQUIRE(f(false, 1234567890123ULL, 9876543210987ULL) == 9876543210987ULL);
}

PROGRAM_TEST("expression-tests/selectFloat", selectFloat) {
	REQUIRE(f(true, 3.14f, 2.71f) == 3.14f);
	REQUIRE(f(false, 3.14f, 2.71f) == 2.71f);
}

PROGRAM_TEST("expression-tests/selectDouble", selectDouble) {
	REQUIRE(f(true, 3.14159, 2.71828) == 3.14159);
	REQUIRE(f(false, 3.14159, 2.71828) == 2.71828);
}

PROGRAM_TEST("expression-tests/selectBool", selectBool) {
	REQUIRE(f(true, true, false) == true);
	REQUIRE(f(false, true, false) == false);
	REQUIRE(f(true, false, true) == false);
	REQUIRE(f(false, false, true) == true);
}

PROGRAM_TEST("expression-tests/selectInLoop", selectInLoop) {
	// For count=4: i=0 (even->10), i=1 (odd->20), i=2 (even->10), i=3 (odd->20)
	// sum = 10 + 20 + 10 + 20 = 60
	REQUIRE(f(4) == 60);
	// For count=5: sum = 10 + 20 + 10 + 20 + 10 = 70
	REQUIRE(f(5) == 70);
	// For count=0: sum = 0
	REQUIRE(f(0) == 0);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("expression-tests/selectBasedOnComparison", selectBasedOnComparison) {
	REQUIRE(f(10, 5) == 10); // max(10, 5) = 10
	REQUIRE(f(3, 7) == 7);   // max(3, 7) = 7
	REQUIRE(f(5, 5) == 5);   // max(5, 5) = 5
	f.matchesInterpreter(someIntPairs);
}

PROGRAM_TEST("expression-tests/nestedSelect", nestedSelect) {
	REQUIRE(f(15) == 200); // x > 10 -> 200
	REQUIRE(f(8) == 100);  // x <= 10 && x > 5 -> 100
	REQUIRE(f(3) == 50);   // x <= 5 -> 50
	REQUIRE(f(11) == 200); // x > 10 -> 200
	REQUIRE(f(5) == 50);   // x <= 5 -> 50
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/selectInt8", selectInt8) {
	REQUIRE(f(true, static_cast<int8_t>(42), static_cast<int8_t>(100)) == static_cast<int8_t>(42));
	REQUIRE(f(false, static_cast<int8_t>(42), static_cast<int8_t>(100)) == static_cast<int8_t>(100));
}

PROGRAM_TEST("expression-tests/selectInt16", selectInt16) {
	REQUIRE(f(true, static_cast<int16_t>(1000), static_cast<int16_t>(2000)) == static_cast<int16_t>(1000));
	REQUIRE(f(false, static_cast<int16_t>(1000), static_cast<int16_t>(2000)) == static_cast<int16_t>(2000));
}

PROGRAM_TEST("expression-tests/selectPointer", selectPointer) {
	int32_t a = 42;
	int32_t b = 100;
	int32_t* result_true = f(true, &a, &b);
	int32_t* result_false = f(false, &a, &b);
	REQUIRE(result_true == &a);
	REQUIRE(result_false == &b);
	REQUIRE(*result_true == 42);
	REQUIRE(*result_false == 100);
}

PROGRAM_TEST("expression-tests/selectPointerAndDeref", selectPointerAndDeref) {
	int32_t a = 42;
	int32_t b = 100;
	REQUIRE(f(true, &a, &b) == 42);
	REQUIRE(f(false, &a, &b) == 100);
}

// Regression for issue #321: a zero-trip loop inside a never-taken if,
// merged after the if and consumed by a select. The runtime result is
// always 0.0f (the loop never runs, so result stays 0.0f and the select
// picks its false value). The AsmJit backend previously returned garbage
// for the p == 0 case.
PROGRAM_TEST("select-tests/zeroTripLoopInUntakenIfMerge", zeroTripLoopInUntakenIfMerge) {
	REQUIRE(f(0.0f) == 0.0f); // if not taken
	REQUIRE(f(1.0f) == 0.0f); // if taken, but loop is zero-trip -> still 0.0f
	REQUIRE(f(-3.5f) == 0.0f);
}

} // namespace nautilus::engine
