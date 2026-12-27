#include "BoolOperations.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("bool-tests/boolNot", boolNot) {
	REQUIRE(f(true) == false);
	REQUIRE(f(false) == true);
}

PROGRAM_TEST("bool-tests/boolAnd", boolAnd) {
	REQUIRE(f(true, false) == false);
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, true) == false);
	REQUIRE(f(false, false) == false);
}

PROGRAM_TEST("bool-tests/boolOr", boolOr) {
	REQUIRE(f(true, false) == true);
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, true) == true);
	REQUIRE(f(false, false) == false);
}

PROGRAM_TEST("bool-tests/boolAssignment", boolAssignment) {
	REQUIRE(f(true) == true);
	REQUIRE(f(false) == false);
}

PROGRAM_TEST("bool-tests/boolAssignmentOr", boolAssignmentOr) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(true, false) == true);
	REQUIRE(f(false, true) == true);
	REQUIRE(f(false, false) == false);
}

PROGRAM_TEST("bool-tests/boolConst", boolConst) {
	REQUIRE(f(true) == true);
	REQUIRE(f(false) == false);
}

PROGRAM_TEST("bool-tests/boolEquals", boolEquals) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, false) == true);
	REQUIRE(f(false, true) == false);
	REQUIRE(f(true, false) == false);
}

PROGRAM_TEST("bool-tests/boolNotEquals", boolNotEquals) {
	REQUIRE(f(true, true) == false);
	REQUIRE(f(false, false) == false);
	REQUIRE(f(false, true) == true);
	REQUIRE(f(true, false) == true);
}

PROGRAM_TEST("bool-tests/boolIfElse", boolIfElse) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, false) == false);
	REQUIRE(f(false, true) == false);
	REQUIRE(f(true, false) == false);
}

// Regression for #377: default-constructed val<bool> used as a branch
// condition must lower to an i1 in the MLIR backend (was stamped i32).
PROGRAM_TEST("bool-tests/defaultConstructedBoolBranch", defaultConstructedBoolBranch) {
	REQUIRE(f(42) == true);
	REQUIRE(f(0) == false);
	REQUIRE(f(7) == false);
}

PROGRAM_TEST("bool-tests/boolNestedFunction", boolNestedFunction) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, false) == true);
	REQUIRE(f(false, true) == false);
	REQUIRE(f(true, false) == false);
}

PROGRAM_TEST("bool-tests/operatorBool", operatorBool<bool>) {
	REQUIRE(f(true) == true);
	REQUIRE(f(false) == false);
}

PROGRAM_TEST("bool-tests/ptrIsNonNull", ptrIsNonNull) {
	int32_t tmp = 1234;
	REQUIRE(f(nullptr) == false);
	REQUIRE(f(&tmp) == true);
}

PROGRAM_TEST("bool-tests/sumLinkedList", sumLinkedList) {
	SECTION("sumLinkedList null head") {
		REQUIRE(f(nullptr) == 0);
	}
	SECTION("sumLinkedList walks and reassigns cursor") {
		ListNode n2 {30, nullptr};
		ListNode n1 {20, &n2};
		ListNode n0 {10, &n1};
		REQUIRE(f(&n0) == 60);
	}
}

PROGRAM_TEST("bool-tests/boolStoredUsedTwice", boolStoredUsedTwice) {
	REQUIRE(f(2, 1) == 111);
	REQUIRE(f(1, 2) == 100);
	REQUIRE(f(1, 1) == 100);
}

PROGRAM_TEST("bool-tests/boolToIntArithmetic", boolToIntArithmetic) {
	REQUIRE(f(2, 1) == 11);
	REQUIRE(f(1, 2) == 2);
	REQUIRE(f(-5, -7) == 3);
}

PROGRAM_TEST("bool-tests/boolEqualsMixed", boolEqualsMixed) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(false, false) == true);
	REQUIRE(f(true, false) == false);
	REQUIRE(f(false, true) == false);
}

PROGRAM_TEST("bool-tests/boolNotEqualsMixed", boolNotEqualsMixed) {
	REQUIRE(f(true, true) == false);
	REQUIRE(f(false, false) == false);
	REQUIRE(f(true, false) == true);
	REQUIRE(f(false, true) == true);
}

PROGRAM_TEST("bool-tests/boolComplexOps", boolComplexOps) {
	// (a == b) && (b != c)
	REQUIRE(f(true, true, false) == true);    // (T == T) && (T != F) = T && T = T
	REQUIRE(f(true, true, true) == false);    // (T == T) && (T != T) = T && F = F
	REQUIRE(f(true, false, true) == false);   // (T == F) && (F != T) = F && T = F
	REQUIRE(f(false, false, true) == true);   // (F == F) && (F != T) = T && T = T
	REQUIRE(f(false, false, false) == false); // (F == F) && (F != F) = T && F = F
}

PROGRAM_TEST("bool-tests/boolProbabilityTest", boolProbabilityTest) {
	REQUIRE(f(true) == true);
	REQUIRE(f(false) == false);
}

// Regression: the bytecode backend used to leave stale upper bytes in the
// 64-bit register slot when writing a narrow bool result, which the
// function-return path then read as a non-zero int64_t and reported
// as `true`. See ByteCode.hpp writeReg<>.
PROGRAM_TEST("bool-tests/invokeReturnsFalseAfterDirtyReg", invokeReturnsFalseAfterDirtyReg) {
	REQUIRE(f() == false);
}

PROGRAM_TEST("bool-tests/invokeReturnsTrueAfterDirtyReg", invokeReturnsTrueAfterDirtyReg) {
	REQUIRE(f() == true);
}

PROGRAM_TEST("bool-tests/invokePointerCmpFalse", invokePointerCmpFalse) {
	REQUIRE(f() == false);
}

// Narrow-integer return regression: each writeReg<T> path in the
// the bytecode backend must zero-extend into the full 64-bit register slot.
// We test 0, -1 / max, and a typical mid value for each width.
PROGRAM_TEST("bool-tests/invokeReturnsI8AfterDirtyReg", invokeReturnsI8AfterDirtyReg) {
	REQUIRE(f(int8_t {0}) == int8_t {0});
	REQUIRE(f(int8_t {-1}) == int8_t {-1});
	REQUIRE(f(int8_t {42}) == int8_t {42});
	REQUIRE(f(std::numeric_limits<int8_t>::min()) == std::numeric_limits<int8_t>::min());
}

PROGRAM_TEST("bool-tests/invokeReturnsI16AfterDirtyReg", invokeReturnsI16AfterDirtyReg) {
	REQUIRE(f(int16_t {0}) == int16_t {0});
	REQUIRE(f(int16_t {-1}) == int16_t {-1});
	REQUIRE(f(int16_t {1234}) == int16_t {1234});
	REQUIRE(f(std::numeric_limits<int16_t>::min()) == std::numeric_limits<int16_t>::min());
}

PROGRAM_TEST("bool-tests/invokeReturnsI32AfterDirtyReg", invokeReturnsI32AfterDirtyReg) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(-1) == -1);
	REQUIRE(f(123456) == 123456);
	REQUIRE(f(std::numeric_limits<int32_t>::min()) == std::numeric_limits<int32_t>::min());
}

PROGRAM_TEST("bool-tests/invokeReturnsI64AfterDirtyReg", invokeReturnsI64AfterDirtyReg) {
	REQUIRE(f(int64_t {0}) == int64_t {0});
	REQUIRE(f(int64_t {-1}) == int64_t {-1});
	REQUIRE(f(int64_t {1234567890123}) == int64_t {1234567890123});
}

PROGRAM_TEST("bool-tests/invokeReturnsU8AfterDirtyReg", invokeReturnsU8AfterDirtyReg) {
	REQUIRE(f(uint8_t {0}) == uint8_t {0});
	REQUIRE(f(uint8_t {0xFF}) == uint8_t {0xFF});
	REQUIRE(f(uint8_t {0x7F}) == uint8_t {0x7F});
}

PROGRAM_TEST("bool-tests/invokeReturnsU16AfterDirtyReg", invokeReturnsU16AfterDirtyReg) {
	REQUIRE(f(uint16_t {0}) == uint16_t {0});
	REQUIRE(f(uint16_t {0xFFFF}) == uint16_t {0xFFFF});
	REQUIRE(f(uint16_t {0x1234}) == uint16_t {0x1234});
}

PROGRAM_TEST("bool-tests/invokeReturnsU32AfterDirtyReg", invokeReturnsU32AfterDirtyReg) {
	REQUIRE(f(uint32_t {0}) == uint32_t {0});
	REQUIRE(f(uint32_t {0xFFFFFFFFu}) == uint32_t {0xFFFFFFFFu});
	REQUIRE(f(uint32_t {0xDEADBEEFu}) == uint32_t {0xDEADBEEFu});
}

PROGRAM_TEST("bool-tests/invokeReturnsU64AfterDirtyReg", invokeReturnsU64AfterDirtyReg) {
	REQUIRE(f(uint64_t {0}) == uint64_t {0});
	REQUIRE(f(uint64_t {0xFFFFFFFFFFFFFFFFull}) == uint64_t {0xFFFFFFFFFFFFFFFFull});
}

// Cast after invoke: exercises readReg<NarrowType> on top of a slot
// whose upper bytes were potentially polluted by a prior proxy call.
PROGRAM_TEST("bool-tests/invokeI8ThenCastToI64", invokeI8ThenCastToI64) {
	REQUIRE(f(int8_t {0}) == 0);
	REQUIRE(f(int8_t {-1}) == -1);
	REQUIRE(f(int8_t {127}) == 127);
	REQUIRE(f(int8_t {-128}) == -128);
}

PROGRAM_TEST("bool-tests/invokeI16ThenCastToI64", invokeI16ThenCastToI64) {
	REQUIRE(f(int16_t {0}) == 0);
	REQUIRE(f(int16_t {-1}) == -1);
	REQUIRE(f(int16_t {-32768}) == -32768);
}

PROGRAM_TEST("bool-tests/invokeI32ThenCastToI64", invokeI32ThenCastToI64) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(-1) == -1);
	REQUIRE(f(std::numeric_limits<int32_t>::min()) == std::numeric_limits<int32_t>::min());
}

PROGRAM_TEST("bool-tests/invokeU8ThenCastToU64", invokeU8ThenCastToU64) {
	REQUIRE(f(uint8_t {0}) == 0u);
	REQUIRE(f(uint8_t {0xFF}) == 0xFFu);
}

PROGRAM_TEST("bool-tests/invokeU16ThenCastToU64", invokeU16ThenCastToU64) {
	REQUIRE(f(uint16_t {0}) == 0u);
	REQUIRE(f(uint16_t {0xFFFF}) == 0xFFFFu);
}

PROGRAM_TEST("bool-tests/invokeU32ThenCastToU64", invokeU32ThenCastToU64) {
	REQUIRE(f(uint32_t {0}) == 0u);
	REQUIRE(f(uint32_t {0xFFFFFFFFu}) == 0xFFFFFFFFu);
}

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
// `false && rhs` must not invoke the rhs proxy call at runtime.
PROGRAM_TEST("bool-tests/shortCircuitAndSkipsRhs", shortCircuitAndRhsCounter) {
	shortCircuitSideEffectCounter = 0;
	REQUIRE(f(false) == false);
	REQUIRE(shortCircuitSideEffectCounter == 0);
	REQUIRE(f(true) == true);
	REQUIRE(shortCircuitSideEffectCounter == 1);
}
#endif

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
// `true || rhs` must not invoke the rhs proxy call at runtime.
PROGRAM_TEST("bool-tests/shortCircuitOrSkipsRhs", shortCircuitOrRhsCounter) {
	shortCircuitSideEffectCounter = 0;
	REQUIRE(f(true) == true);
	REQUIRE(shortCircuitSideEffectCounter == 0);
	REQUIRE(f(false) == false);
	REQUIRE(shortCircuitSideEffectCounter == 1);
}
#endif

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
// The classic divide-by-zero guard: would SIGFPE without short-circuit.
PROGRAM_TEST("bool-tests/shortCircuitGuardDivByZero", shortCircuitGuardDivByZero) {
	REQUIRE(f(0) == 0);  // would crash without short-circuit
	REQUIRE(f(1) == 10); // 10 / 1 == 10, > 1
	REQUIRE(f(5) == 2);  // 10 / 5 == 2,  > 1
	REQUIRE(f(20) == 0); // 10 / 20 == 0, not > 1
}
#endif

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
// Null-pointer guard: would segfault without short-circuit.
PROGRAM_TEST("bool-tests/shortCircuitGuardNullDeref", shortCircuitGuardNullDeref) {
	int32_t target = 42;
	int32_t other = 7;
	REQUIRE(f(nullptr) == 0); // would crash without short-circuit
	REQUIRE(f(&target) == 1);
	REQUIRE(f(&other) == 0);
}
#endif

// `!(a < b)` is not `a >= b` for floats: with a NaN operand both comparisons are false, so the negation is true.
TEMPLATE_TEST_CASE("Negated comparisons of floats", "[program]", float, double) {
	using T = TestType;
	const auto check = [](const char* name, auto function, auto expected) {
		checkProgram(name, function, [&](auto& f) {
			const T nan = std::numeric_limits<T>::quiet_NaN();
			for (const auto& [a, b] : std::vector<std::pair<T, T>> {
			         {nan, T(1)}, {T(1), nan}, {nan, nan}, {T(1), T(2)}, {T(2), T(1)}, {T(1), T(1)}}) {
				CAPTURE(a, b);
				REQUIRE(f(a, b) == expected(a, b));
			}
		});
	};
	check("bool-tests/notLessThan", notLessThan<T>, [](T a, T b) { return !(a < b); });
	check("bool-tests/notLessEquals", notLessEquals<T>, [](T a, T b) { return !(a <= b); });
	check("bool-tests/notGreaterThan", notGreaterThan<T>, [](T a, T b) { return !(a > b); });
	check("bool-tests/notGreaterEquals", notGreaterEquals<T>, [](T a, T b) { return !(a >= b); });
	check("bool-tests/branchOnNotLessThan", branchOnNotLessThan<T>, [](T a, T b) { return !(a < b) ? 1 : 0; });
}

} // namespace nautilus::engine
