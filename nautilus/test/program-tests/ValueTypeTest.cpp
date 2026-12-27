#include "ProgramTest.hpp"
#include "ValueTypeFunctions.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("value-tracing-tests/constructAndAccess", constructAndAccess) {
	REQUIRE(f() == 42);
}

PROGRAM_TEST("value-tracing-tests/constructSetBothFields", constructSetBothFields) {
	REQUIRE(f() == 42);
}

PROGRAM_TEST("value-tracing-tests/constructNonTrivialDefault", constructNonTrivialDefault) {
	REQUIRE(f() == 7);
}

PROGRAM_TEST("value-tracing-tests/constructAndCall", constructAndCall) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 5) == 10);
	REQUIRE(f((int32_t) 21) == 42);
	// edge cases: negative and INT_MAX/2
	REQUIRE(f((int32_t) -3) == -6);
}

PROGRAM_TEST("value-tracing-tests/constructWithArgs", constructWithArgs) {
	REQUIRE(f((int32_t) 0, (int32_t) 0) == 0);
	REQUIRE(f((int32_t) 10, (int32_t) 32) == 42);
	REQUIRE(f((int32_t) -5, (int32_t) 5) == 0);
	REQUIRE(f((int32_t) -10, (int32_t) -10) == -20);
	REQUIRE(f((int32_t) 1, (int32_t) 0) == 1);
}

PROGRAM_TEST("value-tracing-tests/copyConstruct", copyConstruct) {
	REQUIRE(f() == 52);
}

PROGRAM_TEST("value-tracing-tests/copyAssign", copyAssign) {
	REQUIRE(f() == 42);
}

PROGRAM_TEST("value-tracing-tests/copyConstructNonTrivial", copyConstructNonTrivial) {
	REQUIRE(f() == 99);
}

PROGRAM_TEST("value-tracing-tests/moveConstructTrivial", moveConstructTrivial) {
	REQUIRE(f() == 52);
}

PROGRAM_TEST("value-tracing-tests/moveConstructNonTrivial", moveConstructNonTrivial) {
	REQUIRE(f() == 99);
}

PROGRAM_TEST("value-tracing-tests/moveAssign", moveAssign) {
	REQUIRE(f() == 1);
}

PROGRAM_TEST("value-tracing-tests/moveAssignSelf", moveAssignSelf) {
	REQUIRE(f() == 5);
}

PROGRAM_TEST("value-tracing-tests/moveDtorBalance", moveDtorBalance) {
	CountedDtor::ctor_count = 0;
	CountedDtor::dtor_count = 0;
	REQUIRE(f() == 7);
	REQUIRE(CountedDtor::ctor_count >= 1);
	REQUIRE(CountedDtor::ctor_count == CountedDtor::dtor_count);
}

PROGRAM_TEST("value-tracing-tests/returnByValue", returnByValue) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 42) == 42);
	REQUIRE(f((int32_t) -7) == -7);
}

PROGRAM_TEST("value-tracing-tests/returnByValueCond", returnByValueCond) {
	REQUIRE(f((int32_t) 1) == 1);
	REQUIRE(f((int32_t) 0) == 2);
	REQUIRE(f((int32_t) -3) == 2);
}

PROGRAM_TEST("value-tracing-tests/staticLoopAssignStructToOuter", staticLoopAssignStructToOuter) {
	// Final iteration writes inner.a=3, inner.b=30 into outer; sum is 33.
	REQUIRE(f() == 33);
}

PROGRAM_TEST("value-tracing-tests/nonTrivialDestructor", nonTrivialDestructor) {
	REQUIRE(f() == 42);
}

PROGRAM_TEST("value-tracing-tests/modifyInLoop", modifyInLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 1) == 1);
	REQUIRE(f((int32_t) 5) == 5);
	REQUIRE(f((int32_t) 10) == 10);
	REQUIRE(f((int32_t) 100) == 100);
}

PROGRAM_TEST("value-tracing-tests/copyInLoop", copyInLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 1) == 10);
	REQUIRE(f((int32_t) 3) == 30);
	REQUIRE(f((int32_t) 10) == 100);
}

PROGRAM_TEST("value-tracing-tests/mixedAlignSetAll", mixedAlignSetAll) {
	// 1 + 10 + 100
	REQUIRE(f((int8_t) 1, (int32_t) 10, (int64_t) 100) == 111);
	// -1 + 0 + 0
	REQUIRE(f((int8_t) -1, (int32_t) 0, (int64_t) 0) == -1);
	REQUIRE(f((int8_t) 0, (int32_t) 0, (int64_t) 0) == 0);
	REQUIRE(f((int8_t) 127, (int32_t) 1000, (int64_t) 100000) == 101127);
}

PROGRAM_TEST("value-tracing-tests/mixedAlignNoClobber", mixedAlignNoClobber) {
	// large=1000 must survive writes to small and medium
	REQUIRE(f() == 1000);
}

PROGRAM_TEST("value-tracing-tests/reversePaddingAccess", reversePaddingAccess) {
	// 100 + 10 + 5
	REQUIRE(f((int64_t) 100, (int8_t) 10, (int16_t) 5) == 115);
	REQUIRE(f((int64_t) 0, (int8_t) 0, (int16_t) 0) == 0);
	REQUIRE(f((int64_t) -50, (int8_t) -1, (int16_t) -2) == -53);
}

PROGRAM_TEST("value-tracing-tests/doubleAndByteAccess", doubleAndByteAccess) {
	REQUIRE(f(3.5, (int8_t) 2) == Catch::Approx(5.5));
	REQUIRE(f(0.0, (int8_t) 0) == Catch::Approx(0.0));
	REQUIRE(f(-1.5, (int8_t) 1) == Catch::Approx(-0.5));
}

PROGRAM_TEST("value-tracing-tests/mixedAlignModifyInLoop", mixedAlignModifyInLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	// 1 + 10 + 100
	REQUIRE(f((int32_t) 1) == 111);
	// 5 + 50 + 500
	REQUIRE(f((int32_t) 5) == 555);
}

PROGRAM_TEST("value-tracing-tests/mixedAlignConditionalReturn", mixedAlignConditionalReturn) {
	// x > 0: 1 + 2 + x
	REQUIRE(f((int64_t) 10) == 13);
	REQUIRE(f((int64_t) 1) == 4);
	// x <= 0: returns x
	REQUIRE(f((int64_t) 0) == 0);
	REQUIRE(f((int64_t) -5) == -5);
}

PROGRAM_TEST("value-tracing-tests/multiStructMultiLoop", multiStructMultiLoop) {
	// count=0: no iterations
	REQUIRE(f((int32_t) 0) == 0);
	// count=1: 100 + 200 + 33
	REQUIRE(f((int32_t) 1) == 333);
	// count=3: 3*100 + 3*200 + 3*33
	REQUIRE(f((int32_t) 3) == 999);
}

PROGRAM_TEST("value-tracing-tests/twoStructsSameLoop", twoStructsSameLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	// each iteration: 10 + 20 = 30
	REQUIRE(f((int32_t) 1) == 30);
	REQUIRE(f((int32_t) 5) == 150);
}

PROGRAM_TEST("value-tracing-tests/outerAndInnerStructLoop", outerAndInnerStructLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	// each iteration adds 5
	REQUIRE(f((int32_t) 1) == 5);
	REQUIRE(f((int32_t) 10) == 50);
}

PROGRAM_TEST("value-tracing-tests/multiStructConditionalLoop", multiStructConditionalLoop) {
	// selector <= 0: returns selector
	REQUIRE(f((int32_t) 5, (int64_t) 0) == 0);
	REQUIRE(f((int32_t) 5, (int64_t) -3) == -3);
	// selector > 0: each iteration 7 + 3 = 10
	REQUIRE(f((int32_t) 0, (int64_t) 1) == 0);
	REQUIRE(f((int32_t) 1, (int64_t) 1) == 10);
	REQUIRE(f((int32_t) 4, (int64_t) 1) == 40);
}

PROGRAM_TEST("value-tracing-tests/modifyStructInLoopWithNestedCall", modifyStructInLoopWithNestedCall) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 1) == 1);
	REQUIRE(f((int32_t) 5) == 5);
	REQUIRE(f((int32_t) 10) == 10);
}

PROGRAM_TEST("value-tracing-tests/constructStructInLoopWithNestedCall", constructStructInLoopWithNestedCall) {
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 1) == 0);  // sum of i for i in [0..1) = 0
	REQUIRE(f((int32_t) 4) == 6);  // 0+1+2+3 = 6
	REQUIRE(f((int32_t) 5) == 10); // 0+1+2+3+4 = 10
}

PROGRAM_TEST("value-tracing-tests/multipleNestedCallsInLoop", multipleNestedCallsInLoop) {
	// iter 0: a=0, b=100, sumFields=100, a becomes 0+100=100
	// iter 1: a=100, b=100, sumFields=200, a becomes 100+200=300
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) 1) == 100);
	REQUIRE(f((int32_t) 2) == 300);
}

PROGRAM_TEST("value-tracing-tests/allocaMergeBug", allocaMergeBug) {
	// fillSmall: a=42, fillLarge: sum(1..8)=36, result = 36 + 42 = 78
	REQUIRE(f() == 78);
}

PROGRAM_TEST("value-tracing-tests/allocaMergeInLoop", allocaMergeInLoop) {
	REQUIRE(f((int32_t) 0) == 0);
	// each iteration: 36 + 42 = 78
	REQUIRE(f((int32_t) 1) == 78);
	REQUIRE(f((int32_t) 3) == 234);
}

PROGRAM_TEST("value-tracing-tests/structInConditionalReturn", structInConditionalReturn) {
	REQUIRE(f(5) == 15);
	REQUIRE(f(0) == 0);
	REQUIRE(f(-5) == -5);
}

PROGRAM_TEST("value-tracing-tests/structInBothBranches", structInBothBranches) {
	REQUIRE(f(5) == 5);
	REQUIRE(f(0) == 42);
}

PROGRAM_TEST("value-tracing-tests/structInNestedConditionalReturn", structInNestedConditionalReturn) {
	REQUIRE(f(5) == 5);
	REQUIRE(f(0) == 0);
}

} // namespace nautilus::engine
