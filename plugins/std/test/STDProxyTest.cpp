
#include "ProgramTest.hpp"
#include "nautilus/std/cmath.h"
#include "nautilus/std/cstdlib.h"
#include <cstdlib>
#include <cstring>

namespace nautilus::engine {

template <typename T>
val<T> absTest(val<T> x) {
	return abs(x);
}

template <typename T>
val<T> sinTest(val<T> x) {
	return sin(x);
}

auto getInt(val<const char*> str) {
	return atoi(str);
}

/// The sum of the `count` elements of an array from `calloc`, or -1 if there is no array.
val<int64_t> callocSum(val<size_t> count) {
	val<void*> memory = calloc(count, val<size_t>(sizeof(int64_t)));
	if (memory == nullptr) {
		return val<int64_t>(-1);
	}
	auto values = static_cast<val<int64_t*>>(memory);
	val<int64_t> sum = 0;
	for (val<size_t> i = 0; i < count; i = i + 1) {
		sum = sum + values[i];
	}
	free(memory);
	return sum;
}

PROGRAM_TEST("cstdlib/calloc", callocSum) {
	// leave blocks of the sizes that the calls below ask for in the allocator, with every bit set
	for (size_t count : {size_t(100), size_t(64)}) {
		void* dirty = std::malloc(count * sizeof(int64_t));
		std::memset(dirty, 0xFF, count * sizeof(int64_t));
		std::free(dirty);
	}
	// 100 is no alignment, 64 is one: `calloc` has to take neither as such
	REQUIRE(f(size_t(100)) == 0);
	REQUIRE(f(size_t(64)) == 0);
}

PROGRAM_TEST("cstdlib/atoi", getInt) {
	REQUIRE(f("42") == 42);
	REQUIRE(f("0") == 0);
}

PROGRAM_TEST("cmath/abs_f", absTest<float>) {
	REQUIRE(f(1.0f) == 1.f);
	REQUIRE(f(0.f) == 0.f);
	REQUIRE(f(-1.f) == 1.f);
	REQUIRE(f(INFINITY) == INFINITY);
}

PROGRAM_TEST("cmath/abs_d", absTest<double>) {
	REQUIRE(f(1.0) == 1.);
	REQUIRE(f(0.) == 0.);
	REQUIRE(f(-1.) == 1.);
	REQUIRE(f((double) INFINITY) == (double) INFINITY);
}

PROGRAM_TEST("cmath/sin_f", sinTest<float>) {
	REQUIRE(f(1.0f) == std::sin(1.0f));
	REQUIRE(f(0.f) == std::sin(0.f));
	REQUIRE(f(-1.f) == std::sin(-1.f));
	REQUIRE(std::isnan(f(INFINITY)));
}

PROGRAM_TEST("cmath/sin_d", sinTest<double>) {
	REQUIRE(f(1.0) == std::sin(1.0));
	REQUIRE(f(0.) == std::sin(0.));
	REQUIRE(f(-1.0) == std::sin(-1.0));
	REQUIRE(std::isnan(f((double) INFINITY)));
}

} // namespace nautilus::engine
