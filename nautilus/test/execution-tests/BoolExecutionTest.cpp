#include "BoolOperations.hpp"
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <limits>
#include <utility>
#include <vector>

namespace nautilus::engine {

template <typename T>
void checkNegatedFloatCompares(engine::NautilusEngine& engine) {
	const T nan = std::numeric_limits<T>::quiet_NaN();
	const std::vector<std::pair<T, T>> inputs = {{nan, T(1)},  {T(1), nan},  {nan, nan},
	                                             {T(1), T(2)}, {T(2), T(1)}, {T(1), T(1)}};
	auto lt = engine.registerFunction(notLessThan<T>);
	auto le = engine.registerFunction(notLessEquals<T>);
	auto gt = engine.registerFunction(notGreaterThan<T>);
	auto ge = engine.registerFunction(notGreaterEquals<T>);
	auto branch = engine.registerFunction(branchOnNotLessThan<T>);
	for (const auto& [a, b] : inputs) {
		CAPTURE(a, b);
		REQUIRE(lt(a, b) == !(a < b));
		REQUIRE(le(a, b) == !(a <= b));
		REQUIRE(gt(a, b) == !(a > b));
		REQUIRE(ge(a, b) == !(a >= b));
		REQUIRE(branch(a, b) == (!(a < b) ? 1 : 0));
	}
}

void boolTest(engine::NautilusEngine& engine) {

	SECTION("boolNot") {
		auto f = engine.registerFunction(boolNot);
		REQUIRE(f(true) == false);
		REQUIRE(f(false) == true);
	}

	SECTION("boolAnd") {
		auto f = engine.registerFunction(boolAnd);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, true) == false);
		REQUIRE(f(false, false) == false);
		REQUIRE(f(false, true) == false);
	}

	SECTION("boolOr") {
		auto f = engine.registerFunction(boolOr);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, true) == true);
		REQUIRE(f(false, false) == false);
		REQUIRE(f(false, true) == true);
	}

	SECTION("boolAssignment") {
		auto f = engine.registerFunction(boolAssignment);
		REQUIRE(f(true) == true);
		REQUIRE(f(false) == false);
	}

	SECTION("boolAssignmentOr") {
		auto f = engine.registerFunction(boolAssignmentOr);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(true, false) == true);
		REQUIRE(f(false, true) == true);
		REQUIRE(f(false, false) == false);
	}

	SECTION("boolConst") {
		auto f = engine.registerFunction(boolConst);
		REQUIRE(f(true) == true);
		REQUIRE(f(false) == false);
	}

	SECTION("boolEquals") {
		auto f = engine.registerFunction(boolEquals);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, false) == true);
		REQUIRE(f(false, true) == false);
		REQUIRE(f(true, false) == false);
	}

	SECTION("boolNotEquals") {
		auto f = engine.registerFunction(boolNotEquals);
		REQUIRE(f(true, true) == false);
		REQUIRE(f(false, false) == false);
		REQUIRE(f(false, true) == true);
		REQUIRE(f(true, false) == true);
	}

	SECTION("boolIfElse") {
		auto f = engine.registerFunction(boolIfElse);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, false) == false);
		REQUIRE(f(false, true) == false);
		REQUIRE(f(true, false) == false);
	}

	// Regression for #377: default-constructed val<bool> used as a branch
	// condition must lower to an i1 in the MLIR backend (was stamped i32).
	SECTION("defaultConstructedBoolBranch") {
		auto f = engine.registerFunction(defaultConstructedBoolBranch);
		REQUIRE(f(42) == true);
		REQUIRE(f(0) == false);
		REQUIRE(f(7) == false);
	}

	SECTION("boolNestedFunction") {
		auto f = engine.registerFunction(boolNestedFunction);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, false) == true);
		REQUIRE(f(false, true) == false);
		REQUIRE(f(true, false) == false);
	}

	SECTION("operatorBool") {
		auto f = engine.registerFunction(operatorBool<bool>);
		REQUIRE(f(true) == true);
		REQUIRE(f(false) == false);
	}

	SECTION("ptrIsNonNull") {
		auto f = engine.registerFunction(ptrIsNonNull);
		int32_t tmp = 1234;
		REQUIRE(f(nullptr) == false);
		REQUIRE(f(&tmp) == true);
	}

	SECTION("sumLinkedList null head") {
		auto f = engine.registerFunction(sumLinkedList);
		REQUIRE(f(nullptr) == 0);
	}

	SECTION("sumLinkedList walks and reassigns cursor") {
		auto f = engine.registerFunction(sumLinkedList);
		ListNode n2 {30, nullptr};
		ListNode n1 {20, &n2};
		ListNode n0 {10, &n1};
		REQUIRE(f(&n0) == 60);
	}

	SECTION("boolStoredUsedTwice") {
		auto f = engine.registerFunction(boolStoredUsedTwice);
		REQUIRE(f(2, 1) == 111);
		REQUIRE(f(1, 2) == 100);
		REQUIRE(f(1, 1) == 100);
	}

	SECTION("boolToIntArithmetic") {
		auto f = engine.registerFunction(boolToIntArithmetic);
		REQUIRE(f(2, 1) == 11);
		REQUIRE(f(1, 2) == 2);
		REQUIRE(f(-5, -7) == 3);
	}

	SECTION("boolEqualsMixed") {
		auto f = engine.registerFunction(boolEqualsMixed);
		REQUIRE(f(true, true) == true);
		REQUIRE(f(false, false) == true);
		REQUIRE(f(true, false) == false);
		REQUIRE(f(false, true) == false);
	}

	SECTION("boolNotEqualsMixed") {
		auto f = engine.registerFunction(boolNotEqualsMixed);
		REQUIRE(f(true, true) == false);
		REQUIRE(f(false, false) == false);
		REQUIRE(f(true, false) == true);
		REQUIRE(f(false, true) == true);
	}

	SECTION("boolComplexOps") {
		auto f = engine.registerFunction(boolComplexOps);
		// (a == b) && (b != c)
		REQUIRE(f(true, true, false) == true);    // (T == T) && (T != F) = T && T = T
		REQUIRE(f(true, true, true) == false);    // (T == T) && (T != T) = T && F = F
		REQUIRE(f(true, false, true) == false);   // (T == F) && (F != T) = F && T = F
		REQUIRE(f(false, false, true) == true);   // (F == F) && (F != T) = T && T = T
		REQUIRE(f(false, false, false) == false); // (F == F) && (F != F) = T && F = F
	}

	SECTION("boolProbabilityTest") {
		auto f = engine.registerFunction(boolProbabilityTest);
		REQUIRE(f(true) == true);
		REQUIRE(f(false) == false);
	}

	// Regression: the bytecode backend used to leave stale upper bytes in the
	// 64-bit register slot when writing a narrow bool result, which the
	// function-return path then read as a non-zero int64_t and reported
	// as `true`. See ByteCode.hpp writeReg<>.
	SECTION("invokeReturnsFalseAfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsFalseAfterDirtyReg);
		REQUIRE(f() == false);
	}
	SECTION("invokeReturnsTrueAfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsTrueAfterDirtyReg);
		REQUIRE(f() == true);
	}
	SECTION("invokePointerCmpFalse") {
		auto f = engine.registerFunction(invokePointerCmpFalse);
		REQUIRE(f() == false);
	}

	// Narrow-integer return regression: each writeReg<T> path in the
	// the bytecode backend must zero-extend into the full 64-bit register slot.
	// We test 0, -1 / max, and a typical mid value for each width.
	SECTION("invokeReturnsI8AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsI8AfterDirtyReg);
		REQUIRE(f(int8_t {0}) == int8_t {0});
		REQUIRE(f(int8_t {-1}) == int8_t {-1});
		REQUIRE(f(int8_t {42}) == int8_t {42});
		REQUIRE(f(std::numeric_limits<int8_t>::min()) == std::numeric_limits<int8_t>::min());
	}
	SECTION("invokeReturnsI16AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsI16AfterDirtyReg);
		REQUIRE(f(int16_t {0}) == int16_t {0});
		REQUIRE(f(int16_t {-1}) == int16_t {-1});
		REQUIRE(f(int16_t {1234}) == int16_t {1234});
		REQUIRE(f(std::numeric_limits<int16_t>::min()) == std::numeric_limits<int16_t>::min());
	}
	SECTION("invokeReturnsI32AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsI32AfterDirtyReg);
		REQUIRE(f(0) == 0);
		REQUIRE(f(-1) == -1);
		REQUIRE(f(123456) == 123456);
		REQUIRE(f(std::numeric_limits<int32_t>::min()) == std::numeric_limits<int32_t>::min());
	}
	SECTION("invokeReturnsI64AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsI64AfterDirtyReg);
		REQUIRE(f(int64_t {0}) == int64_t {0});
		REQUIRE(f(int64_t {-1}) == int64_t {-1});
		REQUIRE(f(int64_t {1234567890123}) == int64_t {1234567890123});
	}
	SECTION("invokeReturnsU8AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsU8AfterDirtyReg);
		REQUIRE(f(uint8_t {0}) == uint8_t {0});
		REQUIRE(f(uint8_t {0xFF}) == uint8_t {0xFF});
		REQUIRE(f(uint8_t {0x7F}) == uint8_t {0x7F});
	}
	SECTION("invokeReturnsU16AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsU16AfterDirtyReg);
		REQUIRE(f(uint16_t {0}) == uint16_t {0});
		REQUIRE(f(uint16_t {0xFFFF}) == uint16_t {0xFFFF});
		REQUIRE(f(uint16_t {0x1234}) == uint16_t {0x1234});
	}
	SECTION("invokeReturnsU32AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsU32AfterDirtyReg);
		REQUIRE(f(uint32_t {0}) == uint32_t {0});
		REQUIRE(f(uint32_t {0xFFFFFFFFu}) == uint32_t {0xFFFFFFFFu});
		REQUIRE(f(uint32_t {0xDEADBEEFu}) == uint32_t {0xDEADBEEFu});
	}
	SECTION("invokeReturnsU64AfterDirtyReg") {
		auto f = engine.registerFunction(invokeReturnsU64AfterDirtyReg);
		REQUIRE(f(uint64_t {0}) == uint64_t {0});
		REQUIRE(f(uint64_t {0xFFFFFFFFFFFFFFFFull}) == uint64_t {0xFFFFFFFFFFFFFFFFull});
	}

	// Cast after invoke: exercises readReg<NarrowType> on top of a slot
	// whose upper bytes were potentially polluted by a prior proxy call.
	SECTION("invokeI8ThenCastToI64") {
		auto f = engine.registerFunction(invokeI8ThenCastToI64);
		REQUIRE(f(int8_t {0}) == 0);
		REQUIRE(f(int8_t {-1}) == -1);
		REQUIRE(f(int8_t {127}) == 127);
		REQUIRE(f(int8_t {-128}) == -128);
	}
	SECTION("invokeI16ThenCastToI64") {
		auto f = engine.registerFunction(invokeI16ThenCastToI64);
		REQUIRE(f(int16_t {0}) == 0);
		REQUIRE(f(int16_t {-1}) == -1);
		REQUIRE(f(int16_t {-32768}) == -32768);
	}
	SECTION("invokeI32ThenCastToI64") {
		auto f = engine.registerFunction(invokeI32ThenCastToI64);
		REQUIRE(f(0) == 0);
		REQUIRE(f(-1) == -1);
		REQUIRE(f(std::numeric_limits<int32_t>::min()) == std::numeric_limits<int32_t>::min());
	}
	SECTION("invokeU8ThenCastToU64") {
		auto f = engine.registerFunction(invokeU8ThenCastToU64);
		REQUIRE(f(uint8_t {0}) == 0u);
		REQUIRE(f(uint8_t {0xFF}) == 0xFFu);
	}
	SECTION("invokeU16ThenCastToU64") {
		auto f = engine.registerFunction(invokeU16ThenCastToU64);
		REQUIRE(f(uint16_t {0}) == 0u);
		REQUIRE(f(uint16_t {0xFFFF}) == 0xFFFFu);
	}
	SECTION("invokeU32ThenCastToU64") {
		auto f = engine.registerFunction(invokeU32ThenCastToU64);
		REQUIRE(f(uint32_t {0}) == 0u);
		REQUIRE(f(uint32_t {0xFFFFFFFFu}) == 0xFFFFFFFFu);
	}

	// `!(a < b)` is not `a >= b` for floats: with a NaN operand both
	// comparisons are false, so the negation is true.
	SECTION("negatedFloatCompareWithNaN") {
		checkNegatedFloatCompares<float>(engine);
		checkNegatedFloatCompares<double>(engine);
	}

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	// `false && rhs` must not invoke the rhs proxy call at runtime.
	SECTION("shortCircuitAndSkipsRhs") {
		auto f = engine.registerFunction(shortCircuitAndRhsCounter);
		shortCircuitSideEffectCounter = 0;
		REQUIRE(f(false) == false);
		REQUIRE(shortCircuitSideEffectCounter == 0);
		REQUIRE(f(true) == true);
		REQUIRE(shortCircuitSideEffectCounter == 1);
	}

	// `true || rhs` must not invoke the rhs proxy call at runtime.
	SECTION("shortCircuitOrSkipsRhs") {
		auto f = engine.registerFunction(shortCircuitOrRhsCounter);
		shortCircuitSideEffectCounter = 0;
		REQUIRE(f(true) == true);
		REQUIRE(shortCircuitSideEffectCounter == 0);
		REQUIRE(f(false) == false);
		REQUIRE(shortCircuitSideEffectCounter == 1);
	}

	// The classic divide-by-zero guard: would SIGFPE without short-circuit.
	SECTION("shortCircuitGuardDivByZero") {
		auto f = engine.registerFunction(shortCircuitGuardDivByZero);
		REQUIRE(f(0) == 0);  // would crash without short-circuit
		REQUIRE(f(1) == 10); // 10 / 1 == 10, > 1
		REQUIRE(f(5) == 2);  // 10 / 5 == 2,  > 1
		REQUIRE(f(20) == 0); // 10 / 20 == 0, not > 1
	}

	// Null-pointer guard: would segfault without short-circuit.
	SECTION("shortCircuitGuardNullDeref") {
		auto f = engine.registerFunction(shortCircuitGuardNullDeref);
		int32_t target = 42;
		int32_t other = 7;
		REQUIRE(f(nullptr) == 0); // would crash without short-circuit
		REQUIRE(f(&target) == 1);
		REQUIRE(f(&other) == 0);
	}
#endif
}

TEST_CASE("Bool Interpreter Test") {
	auto engine = nautilus::testing::makeEngine("interpreter");
	boolTest(engine);
}

#ifdef ENABLE_TRACING
TEST_CASE("Bool Compiler Test") {
	nautilus::testing::forEachBackend([](engine::NautilusEngine& engine) { boolTest(engine); }, false);
}
#endif
} // namespace nautilus::engine
