#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		CHECK(engine.registerFunction(firstAfterSwap<T>)(first, second) == second);
		CHECK(engine.registerFunction(secondAfterSwap<T>)(first, second) == first);
		CHECK(engine.registerFunction(movedThenSourceAssigned<T>)(first, second) == first);
		CHECK(engine.registerFunction(movedThenAssigned<T>)(first, second) == first);
		CHECK(engine.registerFunction(exchanged<T>)(first, second) == first);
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
	testing::forEachBackend([](NautilusEngine& engine) {
		auto swapped = engine.registerFunction(+[](val<Color> x, val<Color> y) {
			std::swap(x, y);
			return static_cast<val<int32_t>>(x) * 10 + static_cast<val<int32_t>>(y);
		});
		CHECK(swapped(Color::Red, Color::Green) == 90);
		CHECK(swapped(Color::Green, Color::Red) == 9);

		auto moved = engine.registerFunction(+[](val<Color> x) {
			val<Color> y = std::move(x);
			x = Color::Red;
			return static_cast<val<int32_t>>(y);
		});
		CHECK(moved(Color::Green) == 9);
	});
}

TEST_CASE("A moved val<struct> is independent of its source", "[aliasing]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto swapped = engine.registerFunction(+[](val<int32_t> x, val<int32_t> y) {
			val<Pair> first;
			first.set(&Pair::a, x);
			first.set(&Pair::b, x + 1);
			val<Pair> second;
			second.set(&Pair::a, y);
			second.set(&Pair::b, y + 1);
			std::swap(first, second);
			return val<int32_t>(first.get(&Pair::a)) * 1000 + val<int32_t>(first.get(&Pair::b)) * 100 +
			       val<int32_t>(second.get(&Pair::a)) * 10 + val<int32_t>(second.get(&Pair::b));
		});
		CHECK(swapped(2, 7) == 7823);
	});
}

TEST_CASE("std::swap of loop-carried vals", "[aliasing]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto fibonacci = engine.registerFunction(+[](val<int32_t> n) {
			val<int32_t> a = 0;
			val<int32_t> b = 1;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				a = a + b;
				std::swap(a, b);
			}
			return a;
		});
		CHECK(fibonacci(0) == 0);
		CHECK(fibonacci(1) == 1);
		CHECK(fibonacci(10) == 55);
	});
}

TEST_CASE("Growing a vector of vals", "[aliasing]") {
	// a reallocation moves every element from one call site
	testing::forEachBackend([](NautilusEngine& engine) {
		auto grown = engine.registerFunction(+[](val<int64_t> x) {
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
	testing::forEachBackend([](NautilusEngine& engine) {
		// without the `reserve` the vector moves its elements in the body, where the new ones must not leave it
		auto pushInArm = engine.registerFunction(+[](val<int32_t> n) {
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
	testing::forEachBackend([](NautilusEngine& engine) {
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
		CHECK(engine.registerFunction(reversed)(1) == 4321);

		std::function<val<int32_t>(val<int32_t>)> rotated = [&](val<int32_t> x) {
			std::array<val<int32_t>, 4> values {x, x + 1, x + 2, x + 3};
			std::rotate(values.begin(), values.begin() + 1, values.end());
			return digits(values);
		};
		CHECK(engine.registerFunction(rotated)(1) == 2341);

		std::function<val<int32_t>(val<int32_t>)> inserted = [&](val<int32_t> x) {
			std::vector<val<int32_t>> values {x, x + 1, x + 2};
			values.reserve(8);
			values.insert(values.begin(), x + 8);
			values.erase(values.begin() + 1);
			return digits(values);
		};
		CHECK(engine.registerFunction(inserted)(1) == 923);
	});
}

TEST_CASE("A cast pointer is independent of its source", "[aliasing]") {
	std::array<int32_t, 8> data {0, 1, 2, 3, 4, 5, 6, 7};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto castAdvanced = engine.registerFunction(+[](val<int32_t*> p) {
			auto bytes = static_cast<val<uint8_t*>>(p);
			bytes += 4;
			return val<int32_t>(*p) * 10 + val<int32_t>(*static_cast<val<int32_t*>>(bytes));
		});
		CHECK(castAdvanced(&data[2]) == 23);

		auto voidAssigned = engine.registerFunction(+[](val<int32_t*> p, val<int32_t*> q) {
			val<void*> erased = p;
			erased = q;
			return val<int32_t>(*p) * 10 + val<int32_t>(*static_cast<val<int32_t*>>(erased));
		});
		CHECK(voidAssigned(&data[2], &data[5]) == 25);

		auto constAdvanced = engine.registerFunction(+[](val<int32_t*> p) {
			val<int32_t> sum = 0;
			val<const int32_t*> cursor = p;
			for (val<int32_t> i = 0; i < 4; i = i + 1) {
				sum += *cursor;
				++cursor;
			}
			return sum * 10 + *p;
		});
		CHECK(constAdvanced(&data[1]) == 101);

		auto sourceAssigned = engine.registerFunction(+[](val<int32_t*> p, val<int32_t*> q) {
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto sum = engine.registerFunction(+[](val<Node*> list) {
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

} // namespace nautilus::engine
