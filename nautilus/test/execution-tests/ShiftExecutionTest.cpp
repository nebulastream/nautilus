// `a << b` and `a >> b` have the promoted type of `a` alone, whatever the type of `b` is, and wrap at its width (NIR
// spec D10/D11). These tests shift a val by a val amount of the same, a narrower and a wider type, for every width and
// signedness of the shifted value, on every backend, and compare with plain C++. The amounts stay below the width of
// the promoted type: C++ does not define the others, and masking them is the business of the NIR tests.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace nautilus::engine {

namespace {

template <typename T, typename A>
void shiftKernel(val<T> x, val<A> amount, val<int64_t*> out) {
	out[0] = static_cast<val<int64_t>>(x << amount);
	out[1] = static_cast<val<int64_t>>(x >> amount);
}

template <typename T, typename A>
void checkShifts(NautilusEngine& engine) {
	using Promoted = decltype(+std::declval<T>());
	using UnsignedPromoted = std::make_unsigned_t<Promoted>;
	constexpr int bits = sizeof(Promoted) * 8;
	auto f = engine.registerFunction(&shiftKernel<T, A>);

	std::vector<T> values;
	for (long long v : {0LL, 1LL, -1LL, 2LL, 3LL, 100LL, -100LL, 127LL, -128LL, 255LL, 0x5555LL, 0x7fffLL, -0x8000LL,
	                    0xffffLL, 0x55555555LL, 0x7fffffffLL, -0x80000000LL, 0xffffffffLL, 0x7fffffffffffffffLL}) {
		values.push_back(static_cast<T>(v));
	}
	values.push_back(std::numeric_limits<T>::min());
	values.push_back(std::numeric_limits<T>::max());

	for (const T x : values) {
		for (int k = 0; k < bits; ++k) {
			const auto amount = static_cast<A>(k);
			std::array<int64_t, 2> got {};
			f(x, amount, got.data());
			// the left shift in the unsigned type: wrapping is what is defined of it
			const auto left = static_cast<Promoted>(static_cast<UnsignedPromoted>(static_cast<Promoted>(x)) << k);
			const auto right = static_cast<Promoted>(static_cast<Promoted>(x) >> k);
			INFO("x = " << +x << ", amount = " << k << ", x is " << typeid(T).name() << ", amount is "
			            << typeid(A).name());
			CHECK(got[0] == static_cast<int64_t>(left));
			CHECK(got[1] == static_cast<int64_t>(right));
		}
	}
}

template <typename T>
void checkAllAmounts(NautilusEngine& engine) {
	checkShifts<T, T>(engine);
	checkShifts<T, int32_t>(engine);
	checkShifts<T, uint8_t>(engine);
	checkShifts<T, int64_t>(engine);
	checkShifts<T, uint64_t>(engine);
}

} // namespace

TEST_CASE("Shifts: narrow shifted values") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int8_t>(engine);
		checkAllAmounts<uint8_t>(engine);
		checkAllAmounts<int16_t>(engine);
		checkAllAmounts<uint16_t>(engine);
	});
}

// An int32_t shifted out of its 32 bits keeps 32 bits.
TEST_CASE("Shifts: 32-bit shifted values wrap") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int32_t>(engine);
		checkAllAmounts<uint32_t>(engine);
	});
}

TEST_CASE("Shifts: 64-bit shifted values") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int64_t>(engine);
		checkAllAmounts<uint64_t>(engine);
	});
}

namespace {

// The cases of the fix on main (#645), which the kernels above do not have: a shift whose result is not widened, the
// compound assignment, a literal on either side, and the result types. In C++ the operands of a shift are promoted
// separately and the result has the promoted type of the left operand: the right operand never changes the signedness
// or the width of the value that is shifted.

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

// The amount must be narrowed to the promoted type of a narrower left operand.
val<int32_t> shiftRightInt8ByUnsigned64(val<int8_t> x, val<uint64_t> n) {
	return x >> n;
}

val<int32_t> shiftRightSignedByUnsigned8(val<int32_t> x, val<uint8_t> n) {
	return x >> n;
}

val<int32_t> shiftRightCompoundByUnsigned64(val<int32_t> x, val<uint64_t> n) {
	x >>= n;
	return x;
}

// A literal follows the same rule: on the left it decides the type of the shift, on the right it does not.
val<uint64_t> shiftLeftLiteralUnsigned64BySigned(val<int32_t> n) {
	return uint64_t {1} << n;
}

val<int64_t> shiftRightLiteralSignedByUnsignedThenWiden(val<uint32_t> n) {
	return static_cast<val<int64_t>>(int32_t {-8} >> n);
}

val<uint64_t> shiftLeftLiteralUnsignedByUnsigned64ThenWiden(val<uint64_t> n) {
	return static_cast<val<uint64_t>>(0x80000000u << n);
}

val<int32_t> shiftRightSignedByLiteralUnsigned64(val<int32_t> x) {
	return x >> uint64_t {1};
}

template <typename Left, typename Right>
using shift_left_t = decltype(std::declval<Left>() << std::declval<Right>());

static_assert(std::is_same_v<shift_left_t<uint64_t, val<int32_t>>, val<uint64_t>>);
static_assert(std::is_same_v<shift_left_t<uint32_t, val<int32_t>>, val<uint32_t>>);
static_assert(std::is_same_v<shift_left_t<int32_t, val<uint32_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<int32_t, val<uint64_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<uint8_t, val<uint64_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<val<int32_t>, uint64_t>, val<int32_t>>);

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
		SECTION("int8 >> uint64") {
			auto f = engine.registerFunction(shiftRightInt8ByUnsigned64);
			REQUIRE(f(int8_t {-8}, uint64_t {1}) == -4);
		}
		SECTION("int32 >> uint8") {
			auto f = engine.registerFunction(shiftRightSignedByUnsigned8);
			REQUIRE(f(-8, uint8_t {1}) == -4);
		}
		SECTION("int32 >>= uint64") {
			auto f = engine.registerFunction(shiftRightCompoundByUnsigned64);
			REQUIRE(f(-8, uint64_t {1}) == -4);
		}
		SECTION("uint64 literal << int32") {
			auto f = engine.registerFunction(shiftLeftLiteralUnsigned64BySigned);
			REQUIRE(f(40) == uint64_t {1} << 40);
		}
		SECTION("int32 literal >> uint32, widened") {
			auto f = engine.registerFunction(shiftRightLiteralSignedByUnsignedThenWiden);
			REQUIRE(f(1u) == -4);
		}
		SECTION("uint32 literal << uint64, widened") {
			auto f = engine.registerFunction(shiftLeftLiteralUnsignedByUnsigned64ThenWiden);
			REQUIRE(f(uint64_t {1}) == 0);
		}
		SECTION("int32 >> uint64 literal") {
			auto f = engine.registerFunction(shiftRightSignedByLiteralUnsigned64);
			REQUIRE(f(-8) == -4);
		}
	});
}

} // namespace nautilus::engine
