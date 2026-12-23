#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>

namespace nautilus::engine {

namespace {

// In C++ the operands of a shift are promoted separately and the result has the promoted type of the left operand:
// the right operand never changes the signedness or the width of the value that is shifted.

val<int32_t> shiftRightSignedByUnsigned(val<int32_t> x, val<uint32_t> n) {
	return x >> n;
}

val<int64_t> shiftRightSigned64ByUnsigned64(val<int64_t> x, val<uint64_t> n) {
	return x >> n;
}

val<int64_t> shiftRightSignedBySizeThenWiden(val<int32_t> x, val<size_t> n) {
	return static_cast<val<int64_t>>(x >> n);
}

val<uint64_t> shiftLeftUnsignedBySigned64ThenWiden(val<uint32_t> x, val<int64_t> n) {
	return static_cast<val<uint64_t>>(x << n);
}

val<int64_t> shiftLeftSignedBySigned64ThenWiden(val<int32_t> x, val<int64_t> n) {
	return static_cast<val<int64_t>>(x << n);
}

} // namespace

TEST_CASE("Shift result keeps the type of the left operand") {
	nautilus::testing::forEachBackend([](engine::NautilusEngine& engine) {
		SECTION("int32 >> uint32") {
			auto f = engine.registerFunction(shiftRightSignedByUnsigned);
			REQUIRE(f(-8, 1u) == (-8 >> 1u));
			REQUIRE(f(INT32_MIN, 31u) == (INT32_MIN >> 31u));
			REQUIRE(f(100, 2u) == (100 >> 2u));
		}
		SECTION("int64 >> uint64") {
			auto f = engine.registerFunction(shiftRightSigned64ByUnsigned64);
			REQUIRE(f(int64_t {-8}, uint64_t {1}) == (int64_t {-8} >> uint64_t {1}));
			REQUIRE(f(INT64_MIN, uint64_t {63}) == (INT64_MIN >> uint64_t {63}));
		}
		SECTION("int32 >> size_t, widened") {
			auto f = engine.registerFunction(shiftRightSignedBySizeThenWiden);
			REQUIRE(f(-8, size_t {1}) == static_cast<int64_t>(-8 >> size_t {1}));
		}
		SECTION("uint32 << int64, widened") {
			auto f = engine.registerFunction(shiftLeftUnsignedBySigned64ThenWiden);
			REQUIRE(f(0x80000000u, int64_t {1}) == static_cast<uint64_t>(0x80000000u << int64_t {1}));
			REQUIRE(f(3u, int64_t {4}) == static_cast<uint64_t>(3u << int64_t {4}));
		}
		SECTION("int32 << int64, widened") {
			auto f = engine.registerFunction(shiftLeftSignedBySigned64ThenWiden);
			REQUIRE(f(0x40000000, int64_t {1}) == static_cast<int64_t>(int32_t(0x40000000u << 1)));
		}
	});
}

} // namespace nautilus::engine
