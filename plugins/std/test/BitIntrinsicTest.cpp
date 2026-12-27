#include "FunctionTable.hpp"
#include "ProgramTest.hpp"
#include "nautilus/std/plugin.hpp"
#include <algorithm>
#include <nautilus/std/bit.h>

namespace nautilus::testing {

namespace {

// ============================================================================
// Bit Intrinsic Test Functions - Unary Operations
// ============================================================================

// Test function for countl_zero intrinsic
val<uint32_t> countlZeroFunction(val<uint32_t> x) {
	return countl_zero(x);
}

// Test function for countr_zero intrinsic
val<uint32_t> countrZeroFunction(val<uint32_t> x) {
	return countr_zero(x);
}

// Test function for popcount intrinsic
val<uint32_t> popcountFunction(val<uint32_t> x) {
	return popcount(x);
}

// Test function for countl_zero (64-bit) intrinsic
val<uint64_t> countlZero64Function(val<uint64_t> x) {
	return countl_zero(x);
}

// Test function for countr_zero (64-bit) intrinsic
val<uint64_t> countrZero64Function(val<uint64_t> x) {
	return countr_zero(x);
}

// Test function for popcount (64-bit) intrinsic
val<uint64_t> popcount64Function(val<uint64_t> x) {
	return popcount(x);
}

// Test function for byteswap (32-bit) intrinsic
val<uint32_t> byteswap32Function(val<uint32_t> x) {
	return byteswap(x);
}

// Test function for byteswap (64-bit) intrinsic
val<uint64_t> byteswap64Function(val<uint64_t> x) {
	return byteswap(x);
}

// ============================================================================
// Bit Intrinsic Test Functions - Binary Operations
// ============================================================================

// Test function for rotl (rotate left) intrinsic
val<uint32_t> rotlFunction(val<uint32_t> x, val<uint32_t> s) {
	return rotl(x, s);
}

// Test function for rotr (rotate right) intrinsic
val<uint32_t> rotrFunction(val<uint32_t> x, val<uint32_t> s) {
	return rotr(x, s);
}

// Test function for rotl (64-bit) intrinsic
val<uint64_t> rotl64Function(val<uint64_t> x, val<uint64_t> s) {
	return rotl(x, s);
}

// Test function for rotr (64-bit) intrinsic
val<uint64_t> rotr64Function(val<uint64_t> x, val<uint64_t> s) {
	return rotr(x, s);
}

} // namespace

PROGRAM_TEST("bit/popcount", popcountFunction) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(1) == 1);
	REQUIRE(f(0xFFFFFFFF) == 32);
	REQUIRE(f(0x0F0F0F0F) == 16);
	REQUIRE(f(0b10110101) == 5);
	REQUIRE(f(0x80000000) == 1);
}

PROGRAM_TEST("bit/popcount64", popcount64Function) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(1) == 1);
	REQUIRE(f(0xFFFFFFFFFFFFFFFF) == 64);
	REQUIRE(f(0x0F0F0F0F0F0F0F0F) == 32);
	REQUIRE(f(0x8000000000000000) == 1);
}

PROGRAM_TEST("bit/countlZero", countlZeroFunction) {
	REQUIRE(f(0) == 32);
	REQUIRE(f(1) == 31);
	REQUIRE(f(0x80000000) == 0);
	REQUIRE(f(0x40000000) == 1);
	REQUIRE(f(0x0000FFFF) == 16);
}

PROGRAM_TEST("bit/countlZero64", countlZero64Function) {
	REQUIRE(f(0) == 64);
	REQUIRE(f(1) == 63);
	REQUIRE(f(0x8000000000000000) == 0);
}

PROGRAM_TEST("bit/countrZero", countrZeroFunction) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(2) == 1);
	REQUIRE(f(4) == 2);
	REQUIRE(f(0x80000000) == 31);
	REQUIRE(f(0x00000100) == 8);
}

PROGRAM_TEST("bit/countrZero64", countrZero64Function) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(2) == 1);
	REQUIRE(f(0x8000000000000000) == 63);
}

PROGRAM_TEST("bit/byteswap32", byteswap32Function) {
	REQUIRE(f(0x12345678) == 0x78563412);
	REQUIRE(f(0x00000001) == 0x01000000);
	REQUIRE(f(0xFF000000) == 0x000000FF);
	REQUIRE(f(0xAABBCCDD) == 0xDDCCBBAA);
	// Double byteswap is identity
	REQUIRE(f(f(0x12345678)) == 0x12345678);
}

PROGRAM_TEST("bit/byteswap64", byteswap64Function) {
	REQUIRE(f(0x0102030405060708) == 0x0807060504030201);
	REQUIRE(f(0xFF00000000000000) == 0x00000000000000FF);
	// Double byteswap is identity
	REQUIRE(f(f(0x0102030405060708)) == 0x0102030405060708);
}

PROGRAM_TEST("bit/rotl", rotlFunction) {
	REQUIRE(f(0x80000000, 1) == 0x00000001);
	REQUIRE(f(0x00000001, 1) == 0x00000002);
	REQUIRE(f(0x12345678, 0) == 0x12345678);
	REQUIRE(f(0x12345678, 8) == 0x34567812);
	REQUIRE(f(0xFFFFFFFF, 16) == 0xFFFFFFFF);
}

PROGRAM_TEST("bit/rotr", rotrFunction) {
	REQUIRE(f(0x00000001, 1) == 0x80000000);
	REQUIRE(f(0x80000000, 1) == 0x40000000);
	REQUIRE(f(0x12345678, 0) == 0x12345678);
	REQUIRE(f(0x12345678, 8) == 0x78123456);
	REQUIRE(f(0xFFFFFFFF, 16) == 0xFFFFFFFF);
}

PROGRAM_TEST("bit/rotl64", rotl64Function) {
	REQUIRE(f(0x8000000000000000, 1) == 0x0000000000000001);
	REQUIRE(f(0x0000000000000001, 1) == 0x0000000000000002);
	REQUIRE(f(0x0102030405060708, 0) == 0x0102030405060708);
}

PROGRAM_TEST("bit/rotr64", rotr64Function) {
	REQUIRE(f(0x0000000000000001, 1) == 0x8000000000000000);
	REQUIRE(f(0x8000000000000000, 1) == 0x4000000000000000);
	REQUIRE(f(0x0102030405060708, 0) == 0x0102030405060708);
}

TEST_CASE("rotl and rotr are inverses", "[std][intrinsic]") {
	forEachStage([](Stage& stage) {
		auto left = stage.registerFunction(rotlFunction);
		auto right = stage.registerFunction(rotrFunction);
		REQUIRE(right(left(0x12345678, 13), 13) == 0x12345678);
		REQUIRE(left(right(0x12345678, 13), 13) == 0x12345678);
	});
}

namespace {

/// Every function of <bit>, for one unsigned type.
template <typename T>
void checkBits(Stage& stage) {
	constexpr T max = std::numeric_limits<T>::max();
	constexpr T width = std::numeric_limits<T>::digits;
#define BIT_ROW(name)                                                                                                  \
	{                                                                                                                  \
		#name, [](val<T> x) -> val<T> { return static_cast<val<T>>(nautilus::name(x)); }, [](T x) -> T {               \
			return static_cast<T>(std::name(x));                                                                       \
		}                                                                                                              \
	}
	std::vector<Row<T, T>> rows {BIT_ROW(countl_zero),
	                             BIT_ROW(countl_one),
	                             BIT_ROW(countr_zero),
	                             BIT_ROW(countr_one),
	                             BIT_ROW(popcount),
	                             BIT_ROW(has_single_bit),
	                             BIT_ROW(bit_width),
	                             BIT_ROW(bit_floor),
	                             // half of the value, as the result has to be representable
	                             {"bit_ceil", [](val<T> x) -> val<T> { return bit_ceil(val<T>(x / T(2))); },
	                              [](T x) -> T { return std::bit_ceil(static_cast<T>(x / 2)); }}};
	if constexpr (sizeof(T) > 1) {
		rows.push_back({"byteswap", [](val<T> x) { return byteswap(x); },
		                [](T x) { // std::byteswap is C++23
			                auto bytes = std::bit_cast<std::array<uint8_t, sizeof(T)>>(x);
			                std::ranges::reverse(bytes);
			                return std::bit_cast<T>(bytes);
		                }});
	}
	const std::vector<T> values {
	    0, 1, 2, 3, 0x29, T(0x1234567890ABCDEF), T(max / 2), T(max / 2 + 1), T(max / 2 + 2), T(max - 1), max};
	checkRows(stage, rows, std::vector<std::tuple<T>>(values.begin(), values.end()));

	// A rotation by the width of the type or more is one by the rest.
#define ROTATE_ROW(name)                                                                                               \
	{                                                                                                                  \
		#name, [](val<T> x, val<T> s) { return nautilus::name(x, s); }, [](T x, T s) {                                 \
			return std::name(x, static_cast<int>(s));                                                                  \
		}                                                                                                              \
	}
	std::vector<std::tuple<T, T>> rotations;
	for (const T value : values) {
		for (const T by : {T(0), T(1), T(3), T(width - 1), width, T(width + 1), max}) {
			rotations.emplace_back(value, by);
		}
	}
	checkRows(stage, std::vector<Row<T, T, T>> {ROTATE_ROW(rotl), ROTATE_ROW(rotr)}, rotations);
}

} // namespace

TEST_CASE("bit: the functions are those of C++ for every width", "[std][bit]") {
	forEachStage([](Stage& stage) {
		checkBits<uint8_t>(stage);
		checkBits<uint16_t>(stage);
		checkBits<uint32_t>(stage);
		checkBits<uint64_t>(stage);
	});
}

} // namespace nautilus::testing
