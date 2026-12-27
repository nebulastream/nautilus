#include "EnumFunction.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("enum-tests/callEnumClassFunction", callEnumClassFunction) {
	REQUIRE(f(LogLevel::LOG_DEBUG) == 6);
	REQUIRE(f(LogLevel::LOG_NONE) == 1);
}

PROGRAM_TEST("enum-tests/handleEnumLogLevel", handleEnumLogLevel) {
	REQUIRE(f(LogLevel::LOG_INFO));
	REQUIRE(f(LogLevel::LOG_DEBUG));
	REQUIRE(!f(LogLevel::LOG_NONE));
}

PROGRAM_TEST("enum-tests/callEnumFunction", callEnumFunction) {
	REQUIRE(f(Color::BLUE) == 42);
	REQUIRE(f(Color::GREEN) == 1);
}

PROGRAM_TEST("enum-tests/handleEnum", handleEnum) {
	REQUIRE(f(Color::BLUE) == 1);
	REQUIRE(f(Color::GREEN) == 0);
}

PROGRAM_TEST("enum-tests/handleEnumNotEqual", handleEnumNotEqual) {
	REQUIRE(f(Color::BLUE) == 0);
	REQUIRE(f(Color::GREEN) == 1);
}

PROGRAM_TEST("enum-tests/handleEnumLogLevelNotEqual", handleEnumLogLevelNotEqual) {
	REQUIRE(!f(LogLevel::LOG_INFO));
	REQUIRE(!f(LogLevel::LOG_DEBUG));
	REQUIRE(f(LogLevel::LOG_NONE));
}

PROGRAM_TEST("enum-tests/compareConstEnums", compareConstEnums) {
	REQUIRE(f(Color::BLUE, Color::BLUE));
	REQUIRE(f(Color::BLUE, Color::GREEN));
}

PROGRAM_TEST("enum-tests/isEnum", isEnum) {
	REQUIRE(f(Color::BLUE) == 1);
	REQUIRE(f(Color::GREEN) == 2);
}

// A function that returns a val of an enum cannot be called through an engine without a backend: "ModuleFunction type
// mismatch", as the interpreted function returns a val<Color> and the call expects one of the underlying type.
PROGRAM_TEST_WITH("enum-tests/getEnum", ({.interpreter = false}), getEnum) {
	REQUIRE(f() == Color::BLUE);
}

} // namespace nautilus::engine
