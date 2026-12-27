
#include "ProgramTest.hpp"
#include "nautilus/select.hpp"
#include "nautilus/std/string.h"
#include "nautilus/std/string_view.h"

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

// --- Who deletes a string, on the normal path and when a call throws (the leaks show in the sanitizer builds) ---

namespace {

// longer than what a string keeps inside of itself
constexpr const char* LONG = "a string that is allocated on the heap";
const auto LONG_SIZE = std::string(LONG).size();

val<char> stringAtOutOfRange(val<const char*> text, val<size_t> index) {
	val<std::string> str(text);
	val<std::string> other(text);
	str += "!";
	return other.at(index);
}

val<size_t> stringThrowsInConstruction(val<bool> fails) {
	val<std::string> first(LONG);
	val<std::string> second(invoke(
	    +[](bool fails) { return fails ? throw std::runtime_error("expected") : new std::string(LONG); }, fails));
	return first.size() + second.size();
}

val<size_t> stringCopied(val<const char*> text, val<size_t> index) {
	val<std::string> str(text);
	val<std::string> copy = str;
	val<std::string> assigned;
	assigned = str;
	copy += "!";
	assigned += "??";
	str.at(index);
	return str.size() * 10000 + copy.size() * 100 + assigned.size();
}

val<size_t> stringAssignedInLoop(val<size_t> n, val<size_t> index) {
	val<std::string> last(LONG);
	for (val<size_t> i = 0; i < n; i = i + 1) {
		val<std::string> current("x");
		current.append(i, val<char>('y'));
		last = current;
		last.at(index);
	}
	return last.size();
}

val<std::string*> stringReleasedInBranch(val<const char*> text, val<bool> release, val<size_t> index) {
	val<std::string> str(text);
	val<std::string*> result(nullptr);
	if (release) {
		result = str.release();
		str = val<std::string>(text);
	}
	str.at(index);
	return result;
}

} // namespace

PROGRAM_TEST("string/stringAtOutOfRange", stringAtOutOfRange) {
	REQUIRE(f(LONG, 2) == 's');
	REQUIRE_THROWS_AS(f(LONG, 100), std::out_of_range);
}

PROGRAM_TEST("string/stringThrowsInConstruction", stringThrowsInConstruction) {
	REQUIRE(f(false) == 2 * LONG_SIZE);
	REQUIRE_THROWS_AS(f(true), std::runtime_error);
}

PROGRAM_TEST("string/stringCopied", stringCopied) {
	REQUIRE(f("abc", 0) == 30405);
	REQUIRE(f(LONG, 0) == LONG_SIZE * 10101 + 102);
	REQUIRE_THROWS_AS(f(LONG, 100), std::out_of_range);
}

PROGRAM_TEST("string/stringAssignedInLoop", stringAssignedInLoop) {
	REQUIRE(f(0, 0) == LONG_SIZE);
	REQUIRE(f(40, 0) == 40);
	REQUIRE_THROWS_AS(f(40, 1), std::out_of_range);
}

PROGRAM_TEST("string/stringReleasedInBranch", stringReleasedInBranch) {
	REQUIRE(f(LONG, false, 0) == nullptr);
	std::unique_ptr<std::string> released(f(LONG, true, 0));
	REQUIRE(*released == LONG);
	REQUIRE_THROWS_AS(f(LONG, false, 100), std::out_of_range);
}

// --- string_view ---

namespace {

val<char> stringViewAt(val<const char*> text, val<size_t> index) {
	val<std::string_view> view(text);
	return view.at(index);
}

val<size_t> stringViewCopied(val<const char*> text, val<size_t> count) {
	val<std::string_view> view(text, count);
	val<std::string_view> copy = view;
	copy.remove_prefix(1);
	val<std::string_view> assigned;
	val<bool> emptyBefore = assigned.empty();
	assigned = copy;
	assigned.remove_suffix(1);
	val<size_t> sizes = view.size() * 100 + copy.size() * 10 + assigned.size();
	return select(emptyBefore, sizes, val<size_t>(0));
}

val<size_t> stringViewOfString(val<const char*> text) {
	val<std::string> str(text);
	val<std::string_view> view = str;
	return view.size();
}

} // namespace

PROGRAM_TEST("string/stringViewAt", stringViewAt) {
	REQUIRE(f("abc", 2) == 'c');
	REQUIRE_THROWS_AS(f("abc", 3), std::out_of_range);
}

// A view is a value: a copy changes on its own.
PROGRAM_TEST("string/stringViewCopied", stringViewCopied) {
	REQUIRE(f("abcdef", 4) == 432);
	REQUIRE(f("xy", 2) == 210);
}

PROGRAM_TEST("string/stringViewOfString", stringViewOfString) {
	REQUIRE(f("abc") == 3);
	REQUIRE(f("") == 0);
}

} // namespace nautilus::engine
