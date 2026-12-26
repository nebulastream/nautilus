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

enum class Color : int32_t { Red = 0, Green = 9 };
enum class Small : uint8_t { Low = 1, High = 200 };

constexpr int COMPARISONS = 24;

template <typename E, typename X, typename Out>
void compareAll(const X& x, const X& y, Out&& out) {
	constexpr E k = Constant<E>;
	out(0, x == y);
	out(1, x != y);
	out(2, x < y);
	out(3, x <= y);
	out(4, x > y);
	out(5, x >= y);
	out(6, x == k);
	out(7, x != k);
	out(8, x < k);
	out(9, x <= k);
	out(10, x > k);
	out(11, x >= k);
	out(12, k == x);
	out(13, k != x);
	out(14, k < x);
	out(15, k <= x);
	out(16, k > x);
	out(17, k >= x);
	out(18, x == x);
	out(19, x != x);
	out(20, x < x);
	out(21, x <= x);
	out(22, x > x);
	out(23, x >= x);
}

template <typename E>
void compareKernel(val<const E*> left, val<const E*> right, val<bool*> results, val<int32_t> size) {
	for (val<int32_t> i = 0; i < size; i = i + 1) {
		const val<E> x = left[i];
		const val<E> y = right[i];
		val<bool*> slot = results + i * COMPARISONS;
		compareAll<E>(x, y, [&](int index, const val<bool>& result) { slot[index] = result; });
	}
}

template <typename E>
void compareElementKernel(val<E*> left, val<E*> right, val<bool*> results, val<int32_t> size) {
	constexpr E k = Constant<E>;
	for (val<int32_t> i = 0; i < size; i = i + 1) {
		val<bool*> slot = results + i * COMPARISONS;
		val<E> y = right[i];
		slot[0] = left[i] == right[i];
		slot[1] = left[i] != right[i];
		slot[2] = left[i] < y;
		slot[3] = left[i] <= y;
		slot[4] = left[i] > y;
		slot[5] = left[i] >= y;
		slot[6] = left[i] == k;
		slot[7] = left[i] != k;
		slot[8] = left[i] < k;
		slot[9] = left[i] <= k;
		slot[10] = left[i] > k;
		slot[11] = left[i] >= k;
		slot[12] = k == left[i];
		slot[13] = k != left[i];
		slot[14] = k < left[i];
		slot[15] = k <= left[i];
		slot[16] = k > left[i];
		slot[17] = k >= left[i];
		val<E> x = left[i];
		slot[18] = x == left[i];
		slot[19] = x != left[i];
		slot[20] = x < left[i];
		slot[21] = x <= left[i];
		slot[22] = x > left[i];
		slot[23] = x >= left[i];
	}
}

template <typename E>
val<E> identity(val<E> x) {
	return x;
}

template <typename E>
void checkComparisons(CompiledModule& module) {
	std::vector<E> left;
	std::vector<E> right;
	std::vector<bool> expected;
	for (E x : valuesOf<E>()) {
		for (E y : valuesOf<E>()) {
			left.push_back(x);
			right.push_back(y);
			compareAll<E>(x, y, [&](int, bool result) { expected.push_back(result); });
		}
	}
	const auto size = static_cast<int32_t>(left.size());
	std::array<bool, 64 * COMPARISONS> results {};
	module.getFunction<void(const E*, const E*, bool*, int32_t)>("compare")(left.data(), right.data(), results.data(),
	                                                                        size);
	CHECK(std::vector<bool>(results.begin(), results.begin() + static_cast<long>(expected.size())) == expected);
	results.fill(false);
	module.getFunction<void(E*, E*, bool*, int32_t)>("compareElements")(left.data(), right.data(), results.data(),
	                                                                    size);
	CHECK(std::vector<bool>(results.begin(), results.begin() + static_cast<long>(expected.size())) == expected);
}

} // namespace

TEMPLATE_TEST_CASE("Comparisons of val<enum>", "[enum]", I8, U8, I16, U16, I32, U32, I64, U64, Flag, Plain, Fixed) {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto module = engine.createModule();
		module.registerFunction("compare", compareKernel<TestType>);
		module.registerFunction("compareElements", compareElementKernel<TestType>);
		auto compiled = module.compile();
		checkComparisons<TestType>(compiled);
	});
}

TEST_CASE("A function that returns val<enum>", "[enum]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// registerFunction names the function by the underlying type
		CHECK(engine.registerFunction(identity<Color>)(Color::Green) == 9);
		CHECK(engine.registerFunction(identity<Small>)(Small::High) == 200);

		auto module = engine.createModule();
		module.registerFunction("identity", identity<Color>);
		auto compiled = module.compile();
		CHECK(compiled.getFunction<int32_t(Color)>("identity")(Color::Green) == 9);
		CHECK(compiled.getFunction<Color(Color)>("identity")(Color::Green) == Color::Green);
	});
}

// ---- the types of the operators, and what C++ does not allow -------------------------------------------------------

template <typename L, typename R>
concept LessThan = requires(L left, R right) { left < right; };
template <typename L, typename R>
concept Equality = requires(L left, R right) { left == right; };
template <typename L, typename R>
concept BitwiseOr = requires(L left, R right) { left | right; };

TEST_CASE("A val<enum class> converts and compares only as in C++", "[enum]") {
	STATIC_REQUIRE(std::is_same_v<decltype(std::declval<val<I8>>() < std::declval<val<I8>>()), val<bool>>);
	STATIC_REQUIRE(std::is_same_v<decltype(I8 {} == std::declval<val<I8>>()), val<bool>>);
	STATIC_REQUIRE(std::is_same_v<decltype(I8 {} != std::declval<val<I8&>>()), val<bool>>);
	STATIC_REQUIRE(std::is_same_v<decltype(*std::declval<val<I8*>>()), val<I8&>>);

	// other enums and integers are not operands of a scoped enum
	STATIC_REQUIRE(!LessThan<val<I8>, val<U8>>);
	STATIC_REQUIRE(!LessThan<val<I8>, int>);
	STATIC_REQUIRE(!LessThan<int, val<I8>>);
	STATIC_REQUIRE(!LessThan<val<I32>, val<int32_t>>);
	STATIC_REQUIRE(!Equality<val<I8>, int>);
	STATIC_REQUIRE(!Equality<val<I8>, val<U8>>);
	STATIC_REQUIRE(!BitwiseOr<val<I8>, val<I8>>);
	STATIC_REQUIRE(!BitwiseOr<val<I8>, I8>);
	STATIC_REQUIRE(!BitwiseOr<val<Plain>, val<Fixed>>);

	// implicit only to and from the underlying type, everything else by static_cast
	STATIC_REQUIRE(std::is_convertible_v<val<I32>, val<int32_t>>);
	STATIC_REQUIRE(std::is_convertible_v<val<int32_t>, val<I32>>);
	STATIC_REQUIRE(!std::is_convertible_v<val<I32>, val<int64_t>>);
	STATIC_REQUIRE(!std::is_convertible_v<val<I32>, val<bool>>);
	STATIC_REQUIRE(!std::is_convertible_v<val<int64_t>, val<I32>>);
	STATIC_REQUIRE(!std::is_convertible_v<val<I32>, val<U32>>);
	STATIC_REQUIRE(!std::is_convertible_v<int, val<I32>>);
	STATIC_REQUIRE(std::is_constructible_v<val<I32>, val<U32>>);
	STATIC_REQUIRE(std::is_constructible_v<val<int64_t>, val<I32>>);
	STATIC_REQUIRE(!std::is_constructible_v<val<I32>, val<int32_t*>>);
}

} // namespace nautilus::engine
