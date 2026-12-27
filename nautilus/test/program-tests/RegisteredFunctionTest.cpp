#include "ProgramTest.hpp"
#include <functional>

// What an engine registers besides function pointers: lambdas, closures and bound member functions.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

struct Adder {
	int32_t state = 0;

	val<int32_t> addTwenty(val<int32_t> x) {
		return x + 20;
	}
	val<int32_t> addState(val<int32_t> x) {
		return x + state;
	}
};

const std::function<val<int32_t>(val<int32_t>)> lambda = [](val<int32_t> x) {
	return x;
};
const std::function<val<int32_t>(val<int32_t>)> closure = [captured = 42](val<int32_t> x) {
	return x + captured;
};
const std::function<val<int8_t>(val<int8_t*>)> loadLambda = [](val<int8_t*> pointer) -> val<int8_t> {
	return *pointer;
};
const std::function<val<int8_t>(val<int8_t**>)> loadTwiceLambda = [](val<int8_t**> pointer) -> val<int8_t> {
	val<int8_t*> inner = *pointer;
	return *inner;
};
const std::function<void(val<int8_t*>)> voidLambda = [](val<int8_t*> pointer) {
	*pointer = 42;
};

Adder adder {.state = 100};
const std::function<val<int32_t>(val<int32_t>)> boundMember =
    std::bind(&Adder::addTwenty, &adder, std::placeholders::_1);
const std::function<val<int32_t>(val<int32_t>)> boundMemberWithState =
    std::bind(&Adder::addState, &adder, std::placeholders::_1);

} // namespace

PROGRAM_TEST("registered-function-tests/lambda", lambda) {
	REQUIRE(f(42) == 42);
	REQUIRE(f(1) == 1);
}

PROGRAM_TEST("registered-function-tests/closure", closure) {
	REQUIRE(f(42) == 84);
	REQUIRE(f(1) == 43);
}

PROGRAM_TEST("registered-function-tests/loadLambda", loadLambda) {
	int8_t value = 42;
	REQUIRE(f(&value) == 42);
}

PROGRAM_TEST("registered-function-tests/loadTwiceLambda", loadTwiceLambda) {
	int8_t value = 42;
	int8_t* pointer = &value;
	REQUIRE(f(&pointer) == 42);
}

PROGRAM_TEST("registered-function-tests/voidLambda", voidLambda) {
	int8_t value = 1;
	f(&value);
	REQUIRE(value == 42);
}

PROGRAM_TEST("registered-function-tests/boundMember", boundMember) {
	REQUIRE(f(42) == 62);
	REQUIRE(f(1) == 21);
}

PROGRAM_TEST("registered-function-tests/boundMemberWithState", boundMemberWithState) {
	REQUIRE(f(42) == 142);
	REQUIRE(f(1) == 101);
}

} // namespace nautilus::engine
