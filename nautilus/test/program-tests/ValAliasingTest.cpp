#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

/// A `val` made from another one by a move or a pointer cast is a variable of its own: assigning to one of the two must
/// not show in the other. The tracer records an assignment on the reference of its target, so two vals that shared a
/// reference were one variable in compiled code, and only there.
namespace nautilus::engine {

namespace {

enum class Color : int32_t { Red = 0, Green = 9 };

struct Pair {
	int32_t a;
	int32_t b;
};

struct Node {
	int32_t value;
	Node* next;
};

template <typename T>
val<T> firstAfterSwap(val<T> x, val<T> y) {
	std::swap(x, y);
	return x;
}

template <typename T>
val<T> secondAfterSwap(val<T> x, val<T> y) {
	std::swap(x, y);
	return y;
}

template <typename T>
val<T> movedThenSourceAssigned(val<T> x, val<T> y) {
	val<T> moved = std::move(x);
	x = y;
	return moved;
}

template <typename T>
val<T> movedThenAssigned(val<T> x, val<T> y) {
	val<T> moved = std::move(x);
	moved = y;
	return x;
}

template <typename T>
val<T> exchanged(val<T> x, val<T> y) {
	return std::exchange(x, y);
}

template <typename T>
void checkIndependent(T first, T second) {
	testing::forEachStage([&](testing::Stage& stage) {
		CHECK(stage.registerFunction(firstAfterSwap<T>)(first, second) == second);
		CHECK(stage.registerFunction(secondAfterSwap<T>)(first, second) == first);
		CHECK(stage.registerFunction(movedThenSourceAssigned<T>)(first, second) == first);
		CHECK(stage.registerFunction(movedThenAssigned<T>)(first, second) == first);
		CHECK(stage.registerFunction(exchanged<T>)(first, second) == first);
	});
}

} // namespace

TEMPLATE_TEST_CASE("A moved val is independent of its source", "[aliasing]", int8_t, uint8_t, int16_t, uint16_t,
                   int32_t, uint32_t, int64_t, uint64_t, float, double) {
	checkIndependent<TestType>(TestType {2}, TestType {7});
}

TEST_CASE("A moved val<bool> is independent of its source", "[aliasing]") {
	checkIndependent<bool>(true, false);
	checkIndependent<bool>(false, true);
}

TEST_CASE("A moved val<T*> is independent of its source", "[aliasing]") {
	std::array<int32_t, 2> data {1, 2};
	checkIndependent<int32_t*>(&data[0], &data[1]);
	checkIndependent<void*>(&data[0], &data[1]);
}

TEST_CASE("A moved val<enum> is independent of its source", "[aliasing]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto swapped = stage.registerFunction(+[](val<Color> x, val<Color> y) {
			std::swap(x, y);
			return static_cast<val<int32_t>>(x) * 10 + static_cast<val<int32_t>>(y);
		});
		CHECK(swapped(Color::Red, Color::Green) == 90);
		CHECK(swapped(Color::Green, Color::Red) == 9);

		auto moved = stage.registerFunction(+[](val<Color> x) {
			val<Color> y = std::move(x);
			x = Color::Red;
			return static_cast<val<int32_t>>(y);
		});
		CHECK(moved(Color::Green) == 9);
	});
}

namespace {

auto movedStruct(val<int32_t> x, val<int32_t> y) {
	val<Pair> first;
	first.set(&Pair::a, x);
	first.set(&Pair::b, x + 1);
	val<Pair> second;
	second.set(&Pair::a, y);
	second.set(&Pair::b, y + 1);
	std::swap(first, second);
	return val<int32_t>(first.get(&Pair::a)) * 1000 + val<int32_t>(first.get(&Pair::b)) * 100 +
	       val<int32_t>(second.get(&Pair::a)) * 10 + val<int32_t>(second.get(&Pair::b));
}

} // namespace

// A moved val<struct> is independent of its source.
PROGRAM_TEST("val-aliasing-tests/movedStruct", movedStruct) {
	CHECK(f(2, 7) == 7823);
}

namespace {

auto swapLoopCarried(val<int32_t> n) {
	val<int32_t> a = 0;
	val<int32_t> b = 1;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		a = a + b;
		std::swap(a, b);
	}
	return a;
}

} // namespace

// Std::swap of loop-carried vals.
PROGRAM_TEST("val-aliasing-tests/swapLoopCarried", swapLoopCarried) {
	CHECK(f(0) == 0);
	CHECK(f(1) == 1);
	CHECK(f(10) == 55);
}

TEST_CASE("Growing a vector of vals", "[aliasing]") {
	// a reallocation moves every element from one call site
	testing::forEachStage([](testing::Stage& stage) {
		auto grown = stage.registerFunction(+[](val<int64_t> x) {
			std::vector<val<int64_t>> values;
			for (static_val<int> i = 0; i < 9; ++i) {
				values.push_back(x + i);
			}
			val<int64_t> result = 0;
			for (static_val<size_t> i = 0; i < values.size(); ++i) {
				result = result * 10 + values[i];
			}
			return result;
		});
		CHECK(grown(1) == 123456789);
	});
}

TEST_CASE("A vector of vals with enough capacity grows in a construct", "[aliasing]") {
	testing::forEachStage([](testing::Stage& stage) {
		// without the `reserve` the vector moves its elements in the body, where the new ones must not leave it
		auto pushInArm = stage.registerFunction(+[](val<int32_t> n) {
			std::vector<val<int32_t>> values;
			values.reserve(2);
			values.push_back(n + 1);
			If(n > 5, [&] {
				values.push_back(n);
				values[0] += values.back();
				values.pop_back();
			});
			return values[0];
		});
		CHECK(pushInArm(3) == 4);
		CHECK(pushInArm(6) == 13);
	});
}

TEST_CASE("Standard algorithms that move vals", "[aliasing]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto digits = [](const auto& values) {
			val<int32_t> result = 0;
			for (static_val<size_t> i = 0; i < values.size(); ++i) {
				result = result * 10 + values[i];
			}
			return result;
		};
		std::function<val<int32_t>(val<int32_t>)> reversed = [&](val<int32_t> x) {
			std::array<val<int32_t>, 4> values {x, x + 1, x + 2, x + 3};
			std::reverse(values.begin(), values.end());
			return digits(values);
		};
		CHECK(stage.registerFunction(reversed)(1) == 4321);

		std::function<val<int32_t>(val<int32_t>)> rotated = [&](val<int32_t> x) {
			std::array<val<int32_t>, 4> values {x, x + 1, x + 2, x + 3};
			std::rotate(values.begin(), values.begin() + 1, values.end());
			return digits(values);
		};
		CHECK(stage.registerFunction(rotated)(1) == 2341);

		std::function<val<int32_t>(val<int32_t>)> inserted = [&](val<int32_t> x) {
			std::vector<val<int32_t>> values {x, x + 1, x + 2};
			values.reserve(8);
			values.insert(values.begin(), x + 8);
			values.erase(values.begin() + 1);
			return digits(values);
		};
		CHECK(stage.registerFunction(inserted)(1) == 923);
	});
}

TEST_CASE("A cast pointer is independent of its source", "[aliasing]") {
	std::array<int32_t, 8> data {0, 1, 2, 3, 4, 5, 6, 7};
	testing::forEachStage([&](testing::Stage& stage) {
		auto castAdvanced = stage.registerFunction(+[](val<int32_t*> p) {
			auto bytes = static_cast<val<uint8_t*>>(p);
			bytes += 4;
			return val<int32_t>(*p) * 10 + val<int32_t>(*static_cast<val<int32_t*>>(bytes));
		});
		CHECK(castAdvanced(&data[2]) == 23);

		auto voidAssigned = stage.registerFunction(+[](val<int32_t*> p, val<int32_t*> q) {
			val<void*> erased = p;
			erased = q;
			return val<int32_t>(*p) * 10 + val<int32_t>(*static_cast<val<int32_t*>>(erased));
		});
		CHECK(voidAssigned(&data[2], &data[5]) == 25);

		auto constAdvanced = stage.registerFunction(+[](val<int32_t*> p) {
			val<int32_t> sum = 0;
			val<const int32_t*> cursor = p;
			for (val<int32_t> i = 0; i < 4; i = i + 1) {
				sum += *cursor;
				++cursor;
			}
			return sum * 10 + *p;
		});
		CHECK(constAdvanced(&data[1]) == 101);

		auto sourceAssigned = stage.registerFunction(+[](val<int32_t*> p, val<int32_t*> q) {
			val<const int32_t*> view = p;
			p = q;
			return val<int32_t>(*view);
		});
		CHECK(sourceAssigned(&data[2], &data[5]) == 2);
	});
}

TEST_CASE("A list walk through a cast pointer", "[aliasing]") {
	Node last {20, nullptr};
	Node first {10, &last};
	testing::forEachStage([&](testing::Stage& stage) {
		auto sum = stage.registerFunction(+[](val<Node*> list) {
			val<void*> cursor = list;
			val<int32_t> result = 0;
			while (cursor != nullptr) {
				auto node = static_cast<val<Node*>>(cursor);
				result = result * 100 + node.get(&Node::value);
				node = node.get(&Node::next);
				cursor = node;
			}
			return result * 100 + list.get(&Node::value);
		});
		CHECK(sum(&first) == 102010);
	});
}

namespace {

/// Vals as members: moving the aggregate moves each of them.
struct Accumulator {
	val<int64_t> sum;
	val<bool> seen;
	val<const int64_t*> cursor;
};

Accumulator advance(Accumulator accumulator, const val<int64_t>& limit) {
	accumulator.sum += val<int64_t>(*accumulator.cursor);
	accumulator.seen = accumulator.seen || accumulator.sum > limit;
	++accumulator.cursor;
	return accumulator;
}

val<int64_t> movedAggregate(val<const int64_t*> data, val<int64_t> n, val<int64_t> limit) {
	Accumulator accumulator {0, false, data};
	for (val<int64_t> i = 0; i < n; ++i) {
		accumulator = advance(std::move(accumulator), limit);
	}
	return select(accumulator.seen, accumulator.sum, -accumulator.sum);
}

void addTwice(val<int32_t>& target, const val<int32_t>& amount) {
	target += amount;
	target += amount;
}

/// The parameters may be the same variable.
val<int32_t> aliasedParameters(val<int32_t> x, val<int32_t> y) {
	addTwice(x, y);
	addTwice(y, y);
	return x * 100 + y;
}

val<int32_t> selfAssigned(val<int32_t> x) {
	auto& same = x;
	x = same;
	x = std::move(same);
	std::swap(x, same);
	x += x;
	x -= x + x;
	return x;
}

val<int32_t> nativeConditionalOperand(val<int32_t> x, val<int32_t> y, val<bool> c) {
	val<int32_t> result = 1;
	result += c ? x : y;
	result = result * 100 + ~(c ? y : x);
	return result * 100 + select(x < y, c ? x : y, y);
}

val<int32_t> optionalVal(val<int32_t> x) {
	std::optional<val<int32_t>> value;
	value = x + 1;
	std::optional<val<int32_t>> moved = std::move(value);
	value.emplace(x);
	*value += *moved;
	moved.reset();
	return *value;
}

/// The move is the first operation after the paths merge.
val<int32_t> structMovedAfterMerge(val<int32_t> x) {
	val<Pair> pair;
	pair.set(&Pair::a, x);
	pair.set(&Pair::b, x);
	if (x > 3) {
		pair.set(&Pair::a, x * 2);
	}
	val<Pair> moved = std::move(pair);
	return val<int32_t>(moved.get(&Pair::a)) + val<int32_t>(moved.get(&Pair::b));
}

} // namespace

PROGRAM_TEST("val-aliasing-tests/movedAggregate", movedAggregate) {
	const std::array<int64_t, 4> data {5, -2, 40, 1};
	CHECK(f(data.data(), 0, 10) == 0);
	CHECK(f(data.data(), 2, 10) == -3);
	CHECK(f(data.data(), 4, 10) == 44);
}

PROGRAM_TEST("val-aliasing-tests/aliasedParameters", aliasedParameters) {
	CHECK(f(1, 3) == 712);
}

PROGRAM_TEST("val-aliasing-tests/selfAssigned", selfAssigned) {
	CHECK(f(7) == -14);
}

// A native `?:` picks a different source on each path: the operators and select take their operands by value for it.
PROGRAM_TEST("val-aliasing-tests/nativeConditionalOperand", nativeConditionalOperand) {
	CHECK(f(2, 5, true) == (3 * 100 - 6) * 100 + 2);
	CHECK(f(2, 5, false) == (6 * 100 - 3) * 100 + 5);
	CHECK(f(5, 2, true) == (6 * 100 - 3) * 100 + 2);
}

PROGRAM_TEST("val-aliasing-tests/optionalVal", optionalVal) {
	CHECK(f(4) == 9);
}

PROGRAM_TEST("val-aliasing-tests/structMovedAfterMerge", structMovedAfterMerge) {
	CHECK(f(1) == 2);
	CHECK(f(5) == 15);
}

TEST_CASE("The moves of vals when a finished pass unwinds", "[aliasing]") {
	// a move records an operation, which can end the pass with an exception (tracing.unwindPausedPasses)
	testing::checkProgramsWith("val-aliasing-tests",
	                           [](engine::Options& options) { options.setOption("tracing.unwindPausedPasses", true); });
}

} // namespace nautilus::engine
