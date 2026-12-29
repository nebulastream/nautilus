#include "ProgramTest.hpp"
#include "nautilus/select.hpp"
#include <limits>
#include <vector>

// Conditions that are put together from compares and bools, and what reads them: a branch, a `select`, a number that is
// added to something. The asmjit backend keeps them in the flags of the CPU as long as it can.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

/// Two ranges, each a chain of its own, and two bools.
val<int64_t> countRanges(val<int64_t> x, val<int64_t> count, val<bool> a, val<bool> b) {
	val<bool> passes = x <= -5 || (x >= 0 && x <= 3) || (x >= 100 && x <= 5000);
	passes = passes && a && b;
	return count + select(passes, val<int64_t>(1), val<int64_t>(0));
}

val<int32_t> countNotInRanges(val<int32_t> x, val<int32_t> count, val<bool> a) {
	val<bool> inside = (x >= 0 && x <= 3) || (x >= 7 && x < 9) || a;
	return count + select(inside, val<int32_t>(0), val<int32_t>(1));
}

val<int64_t> branchOnRanges(val<int64_t> x, val<int64_t> y, val<bool> a) {
	val<int64_t> result = 1;
	if ((x > 1 && y > 1) || (x < -1 && y < -1)) {
		result = 2;
	}
	if ((a || x == y) && (y == 0 || a)) {
		result = result + 10;
	}
	return result;
}

val<int64_t> selectOnRanges(val<int64_t> x, val<int64_t> y, val<double> f, val<bool> a) {
	val<bool> either = (x > 1 && f < 2.5) || (y < 1 && f >= 0.0);
	return select(either && a, x, y);
}

/// One compare that three conditions read, and a condition of bools alone.
val<int64_t> sharedCompare(val<int64_t> x, val<int64_t> y, val<bool> a, val<bool> b) {
	val<bool> less = x < y;
	val<int64_t> first = x + select(less && a, val<int64_t>(1), val<int64_t>(0));
	val<int64_t> second = y + select(less || b, val<int64_t>(1), val<int64_t>(0));
	val<int64_t> third = select(less && y > 3, first, second);
	return first * 1000 + second * 10 + third + select(a && b, val<int64_t>(1), val<int64_t>(0));
}

/// A bool that the loop carries, next to the count.
val<int64_t> foundInLoop(val<int64_t*> values, val<int64_t> n, val<int64_t> key) {
	val<bool> found = false;
	val<int64_t> count = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = values[i];
		found = found || (v >= key && v <= key + 1) || v == 77;
		count = count + select(found && v != key, val<int64_t>(1), val<int64_t>(0));
	}
	return select(found, count, val<int64_t>(-1));
}

template <typename T>
val<T> boolAsNumber(val<bool> a) {
	return select(a, val<T>(1), val<T>(0)) * val<T>(3) + select(a, val<T>(0), val<T>(1));
}

/// Conversions of conditions, and additions that could also be an address or a scaled index.
template <typename T>
val<T> addedConditions(val<T> x, val<T> y, val<bool> a) {
	val<T> sum = x + static_cast<val<T>>(x < y);
	sum = sum + static_cast<val<T>>(a);
	sum = x * val<T>(8) + static_cast<val<T>>(sum == y) + sum;
	sum = val<T>(5) + static_cast<val<T>>(sum > y) + sum;
	sum = sum + (static_cast<val<T>>(x == y) + static_cast<val<T>>(y > x));
	return sum;
}

val<int64_t> conditionInIndex(val<int64_t*> values, val<int64_t> i, val<int64_t> x) {
	val<int64_t> index = i + select(x > 4, val<int64_t>(1), val<int64_t>(0));
	return values[index] + values[index + select(x > 6 && x < 9, val<int64_t>(0), val<int64_t>(1))];
}

const std::vector<int64_t> values = {-1000000007, -6, -5, -1, 0, 1, 3, 4, 7, 8, 9, 99, 100, 5000, 5001};

} // namespace

PROGRAM_TEST("condition-chain-tests/countRanges", countRanges) {
	for (const auto x : values) {
		for (const bool a : {false, true}) {
			for (const bool b : {false, true}) {
				const bool passes = (x <= -5 || (x >= 0 && x <= 3) || (x >= 100 && x <= 5000)) && a && b;
				INFO(x << " " << a << " " << b);
				REQUIRE(f(x, 41, a, b) == 41 + (passes ? 1 : 0));
			}
		}
	}
}

PROGRAM_TEST("condition-chain-tests/countNotInRanges", countNotInRanges) {
	for (const auto v : values) {
		const auto x = static_cast<int32_t>(v);
		for (const bool a : {false, true}) {
			const bool inside = (x >= 0 && x <= 3) || (x >= 7 && x < 9) || a;
			INFO(x << " " << a);
			REQUIRE(f(x, -1, a) == (inside ? -1 : 0));
		}
	}
}

PROGRAM_TEST("condition-chain-tests/branchOnRanges", branchOnRanges) {
	for (const auto x : values) {
		for (const auto y : values) {
			for (const bool a : {false, true}) {
				const int64_t first = (x > 1 && y > 1) || (x < -1 && y < -1) ? 2 : 1;
				INFO(x << " " << y << " " << a);
				REQUIRE(f(x, y, a) == first + ((a || x == y) && (y == 0 || a) ? 10 : 0));
			}
		}
	}
}

PROGRAM_TEST("condition-chain-tests/selectOnRanges", selectOnRanges) {
	for (const auto x : values) {
		for (const auto y : {int64_t {-2}, int64_t {0}, int64_t {1}, int64_t {6}}) {
			for (const double z : {-1.0, 0.0, 2.4, 2.5, std::numeric_limits<double>::quiet_NaN()}) {
				for (const bool a : {false, true}) {
					INFO(x << " " << y << " " << z << " " << a);
					REQUIRE(f(x, y, z, a) == (((x > 1 && z < 2.5) || (y < 1 && z >= 0.0)) && a ? x : y));
				}
			}
		}
	}
}

PROGRAM_TEST("condition-chain-tests/sharedCompare", sharedCompare) {
	for (const auto x : values) {
		for (const auto y : values) {
			for (const bool a : {false, true}) {
				for (const bool b : {false, true}) {
					const int64_t first = x + (x < y && a), second = y + (x < y || b);
					INFO(x << " " << y << " " << a << " " << b);
					REQUIRE(f(x, y, a, b) ==
					        first * 1000 + second * 10 + (x < y && y > 3 ? first : second) + (a && b));
				}
			}
		}
	}
}

PROGRAM_TEST("condition-chain-tests/foundInLoop", foundInLoop) {
	auto data = values;
	data.push_back(77);
	data.push_back(5);
	for (const int64_t key : {int64_t {-6}, int64_t {3}, int64_t {5}, int64_t {6000}}) {
		for (const size_t n : {size_t {0}, size_t {3}, data.size() - 2, data.size()}) {
			bool found = false;
			int64_t count = 0;
			for (size_t i = 0; i < n; ++i) {
				found = found || (data[i] >= key && data[i] <= key + 1) || data[i] == 77;
				count += found && data[i] != key;
			}
			INFO(key << " " << n);
			REQUIRE(f(data.data(), static_cast<int64_t>(n), key) == (found ? count : -1));
		}
	}
}

PROGRAM_TEST("condition-chain-tests/boolAsInt8", boolAsNumber<int8_t>) {
	REQUIRE(f(true) == 3);
	REQUIRE(f(false) == 1);
}
PROGRAM_TEST("condition-chain-tests/boolAsInt32", boolAsNumber<int32_t>) {
	REQUIRE(f(true) == 3);
	REQUIRE(f(false) == 1);
}
PROGRAM_TEST("condition-chain-tests/boolAsUInt64", boolAsNumber<uint64_t>) {
	REQUIRE(f(true) == 3);
	REQUIRE(f(false) == 1);
}

PROGRAM_TEST("condition-chain-tests/addedConditionsInt64", addedConditions<int64_t>) {
	for (const auto x : values) {
		for (const auto y : values) {
			for (const bool a : {false, true}) {
				int64_t sum = x + (x < y);
				sum = sum + a;
				sum = x * 8 + (sum == y) + sum;
				sum = 5 + (sum > y) + sum;
				sum = sum + ((x == y) + (y > x));
				INFO(x << " " << y << " " << a);
				REQUIRE(f(x, y, a) == sum);
			}
		}
	}
}
PROGRAM_TEST("condition-chain-tests/addedConditionsUInt32", addedConditions<uint32_t>) {
	for (const uint32_t x : {0u, 1u, 7u, 0x7fffffffu, 0xfffffffeu, 0xffffffffu}) {
		for (const uint32_t y : {0u, 1u, 8u, 0x80000000u, 0xffffffffu}) {
			for (const bool a : {false, true}) {
				uint32_t sum = x + (x < y);
				sum = sum + a;
				sum = x * 8 + (sum == y) + sum;
				sum = 5 + (sum > y) + sum;
				sum = sum + ((x == y) + (y > x));
				INFO(x << " " << y << " " << a);
				REQUIRE(f(x, y, a) == sum);
			}
		}
	}
}

PROGRAM_TEST("condition-chain-tests/conditionInIndex", conditionInIndex) {
	int64_t data[] = {1, 20, 300, 4000};
	for (int64_t i : {0, 1}) {
		for (int64_t x : {4, 5, 7, 9}) {
			const int64_t index = i + (x > 4);
			INFO(i << " " << x);
			REQUIRE(f(data, i, x) == data[index] + data[index + (x > 6 && x < 9 ? 0 : 1)]);
		}
	}
}

} // namespace nautilus::engine
