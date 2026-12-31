
#include "ProgramTest.hpp"
#include "nautilus/std/cstring.h"
#include "nautilus/std/string.h"
#include "nautilus/std/string_view.h"
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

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

// ---- the members at the edges of a string: empty, one character, the capacity of the small buffer
// ---------------------

val<size_t> stringSizes(val<const char*> input, val<size_t*> out) {
	val<std::string> str(input);
	out[0] = str.size();
	out[1] = str.length();
	out[2] = str.capacity();
	out[3] = str.max_size();
	out[4] = static_cast<val<size_t>>(str.empty());
	return strlen(str.c_str());
}

// front, back and operator[] of a string that is not empty; [size()] is the terminator
val<int32_t> stringEnds(val<const char*> input) {
	val<std::string> str(input);
	val<int32_t> front = static_cast<val<int32_t>>(str.front());
	val<int32_t> back = static_cast<val<int32_t>>(str.back());
	val<int32_t> terminator = static_cast<val<int32_t>>(str[str.size()]);
	val<int32_t> first = static_cast<val<int32_t>>(*str.data());
	return front * 65536 + back * 256 + terminator + (first - front);
}

val<char> stringAt(val<const char*> input, val<size_t> index) {
	val<std::string> str(input);
	return str.at(index);
}

val<size_t> stringClear(val<const char*> input) {
	val<std::string> str(input);
	val<size_t> capacity = str.capacity();
	str.clear();
	// cleared, with its storage
	return str.size() + static_cast<val<size_t>>(!str.empty()) + static_cast<val<size_t>>(str.capacity() < capacity);
}

val<size_t> stringReserve(val<size_t> capacity) {
	val<std::string> str;
	str.reserve(capacity);
	return str.capacity();
}

void stringInsert(val<const char*> input, val<size_t> index, val<const char*> text, val<char*> output) {
	val<std::string> str(input);
	str.insert(index, text);
	str.insert(val<size_t>(0), val<size_t>(2), val<char>('#'));
	str.copy(output, str.size());
}

val<size_t> stringAppends(val<const char*> input, val<size_t> count, val<char*> output) {
	val<std::string> str(input);
	val<std::string> other(input);
	str.append(count, val<char>('x'));
	str.append(other);
	str.append(other, val<size_t>(1), count);
	str += other;
	str += input;
	str.append(output, count); // the first characters of the buffer
	str.copy(output, str.size());
	return str.size(); // copy writes no terminator
}

// copy takes at most what follows the position, and does not write a terminator
val<size_t> stringCopyPart(val<const char*> input, val<char*> output, val<size_t> count, val<size_t> position) {
	val<std::string> str(input);
	return str.copy(output, count, position);
}

// The members that check their arguments throw the exception of the library through the compiled code. The string
// belongs to the caller here: a kernel that is left by an exception does not run the destructor of its
// val<std::string>.
val<int32_t> stringChecked(val<std::string*> string, val<int32_t> member, val<size_t> a, val<size_t> b,
                           val<char*> buffer) {
	val<std::string> str(string);
	// in the interpreter the exception unwinds the kernel, and the destructor of `str` would delete the caller's string
	struct Borrowed {
		val<std::string>& string;
		~Borrowed() {
			string.release();
		}
	} const borrowed {str};
	val<int32_t> result = 0;
	if (member == 0) {
		result = static_cast<val<int32_t>>(str.at(a));
	} else if (member == 1) {
		str.reserve(a);
	} else if (member == 2) {
		str.insert(a, val<const char*>(buffer));
	} else if (member == 3) {
		str.insert(a, b, val<char>('#'));
	} else if (member == 4) {
		str.append(str, a, b);
	} else {
		result = static_cast<val<int32_t>>(str.copy(buffer, a, b));
	}
	return result;
}

PROGRAM_TEST("string/stringChecked", stringChecked) {
	const auto none = std::numeric_limits<size_t>::max();
	std::array<char, 16> buffer {"xy"};
	std::string string = "abc";
	// at
	REQUIRE(f(&string, 0, 2, 0, buffer.data()) == 'c');
	REQUIRE_THROWS_AS(f(&string, 0, 3, 0, buffer.data()), std::out_of_range);
	REQUIRE_THROWS_AS(f(&string, 0, none, 0, buffer.data()), std::out_of_range);
	// reserve
	REQUIRE_THROWS_AS(f(&string, 1, none, 0, buffer.data()), std::length_error);
	// insert: the end is a position, one past it is not
	f(&string, 2, 3, 0, buffer.data());
	REQUIRE(string == "abcxy");
	REQUIRE_THROWS_AS(f(&string, 2, 6, 0, buffer.data()), std::out_of_range);
	REQUIRE_THROWS_AS(f(&string, 3, 6, 1, buffer.data()), std::out_of_range);
	REQUIRE_THROWS_AS(f(&string, 3, 0, none, buffer.data()), std::length_error);
	f(&string, 3, 5, 0, buffer.data()); // no character
	REQUIRE(string == "abcxy");
	// append of a part of itself
	f(&string, 4, 5, none, buffer.data()); // from the end: nothing
	REQUIRE(string == "abcxy");
	REQUIRE_THROWS_AS(f(&string, 4, 6, 1, buffer.data()), std::out_of_range);
	f(&string, 4, 3, none, buffer.data());
	REQUIRE(string == "abcxyxy");
	// copy
	REQUIRE(f(&string, 5, 100, 5, buffer.data()) == 2);
	REQUIRE(f(&string, 5, 1, 7, buffer.data()) == 0);
	REQUIRE_THROWS_AS(f(&string, 5, 1, 8, buffer.data()), std::out_of_range);
	// an exception left the string as it was
	REQUIRE(string == "abcxyxy");
	// an empty string
	std::string empty;
	REQUIRE_THROWS_AS(f(&empty, 0, 0, 0, buffer.data()), std::out_of_range);
}

PROGRAM_TEST("string/stringSizes", stringSizes) {
	// 15 and 16 characters: with and without the small buffer of the common implementations
	for (const std::string& text :
	     std::initializer_list<std::string> {"", "a", "123456789012345", "1234567890123456", std::string(1000, 'y')}) {
		CAPTURE(text.size());
		size_t out[5] = {};
		REQUIRE(f(text.c_str(), out) == text.size());
		REQUIRE(out[0] == text.size());
		REQUIRE(out[1] == text.size());
		REQUIRE(out[2] >= text.size());
		REQUIRE(out[3] == text.max_size());
		REQUIRE(out[4] == (text.empty() ? 1 : 0));
	}
	// a string made of a C string ends at the first terminator
	size_t out[5] = {};
	REQUIRE(f("ab\0cd", out) == 2);
}

PROGRAM_TEST("string/stringEnds", stringEnds) {
	REQUIRE(f("a") == 'a' * 65536 + 'a' * 256);
	REQUIRE(f("abc") == 'a' * 65536 + 'c' * 256);
	REQUIRE(f("1234567890123456") == '1' * 65536 + '6' * 256);
}

PROGRAM_TEST("string/stringAt", stringAt) {
	REQUIRE(f("abc", 0) == 'a');
	REQUIRE(f("abc", 2) == 'c');
}

PROGRAM_TEST("string/stringClear", stringClear) {
	REQUIRE(f("") == 0);
	REQUIRE(f("abc") == 0);
	REQUIRE(f(std::string(500, 'z').c_str()) == 0);
}

PROGRAM_TEST("string/stringReserve", stringReserve) {
	REQUIRE(f(0) < 4096); // nothing is reserved for nothing
	REQUIRE(f(1) >= 1);
	REQUIRE(f(4096) >= 4096);
}

PROGRAM_TEST("string/stringInsert", stringInsert) {
	auto insert = [&](const char* input, size_t index, const char* text) {
		std::array<char, 64> output {};
		f(input, index, text, output.data());
		return std::string(output.data());
	};
	REQUIRE(insert("", 0, "") == "##");
	REQUIRE(insert("ad", 1, "bc") == "##abcd");
	REQUIRE(insert("ab", 2, "cd") == "##abcd"); // at the end
	REQUIRE(insert("ab", 0, "") == "##ab");
}

PROGRAM_TEST("string/stringAppends", stringAppends) {
	auto append = [&](const std::string& input, size_t count) {
		std::array<char, 128> output {"0123456789"};
		const auto size = f(input.c_str(), count, output.data());
		return std::string(output.data(), size);
	};
	auto expected = [](const std::string& input, size_t count) {
		std::string str(input);
		str.append(count, 'x');
		str.append(input);
		str.append(input, 1, count);
		str += input;
		str += input.c_str();
		str.append("0123456789", count);
		return str;
	};
	REQUIRE(append("ab", 0) == expected("ab", 0));
	REQUIRE(append("ab", 1) == expected("ab", 1));
	REQUIRE(append("abcdef", 3) == expected("abcdef", 3));
	REQUIRE(append("ab", 9) == expected("ab", 9)); // a count beyond the end of the other string takes its rest
}

PROGRAM_TEST("string/stringCopyPart", stringCopyPart) {
	std::array<char, 8> output;
	output.fill('#');
	REQUIRE(f("abcdef", output.data(), 2, 1) == 2);
	REQUIRE(std::string(output.data(), 4) == "bc##");
	REQUIRE(f("abcdef", output.data(), 100, 4) == 2); // the rest
	REQUIRE(f("abcdef", output.data(), 0, 0) == 0);
	REQUIRE(f("abcdef", output.data(), 5, 6) == 0); // the position of the end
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

// A copy is a string of its own: changing one leaves the other, and each is destroyed once.
val<size_t> stringCopies(val<const char*> input, val<char*> output) {
	val<std::string> original(input);
	val<std::string> copy = original;
	copy.append(val<size_t>(2), val<char>('!'));
	val<std::string> assigned;
	assigned = copy;
	auto& itself = assigned;
	assigned = itself;
	copy.clear();
	val<std::string> moved = std::move(original);
	val<std::string> taken("replaced");
	taken = std::move(moved);
	// taken: the input; assigned: the input and "!!"; copy: empty
	taken.append(assigned);
	taken.append(copy);
	taken.copy(output, taken.size());
	return taken.size();
}

PROGRAM_TEST("string/stringCopies", stringCopies) {
	for (const std::string& text : std::initializer_list<std::string> {"", "ab", std::string(100, 'z')}) {
		std::array<char, 256> output {};
		const auto size = f(text.c_str(), output.data());
		REQUIRE(std::string(output.data(), size) == text + text + "!!");
	}
}

// An assignment on one path only: the string is that of the path taken.
val<size_t> stringAssignedOnOnePath(val<const char*> input, val<bool> replace) {
	val<std::string> str(input);
	val<std::string> other("other");
	if (replace) {
		str = other;
	}
	return str.size();
}

PROGRAM_TEST("string/stringAssignedOnOnePath", stringAssignedOnOnePath) {
	REQUIRE(f("ab", false) == 2);
	REQUIRE(f("ab", true) == 5);
}

// A view is made when the code runs, of the characters of that call, and it is copied, assigned and destroyed like the
// view of C++.
val<size_t> stringViews(val<const char*> input, val<size_t> count, val<char*> output) {
	val<std::string_view> whole(input);
	val<std::string_view> part(input, count);
	val<std::string_view> copy = part;
	copy.remove_prefix(val<size_t>(1));
	val<std::string_view> assigned;
	assigned = whole;
	assigned = std::move(copy);
	val<std::string> owner(input);
	val<std::string_view> ofString = owner;
	output[0] = part.front();
	output[1] = part.back();
	output[2] = assigned.front();
	return whole.size() * 1000000 + part.size() * 10000 + assigned.size() * 100 + ofString.size() +
	       static_cast<val<size_t>>(whole.compare(part) > 0) * 100000000;
}

PROGRAM_TEST("string/stringViews", stringViews) {
	for (const std::string& text : std::initializer_list<std::string> {"abcdef", "xy", "0123456789012345678"}) {
		for (const size_t count : {size_t {2}, text.size()}) {
			CAPTURE(text, count);
			std::array<char, 4> output {};
			const std::string_view whole(text), part(text.data(), count);
			const auto expected = whole.size() * 1000000 + part.size() * 10000 + (part.size() - 1) * 100 + text.size() +
			                      (whole.compare(part) > 0 ? 100000000 : 0);
			REQUIRE(f(text.c_str(), count, output.data()) == expected);
			REQUIRE(output[0] == part.front());
			REQUIRE(output[1] == part.back());
			REQUIRE(output[2] == part[1]);
		}
	}
}

// ---- strings in the right operand of `&&` that tracing.shortCircuit skips

val<bool> isLong(val<const char*> text) {
	val<std::string> owner(text);
	val<std::string> copy = owner;
	copy.append("!");
	val<std::string> moved = std::move(copy);
	owner = std::move(moved);
	val<std::string_view> view = owner;
	return view.size() > val<size_t>(4);
}

val<bool> longStringInOperand(val<const char*> text) {
	return text != nullptr && isLong(text);
}

// Compiled, these are NAUT-T011: C++ destroys the temporaries after the operator.
val<bool> temporaryStringInOperand(val<const char*> text) {
	return text != nullptr && val<std::string>(text).append("!").size() > val<size_t>(4);
}
val<bool> temporaryViewInOperand(val<const char*> text) {
	return text != nullptr && val<std::string_view>(text).size() > val<size_t>(3);
}

#ifdef ENABLE_TRACING
testing::ProgramOptions skipsOperands() {
	testing::ProgramOptions options;
	options.tweak = [](engine::Options& engineOptions) {
		engineOptions.setOption("tracing.shortCircuit", true);
	};
	return options;
}

PROGRAM_TEST_WITH("string/longStringInOperand", ({skipsOperands()}), longStringInOperand) {
	REQUIRE_FALSE(f(nullptr));
	REQUIRE_FALSE(f("abc"));
	REQUIRE(f("a string that does not fit into the object itself"));
}

TEST_CASE("Temporary strings in a skipped operand of an interpreted function") {
	auto engine = testing::makeEngine("interpreter", skipsOperands().tweak);
	for (auto* function : {temporaryStringInOperand, temporaryViewInOperand}) {
		auto f = engine.registerFunction(function);
		REQUIRE_FALSE(f(nullptr));
		REQUIRE_FALSE(f("abc"));
		REQUIRE(f("a string that does not fit into the object itself"));
	}
}
#endif

} // namespace nautilus::engine
