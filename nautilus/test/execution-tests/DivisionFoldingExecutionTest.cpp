// The folding rules of D10 (docs/plans/nautilus-0.4/06-semantics.md §4, M6.1) end to end: a division by 1, a divisor
// that a range proof keeps from 0, and the constant zero divisor that always throws, on every backend.
#include "ExecutionTest.hpp"
#include "nautilus/config.hpp"

#ifdef ENABLE_TRACING

#include <catch2/catch_all.hpp>
#include <cstdint>
#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>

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

TEST_CASE("division folding: identities, proven divisors and the constant zero divisor", "[d10][fold]") {
	// not the interpreter (plain C++ arithmetic on the values) and not the 0.3 pipeline: D10 is the 0.4 semantics
	for (const auto& backend : testing::availableBackends()) {
		if (backend.rfind("legacy-", 0) == 0) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			auto one = engine.registerFunction(byOne);
			REQUIRE(one(-7) == -7);
			auto bounded = engine.registerFunction(byBoundedDivisor);
			for (int64_t x : {int64_t {-1000}, int64_t {0}, int64_t {12345}}) {
				for (int64_t y : {int64_t {0}, int64_t {6}, int64_t {255}, int64_t {-1}}) {
					const int64_t divisor = (y & 0xff) + 1;
					REQUIRE(bounded(x, y) == x / divisor + x % divisor);
				}
			}
			auto zero = engine.registerFunction(byZero);
			REQUIRE_THROWS_WITH(zero(5), Catch::Matchers::ContainsSubstring("division"));
			auto variable = engine.registerFunction(byVariable);
			REQUIRE(variable(9, 3) == 3);
			REQUIRE_THROWS_WITH(variable(9, 0), Catch::Matchers::ContainsSubstring("division"));
			REQUIRE_THROWS_WITH(variable(INT64_MIN, -1), Catch::Matchers::ContainsSubstring("division"));
		}
	}
}

} // namespace nautilus

#endif // ENABLE_TRACING
