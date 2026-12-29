
#include "ProgramTest.hpp"
#include "nautilus/std/cmath.h"
#include "nautilus/std/cstdlib.h"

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
