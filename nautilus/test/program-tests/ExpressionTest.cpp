#include "ExpressionFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("control-flow-tests/constructComplexReturnObject", constructComplexReturnObject) {
	REQUIRE(f(0, 2) == 2);
	REQUIRE(f(3, 1) == 6);
}

PROGRAM_TEST("control-flow-tests/constructComplexReturnObject2", constructComplexReturnObject2) {
	REQUIRE(f(0, 2) == 44);
	REQUIRE(f(3, 1) == 48);
}

PROGRAM_TEST("expression-tests/negate_i32", negate<int32_t>) {
	REQUIRE(f(0) == -1);
	REQUIRE(f(1) == -2);
	REQUIRE(f(INT_MAX) == INT_MIN);
	REQUIRE(f(INT_MIN) == INT_MAX);
}

PROGRAM_TEST("expression-tests/negate_f32", negate<float>) {
	REQUIRE(f(42.5f) == -42.5f);
	REQUIRE(f(-42.5f) == 42.5f);
	// IEEE-754 sign-flip must be exact for zero, not just numerically equal
	// (0.0f == -0.0f, so the value alone can't distinguish them).
	REQUIRE(std::signbit(f(0.0f)));
	REQUIRE_FALSE(std::signbit(f(-0.0f)));
}

PROGRAM_TEST("expression-tests/negate_f64", negate<double>) {
	REQUIRE(f(42.5) == -42.5);
	REQUIRE(f(-42.5) == 42.5);
	REQUIRE(std::signbit(f(0.0)));
	REQUIRE_FALSE(std::signbit(f(-0.0)));
}

PROGRAM_TEST("expression-tests/divideByNegativeZeroConstant_f32", divideByNegativeZeroConstant<float>) {
	REQUIRE(f(1.0f) == -std::numeric_limits<float>::infinity());
	REQUIRE(f(-1.0f) == std::numeric_limits<float>::infinity());
}

PROGRAM_TEST("expression-tests/negativeZeroConstant_f32", negativeZeroConstant<float>) {
	REQUIRE(std::signbit(f(1.0f)));
}

PROGRAM_TEST("expression-tests/divideByNegativeZeroConstant_f64", divideByNegativeZeroConstant<double>) {
	REQUIRE(f(1.0) == -std::numeric_limits<double>::infinity());
	REQUIRE(f(-1.0) == std::numeric_limits<double>::infinity());
}

PROGRAM_TEST("expression-tests/negativeZeroConstant_f64", negativeZeroConstant<double>) {
	REQUIRE(std::signbit(f(1.0)));
}

PROGRAM_TEST("expression-tests/negate_u32", negate<uint32_t>) {
	REQUIRE(f((uint32_t) 0) == UINT_MAX);
	REQUIRE(f((uint32_t) 1) == UINT_MAX - 1);
	REQUIRE(f((uint32_t) INT_MAX) == (uint32_t) INT_MIN);
	REQUIRE(f((uint32_t) INT_MIN) == (uint32_t) INT_MAX);
	REQUIRE(f(UINT_MAX) == 0);
}

PROGRAM_TEST("expression-tests/negate_char", negate<char>) {
	REQUIRE(f((char) 0) == (char) -1);
	REQUIRE(f((char) 1) == (char) -2);
	REQUIRE(f((char) CHAR_MAX) == (char) CHAR_MIN);
	REQUIRE(f((char) CHAR_MIN) == (char) CHAR_MAX);
}

PROGRAM_TEST("expression-tests/logicalNot_bool", logicalNot<bool>) {
	REQUIRE(f(true) == false);
	REQUIRE(f(false) == true);
}

PROGRAM_TEST("expression-tests/incrementPost", incrementPost) {
	REQUIRE(f(1) == 3);
	REQUIRE(f(0) == 1);
}

PROGRAM_TEST("expression-tests/incrementPre", incrementPre) {
	REQUIRE(f(1) == 4);
	REQUIRE(f(0) == 2);
}

PROGRAM_TEST("expression-tests/decrementPost", decrementPost) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(0) == -1);
}

PROGRAM_TEST("expression-tests/decrementPre", decrementPre) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(0) == -2);
}

PROGRAM_TEST("expression-tests/assignAdd", assignAdd) {
	REQUIRE(f(1) == 6);
	REQUIRE(f(0) == 5);
}

PROGRAM_TEST("expression-tests/assignSub", assignSub) {
	REQUIRE(f(5) == 0);
	REQUIRE(f(1) == -4);
}

PROGRAM_TEST("expression-tests/assignMul", assignMul) {
	REQUIRE(f(2) == 10);
	REQUIRE(f(10) == 50);
}

PROGRAM_TEST("expression-tests/assignDiv", assignDiv) {
	REQUIRE(f(5) == 1);
	REQUIRE(f(10) == 2);
}

PROGRAM_TEST("expression-tests/assignMod", assignMod) {
	REQUIRE(f(7) == 2);
	REQUIRE(f(5) == 0);
}

PROGRAM_TEST("expression-tests/assignAnd", assignAnd) {
	REQUIRE(f(7) == 5);
	REQUIRE(f(5) == 5);
}

PROGRAM_TEST("expression-tests/assignOr", assignOr) {
	REQUIRE(f(7) == 7);
	REQUIRE(f(5) == 5);
}

PROGRAM_TEST("expression-tests/assignXor", assignXor) {
	REQUIRE(f(7) == 2);
	REQUIRE(f(5) == 0);
}

PROGRAM_TEST("expression-tests/assignShl", assignShl) {
	REQUIRE(f(7) == 224);
	REQUIRE(f(5) == 160);
}

PROGRAM_TEST("expression-tests/assignShr", assignShr) {
	REQUIRE(f(7) == 0);
	REQUIRE(f(5) == 0);
}

PROGRAM_TEST("expression-tests/shiftRight_i8", shiftRight<int8_t>) {
	REQUIRE(f((int8_t) -128, (int8_t) 1) == (int8_t) (-128 >> 1));
	REQUIRE(f((int8_t) -1, (int8_t) 1) == (int8_t) (-1 >> 1));
	REQUIRE(f((int8_t) -128, (int8_t) 7) == (int8_t) (-128 >> 7));
}

PROGRAM_TEST("expression-tests/shiftRight_ui8", shiftRight<uint8_t>) {
	REQUIRE(f((uint8_t) 0x80, (uint8_t) 1) == (uint8_t) (0x80 >> 1));
	REQUIRE(f((uint8_t) 0xFF, (uint8_t) 1) == (uint8_t) (0xFF >> 1));
	REQUIRE(f((uint8_t) 0x80, (uint8_t) 7) == (uint8_t) (0x80 >> 7));
}

PROGRAM_TEST("expression-tests/shiftRight_i32", shiftRight<int32_t>) {
	REQUIRE(f(INT32_MIN, (int32_t) 1) == (INT32_MIN >> 1));
	REQUIRE(f((int32_t) -1, (int32_t) 1) == ((int32_t) -1 >> 1));
	REQUIRE(f(INT32_MIN, (int32_t) 31) == (INT32_MIN >> 31));
}

PROGRAM_TEST("expression-tests/shiftRight_ui32", shiftRight<uint32_t>) {
	REQUIRE(f((uint32_t) 0x80000000, (uint32_t) 1) == (uint32_t) (0x80000000u >> 1));
	REQUIRE(f((uint32_t) 0xFFFFFFFF, (uint32_t) 1) == (uint32_t) (0xFFFFFFFFu >> 1));
	REQUIRE(f((uint32_t) 0x80000000, (uint32_t) 31) == (uint32_t) (0x80000000u >> 31));
}

PROGRAM_TEST("expression-tests/shiftRight_i64", shiftRight<int64_t>) {
	REQUIRE(f(INT64_MIN, (int64_t) 1) == (INT64_MIN >> 1));
	REQUIRE(f((int64_t) -1, (int64_t) 1) == ((int64_t) -1 >> 1));
	REQUIRE(f(INT64_MIN, (int64_t) 63) == (INT64_MIN >> 63));
}

PROGRAM_TEST("expression-tests/shiftRight_ui64", shiftRight<uint64_t>) {
	REQUIRE(f((uint64_t) 0x8000000000000000ULL, (uint64_t) 1) == (uint64_t) (0x8000000000000000ULL >> 1));
	REQUIRE(f((uint64_t) 0xFFFFFFFFFFFFFFFFULL, (uint64_t) 1) == (uint64_t) (0xFFFFFFFFFFFFFFFFULL >> 1));
	REQUIRE(f((uint64_t) 0x8000000000000000ULL, (uint64_t) 63) == (uint64_t) (0x8000000000000000ULL >> 63));
}

PROGRAM_TEST("expression-tests/assignment1", assignment1) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(42) == 42);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/assignment2", assignment2) {
	REQUIRE(f(1) == 2);
	REQUIRE(f(42) == 43);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/assignment3", assignment3) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(42) == 42);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/assignment4", assignment4) {
	REQUIRE(f(1) == 2);
	REQUIRE(f(42) == 43);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/assignment5", assignment5) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(42) == 42);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/int8AddExpression", int8AddExpression) {
	REQUIRE(f((int8_t) 1) == 3);
	f.matchesInterpreter({-128, -1, 0, 1, 125, 127});
}

PROGRAM_TEST("expression-tests/int16AddExpression", int16AddExpression) {
	REQUIRE(f((int16_t) 8) == 13);
	f.matchesInterpreter({-32768, -1, 0, 32767});
}

PROGRAM_TEST("expression-tests/int32AddExpression", int32AddExpression) {
	REQUIRE(f((int32_t) 8) == 13);
	f.matchesInterpreter(someInts);
}

PROGRAM_TEST("expression-tests/int64AddExpression", int64AddExpression) {
	REQUIRE(f((int64_t) 7) == 14);
	REQUIRE(f((int64_t) -7) == 0);
	REQUIRE(f((int64_t) -14) == -7);
	f.matchesInterpreter({-1, 0, 1ll << 40, INT64_MAX - 3});
}

PROGRAM_TEST("expression-tests/addInt64AndLiteral", addInt64AndLiteral) {
	REQUIRE(f((int64_t) -1) == 0);
	REQUIRE(f(INT64_MAX - 1) == INT64_MAX);
}

PROGRAM_TEST("expression-tests/literalMinusInt64", literalMinusInt64) {
	REQUIRE(f((int64_t) 20) == -10);
}

PROGRAM_TEST("expression-tests/compareUInt64AndLiteral", compareUInt64AndLiteral) {
	REQUIRE(f((uint64_t) 7) == true);
	REQUIRE(f((uint64_t) 7 + (uint64_t {1} << 32)) == false);
}

PROGRAM_TEST("expression-tests/mulDoubleAndLiteral", mulDoubleAndLiteral) {
	REQUIRE(f(1.25) == 2.5);
}

PROGRAM_TEST("expression-tests/addFloatAndInt64Literal", addFloatAndInt64Literal) {
	REQUIRE(f(0.5f) == 3.5f);
}

PROGRAM_TEST("expression-tests/floatAddExpression", floatAddExpression) {
	REQUIRE(f((float) 7.0) == 14);
	REQUIRE(f((float) -7) == 0);
	REQUIRE(f((float) -14) == -7);
	f.matchesInterpreter({-1.5f, 0.0f, 2.25f, 1e10f});
}

PROGRAM_TEST("expression-tests/doubleAddExpression", doubleAddExpression) {
	REQUIRE(f((double) 7.0) == 14);
	REQUIRE(f((double) -7) == 0);
	REQUIRE(f((double) -14) == -7);
	f.matchesInterpreter({-1.5, 0.0, 2.25, 1e300});
}

PROGRAM_TEST("expression-tests/mulInt64AndNotDefinedI64", mulInt64AndNotDefinedI64) {
	REQUIRE(f((int64_t) 1) == 0);
	REQUIRE(f((int64_t) -1) == 0);
	REQUIRE(f((int64_t) 0) == 0);
}

PROGRAM_TEST("expression-tests/subInt8AndInt8", subInt8AndInt8) {
	REQUIRE(f((int8_t) 1, (int8_t) 2) == -1);
	REQUIRE(f((int8_t) 123, (int8_t) 123) == 0);
	REQUIRE(f((int8_t) 78, (int8_t) 70) == 8);
	REQUIRE(f((int8_t) -128, (int8_t) 1) == -129);
}

PROGRAM_TEST("expression-tests/subInt8AndInt8TruncateResult", subInt8AndInt8TruncateResult) {
	REQUIRE(f((int8_t) 1, (int8_t) 2) == -1);
	REQUIRE(f((int8_t) 123, (int8_t) 123) == 0);
	REQUIRE(f((int8_t) 78, (int8_t) 70) == 8);
	REQUIRE(f((int8_t) -128, (int8_t) 1) == 127);
}

PROGRAM_TEST("expression-tests/addInt8AndInt32", addInt8AndInt32) {
	REQUIRE(f((int8_t) 1, (int32_t) 2) == 3);
	REQUIRE(f((int8_t) 123, (int32_t) 123) == 246);
	REQUIRE(f((int8_t) 78, (int32_t) 70) == 148);
	REQUIRE(f((int8_t) -128, (int32_t) -1) == -129);
}

// C++ Semantic Equivalence Tests
PROGRAM_TEST("expression-tests/chainedPrefixIncrement", chainedPrefixIncrement) {
	// ++(++x) should add 2 to x
	REQUIRE(f(0) == 2);
	REQUIRE(f(5) == 7);
	REQUIRE(f(-3) == -1);
}

PROGRAM_TEST("expression-tests/chainedPrefixDecrement", chainedPrefixDecrement) {
	// --(--x) should subtract 2 from x
	REQUIRE(f(5) == 3);
	REQUIRE(f(2) == 0);
	REQUIRE(f(0) == -2);
}

PROGRAM_TEST("expression-tests/unaryPlus", unaryPlus) {
	REQUIRE(f(42) == 42);
	REQUIRE(f(-42) == -42);
	REQUIRE(f(0) == 0);
}

PROGRAM_TEST("expression-tests/unaryMinus", unaryMinus) {
	REQUIRE(f(42) == -42);
	REQUIRE(f(-42) == 42);
	REQUIRE(f(0) == 0);
}

PROGRAM_TEST("expression-tests/moveAssignment", moveAssignment) {
	REQUIRE(f(42) == 42);
	REQUIRE(f(0) == 0);
	REQUIRE(f(-123) == -123);
}

PROGRAM_TEST("expression-tests/prefixIncrementReturnValue", prefixIncrementReturnValue) {
	// (++x) + 1 = x + 2
	REQUIRE(f(0) == 2);
	REQUIRE(f(5) == 7);
}

PROGRAM_TEST("expression-tests/prefixDecrementReturnValue", prefixDecrementReturnValue) {
	// (--x) + 1 = x
	REQUIRE(f(5) == 5);
	REQUIRE(f(0) == 0);
}

// Regression (differential fuzzer): wrapped u32 subtraction feeding an
// unsigned compare; see u32WrapSubThenCompare in ExpressionFunctions.hpp.
PROGRAM_TEST("expression-tests/u32WrapSubThenCompare", u32WrapSubThenCompare) {
	// Wrapped: 159212978 - 4279714710 = 174465564 (mod 2^32) <= 882064733.
	REQUIRE(f(159212978u, 882064733u) == 1u);
	// Not wrapped: 4279714711 - 4279714710 = 1.
	REQUIRE(f(4279714711u, 0u) == 0u);
	REQUIRE(f(4279714711u, 1u) == 1u);
	// Wrapped from zero: 0 - 4279714710 = 15252586 (mod 2^32).
	REQUIRE(f(0u, 15252585u) == 0u);
	REQUIRE(f(0u, 15252586u) == 1u);
}

// Regression (differential fuzzer, issue #542): f32 constant folding must
// round to float; see f32ConstProductUnderflowIsNonZero in ExpressionFunctions.hpp.
PROGRAM_TEST("expression-tests/f32ConstProductUnderflowIsNonZero", f32ConstProductUnderflowIsNonZero) {
	REQUIRE(f() == false);
}

PROGRAM_TEST("expression-tests/f32ConstQuotientUnderflowIsNonZero", f32ConstQuotientUnderflowIsNonZero) {
	REQUIRE(f() == false);
}

PROGRAM_TEST("expression-tests/f32ConstProductOverflowThenScale", f32ConstProductOverflowThenScale) {
	REQUIRE(f() == -std::numeric_limits<float>::infinity());
}

PROGRAM_TEST("expression-tests/castFloatToDoubleAddExpression", castFloatToDoubleAddExpression) {
	REQUIRE(f(1.5f) == 8.5);
	REQUIRE(f(-7.0f) == 0.0);
}

PROGRAM_TEST("expression-tests/castInt8ToInt64AddExpression", castInt8ToInt64AddExpression) {
	REQUIRE(f(int8_t(127)) == 134);
	REQUIRE(f(int8_t(-128)) == -121);
}

PROGRAM_TEST("expression-tests/castInt8ToInt64AddExpression2", castInt8ToInt64AddExpression2) {
	REQUIRE(f(int8_t(127)) == 169);
	REQUIRE(f(int8_t(-128)) == -86);
}

PROGRAM_TEST("expression-tests/shiftLeft_i8", shiftLeft<int8_t>) {
	REQUIRE(f(int8_t(3), int8_t(2)) == 12);
	REQUIRE(f(int8_t(1), int8_t(7)) == int8_t(-128));
	REQUIRE(f(int8_t(-1), int8_t(1)) == int8_t(-2));
}

PROGRAM_TEST("expression-tests/negate_i8", negate<int8_t>) {
	REQUIRE(f(int8_t(0)) == int8_t(-1));
	REQUIRE(f(int8_t(127)) == int8_t(-128));
}

PROGRAM_TEST("expression-tests/addInt64AndStaticVal", addInt64AndStaticVal) {
	REQUIRE(f(int64_t(39)) == 42);
	REQUIRE(f(int64_t(-3)) == 0);
}

PROGRAM_TEST("expression-tests/compareUInt32AndStaticVal", compareUInt32AndStaticVal) {
	// -1 is UINT32_MAX in a comparison with an unsigned value
	REQUIRE(f(uint32_t(0)) == false);
	REQUIRE(f(UINT32_MAX) == false);
}

} // namespace nautilus::engine
