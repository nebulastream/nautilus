#include "FunctionPtrFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("function-ptr-tests/fnPtrIsNull", fnPtrIsNull) {
	REQUIRE(f(nullptr) == true);
	REQUIRE(f(addFn) == false);
}

PROGRAM_TEST("function-ptr-tests/fnPtrNotNull", fnPtrNotNull) {
	REQUIRE(f(nullptr) == false);
	REQUIRE(f(addFn) == true);
}

PROGRAM_TEST("function-ptr-tests/fnPtrEquals", fnPtrEquals) {
	REQUIRE(f(addFn, addFn) == true);
	REQUIRE(f(mulFn, mulFn) == true);
	REQUIRE(f(addFn, mulFn) == false);
}

PROGRAM_TEST("function-ptr-tests/fnPtrNotEquals", fnPtrNotEquals) {
	REQUIRE(f(addFn, mulFn) == true);
	REQUIRE(f(nullptr, addFn) == true);
	REQUIRE(f(addFn, addFn) == false);
}

PROGRAM_TEST("function-ptr-tests/callThroughFnPtr", callThroughFnPtr) {
	REQUIRE(f(addFn, (int32_t) 3, (int32_t) 4) == 7);
	REQUIRE(f(addFn, (int32_t) 0, (int32_t) 0) == 0);
	REQUIRE(f(addFn, (int32_t) -1, (int32_t) 1) == 0);
	REQUIRE(f(mulFn, (int32_t) 3, (int32_t) 4) == 12);
	REQUIRE(f(mulFn, (int32_t) 0, (int32_t) 5) == 0);
	REQUIRE(f(mulFn, (int32_t) -2, (int32_t) 3) == -6);
}

PROGRAM_TEST("function-ptr-tests/callVoidFnPtr", callVoidFnPtr) {
	// returns first argument unchanged
	REQUIRE(f(voidFn, (int32_t) 7, (int32_t) 8) == 7);
	REQUIRE(f(voidFn, (int32_t) 0, (int32_t) 99) == 0);
}

PROGRAM_TEST("function-ptr-tests/fnPtrToVoidPtr", fnPtrToVoidPtr) {
	REQUIRE(f(addFn, (int32_t) 42) == 42);
	REQUIRE(f(mulFn, (int32_t) 5) == 5);
}

PROGRAM_TEST("function-ptr-tests/fnPtrAsTypedArg", fnPtrAsTypedArg) {
	REQUIRE(f(addFn, (int32_t) 10, (int32_t) 20) == 30);
	REQUIRE(f(mulFn, (int32_t) 3, (int32_t) 7) == 21);
}

PROGRAM_TEST("function-ptr-tests/fnPtrCopyAndCall", fnPtrCopyAndCall) {
	REQUIRE(f(addFn, (int32_t) 5, (int32_t) 6) == 11);
	REQUIRE(f(mulFn, (int32_t) 4, (int32_t) 3) == 12);
}

PROGRAM_TEST("function-ptr-tests/fnPtrAssignAndCall", fnPtrAssignAndCall) {
	// second fn ptr wins
	REQUIRE(f(addFn, mulFn, (int32_t) 3, (int32_t) 4) == 12);
	REQUIRE(f(mulFn, addFn, (int32_t) 3, (int32_t) 4) == 7);
}

PROGRAM_TEST("function-ptr-tests/selectFnPtr", selectFnPtr) {
	REQUIRE(f(true, (int32_t) 3, (int32_t) 4) == 7);
	REQUIRE(f(false, (int32_t) 3, (int32_t) 4) == 12);
}

PROGRAM_TEST("function-ptr-tests/fnPtrInLoop", fnPtrInLoop) {
	// sum = 0 + x + x + x + x  for n=4 iterations using add
	REQUIRE(f(addFn, (int32_t) 5, (int32_t) 4) == 20);
	REQUIRE(f(addFn, (int32_t) 1, (int32_t) 10) == 10);
	REQUIRE(f(addFn, (int32_t) 0, (int32_t) 100) == 0);
}

PROGRAM_TEST("function-ptr-tests/fnPtrNullBranch", fnPtrNullBranch) {
	REQUIRE(f(nullptr, (int32_t) 5, (int32_t) 6) == 0);
	REQUIRE(f(addFn, (int32_t) 5, (int32_t) 6) == 11);
	REQUIRE(f(mulFn, (int32_t) 3, (int32_t) 3) == 9);
}

PROGRAM_TEST("function-ptr-tests/fnPtrFromLambda", fnPtrFromLambda) {
	REQUIRE(f((int32_t) 4) == 12);
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) -2) == -6);
}

PROGRAM_TEST("function-ptr-tests/fnPtrRoundtripVoidPtr", fnPtrRoundtripVoidPtr) {
	REQUIRE(f(addFn, (int32_t) 5, (int32_t) 7) == 12);
	REQUIRE(f(mulFn, (int32_t) 4, (int32_t) 3) == 12);
}

PROGRAM_TEST("function-ptr-tests/fnPtrInlineConst", fnPtrInlineConst) {
	REQUIRE(f((int32_t) 3, (int32_t) 4) == 7);
	REQUIRE(f((int32_t) -1, (int32_t) 1) == 0);
	REQUIRE(f((int32_t) 0, (int32_t) 0) == 0);
}

PROGRAM_TEST("function-ptr-tests/fnPtrInlineConstUnary", fnPtrInlineConstUnary) {
	REQUIRE(f((int32_t) 5) == -5);
	REQUIRE(f((int32_t) 0) == 0);
	REQUIRE(f((int32_t) -3) == 3);
}

} // namespace nautilus::engine
