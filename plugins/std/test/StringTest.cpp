
#include "ProgramTest.hpp"
#include "nautilus/std/string.h"

namespace nautilus::engine {

void stringAppendCopy(val<char*> output) {
	val<std::string> str;
	str = str.append("test");
	str.copy(output, str.size());
}

void stringAppendOpCopy(val<char*> output) {
	val<std::string> str;
	str += output;
	str.copy(output, str.size());
}

val<std::string*> stringFromPtrReturnPtr(val<const char*> input) {
	// creates a new string object on the input
	val<std::string> str = val<std::string>(input);
	// releases the underling pointer -> now it is free and needs to be managed by the callee.
	return str.release();
}

val<std::string*> stringReturnPtr() {
	// creates a new string object on the input
	val<std::string> str = "input";
	// releases the underling pointer -> now it is free and needs to be managed by the callee.
	return str.release();
}

PROGRAM_TEST("string/stringAppendCopy", stringAppendCopy) {
	auto array = std::array<char, 42>();
	f(array.data());
	auto s = std::string(array.data());
	REQUIRE(s == "test");
}

PROGRAM_TEST("string/stringFromPtrReturnPtr", stringFromPtrReturnPtr) {
	std::string source = "HelloWorld";
	auto str = f(source.c_str());
	REQUIRE(*str == source);
	delete str;
}

PROGRAM_TEST("string/stringReturnPtr", stringReturnPtr) {
	std::string source = "input";
	auto str = f();
	REQUIRE(*str == source);
	delete str;
}

PROGRAM_TEST("string/stringAppendOpCopy", stringAppendOpCopy) {
	auto array = std::array<char, 42> {"input"};
	f(array.data());
	REQUIRE(std::string(array.data()) == "input");
}

} // namespace nautilus::engine
