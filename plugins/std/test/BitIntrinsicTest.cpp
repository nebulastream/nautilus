#include "ProgramTest.hpp"
#include "nautilus/std/plugin.hpp"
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
	forEachBackend([](engine::NautilusEngine& engine) {
		auto left = engine.registerFunction(rotlFunction);
		auto right = engine.registerFunction(rotrFunction);
		REQUIRE(right(left(0x12345678, 13), 13) == 0x12345678);
		REQUIRE(left(right(0x12345678, 13), 13) == 0x12345678);
	});
}

} // namespace nautilus::testing
