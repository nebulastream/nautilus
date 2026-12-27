#include "LoopFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("loop-tests/sumLoop", sumLoop) {
	REQUIRE(f(10) == 101);
	REQUIRE(f(0) == 1);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/forBreak", forBreak) {
	REQUIRE(f(10) == 100);
	REQUIRE(f(1) == 10);
	REQUIRE(f(2) == 20);
	REQUIRE(f(0) == 0);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/whileBreak", whileBreak) {
	REQUIRE(f(42) == 100);
	REQUIRE(f(40) == 40);
	REQUIRE(f(20) == 20);
	REQUIRE(f(0) == 0);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/whileContinue", whileContinue) {
	REQUIRE(f(20) == 30);
	REQUIRE(f(22) == 30);
	REQUIRE(f(50) == 60);
	REQUIRE(f(1000) == 100);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/nestedSumLoop", nestedSumLoop) {
	REQUIRE(f(10) == 1001);
	REQUIRE(f(0) == 1);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/ifSumLoop", ifSumLoop) {
	REQUIRE(f() == 51);
}

PROGRAM_TEST("loop-tests/ifElseSumLoop", ifElseSumLoop) {
	REQUIRE(f() == 56);
}

PROGRAM_TEST("loop-tests/elseOnlySumLoop", elseOnlySumLoop) {
	REQUIRE(f() == 1);
}

PROGRAM_TEST("loop-tests/nestedIfSumLoop", nestedIfSumLoop) {
	REQUIRE(f() == 41);
}

PROGRAM_TEST("loop-tests/nestedIfElseSumLoop", nestedIfElseSumLoop) {
	REQUIRE(f() == 146);
}

PROGRAM_TEST("loop-tests/nestedElseOnlySumLoop", nestedElseOnlySumLoop) {
	REQUIRE(f() == 1);
}

PROGRAM_TEST("loop-tests/ifInsideLoop", ifInsideLoop) {
	REQUIRE(f(10) == 5);
	REQUIRE(f(0) == 0);
	REQUIRE(f(-5) == 0);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/sumOfNumbers", sumOfNumbers) {
	REQUIRE(f(10) == 55);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/factorial", factorial) {
	REQUIRE(f(10) == 3628800);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/reverseNumber", reverseNumber) {
	REQUIRE(f(10) == 1);
	REQUIRE(f(100) == 1);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("loop-tests/fibonacci", fibonacci) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(0) == 1);
	REQUIRE(f(5) == 5);
	REQUIRE(f(4) == 3);
	REQUIRE(f(6) == 8);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/gcd", gcd) {
	REQUIRE(f(10, 0) == 10);
	REQUIRE(f(10, 2) == 2);
	REQUIRE(f(21, 3) == 3);
	REQUIRE(f(8, 512) == 8);
	f.matchesInterpreter({{12, 18}, {7, 13}, {100, 75}, {9, 3}});
}

PROGRAM_TEST("loop-tests/decimalToBinary", decimalToBinary) {
	REQUIRE(f(10) == 1010);
	REQUIRE(f(1) == 1);
	REQUIRE(f(0) == 0);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/isPrime", isPrime) {
	REQUIRE(f(0) == false);
	REQUIRE(f(1) == false);
	REQUIRE(f(2) == true);
	REQUIRE(f(3) == true);
	REQUIRE(f(15) == false);
	REQUIRE(f(17) == true);
	f.matchesInterpreter({1, 2, 7, 9, 13, 25});
}

PROGRAM_TEST("loop-tests/collatz", collatz) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(2) == 1);
	REQUIRE(f(20) == 7);
	f.matchesInterpreter(positiveInts);
}

PROGRAM_TEST("loop-tests/digitSum", digitSum) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(2) == 2);
	REQUIRE(f(20) == 2);
	REQUIRE(f(25) == 7);
	REQUIRE(f(64) == 10);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("loop-tests/sumOfSquares", sumOfSquares) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(2) == 5);
	REQUIRE(f(20) == 2870);
	REQUIRE(f(25) == 5525);
	f.matchesInterpreter(smallInts);
}

PROGRAM_TEST("loop-tests/countDigits", countDigits) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(2) == 1);
	REQUIRE(f(2870) == 4);
	REQUIRE(f(-1) == 1);
	REQUIRE(f(-2) == 1);
	REQUIRE(f(-2870) == 4);
	f.matchesInterpreter(someInts);
}

} // namespace nautilus::engine
