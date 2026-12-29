#include "ProgramTest.hpp"
#include <limits>
#include <vector>

// Branches on bools that other branches decide: `if (a && b)`, `while (flag)`. The trace merges the ways to such a bool
// in a block that only tests it, and the asmjit backend lets the branches before it skip that block. With an operation
// on both sides, so that no conditional moves replace the branches.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

/// The way to the right side is known, and on the way to the left one the last compare decides.
val<int64_t> bothOf(val<int64_t> x, val<int64_t> y) {
	val<bool> both = false;
	if (x > 3) {
		both = y > 3;
	}
	if (both) {
		return x * y;
	}
	return x - y * 7;
}

val<int64_t> bothOrThird(val<int64_t> x, val<int64_t> y, val<int64_t> z) {
	val<bool> holds = false;
	if (x > 3) {
		holds = y > 3;
	}
	if (!holds) {
		holds = z == x;
	}
	if (holds) {
		return x * y + z;
	}
	return z * 5 - y;
}

/// The bool is a number, too, and is read again behind the branch on it.
val<int64_t> readAgain(val<int64_t> x, val<int64_t> y) {
	val<bool> flag = true;
	val<int64_t> result = y;
	if (x > 0) {
		flag = y < x;
		result = x * 3;
	}
	if (flag) {
		result = result * y + 1;
	}
	if (flag) {
		return result * x;
	}
	return result - x * y;
}

/// Leaves the loop by a flag that is set on some of its ways.
val<int64_t> untilFound(val<int64_t*> values, val<int64_t> n, val<int64_t> key) {
	val<bool> goesOn = n > 0;
	val<int64_t> i = 0, sum = 0;
	while (goesOn) {
		val<int64_t> v = values[i];
		i = i + 1;
		if (v == key) {
			goesOn = false;
		} else {
			sum = sum * 3 + v;
			goesOn = i < n;
		}
	}
	return sum * 100 + i;
}

/// Two loops, the inner one of which decides about both; the values of the last round are read behind the loops.
val<int64_t> nestedFlags(val<int64_t> n, val<int64_t> limit) {
	val<int64_t> sum = 0, last = -1;
	val<bool> outer = true;
	val<int64_t> i = 0;
	while (outer) {
		val<bool> inner = true;
		val<int64_t> j = 0;
		while (inner) {
			last = sum;
			sum = sum + i * j + 1;
			j = j + 1;
			inner = j < n;
			if (sum > limit) {
				inner = false;
				outer = false;
			}
		}
		i = i + 1;
		if (outer) {
			outer = i < n;
		}
	}
	return sum * 1000 + last * 10 + i;
}

/// Doubles: a compare with NaN is false, and so is its opposite.
val<double> rangeOfDoubles(val<double> x, val<double> low, val<double> high) {
	val<bool> inside = false;
	if (x >= low) {
		inside = x < high;
	}
	if (inside) {
		return x * 2.0;
	}
	return low - high;
}

const std::vector<int64_t> values = {-9, -1, 0, 1, 3, 4, 5, 1000003};

} // namespace

PROGRAM_TEST("branch-threading-tests/bothOf", bothOf) {
	for (const auto x : values) {
		for (const auto y : values) {
			INFO(x << " " << y);
			REQUIRE(f(x, y) == (x > 3 && y > 3 ? x * y : x - y * 7));
		}
	}
}

PROGRAM_TEST("branch-threading-tests/bothOrThird", bothOrThird) {
	for (const auto x : values) {
		for (const auto y : values) {
			for (const auto z : values) {
				INFO(x << " " << y << " " << z);
				REQUIRE(f(x, y, z) == ((x > 3 && y > 3) || z == x ? x * y + z : z * 5 - y));
			}
		}
	}
}

PROGRAM_TEST("branch-threading-tests/readAgain", readAgain) {
	for (const auto x : values) {
		for (const auto y : values) {
			const bool flag = x > 0 ? y < x : true;
			// (unsigned: the product of the largest ones wraps around)
			const auto ux = static_cast<uint64_t>(x), uy = static_cast<uint64_t>(y);
			const uint64_t first = x > 0 ? ux * 3 : uy;
			INFO(x << " " << y);
			REQUIRE(f(x, y) == static_cast<int64_t>(flag ? (first * uy + 1) * ux : first - ux * uy));
		}
	}
}

PROGRAM_TEST("branch-threading-tests/untilFound", untilFound) {
	std::vector<int64_t> data = {4, 7, -2, 9, 11, 5};
	for (const int64_t key : {4, -2, 5, 6}) {
		for (const int64_t n : {-1, 0, 1, 3, 6}) {
			int64_t sum = 0, i = 0;
			for (bool goesOn = n > 0; goesOn;) {
				const int64_t v = data[static_cast<size_t>(i++)];
				goesOn = v != key && i < n;
				sum = v == key ? sum : sum * 3 + v;
			}
			INFO(key << " " << n);
			REQUIRE(f(data.data(), n, key) == sum * 100 + i);
		}
	}
}

PROGRAM_TEST("branch-threading-tests/nestedFlags", nestedFlags) {
	for (const int64_t n : {0, 1, 2, 5}) {
		for (const int64_t limit : {0, 3, 17, 1000}) {
			int64_t sum = 0, last = -1, i = 0;
			for (bool outer = true; outer; outer = outer && i < n) {
				int64_t j = 0;
				for (bool inner = true; inner;) {
					last = sum;
					sum += i * j + 1;
					inner = ++j < n && sum <= limit;
					outer = sum <= limit;
				}
				++i;
			}
			INFO(n << " " << limit);
			REQUIRE(f(n, limit) == sum * 1000 + last * 10 + i);
		}
	}
}

PROGRAM_TEST("branch-threading-tests/rangeOfDoubles", rangeOfDoubles) {
	const double nan = std::numeric_limits<double>::quiet_NaN();
	for (const double x : {-1.0, 0.0, 0.5, 2.0, 3.0, nan}) {
		for (const double low : {0.0, nan}) {
			for (const double high : {2.0, nan}) {
				const double expected = x >= low && x < high ? x * 2.0 : low - high;
				const double result = f(x, low, high);
				INFO(x << " " << low << " " << high);
				REQUIRE((result == expected || (result != result && expected != expected)));
			}
		}
	}
}

} // namespace nautilus::engine
