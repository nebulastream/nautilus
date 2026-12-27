#include "PointerFunctions.hpp"
#include "ProgramTest.hpp"
#include <cstdint>

// Operands of different types: the result has the type and the value it has in C++. The full matrix, with literals and
// array elements as operands, is in MixedTypesExecutionTest.cpp.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

template <typename L, typename R>
void checkArithmetic(const std::string& types, L a, R b) {
	checkProgram("arithmetic-tests/mul_" + types, mulAWithB<L, R, decltype(a * b)>,
	             [=](auto& f) { REQUIRE(f(a, b) == a * b); });
	checkProgram("arithmetic-tests/add_" + types, addAWithB<L, R, decltype(a + b)>,
	             [=](auto& f) { REQUIRE(f(a, b) == a + b); });
	checkProgram("arithmetic-tests/sub_" + types, subAWithB<L, R, decltype(a - b)>,
	             [=](auto& f) { REQUIRE(f(a, b) == a - b); });
}

void divideFloatByIntegers(val<int8_t> i8, val<int16_t> i16, val<int32_t> i32, val<int64_t> i64, val<float> f32,
                           val<float*> results) {
	*(results + 0) = f32 / i8;
	*(results + 1) = f32 / (i8 + val<int8_t>(1));
	*(results + 2) = f32 / i16;
	*(results + 3) = f32 / (i16 + val<int16_t>(1));
	*(results + 4) = f32 / i32;
	*(results + 5) = f32 / (i32 + val<int32_t>(1));
	*(results + 6) = f32 / i64;
	*(results + 7) = f32 / (i64 + val<int64_t>(1));
}

} // namespace

TEST_CASE("Arithmetic on operands of different types", "[program]") {
	const int8_t i8 = -42;
	const int16_t i16 = -129;
	const int32_t i32 = -32769;
	const int64_t i64 = -2147483649;
	const uint8_t ui8 = 42;
	const uint16_t ui16 = 256;
	const uint32_t ui32 = 65536;
	const uint64_t ui64 = 4294967296;
	checkArithmetic("ui64_ui8", ui64, ui8);
	checkArithmetic("i16_i8", i16, i8);
	checkArithmetic("ui64_i8", ui64, i8);
	checkArithmetic("i16_ui8", i16, ui8);
	checkArithmetic("f32_f32", -32769.0f, 23.0f);
	checkArithmetic("i64_f64", i64, 23.0);
	checkArithmetic("ui16_ui8", ui16, ui8);
	checkArithmetic("ui32_ui8", ui32, ui8);
	checkArithmetic("f32_ui8", 23.0f, ui8);
	checkArithmetic("f64_ui8", 23.0, ui8);
	checkArithmetic("i16_i32", i16, i32);
}

PROGRAM_TEST("arithmetic-tests/divideFloatByIntegers", divideFloatByIntegers) {
	float results[8] = {};
	f(1, 1, 1, 1, 2.0f, results);
	for (int i = 0; i < 8; i += 2) {
		CAPTURE(i);
		REQUIRE(results[i] == 2.0f);
		REQUIRE(results[i + 1] == 1.0f);
	}
}

} // namespace nautilus::engine
