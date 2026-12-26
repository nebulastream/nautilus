#include "EnumTestTypes.hpp"
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus::engine {

using namespace testing;

namespace {

/// A narrow enum with a value that an int8_t or uint8_t cannot hold: 300 would become 44.
enum Wide : uint16_t { WideNone = 0, WideOne = 1, WideTop = 300, WideMax = 65535 };
/// Its underlying type is unsigned (Clang, GCC), but its values are promoted to int.
enum Loose { LooseZero, LooseOne, LooseFive = 5 };
enum Bits : uint8_t { BitsNone = 0, BitsRead = 1, BitsWrite = 2, BitsHigh = 128 };
enum Unsigned : uint32_t { UnsignedZero = 0, UnsignedMax = 0xFFFFFFFF };

constexpr int COMPARISONS = 24;

// The expected values are those of C++, which warns about some of these comparisons for good reason.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-compare"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif

/// Comparisons with an integer, a literal and a floating-point value, each on either side.
template <typename E, typename X, typename Y, typename Out>
void compareMixed(const X& x, const Y& y, E enumerator, Out&& out) {
	out(0, x == y);
	out(1, x != y);
	out(2, x < y);
	out(3, x <= y);
	out(4, x > y);
	out(5, x >= y);
	out(6, y == x);
	out(7, y != x);
	out(8, y < x);
	out(9, y <= x);
	out(10, y > x);
	out(11, y >= x);
	out(12, y == enumerator);
	out(13, enumerator != y);
	out(14, y < enumerator);
	out(15, enumerator < y);
	out(16, enumerator >= y);
	out(17, x == 5);
	out(18, 5 != x);
	out(19, x > -1);
	out(20, -1 < x);
	out(21, x < 300);
	out(22, 1 >= x);
	out(23, x <= true);
}

template <typename E, typename A, E ENUMERATOR>
void compareMixedKernel(val<const E*> left, val<const A*> right, val<bool*> results, val<int32_t> size) {
	for (val<int32_t> i = 0; i < size; i = i + 1) {
		const val<E> x = left[i];
		const val<A> y = right[i];
		val<bool*> slot = results + i * COMPARISONS;
		compareMixed(x, y, ENUMERATOR, [&](int index, const val<bool>& result) { slot[index] = result; });
	}
}

template <typename E, typename A, E ENUMERATOR>
void checkMixed(NautilusEngine& engine, const std::vector<E>& enums, const std::vector<A>& integers) {
	std::vector<E> left;
	std::vector<A> right;
	std::vector<bool> expected;
	for (E x : enums) {
		for (A y : integers) {
			left.push_back(x);
			right.push_back(y);
			compareMixed(x, y, ENUMERATOR, [&](int, bool result) { expected.push_back(result); });
		}
	}
	std::array<bool, 64 * COMPARISONS> results {};
	auto function = engine.registerFunction(compareMixedKernel<E, A, ENUMERATOR>);
	function(left.data(), right.data(), results.data(), static_cast<int32_t>(left.size()));
	CHECK(std::vector<bool>(results.begin(), results.begin() + static_cast<long>(expected.size())) == expected);
}

} // namespace

TEST_CASE("An unscoped enum compared with integers", "[enum]") {
	forEachBackend([](NautilusEngine& engine) {
		// the enumerator is not converted to the narrow type, which would make it 44
		checkMixed<Wide, int8_t, WideTop>(engine, {WideNone, WideOne, WideTop, WideMax}, {-128, -1, 0, 1, 44, 127});
		checkMixed<Wide, uint8_t, WideTop>(engine, {WideNone, WideOne, WideTop, WideMax}, {0, 1, 44, 255});
		checkMixed<Wide, int64_t, WideMax>(engine, {WideNone, WideOne, WideTop, WideMax},
		                                   {INT64_MIN, -1, 0, 300, 65535, 65536 + 300, INT64_MAX});
		// promoted to int, not converted to the unsigned underlying type: -1 is less than each of the values
		checkMixed<Loose, int32_t, LooseOne>(engine, {LooseZero, LooseOne, LooseFive}, {INT32_MIN, -1, 0, 1, 5, 6});
		checkMixed<Loose, uint32_t, LooseOne>(engine, {LooseZero, LooseOne, LooseFive}, {0, 1, 5, 0xFFFFFFFF});
		checkMixed<Fixed, int16_t, FixedLow>(engine, {FixedLow, FixedZero, FixedHigh}, {-32768, -300, 0, 300, 32767});
		// an unsigned enum makes the comparison unsigned: -1 equals the largest value
		checkMixed<Unsigned, int32_t, UnsignedMax>(engine, {UnsignedZero, UnsignedMax}, {INT32_MIN, -1, 0, 1});
	});
}

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr int OPERATIONS = 26;

/// The integer operators, with the enum on either side, an enumerator, a literal and an integer value.
template <typename E, typename X, typename I, typename Out>
void operate(const X& x, const X& y, const I& i, E enumerator, Out&& out) {
	out(0, x | y);
	out(1, x & y);
	out(2, x ^ y);
	out(3, x + y);
	out(4, x - y);
	out(5, x * y);
	out(6, x | enumerator);
	out(7, enumerator ^ x);
	out(8, x + 1000);
	out(9, 1000 - x);
	out(10, x + i);
	out(11, i - x);
	out(12, i * enumerator);
	out(13, enumerator - i);
	out(14, x / 3);
	out(15, 1000 / (y | 1));
	out(16, i % (y | 1));
	out(17, x % enumerator);
	out(18, x << 3);
	out(19, 1 << (x & 15));
	out(20, x >> 1);
	out(21, i >> (y & 7));
	out(22, -x);
	out(23, ~x);
	out(24, +x);
	out(25, x & ~enumerator);
}

template <typename E, E ENUMERATOR>
void operateKernel(val<const E*> left, val<const E*> right, val<const int16_t*> integers, val<int32_t*> results,
                   val<int32_t> size) {
	for (val<int32_t> index = 0; index < size; index = index + 1) {
		const val<E> x = left[index];
		const val<E> y = right[index];
		const val<int16_t> i = integers[index];
		val<int32_t*> slot = results + index * OPERATIONS;
		operate(x, y, i, ENUMERATOR,
		        [&](int operation, const auto& result) { slot[operation] = static_cast<val<int32_t>>(result); });
	}
}

template <typename E, E ENUMERATOR>
void checkOperations(NautilusEngine& engine, const std::vector<E>& enums) {
	std::vector<E> left;
	std::vector<E> right;
	std::vector<int16_t> integers;
	std::vector<int32_t> expected;
	for (E x : enums) {
		for (E y : enums) {
			for (int16_t i : {int16_t {-7}, int16_t {1000}}) {
				left.push_back(x);
				right.push_back(y);
				integers.push_back(i);
				operate(x, y, i, ENUMERATOR,
				        [&](int, auto result) { expected.push_back(static_cast<int32_t>(result)); });
			}
		}
	}
	std::vector<int32_t> results(expected.size());
	auto function = engine.registerFunction(operateKernel<E, ENUMERATOR>);
	function(left.data(), right.data(), integers.data(), results.data(), static_cast<int32_t>(left.size()));
	CHECK(results == expected);
}

/// Elements as operands, on both sides, and the assignment operators of an integer.
template <typename E>
void elementKernel(val<E*> enums, val<int32_t*> ints, val<int32_t*> results) {
	results[0] = enums[0] | enums[1];
	results[1] = enums[0] + 7;
	results[2] = 7 - enums[1];
	results[3] = ints[0] - enums[1];
	results[4] = enums[0] * ints[1];
	val<int32_t> x = 0;
	x |= enums[0];
	x += enums[1];
	val<E> y = enums[1];
	x ^= y;
	x <<= BitsRead;
	x -= y;
	results[5] = x;
	(x &= BitsHigh) |= BitsWrite;
	results[6] = x;
	val<bool> less = enums[0] < 100;
	val<bool> greater = 100 < enums[1];
	val<bool> equal = ints[0] == enums[0];
	val<bool> atMost = enums[1] <= ints[1];
	results[7] = static_cast<val<int32_t>>(less) + static_cast<val<int32_t>>(greater) * 2 +
	             static_cast<val<int32_t>>(equal) * 4 + static_cast<val<int32_t>>(atMost) * 8;
	ints[1] |= BitsHigh;
	ints[1] += enums[0];
	results[8] = ints[1];
}

} // namespace

TEST_CASE("Arithmetic of an unscoped enum", "[enum]") {
	forEachBackend([](NautilusEngine& engine) {
		checkOperations<Bits, BitsWrite>(engine, {BitsNone, BitsRead, BitsWrite, BitsHigh, Bits(255)});
		checkOperations<Fixed, FixedLow>(engine, {FixedLow, FixedZero, FixedHigh});
		checkOperations<Loose, LooseFive>(engine, {LooseZero, LooseOne, LooseFive});

		auto elements = engine.registerFunction(elementKernel<Bits>);
		std::array<Bits, 2> enums {BitsWrite, BitsHigh};
		std::array<int32_t, 2> ints {2, 200};
		std::array<int32_t, 9> results {};
		elements(enums.data(), ints.data(), results.data());
		// x: 2, 130, 2, 4, -124; -124 & 128 is 128
		CHECK(results == std::array<int32_t, 9> {130, 9, -121, -126, 400, -124, 130, 1 + 2 + 4 + 8, (200 | 128) + 2});
	});
}

namespace {

/// An unscoped enum as an index and a pointer offset: an enumerator, a val and an element, negative ones too.
template <typename E, E ENUMERATOR>
void indexKernel(val<int32_t*> table, val<E> x, val<E*> indices, val<int32_t*> results) {
	results[0] = table[ENUMERATOR];
	results[1] = table[x];
	results[2] = table[indices[0]];
	results[3] = *(table + x);
	results[4] = *(x + table);
	results[5] = *(table - ENUMERATOR);
	results[6] = *(table - x);
	val<int32_t*> moving = table;
	moving += x;
	moving -= ENUMERATOR;
	results[7] = *moving;
	table[x] = 77;
}

template <typename E, E ENUMERATOR>
void checkIndex(NautilusEngine& engine, E x) {
	auto function = engine.registerFunction(indexKernel<E, ENUMERATOR>);
	std::array<int32_t, 41> memory {};
	for (size_t i = 0; i < memory.size(); ++i) {
		memory[i] = static_cast<int32_t>(i) * 3;
	}
	int32_t* table = memory.data() + 20;
	const std::array<int32_t, 8> expected {
	    table[ENUMERATOR],        table[x], table[x], table[x], table[x], *(table - ENUMERATOR), *(table - x),
	    *(table + x - ENUMERATOR)};
	std::array<int32_t, 8> results {};
	function(table, x, &x, results.data());
	CHECK(results == expected);
	CHECK(table[x] == 77);
}

enum Offset : int8_t { OffsetBack = -5, OffsetNone = 0, OffsetAhead = 7 };

} // namespace

TEST_CASE("An unscoped enum as an index", "[enum]") {
	forEachBackend([](NautilusEngine& engine) {
		checkIndex<Offset, OffsetAhead>(engine, OffsetBack);
		checkIndex<Offset, OffsetBack>(engine, OffsetAhead);
		checkIndex<Bits, BitsWrite>(engine, BitsRead);
		checkIndex<Loose, LooseOne>(engine, LooseFive);
	});
	// not a scoped one
	STATIC_REQUIRE(!ptr_offset<val<U8>>);
	STATIC_REQUIRE(!ptr_offset<U8>);
}

// ---- result types --------------------------------------------------------------------------------------------------

template <typename Traced, typename Native>
constexpr bool sameType = std::is_same_v<Traced, val<Native>>;

TEST_CASE("The operators of an unscoped enum have the types of C++", "[enum]") {
	using X = val<Bits>;
	[[maybe_unused]] const X x;
	[[maybe_unused]] const val<Loose> w;
	[[maybe_unused]] const val<Unsigned> u;
	[[maybe_unused]] const val<int64_t> l;
	[[maybe_unused]] const val<int8_t> b;
	[[maybe_unused]] const val<float> f;
	STATIC_REQUIRE(sameType<decltype(x | x), int>);
	STATIC_REQUIRE(sameType<decltype(x | BitsRead), int>);
	STATIC_REQUIRE(sameType<decltype(BitsRead | x), int>);
	STATIC_REQUIRE(sameType<decltype(x + l), int64_t>);
	STATIC_REQUIRE(sameType<decltype(l << x), int64_t>);
	STATIC_REQUIRE(sameType<decltype(x << l), int>);
	STATIC_REQUIRE(sameType<decltype(x + 1U), unsigned>);
	STATIC_REQUIRE(sameType<decltype(x * f), float>);
	STATIC_REQUIRE(sameType<decltype(b + WideTop), int>);
	STATIC_REQUIRE(sameType<decltype(WideTop + b), int>);
	STATIC_REQUIRE(sameType<decltype(w + 1), int>);
	STATIC_REQUIRE(sameType<decltype(-w), int>);
	STATIC_REQUIRE(sameType<decltype(u + 1), unsigned>);
	STATIC_REQUIRE(sameType<decltype(~u), unsigned>);
	STATIC_REQUIRE(sameType<decltype(x < 1), bool>);
	STATIC_REQUIRE(sameType<decltype(1.5F < x), bool>);

	// an unscoped enum converts implicitly as before, to the underlying type
	STATIC_REQUIRE(std::is_convertible_v<X, val<uint8_t>>);
	STATIC_REQUIRE(std::is_constructible_v<val<int64_t>, X>);
	// but no integer converts to it
	STATIC_REQUIRE(!std::is_convertible_v<int, X>);
	STATIC_REQUIRE(!std::is_convertible_v<val<int>, X>);
}

} // namespace nautilus::engine
