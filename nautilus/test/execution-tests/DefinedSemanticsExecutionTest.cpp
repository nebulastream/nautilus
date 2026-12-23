#include "DefinedSemanticsFunctions.hpp"
#include "ExecutionTest.hpp"
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <nautilus/Engine.hpp>

// Integer division and modulo by zero and MIN / -1, shifts by amounts outside the shifted type's width, and float ->
// integer casts out of range or of NaN are undefined in C++. Nautilus defines them, and every check below runs in the
// interpreter and on every backend (see docs/semantics.md).
namespace nautilus::engine {

namespace {

template <typename T>
constexpr T minOf = std::numeric_limits<T>::min();
template <typename T>
constexpr T maxOf = std::numeric_limits<T>::max();

constexpr double nan = std::numeric_limits<double>::quiet_NaN();
constexpr double inf = std::numeric_limits<double>::infinity();

void divisionTests(NautilusEngine& engine) {
	SECTION("i32 division") {
		auto f = engine.registerFunction(divValues<int32_t>);
		REQUIRE(f(7, 2) == 3);
		REQUIRE(f(-7, 2) == -3);
		REQUIRE(f(7, -1) == -7);
		REQUIRE(f(minOf<int32_t>, -1) == minOf<int32_t>);
		REQUIRE(f(minOf<int32_t>, 1) == minOf<int32_t>);
		REQUIRE(f(minOf<int32_t>, -2) == 1073741824);
		REQUIRE_THROWS_AS(f(7, 0), IntegerDivisionByZero);
		REQUIRE_THROWS_AS(f(0, 0), IntegerDivisionByZero);
		REQUIRE_THROWS_AS(f(minOf<int32_t>, 0), IntegerDivisionByZero);
	}
	SECTION("i32 modulo") {
		auto f = engine.registerFunction(modValues<int32_t>);
		REQUIRE(f(7, 3) == 1);
		REQUIRE(f(-7, 3) == -1);
		REQUIRE(f(7, -1) == 0);
		REQUIRE(f(minOf<int32_t>, -1) == 0);
		REQUIRE(f(minOf<int32_t>, 3) == -2);
		REQUIRE_THROWS_AS(f(7, 0), IntegerDivisionByZero);
	}
	SECTION("i64 division and modulo") {
		auto div = engine.registerFunction(divValues<int64_t>);
		REQUIRE(div(minOf<int64_t>, -1) == minOf<int64_t>);
		REQUIRE(div(maxOf<int64_t>, -1) == -maxOf<int64_t>);
		REQUIRE_THROWS_AS(div(1, 0), IntegerDivisionByZero);
		auto mod = engine.registerFunction(modValues<int64_t>);
		REQUIRE(mod(minOf<int64_t>, -1) == 0);
		REQUIRE_THROWS_AS(mod(1, 0), IntegerDivisionByZero);
	}
	SECTION("unsigned division and modulo") {
		auto div = engine.registerFunction(divValues<uint32_t>);
		REQUIRE(div(maxOf<uint32_t>, 2u) == 2147483647u);
		REQUIRE(div(maxOf<uint32_t>, maxOf<uint32_t>) == 1u);
		REQUIRE_THROWS_AS(div(1u, 0u), IntegerDivisionByZero);
		auto mod = engine.registerFunction(modValues<uint64_t>);
		REQUIRE(mod(maxOf<uint64_t>, 10u) == 5u);
		REQUIRE_THROWS_AS(mod(1u, 0u), IntegerDivisionByZero);
	}
	SECTION("narrow operands promote") {
		auto f = engine.registerFunction(divInt8);
		REQUIRE(f(int8_t {-128}, int8_t {-1}) == 128);
		REQUIRE_THROWS_AS(f(int8_t {1}, int8_t {0}), IntegerDivisionByZero);
	}
	SECTION("compound assignment") {
		auto div = engine.registerFunction(divAssign<int32_t>);
		REQUIRE(div(minOf<int32_t>, -1) == minOf<int32_t>);
		REQUIRE_THROWS_AS(div(1, 0), IntegerDivisionByZero);
		auto mod = engine.registerFunction(modAssign<int32_t>);
		REQUIRE(mod(minOf<int32_t>, -1) == 0);
		REQUIRE_THROWS_AS(mod(1, 0), IntegerDivisionByZero);
	}
	SECTION("literal divisors") {
		auto byZero = engine.registerFunction(divByLiteralZero);
		REQUIRE_THROWS_AS(byZero(7), IntegerDivisionByZero);
		auto modByZero = engine.registerFunction(modByLiteralZero);
		REQUIRE_THROWS_AS(modByZero(7), IntegerDivisionByZero);
		auto unsignedByZero = engine.registerFunction(divUnsignedByLiteralZero);
		REQUIRE_THROWS_AS(unsignedByZero(7u), IntegerDivisionByZero);
		auto byMinusOne = engine.registerFunction(divByLiteralMinusOne);
		REQUIRE(byMinusOne(5) == -5);
		REQUIRE(byMinusOne(minOf<int32_t>) == minOf<int32_t>);
		auto int64ByMinusOne = engine.registerFunction(divInt64ByLiteralMinusOne);
		REQUIRE(int64ByMinusOne(minOf<int64_t>) == minOf<int64_t>);
		auto modByMinusOne = engine.registerFunction(modByLiteralMinusOne);
		REQUIRE(modByMinusOne(minOf<int32_t>) == 0);
		REQUIRE(modByMinusOne(5) == 0);
		auto bySeven = engine.registerFunction(divByLiteralSeven);
		REQUIRE(bySeven(50) == 7);
		REQUIRE(bySeven(-50) == -7);
	}
	SECTION("literal dividend") {
		auto f = engine.registerFunction(literalDividedBy);
		REQUIRE(f(7) == 14);
		REQUIRE(f(-1) == -100);
		REQUIRE_THROWS_AS(f(0), IntegerDivisionByZero);
	}
	SECTION("the check comes before the division") {
		auto f = engine.registerFunction(divThenStore);
		int32_t out = 0;
		REQUIRE(f(&out, 9, 3) == 3);
		REQUIRE(out == 2);
		out = 0;
		REQUIRE_THROWS_AS(f(&out, 9, 0), IntegerDivisionByZero);
		REQUIRE(out == 1);
	}
	SECTION("loop-invariant division") {
		auto f = engine.registerFunction(loopInvariantDiv);
		REQUIRE(f(10, 2, 3) == 15);
		REQUIRE(f(minOf<int32_t>, -1, 1) == minOf<int32_t>);
		REQUIRE(f(10, 0, 0) == 0);
		REQUIRE_THROWS_AS(f(10, 0, 3), IntegerDivisionByZero);
	}
	SECTION("floating-point division is IEEE 754") {
		auto f = engine.registerFunction(divFloatValues);
		REQUIRE(f(1.0, 0.0) == inf);
		REQUIRE(f(-1.0, 0.0) == -inf);
		REQUIRE(std::isnan(f(0.0, 0.0)));
	}
}

void shiftTests(NautilusEngine& engine) {
	SECTION("i32 shifts") {
		auto shl = engine.registerFunction(shlValues<int32_t>);
		REQUIRE(shl(1, 31) == minOf<int32_t>);
		REQUIRE(shl(1, 32) == 1);
		REQUIRE(shl(1, 33) == 2);
		REQUIRE(shl(1, -1) == minOf<int32_t>);
		REQUIRE(shl(3, 100) == 48);
		auto shr = engine.registerFunction(shrValues<int32_t>);
		REQUIRE(shr(-8, 1) == -4);
		REQUIRE(shr(-8, 33) == -4);
		REQUIRE(shr(minOf<int32_t>, 31) == -1);
		REQUIRE(shr(minOf<int32_t>, 32) == minOf<int32_t>);
		REQUIRE(shr(16, -28) == 1);
	}
	SECTION("i64 shifts") {
		auto shl = engine.registerFunction(shlValues<int64_t>);
		REQUIRE(shl(1, 63) == minOf<int64_t>);
		REQUIRE(shl(1, 64) == 1);
		REQUIRE(shl(1, 65) == 2);
		auto shr = engine.registerFunction(shrValues<int64_t>);
		REQUIRE(shr(-16, 66) == -4);
	}
	SECTION("unsigned shifts") {
		auto shr = engine.registerFunction(shrValues<uint32_t>);
		REQUIRE(shr(0x80000000u, 31u) == 1u);
		REQUIRE(shr(0x80000000u, 32u) == 0x80000000u);
		REQUIRE(shr(0x80000000u, 0xFFFFFFFFu) == 1u);
		auto shl = engine.registerFunction(shlValues<uint64_t>);
		REQUIRE(shl(1u, 64u) == 1u);
		REQUIRE(shl(1u, 127u) == 0x8000000000000000u);
	}
	SECTION("narrow operands promote") {
		auto f = engine.registerFunction(shlInt8);
		REQUIRE(f(int8_t {1}, int8_t {9}) == 512);
		REQUIRE(f(int8_t {1}, int8_t {33}) == 2);
		REQUIRE(f(int8_t {-1}, int8_t {31}) == minOf<int32_t>);
	}
	SECTION("the shifted type decides the mask") {
		auto f = engine.registerFunction(shlInt32ByInt64);
		REQUIRE(f(1, int64_t {32}) == 1);
		REQUIRE(f(1, int64_t {40}) == 256);
	}
	SECTION("compound assignment") {
		auto f = engine.registerFunction(shlAssign<int32_t>);
		REQUIRE(f(1, 33) == 2);
	}
	SECTION("literal amounts") {
		REQUIRE(engine.registerFunction(shlByLiteral32)(5) == 5);
		REQUIRE(engine.registerFunction(shlByLiteral33)(5) == 10);
		REQUIRE(engine.registerFunction(shrByLiteral35)(64) == 8);
		REQUIRE(engine.registerFunction(shlInt64ByLiteral65)(int64_t {5}) == 10);
		REQUIRE(engine.registerFunction(shlByLiteralMinusOne)(1) == minOf<int32_t>);
	}
}

void castTests(NautilusEngine& engine) {
	SECTION("f64 to i32") {
		auto f = engine.registerFunction(castFloatToInt<double, int32_t>);
		REQUIRE(f(1.9) == 1);
		REQUIRE(f(-1.9) == -1);
		REQUIRE(f(-0.0) == 0);
		REQUIRE(f(2147483647.9) == maxOf<int32_t>);
		REQUIRE(f(2147483648.0) == maxOf<int32_t>);
		REQUIRE(f(3e9) == maxOf<int32_t>);
		REQUIRE(f(-2147483648.0) == minOf<int32_t>);
		REQUIRE(f(-2147483648.9) == minOf<int32_t>);
		REQUIRE(f(-2147483649.0) == minOf<int32_t>);
		REQUIRE(f(-3e9) == minOf<int32_t>);
		REQUIRE(f(inf) == maxOf<int32_t>);
		REQUIRE(f(-inf) == minOf<int32_t>);
		REQUIRE(f(nan) == 0);
		REQUIRE(f(-nan) == 0);
	}
	SECTION("f32 to i32") {
		auto f = engine.registerFunction(castFloatToInt<float, int32_t>);
		REQUIRE(f(2147483520.0f) == 2147483520);
		REQUIRE(f(2147483648.0f) == maxOf<int32_t>);
		REQUIRE(f(-2147483648.0f) == minOf<int32_t>);
		REQUIRE(f(-3e9f) == minOf<int32_t>);
		REQUIRE(f(std::numeric_limits<float>::infinity()) == maxOf<int32_t>);
		REQUIRE(f(std::numeric_limits<float>::quiet_NaN()) == 0);
	}
	SECTION("f64 to i64") {
		auto f = engine.registerFunction(castFloatToInt<double, int64_t>);
		REQUIRE(f(9223372036854774784.0) == 9223372036854774784);
		REQUIRE(f(9223372036854775808.0) == maxOf<int64_t>);
		REQUIRE(f(1e19) == maxOf<int64_t>);
		REQUIRE(f(-9223372036854775808.0) == minOf<int64_t>);
		REQUIRE(f(-1e19) == minOf<int64_t>);
		REQUIRE(f(nan) == 0);
	}
	SECTION("f64 to unsigned") {
		auto u32 = engine.registerFunction(castFloatToInt<double, uint32_t>);
		REQUIRE(u32(-0.5) == 0u);
		REQUIRE(u32(-0.99) == 0u);
		REQUIRE(u32(-1.0) == 0u);
		REQUIRE(u32(-1e30) == 0u);
		REQUIRE(u32(4294967295.9) == maxOf<uint32_t>);
		REQUIRE(u32(4294967296.0) == maxOf<uint32_t>);
		REQUIRE(u32(5e9) == maxOf<uint32_t>);
		REQUIRE(u32(nan) == 0u);
		auto u64 = engine.registerFunction(castFloatToInt<double, uint64_t>);
		REQUIRE(u64(18446744073709549568.0) == 18446744073709549568u);
		REQUIRE(u64(18446744073709551616.0) == maxOf<uint64_t>);
		REQUIRE(u64(-5.0) == 0u);
		REQUIRE(u64(inf) == maxOf<uint64_t>);
	}
	SECTION("narrow targets") {
		auto i8 = engine.registerFunction(castFloatToInt<float, int8_t>);
		REQUIRE(i8(100.7f) == 100);
		REQUIRE(i8(127.9f) == 127);
		REQUIRE(i8(128.0f) == 127);
		REQUIRE(i8(300.0f) == 127);
		REQUIRE(i8(-128.9f) == -128);
		REQUIRE(i8(-300.0f) == -128);
		auto u8 = engine.registerFunction(castFloatToInt<double, uint8_t>);
		REQUIRE(u8(255.5) == 255);
		REQUIRE(u8(256.0) == 255);
		REQUIRE(u8(-3.0) == 0);
		auto i16 = engine.registerFunction(castFloatToInt<double, int16_t>);
		REQUIRE(i16(40000.0) == 32767);
		REQUIRE(i16(-40000.0) == -32768);
		REQUIRE(i16(nan) == 0);
	}
	SECTION("computed input") {
		auto f = engine.registerFunction(castProductToInt);
		REQUIRE(f(1e5, 1e5) == maxOf<int32_t>);
		REQUIRE(f(-1e5, 1e5) == minOf<int32_t>);
		REQUIRE(f(inf, 0.0) == 0);
		REQUIRE(f(3.0, 2.5) == 7);
	}
	SECTION("constant input") {
		REQUIRE(engine.registerFunction(castConstantNaNToInt)() == 0);
		REQUIRE(engine.registerFunction(castConstantOutOfRangeToInt)() == maxOf<int32_t>);
	}
}

} // namespace

TEST_CASE("Defined semantics: integer division and modulo") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { divisionTests(engine); });
}

TEST_CASE("Defined semantics: integer division with LICM") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { divisionTests(engine); }, false,
	                                  [](Options& options) { options.setOption("ir.enableLICM", true); });
}

TEST_CASE("Defined semantics: shift amounts") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { shiftTests(engine); });
}

TEST_CASE("Defined semantics: float to integer casts") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { castTests(engine); });
}

TEST_CASE("Defined semantics without static constant folding") {
	nautilus::testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    divisionTests(engine);
		    shiftTests(engine);
		    castTests(engine);
	    },
	    false, [](Options& options) { options.setOption("engine.foldStaticConstants", false); });
}

} // namespace nautilus::engine
