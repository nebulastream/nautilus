#include "ProgramTest.hpp"
#include "nautilus/std/plugin.hpp"
#include <bit>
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

// The counts of a narrow value: a register holds more bits than the type, which must not be counted
template <typename T>
val<uint64_t> narrowCounts(val<T> x) {
	return (static_cast<val<uint64_t>>(countl_zero(x)) << 16) | (static_cast<val<uint64_t>>(countr_zero(x)) << 8) |
	       static_cast<val<uint64_t>>(popcount(x));
}
template <typename T>
uint64_t expectedCounts(T x) {
	return static_cast<uint64_t>(std::countl_zero(x)) << 16 | static_cast<uint64_t>(std::countr_zero(x)) << 8 |
	       static_cast<uint64_t>(std::popcount(x));
}

val<uint16_t> byteswap16Function(val<uint16_t> x) {
	return byteswap(x);
}

// Rotations by constants, which a backend can encode in the instruction: none, the width, and more than the width too
template <typename T>
val<T> constantRotations(val<T> x) {
	constexpr T bits = sizeof(T) * 8;
	val<T> h = x;
	h = rotl(h, val<T>(7)) + x;
	h = rotr(h, val<T>(bits - 1)) + x;
	h = rotl(h, val<T>(0)) + x;
	h = rotr(h, val<T>(0)) + x;
	h = rotl(h, val<T>(bits)) + x;
	h = rotr(h, val<T>(bits + 5)) + x;
	return rotl(h, val<T>(bits - 1));
}
template <typename T>
T expectedRotations(T x) {
	constexpr int bits = sizeof(T) * 8;
	T h = x;
	h = std::rotl(h, 7) + x;
	h = std::rotr(h, bits - 1) + x;
	h = h + x;
	h = h + x;
	h = h + x;
	h = std::rotr(h, 5) + x;
	return std::rotl(h, bits - 1);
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
	REQUIRE(f(0) == 32);
	REQUIRE(f(1) == 0);
	REQUIRE(f(2) == 1);
	REQUIRE(f(4) == 2);
	REQUIRE(f(0x80000000) == 31);
	REQUIRE(f(0x00000100) == 8);
}

PROGRAM_TEST("bit/countrZero64", countrZero64Function) {
	REQUIRE(f(0) == 64);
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

PROGRAM_TEST("bit/narrowCounts8", narrowCounts<uint8_t>) {
	for (int x = 0; x < 256; x++) {
		CAPTURE(x);
		REQUIRE(f(static_cast<uint8_t>(x)) == expectedCounts(static_cast<uint8_t>(x)));
	}
}

PROGRAM_TEST("bit/narrowCounts16", narrowCounts<uint16_t>) {
	for (int x : {0, 1, 2, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xA5C0, 0xFFFF}) {
		CAPTURE(x);
		REQUIRE(f(static_cast<uint16_t>(x)) == expectedCounts(static_cast<uint16_t>(x)));
	}
}

PROGRAM_TEST("bit/byteswap16", byteswap16Function) {
	REQUIRE(f(0x1234) == 0x3412);
	REQUIRE(f(0x00FF) == 0xFF00);
	REQUIRE(f(0x8001) == 0x0180);
}

PROGRAM_TEST("bit/constantRotations32", constantRotations<uint32_t>) {
	for (uint32_t x : {0u, 1u, 0x80000000u, 0x12345678u, 0xFFFFFFFFu}) {
		CAPTURE(x);
		REQUIRE(f(x) == expectedRotations(x));
	}
}

PROGRAM_TEST("bit/constantRotations64", constantRotations<uint64_t>) {
	for (uint64_t x : {uint64_t(0), uint64_t(1), uint64_t(1) << 63, uint64_t(0x0123456789ABCDEF), ~uint64_t(0)}) {
		CAPTURE(x);
		REQUIRE(f(x) == expectedRotations(x));
	}
}

TEST_CASE("rotl and rotr are inverses", "[std][intrinsic]") {
	forEachStage([](Stage& stage) {
		auto left = stage.registerFunction(rotlFunction);
		auto right = stage.registerFunction(rotrFunction);
		REQUIRE(right(left(0x12345678, 13), 13) == 0x12345678);
		REQUIRE(left(right(0x12345678, 13), 13) == 0x12345678);
	});
}

#ifdef ENABLE_COMPILER
// A backend that has instructions for these does not call them, and must agree with the functions if it is told to
TEST_CASE("the bit operations as calls", "[std][intrinsic]") {
	forEachStage(
	    [](Stage& stage) {
		    auto counts = stage.registerFunction(narrowCounts<uint8_t>);
		    auto rotations = stage.registerFunction(constantRotations<uint64_t>);
		    for (int x = 0; x < 256; x++) {
			    REQUIRE(counts(static_cast<uint8_t>(x)) == expectedCounts(static_cast<uint8_t>(x)));
			    REQUIRE(rotations(uint64_t(x) << 40) == expectedRotations(uint64_t(x) << 40));
		    }
	    },
	    {.interpreter = false, .evaluator = false, .tweak = [](auto& options) {
		     options.setOption("asmjit.enableIntrinsics", false);
		     options.setOption("mlir.enableIntrinsics", false);
	     }});
}
#endif

} // namespace nautilus::testing
