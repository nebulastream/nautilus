#include "ControlFlowFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

// Regression (differential fuzzer): see zeroTripLoopMergeThenAddConstant
// in ControlFlowFunctions.hpp.
PROGRAM_TEST("control-flow-tests/zeroTripLoopMergeThenAddConstant", zeroTripLoopMergeThenAddConstant) {
	REQUIRE(f(uint64_t(0), uint64_t(0)) == 119);
	REQUIRE(f(uint64_t(0), uint64_t(23)) == 142);
	REQUIRE(f(uint64_t(1), uint64_t(23)) == 119); // then-arm: zero-trip loop leaves acc == 0
}

// Regression (differential fuzzer, issue #384): see
// issue384_traceFollowDesync in ControlFlowFunctions.hpp.
PROGRAM_TEST("control-flow-tests/issue384_traceFollowDesync", issue384_traceFollowDesync) {
	float buffer[4] = {1.0f, 2.0f, 3.0f, 4.0f};
	REQUIRE(f(buffer, 1.0f) == 2.0f);
	REQUIRE(f(buffer, -1.0f) == 1.0f);
}

// Regression (differential fuzzer, issue #382): see
// issue382_siblingArgAssignCollision in ControlFlowFunctions.hpp.
PROGRAM_TEST("control-flow-tests/issue382_siblingArgAssignCollision", issue382_siblingArgAssignCollision) {
	uint32_t buffer[1] = {0};
	REQUIRE(f(buffer, 0u) == 0);
	REQUIRE(f(buffer, 7u) == 0);
}

PROGRAM_TEST("control-flow-tests/chainedIf100", chainedIf100) {
	REQUIRE(f(42) == 42);
	REQUIRE(f(200) == 100);
}

PROGRAM_TEST("control-flow-tests/chainedIf500", chainedIf500) {
	REQUIRE(f(42) == 42);
	REQUIRE(f(200) == 200);
	REQUIRE(f(600) == 500);
}

PROGRAM_TEST("control-flow-tests/nestedIf100", nestedIf100) {
	REQUIRE(f(42) == 42);
}

PROGRAM_TEST("control-flow-tests/ifThenCondition", ifThenCondition) {
	REQUIRE(f(42) == 44);
	REQUIRE(f(1) == 43);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/conditionalReturn", conditionalReturn) {
	REQUIRE(f(42) == 1);
	REQUIRE(f(43) == 120);
}

PROGRAM_TEST("control-flow-tests/multipleReturns", multipleReturns) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(2) == 42);
	REQUIRE(f(9) == 42);
	REQUIRE(f(10) == 21);
}

PROGRAM_TEST("control-flow-tests/ifThenElseCondition", ifThenElseCondition) {
	REQUIRE(f(1) == 85);
	REQUIRE(f(42) == 44);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/nestedIfThenElseCondition", nestedIfThenElseCondition) {
	REQUIRE(f(1, 1) == 5);
	REQUIRE(f(42, 1) == 3);
	REQUIRE(f(1, 8) == 10);
	f.matchesInterpreter(someIntPairs);
}

PROGRAM_TEST("control-flow-tests/nestedIfNoElseCondition", nestedIfNoElseCondition) {
	REQUIRE(f(1, 1) == 12);
	REQUIRE(f(42, 1) == 7);
	REQUIRE(f(42, 10) == 16);
	REQUIRE(f(1, -1) == 10);
	f.matchesInterpreter(someIntPairs);
}

PROGRAM_TEST("control-flow-tests/deeplyNestedIfElseIfCondition", deeplyNestedIfElseIfCondition) {
	REQUIRE(f() == 17);
}

PROGRAM_TEST("control-flow-tests/deeplyNestedIfElseCondition", deeplyNestedIfElseCondition) {
	REQUIRE(f() == 12);
}

PROGRAM_TEST("control-flow-tests/andFunction", andFunction) {
	REQUIRE(f(42) == true);
	REQUIRE(f(1) == false);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/andCondition", andCondition) {
	REQUIRE(f(42, 42) == 1);
	REQUIRE(f(8, 42) == 1);
	REQUIRE(f(42, 1) == 1);
	REQUIRE(f(8, 1) == 15);
	f.matchesInterpreter(someIntPairs);
}

PROGRAM_TEST("control-flow-tests/orCondition", orCondition) {
	REQUIRE(f(42) == 1);
	REQUIRE(f(8) == 15);
	REQUIRE(f(1) == 15);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/ifElseIfCondition", ifElseIfCondition) {
	REQUIRE(f() == 23);
}

PROGRAM_TEST("control-flow-tests/doubleIfCondition", doubleIfCondition) {
	REQUIRE(f() == 23);
}

PROGRAM_TEST("control-flow-tests/nestedIf", nestedIf) {
	REQUIRE(f(25) == 1);
	REQUIRE(f(15) == 2);
	REQUIRE(f(5) == 3);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/ifElseIfElse", ifElseIfElse) {
	REQUIRE(f(0) == 10);
	REQUIRE(f(1) == 20);
	REQUIRE(f(5) == 30);
	REQUIRE(f(7) == 30);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/logicalAnd", logicalAnd) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 0);
	REQUIRE(f(6) == 1);
	REQUIRE(f(14) == 1);
	REQUIRE(f(15) == 0);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/logicalOr", logicalOr) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 0);
	REQUIRE(f(10) == 1);
	REQUIRE(f(20) == 1);
	REQUIRE(f(15) == 0);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/ifNotEqual", ifNotEqual) {
	REQUIRE(f(0) == 2);
	REQUIRE(f(5) == 1);
	REQUIRE(f(10) == 2);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/multipleConditions", multipleConditions) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 1);
	REQUIRE(f(9) == 1);
	REQUIRE(f(10) == 0);
	REQUIRE(f(11) == 0);
	REQUIRE(f(20) == 1);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/ifWithTernary", ifWithTernary) {
	REQUIRE(f(1) == 5);
	REQUIRE(f(5) == 5);
	REQUIRE(f(6) == 10);
	REQUIRE(f(10) == 10);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/complexLogicalExpressions", complexLogicalExpressions) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(5) == 0);
	REQUIRE(f(6) == 1);
	REQUIRE(f(9) == 1);
	REQUIRE(f(10) == 0);
	REQUIRE(f(16) == 1);
	REQUIRE(f(19) == 1);
	REQUIRE(f(20) == 0);
	f.matchesInterpreter(someInts);
}

// Re-enabled under short-circuit semantics: the (10 / value) divide is
// only emitted on the `value != 0` branch, so f(0) returns 0 instead of
// faulting on integer divide-by-zero.
PROGRAM_TEST("control-flow-tests/shortCircuitEvaluation", shortCircuitEvaluation) {
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	REQUIRE(f(0) == 0);
	REQUIRE(f(10) == 0);
	REQUIRE(f(5) == 1);
	REQUIRE(f(4) == 1);
#endif
	f.matchesInterpreter(positiveInts);
}

PROGRAM_TEST("control-flow-tests/ifWithFunctionCall", ifWithFunctionCall) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(2) == 0);
	REQUIRE(f(4) == 0);
	REQUIRE(f(5) == 0);
	REQUIRE(f(6) == 1);
	REQUIRE(f(10) == 1);
}

PROGRAM_TEST("control-flow-tests/compoundStatements", compoundStatements) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 0);
	REQUIRE(f(6) == 2);
	REQUIRE(f(10) == 2);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/varyingComplexity", varyingComplexity) {
	REQUIRE(f(0) == 1);
	REQUIRE(f(4) == 1);
	REQUIRE(f(5) == 2);
	REQUIRE(f(7) == 3);
	REQUIRE(f(8) == 2);
	REQUIRE(f(10) == 2);
	REQUIRE(f(11) == 3);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/logicalXOR", logicalXOR) {
	REQUIRE(f(0) == 1);
	REQUIRE(f(6) == 0);
	REQUIRE(f(7) == 0);
	REQUIRE(f(11) == 1);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/nestedIfElseDifferentLevels", nestedIfElseDifferentLevels) {
	REQUIRE(f(0) == -1);
	REQUIRE(f(-42) == -1);
	REQUIRE(f(1) == 1);
	REQUIRE(f(5) == 2);
	REQUIRE(f(6) == 3);
	REQUIRE(f(7) == 2);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/withBranchProbability", withBranchProbability) {
	REQUIRE(f(1) == 42);
	REQUIRE(f(4) == 4);
}

PROGRAM_TEST("control-flow-tests/ifElseIfOnly", ifElseIfOnly) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/compoundAssignment", compoundAssignment) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/multipleElse", multipleElse) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/nestedIf10", nestedIf10) {
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("control-flow-tests/chainedIf10", chainedIf10) {
	f.matchesInterpreter(someInts);
}

} // namespace nautilus::engine
