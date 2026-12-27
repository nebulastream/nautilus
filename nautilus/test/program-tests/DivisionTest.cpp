// The folding rules of D10 (docs/plans/nautilus-0.4/06-semantics.md §4, M6.1) end to end: a division by 1, a divisor
// that a range proof keeps from 0, and the constant zero divisor that always throws, on every backend.
#include "ProgramTest.hpp"
#include <cstdint>

namespace nautilus {
namespace {

val<int64_t> byOne(val<int64_t> x) {
	return x / val<int64_t>(1) + x % val<int64_t>(1);
}

// `(y & 0xff) + 1` is in 1..256: the check is dropped, the result is the same
val<int64_t> byBoundedDivisor(val<int64_t> x, val<int64_t> y) {
	val<int64_t> divisor = (y & val<int64_t>(0xff)) + val<int64_t>(1);
	return x / divisor + x % divisor;
}

val<int64_t> byZero(val<int64_t> x) {
	return (x * val<int64_t>(3)) / val<int64_t>(0);
}

val<int64_t> byVariable(val<int64_t> x, val<int64_t> y) {
	return x / y;
}

} // namespace

// (not the interpreter, which does plain C++ arithmetic on the values)
PROGRAM_TEST_WITH("division-tests/byOne", ({.interpreter = false}), byOne) {
	REQUIRE(f(-7) == -7);
}

PROGRAM_TEST_WITH("division-tests/byBoundedDivisor", ({.interpreter = false}), byBoundedDivisor) {
	for (int64_t x : {int64_t {-1000}, int64_t {0}, int64_t {12345}}) {
		for (int64_t y : {int64_t {0}, int64_t {6}, int64_t {255}, int64_t {-1}}) {
			const int64_t divisor = (y & 0xff) + 1;
			REQUIRE(f(x, y) == x / divisor + x % divisor);
		}
	}
}

PROGRAM_TEST_WITH("division-tests/byZero", ({.interpreter = false}), byZero) {
	REQUIRE_THROWS_WITH(f(5), Catch::Matchers::ContainsSubstring("division"));
}

PROGRAM_TEST_WITH("division-tests/byVariable", ({.interpreter = false}), byVariable) {
	REQUIRE(f(9, 3) == 3);
	REQUIRE_THROWS_WITH(f(9, 0), Catch::Matchers::ContainsSubstring("division"));
	REQUIRE_THROWS_WITH(f(INT64_MIN, -1), Catch::Matchers::ContainsSubstring("division"));
}

} // namespace nautilus
