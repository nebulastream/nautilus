#include "ProgramTest.hpp"
#include "RegionFunctions.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("region-tests/regionNamed", regionNamed) {
	REQUIRE(f(int64_t(0)) == 42);
	REQUIRE(f(int64_t(-42)) == 0);
}

PROGRAM_TEST("region-tests/regionUnnamed", regionUnnamed) {
	REQUIRE(f(int64_t(0)) == 42);
	REQUIRE(f(int64_t(-42)) == 0);
}

PROGRAM_TEST("region-tests/regionNested", regionNested) {
	REQUIRE(f(int64_t(0)) == 3);
	REQUIRE(f(int64_t(-3)) == 0);
}

PROGRAM_TEST("region-tests/regionBranch", regionBranch) {
	REQUIRE(f(int64_t(1)) == 11);
	REQUIRE(f(int64_t(0)) == 21);
}

} // namespace nautilus::engine
