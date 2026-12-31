#include "ProgramTest.hpp"
#include "RunctimeCallFunctions.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("control-flow-tests/multipleVoidReturnsFunction", multipleVoidReturnsFunction) {
	int32_t x = 11;
	f(&x);
	REQUIRE(x == 1);
	f(&x);
	REQUIRE(x == 42);
}

PROGRAM_TEST("runtime-call-tests/useFirstArg", useFirstArg) {
	REQUIRE(f(42, 1) == 42);
	REQUIRE(f(1, 42) == 1);
}

PROGRAM_TEST("runtime-call-tests/useSecondArg", useSecondArg) {
	REQUIRE(f(42, 1) == 1);
	REQUIRE(f(1, 42) == 42);
}

PROGRAM_TEST("runtime-call-tests/useNoArg", useNoArg) {
	REQUIRE(f(43, 1) == 42);
	REQUIRE(f(1, 43) == 42);
}

PROGRAM_TEST("runtime-call-tests/simpleDirectCall", simpleDirectCall) {
	REQUIRE(f(10, 10) == 20);
	REQUIRE(f(0, 1) == 1);
}

PROGRAM_TEST("runtime-call-tests/dynCastCall", dynCastCall) {
	Derived derived;
	REQUIRE(f(&derived) == 0);
}

PROGRAM_TEST("runtime-call-tests/directCallWithNestedCalls", directCallWithNestedCalls) {
	REQUIRE(f(10, 10) == 20);
	REQUIRE(f(0, 1) == 0);
}

PROGRAM_TEST("runtime-call-tests/directCallComplexFunction", directCallComplexFunction) {
	REQUIRE(f(10, 10) == 0);
	REQUIRE(f(100, 100) == 1);
}

PROGRAM_TEST("runtime-call-tests/callTwoFunctions", callTwoFunctions) {
	REQUIRE(f(10, 10) == 20); // 10 + 10 + (10 - 10)
	REQUIRE(f(0, 1) == 0);    // (0 + 1) + (0 - 1)
}

PROGRAM_TEST("runtime-call-tests/loopDirectCall", loopDirectCall) {
	REQUIRE(f(10, 10) == 100);
	REQUIRE(f(1, 1) == 1);
	REQUIRE(f(0, 1) == 0);
}

PROGRAM_TEST("runtime-call-tests/loopDirectCall2", loopDirectCall2) {
	REQUIRE(f(10) == 420);
	REQUIRE(f(1) == 42);
	REQUIRE(f(0) == 0);
}

PROGRAM_TEST("runtime-call-tests/voidFuncCall", voidFuncCall) {
	REQUIRE_NOTHROW(f(10, 10));
}

PROGRAM_TEST("runtime-call-tests/callMemberFunction", callMemberFunction) {
	auto c = Clazz();
	auto res = f(&c);
	REQUIRE(res == 42);
}

PROGRAM_TEST("runtime-call-tests/countFuncCall", callCountFuncCall) {
	REQUIRE(f(true) == 1);
	REQUIRE(f(false) == 2);
}

PROGRAM_TEST("runtime-call-tests/checkModRefAttribute", incrementFuncCallFiveTimesWithModRef) {
	/// Checks that backends do not remove proxy function calls if the function has the ModRef attribute, which
	/// tells the backend that the function modifies state and therefore may have side effects
	REQUIRE(f(true) == 5);
}

PROGRAM_TEST("runtime-call-tests/checkRefAttribute", incrementFuncCallFiveTimesWithRef) {
	/// Checks if backends can handle the 'Ref' attribute, which tells the backend that a proxy function does not
	/// modify memory, allowing the backend to remove duplicate function calls that it otherwise could not remove
	/// because of side effects
	/// Backends that optimize 'Ref' functions should reduce the number of function calls to 'countFuncCall' to 2,
	/// one function call with 'true' and one with 'false' as input argument
	/// (the stages "artifact" and "aot" run the code of mlir)
	REQUIRE(f(true) == (f.stage() == "mlir" || f.stage() == "artifact" || f.stage() == "aot" ? 2 : 5));
}

// Regression (differential fuzzer): narrow i16 return value of a proxy
// call feeding a signed comparison; see i16NarrowCallReturnCompare in
// RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/i16NarrowCallReturnCompare", i16NarrowCallReturnCompare) {
	// 25158 * 3 - 24951 = 50523 -> wraps to -15013 < 0.
	REQUIRE(f(int16_t(25158), int16_t(-24951)) == 1);
	// 100 * 3 + 5 = 305, no wrap, not negative.
	REQUIRE(f(int16_t(100), int16_t(5)) == 0);
	// -100 * 3 + 5 = -295, negative without wrapping.
	REQUIRE(f(int16_t(-100), int16_t(5)) == 1);
}

// Regression (differential fuzzer): narrow i16 *argument* of a proxy call
// truncated from a wider value with live upper bits; see
// i16NarrowCallArgCompare in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/i16NarrowCallArgCompare", i16NarrowCallArgCompare) {
	// 65537 truncates to 1; a caller that skips the extension hands the
	// callee 65537, which is no longer < 5.
	REQUIRE(f(int64_t(65537), int16_t(5)) == 1);
	// 0xFFFE0003 truncates to 3.
	REQUIRE(f(int64_t(0xFFFE0003), int16_t(7)) == 3);
	// Negative wide value truncating to a negative narrow one.
	REQUIRE(f(int64_t(-65538), int16_t(5)) == -2);
}

// Regression (differential fuzzer): if-merged values as proxy-call
// arguments; see ifMergedValueAsCallArg in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/ifMergedValueAsCallArg", ifMergedValueAsCallArg) {
	REQUIRE(f(1, 2, 3) == 4); // sum3(2, 2 ^ 3, 1)
	REQUIRE(f(0, 2, 3) == 3); // outer branch not taken
	REQUIRE(f(1, 0, 3) == 1); // sum3(0, 3 ^ 3, 1)
	REQUIRE(f(5, 0, 0) == 5); // sum3(0, 0 ^ 0, 5)
}

// Regression (differential fuzzer): if-merged values as proxy-call
// arguments; see ifMergedValueAsCallArg in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/twoIfMergedValuesAsCallArgs", twoIfMergedValuesAsCallArgs) {
	REQUIRE(f(1, 2, 3) == 6);  // a = 2, b = 3: sum3(2, 3, 1)
	REQUIRE(f(0, 2, 3) == 3);  // outer branch not taken
	REQUIRE(f(1, 0, 3) == 6);  // a = 3, b = 3: sum3(3, 3, 0)
	REQUIRE(f(5, 0, 0) == 10); // a = 0, b = 5: sum3(0, 5, 5)
}

// Regression (#525): see invokeWithElementRef in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/invokeWithElementRef", invokeWithElementRef) {
	int64_t data[3] = {11, 42, 100};
	REQUIRE(f(data) == 42);
}

// Regression (#525): see invokeWithElementRef in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/invokeWithElementRefs", invokeWithElementRefs) {
	int64_t data[3] = {11, 42, 100};
	REQUIRE(f(data) == 89);
}

// Regression (#525): see invokeWithElementRef in RunctimeCallFunctions.hpp.
PROGRAM_TEST("runtime-call-tests/invokeWithDereferencedPtr", invokeWithDereferencedPtr) {
	int64_t data[3] = {11, 42, 100};
	REQUIRE(f(data) == 11);
}

PROGRAM_TEST("runtime-call-tests/lambdaRuntimeFunction", lambdaRuntimeFunction) {
	REQUIRE(f(21) == 42);
	REQUIRE(f(-1) == -2);
}

PROGRAM_TEST("runtime-call-tests/nestedLambdaRuntimeFunction", nestedLambdaRuntimeFunction) {
	REQUIRE(f(19) == 42);
	REQUIRE(f(-2) == 0);
}

PROGRAM_TEST("runtime-call-tests/callSameFunction", callSameFunction) {
	REQUIRE(f(1) == 4);
	REQUIRE(f(-3) == -12);
}

} // namespace nautilus::engine
