#include "ExceptionFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::testing {

PROGRAM_TEST("exception-handling-tests/withoutCleanup", exceptionCallWithoutCleanup) {
	REQUIRE_THROWS_AS(f(), std::runtime_error);
}

PROGRAM_TEST("exception-handling-tests/withCleanup", exceptionCallWithCleanup) {
	REQUIRE_THROWS_AS(f(), std::runtime_error);
}

PROGRAM_TEST("exception-handling-tests/withTwoCleanups", exceptionCallWithTwoCleanups) {
	REQUIRE_THROWS_AS(f(), std::runtime_error);
}

PROGRAM_TEST("exception-handling-tests/noexceptWithCleanup", exceptionCallNoexceptWithCleanup) {
	REQUIRE(f() == 42);
}

} // namespace nautilus::testing
