#include "ControlFlowFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "ProgramTest.hpp"
#include "nautilus/val_enum.hpp"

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

// Not with 0: without tracing.shortCircuit both operands are evaluated (ShortCircuitTest.cpp has the guards).
PROGRAM_TEST("control-flow-tests/shortCircuitEvaluation", shortCircuitEvaluation) {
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

namespace {

enum class Side : int32_t { Left = 3, Right = 5 };

/// Both arms only assign a variable. A compiler that merges them into one assignment of `c ? a : b` leaves the tracer
/// with one operation for two paths (`tracing::traceAssignment`).
template <typename T>
val<T> assignInArms(val<bool> c, val<T> a, val<T> b) {
	val<T> r = b;
	if (c) {
		r = a;
	} else {
		r = b;
	}
	return r;
}

/// The same where the arms use variables of the caller, which the compiler can tell apart by their address only. Not
/// inlined, since it would know the variables then.
template <typename T>
[[gnu::noinline]] void assignReference(const val<bool>& c, val<T>& r, const val<T>& a, const val<T>& b) {
	if (c) {
		r = a;
	} else {
		r = b;
	}
}
template <typename T>
val<T> assignReferenceInArms(val<bool> c, val<T> a, val<T> b) {
	val<T> r = b;
	assignReference(c, r, a, b);
	return r;
}

[[gnu::noinline]] void assignOneOf(const val<bool>& c, val<int64_t>& r, val<int64_t>& s, const val<int64_t>& a) {
	if (c) {
		r = a;
	} else {
		s = a;
	}
}
val<int64_t> assignOtherVariableInArms(val<bool> c, val<int64_t> a) {
	val<int64_t> r = 1, s = 2;
	assignOneOf(c, r, s, a);
	return r * 100 + s;
}

[[gnu::noinline]] val<int64_t> copyOneOf(const val<bool>& c, const val<int64_t>& a, const val<int64_t>& b) {
	if (c) {
		return a;
	}
	return b;
}
val<int64_t> copyReferenceInArms(val<bool> c, val<int64_t> a, val<int64_t> b) {
	val<int64_t> copy = copyOneOf(c, a, b);
	copy = copy + 1;
	return copy * 1000 + a * 10 + b;
}

} // namespace

PROGRAM_TEST("control-flow-tests/assignIntReferenceInArms", assignReferenceInArms<int64_t>) {
	REQUIRE(f(true, 10, 20) == 10);
	REQUIRE(f(false, 10, 20) == 20);
}

PROGRAM_TEST("control-flow-tests/assignDoubleReferenceInArms", assignReferenceInArms<double>) {
	REQUIRE(f(true, 1.5, 2.5) == 1.5);
	REQUIRE(f(false, 1.5, 2.5) == 2.5);
}

PROGRAM_TEST("control-flow-tests/assignBoolReferenceInArms", assignReferenceInArms<bool>) {
	REQUIRE(f(true, true, false));
	REQUIRE_FALSE(f(false, true, false));
}

PROGRAM_TEST("control-flow-tests/assignPointerReferenceInArms", assignReferenceInArms<int32_t*>) {
	int32_t values[] = {1, 2};
	REQUIRE(f(true, values, values + 1) == values);
	REQUIRE(f(false, values, values + 1) == values + 1);
}

PROGRAM_TEST("control-flow-tests/assignEnumReferenceInArms", assignReferenceInArms<Side>) {
	REQUIRE(static_cast<Side>(f(true, Side::Left, Side::Right)) == Side::Left);
	REQUIRE(static_cast<Side>(f(false, Side::Left, Side::Right)) == Side::Right);
}

PROGRAM_TEST("control-flow-tests/assignOtherVariableInArms", assignOtherVariableInArms) {
	REQUIRE(f(true, 7) == 702);
	REQUIRE(f(false, 7) == 107);
}

PROGRAM_TEST("control-flow-tests/copyReferenceInArms", copyReferenceInArms) {
	REQUIRE(f(true, 1, 2) == 2012);
	REQUIRE(f(false, 1, 2) == 3012);
}

PROGRAM_TEST("control-flow-tests/assignIntInArms", assignInArms<int64_t>) {
	REQUIRE(f(true, 10, 20) == 10);
	REQUIRE(f(false, 10, 20) == 20);
}

PROGRAM_TEST("control-flow-tests/assignDoubleInArms", assignInArms<double>) {
	REQUIRE(f(true, 1.5, 2.5) == 1.5);
	REQUIRE(f(false, 1.5, 2.5) == 2.5);
}

PROGRAM_TEST("control-flow-tests/assignBoolInArms", assignInArms<bool>) {
	REQUIRE(f(true, true, false));
	REQUIRE_FALSE(f(false, true, false));
}

PROGRAM_TEST("control-flow-tests/assignPointerInArms", assignInArms<int32_t*>) {
	int32_t values[] = {1, 2};
	REQUIRE(f(true, values, values + 1) == values);
	REQUIRE(f(false, values, values + 1) == values + 1);
}

PROGRAM_TEST("control-flow-tests/assignEnumInArms", assignInArms<Side>) {
	REQUIRE(static_cast<Side>(f(true, Side::Left, Side::Right)) == Side::Left);
	REQUIRE(static_cast<Side>(f(false, Side::Left, Side::Right)) == Side::Right);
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
