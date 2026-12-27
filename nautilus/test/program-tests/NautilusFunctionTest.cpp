#include "NautilusFunction.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunction", nautilusFunction) {
	REQUIRE(f(3, 4) == 7);
	REQUIRE(f(0, 0) == 0);
	REQUIRE(f(-5, 5) == 0);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInline", nautilusFunctionInline) {
	REQUIRE(f(3, 4) == 7);
	REQUIRE(f(0, 0) == 0);
	REQUIRE(f(-5, 5) == 0);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInlineLambda", nautilusFunctionInlineLambda) {
	REQUIRE(f(3, 4) == 12);
	REQUIRE(f(0, 5) == 0);
	REQUIRE(f(-2, 3) == -6);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInlineMember", nautilusFunctionInlineMember) {
	REQUIRE(f(10, 3) == 7);
	REQUIRE(f(5, 5) == 0);
	REQUIRE(f(0, 1) == -1);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionMultipleInline", nautilusFunctionMultipleInline) {
	// result = (a + b) + (a * b)
	REQUIRE(f(3, 4) == 19); // 7 + 12
	REQUIRE(f(0, 5) == 5);  // 5 + 0
	REQUIRE(f(2, 3) == 11); // 5 + 6
}

// The address of a compiled function (func.addr): the evaluator has no machine code to point to.

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtr", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtr) {
	REQUIRE(f(3, 4) == 7);
	REQUIRE(f(0, 0) == 0);
	REQUIRE(f(-5, 5) == 0);
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrFloat", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrFloat) {
	REQUIRE(f(3.0F, 4.5F) == Catch::Approx(7.5F));
	REQUIRE(f(-1.25F, 1.25F) == Catch::Approx(0.0F));
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrDouble", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrDouble) {
	REQUIRE(f(2.5, 4.0) == Catch::Approx(10.0));
	REQUIRE(f(-3.0, 0.5) == Catch::Approx(-1.5));
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrMixed", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrMixed) {
	REQUIRE(f(1, 2.5, 0.5F, int64_t(10)) == Catch::Approx(14.0));
	REQUIRE(f(-2, 0.25, 1.75F, int64_t(0)) == Catch::Approx(0.0));
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrFloatReturn", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrFloatReturn) {
	REQUIRE(f(3, 5) == Catch::Approx(4.0F));
	REQUIRE(f(1, 0) == Catch::Approx(0.5F));
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrFloatArgs", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrFloatArgs) {
	REQUIRE(f(2.5F, 4.0F) == 10);
	REQUIRE(f(-1.5F, 2.0F) == -3);
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrTenArgs", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrTenArgs) {
	// base .. base+9, i.e. 10*base + 45.
	REQUIRE(f(int64_t(1)) == int64_t(55));
	REQUIRE(f(int64_t(0)) == int64_t(45));
}

PROGRAM_TEST_WITH("nautilus-function-call-tests/nautilusFunctionGetFuncPtrVoid", ({.evaluator = false}),
                  nautilusFunctionGetFuncPtrVoid) {
	int32_t slot = 5;
	REQUIRE(f(&slot) == 15);
	REQUIRE(slot == 15);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInt8", nautilusFunctionInt8) {
	REQUIRE(f(int8_t(3), int8_t(4)) == int8_t(7));
	REQUIRE(f(int8_t(-100), int8_t(-27)) == int8_t(-127));
	REQUIRE(f(int8_t(0), int8_t(0)) == int8_t(0));
	// Two's-complement wraparound at the int8_t boundaries.
	REQUIRE(f(std::numeric_limits<int8_t>::max(), int8_t(1)) == std::numeric_limits<int8_t>::min());
	REQUIRE(f(std::numeric_limits<int8_t>::min(), int8_t(-1)) == std::numeric_limits<int8_t>::max());
	REQUIRE(f(std::numeric_limits<int8_t>::min(), std::numeric_limits<int8_t>::min()) == int8_t(0));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionUInt8", nautilusFunctionUInt8) {
	REQUIRE(f(uint8_t(3), uint8_t(4)) == uint8_t(12));
	REQUIRE(f(uint8_t(0), uint8_t(200)) == uint8_t(0));
	// Unsigned wraparound (mod 256) at and beyond the uint8_t max.
	REQUIRE(f(std::numeric_limits<uint8_t>::max(), uint8_t(1)) == std::numeric_limits<uint8_t>::max());
	REQUIRE(f(std::numeric_limits<uint8_t>::max(), std::numeric_limits<uint8_t>::max()) == uint8_t(1));
	REQUIRE(f(uint8_t(128), uint8_t(2)) == uint8_t(0));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInt16", nautilusFunctionInt16) {
	REQUIRE(f(int16_t(10), int16_t(4)) == int16_t(6));
	REQUIRE(f(int16_t(-1000), int16_t(500)) == int16_t(-1500));
	REQUIRE(f(int16_t(0), int16_t(0)) == int16_t(0));
	// Two's-complement wraparound at the int16_t boundaries.
	REQUIRE(f(std::numeric_limits<int16_t>::min(), int16_t(1)) == std::numeric_limits<int16_t>::max());
	REQUIRE(f(std::numeric_limits<int16_t>::max(), int16_t(-1)) == std::numeric_limits<int16_t>::min());
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionUInt16", nautilusFunctionUInt16) {
	REQUIRE(f(uint16_t(3), uint16_t(4)) == uint16_t(7));
	REQUIRE(f(uint16_t(60000), uint16_t(5000)) == uint16_t(65000));
	// Unsigned wraparound (mod 65536) at and beyond the uint16_t max.
	REQUIRE(f(std::numeric_limits<uint16_t>::max(), uint16_t(1)) == uint16_t(0));
	REQUIRE(f(std::numeric_limits<uint16_t>::max(), std::numeric_limits<uint16_t>::max()) == uint16_t(65534));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionUInt32", nautilusFunctionUInt32) {
	REQUIRE(f(uint32_t(6), uint32_t(7)) == uint32_t(42));
	REQUIRE(f(uint32_t(0), uint32_t(123456)) == uint32_t(0));
	// Unsigned wraparound (mod 2^32) at and beyond the uint32_t max.
	REQUIRE(f(std::numeric_limits<uint32_t>::max(), uint32_t(1)) == std::numeric_limits<uint32_t>::max());
	REQUIRE(f(uint32_t(1) << 16, uint32_t(1) << 16) == uint32_t(0));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionInt64", nautilusFunctionInt64) {
	REQUIRE(f(int64_t(3), int64_t(4)) == int64_t(7));
	REQUIRE(f(int64_t(-9000000000LL), int64_t(1000000000LL)) == int64_t(-8000000000LL));
	REQUIRE(f(int64_t(0), int64_t(0)) == int64_t(0));
	// Two's-complement wraparound at the int64_t boundaries.
	REQUIRE(f(std::numeric_limits<int64_t>::max(), int64_t(1)) == std::numeric_limits<int64_t>::min());
	REQUIRE(f(std::numeric_limits<int64_t>::min(), int64_t(-1)) == std::numeric_limits<int64_t>::max());
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionUInt64", nautilusFunctionUInt64) {
	REQUIRE(f(uint64_t(6), uint64_t(7)) == uint64_t(42));
	REQUIRE(f(uint64_t(0), uint64_t(123456789ULL)) == uint64_t(0));
	// Unsigned wraparound (mod 2^64) at and beyond the uint64_t max.
	REQUIRE(f(std::numeric_limits<uint64_t>::max(), uint64_t(1)) == std::numeric_limits<uint64_t>::max());
	REQUIRE(f(uint64_t(1) << 32, uint64_t(1) << 32) == uint64_t(0));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionFloat", nautilusFunctionFloat) {
	REQUIRE(f(3.5f, 4.25f) == 7.75f);
	REQUIRE(f(0.0f, 0.0f) == 0.0f);
	REQUIRE(f(-3.5f, -4.25f) == -7.75f);
	REQUIRE(f(1.0f, std::numeric_limits<float>::epsilon()) == 1.0f + std::numeric_limits<float>::epsilon());
	// Overflow to +/-infinity beyond the finite float range.
	REQUIRE(std::isinf(f(std::numeric_limits<float>::max(), std::numeric_limits<float>::max())));
	REQUIRE(std::isinf(f(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max())));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionDouble", nautilusFunctionDouble) {
	REQUIRE(f(3.5, 2.0) == 7.0);
	REQUIRE(f(0.0, 123.456) == 0.0);
	REQUIRE(f(-3.5, 2.0) == -7.0);
	// Underflow to zero for a product below the smallest representable magnitude.
	REQUIRE(f(std::numeric_limits<double>::min(), std::numeric_limits<double>::min()) == 0.0);
	// Overflow to +infinity beyond the finite double range.
	REQUIRE(std::isinf(f(std::numeric_limits<double>::max(), 2.0)));
	// Sign of a negative-zero product is preserved.
	REQUIRE(std::signbit(f(-0.0, 5.0)));
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionBool", nautilusFunctionBool) {
	REQUIRE(f(true, true) == true);
	REQUIRE(f(true, false) == false);
	REQUIRE(f(false, true) == false);
	REQUIRE(f(false, false) == false);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionPtr", nautilusFunctionPtr) {
	int32_t value = 10;
	REQUIRE(f(&value, 5) == 15);
	value = -3;
	REQUIRE(f(&value, 3) == 0);
	value = 0;
	REQUIRE(f(&value, 0) == 0);
	// Two's-complement wraparound of the addition through the pointer load.
	value = std::numeric_limits<int32_t>::max();
	REQUIRE(f(&value, 1) == std::numeric_limits<int32_t>::min());
	value = std::numeric_limits<int32_t>::min();
	REQUIRE(f(&value, -1) == std::numeric_limits<int32_t>::max());
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionPtrWrite", nautilusFunctionPtrWrite) {
	double value = 0.0;
	REQUIRE(f(&value, 42.5) == 42.5);
	REQUIRE(value == 42.5);
	REQUIRE(f(&value, -123.456) == -123.456);
	REQUIRE(value == -123.456);
	REQUIRE(f(&value, std::numeric_limits<double>::max()) == std::numeric_limits<double>::max());
	REQUIRE(value == std::numeric_limits<double>::max());
	// Overwriting a non-zero value with zero exercises the store path, not just its initial value.
	REQUIRE(f(&value, 0.0) == 0.0);
	REQUIRE(value == 0.0);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionEnum", nautilusFunctionEnum) {
	// Exhaustive over the whole enum domain.
	REQUIRE(f(NautilusFunctionColor::RED) == 1);
	REQUIRE(f(NautilusFunctionColor::GREEN) == 2);
	REQUIRE(f(NautilusFunctionColor::BLUE) == 3);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunction2", nautilusFunction2) {
	REQUIRE(f(3, 4) == 7);
	REQUIRE(f(-5, 5) == 0);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionVoid", nautilusFunctionVoid) {
	int value = 5;
	REQUIRE(f(&value) == 15);
	REQUIRE(value == 15);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionMultipleResults", nautilusFunctionMultipleResults) {
	REQUIRE(f(2, 3, 4) == 72);
	REQUIRE(f(-1, 1, 1) == -1);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionNested", nautilusFunctionNested) {
	REQUIRE(f(4) == 13);
	REQUIRE(f(-5) == -5);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionConditional", nautilusFunctionConditional) {
	REQUIRE(f(10) == 10);
	REQUIRE(f(11) == 111);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionLoop", nautilusFunctionLoop) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(7) == 7);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionMultiple", nautilusFunctionMultiple) {
	REQUIRE(f(0) == 15);
	REQUIRE(f(-10) == -5);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionRecursiveStyle", nautilusFunctionRecursiveStyle) {
	REQUIRE(f(0) == 3);
	REQUIRE(f(-3) == 0);
}

PROGRAM_TEST("nautilus-function-call-tests/nautilusFunctionComplex", nautilusFunctionComplex) {
	f.matchesInterpreter(someIntPairs);
}

} // namespace nautilus::engine
