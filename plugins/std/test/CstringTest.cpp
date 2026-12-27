#include "FunctionTable.hpp"
#include "nautilus/std/cstring.h"
#include <cstring>

namespace {

using namespace nautilus::testing;
using nautilus::val;

/// C defines only the sign of the result of a comparison.
int32_t sign(int value) {
	return (value > 0) - (value < 0);
}
val<int32_t> sign(val<int> value) {
	return static_cast<val<int32_t>>(value > 0) - static_cast<val<int32_t>>(value < 0);
}

// The same expression finds the function of Nautilus for the vals and that of C for the others: this is not in
// namespace nautilus. S is `char*` or `const char*`, which are different overloads of the functions that search.
#define CSTRING_ROW(R, expression)                                                                                     \
	Row<R, S, const char*, int, size_t> {                                                                              \
		#expression,                                                                                                   \
		    []([[maybe_unused]] val<S> s, [[maybe_unused]] val<const char*> t, [[maybe_unused]] val<int> c,            \
		       [[maybe_unused]] val<size_t> n) { return static_cast<val<R>>(expression); },                            \
		    []([[maybe_unused]] S s, [[maybe_unused]] const char* t, [[maybe_unused]] int c,                           \
		       [[maybe_unused]] size_t n) {                                                                            \
			    return static_cast<R>(expression);                                                                     \
		    }                                                                                                          \
	}

/// Every function that only reads its strings, on strings `s` and `t`, a character and a size up to the size of both.
template <typename S>
void checkReadingFunctions(Stage& stage) {
	char greeting[] = "hello, world";
	char empty[] = "";
	char embedded[] = "ab\0cd"; // a terminator that ends the string, but not the memory
	char negative[] = "\xFF\x80z";
	const std::vector<std::tuple<S, const char*, int, size_t>> inputs {
	    {greeting, "hello, world", 'o', 12},
	    {greeting, "hello, there", 'l', 7}, // equal up to n ...
	    {greeting, "hello, there", 'l', 8}, // ... and not beyond
	    {greeting, "hell", 'z', 5},
	    {greeting, "wo", '\0', 1},
	    {greeting, "", 'h', 0},
	    {greeting, "world, hello", 'd' + 256, 13}, // the character is converted to a char
	    {empty, "a", 'a', 1},
	    {empty, "", '\0', 1},
	    {embedded, "ab", 'c', 3},
	    {embedded, "ab\0xy", 'd', 6},
	    {negative, "\x01", 0x80, 2}, // the comparisons are those of unsigned characters
	};
	checkRows(stage,
	          std::vector {CSTRING_ROW(const char*, strchr(s, c)), CSTRING_ROW(const char*, strrchr(s, c)),
	                       CSTRING_ROW(const char*, strstr(s, t)), CSTRING_ROW(const char*, strpbrk(s, t))},
	          inputs);
	checkRows(stage,
	          std::vector {CSTRING_ROW(size_t, strlen(s)), CSTRING_ROW(size_t, strspn(s, t)),
	                       CSTRING_ROW(size_t, strcspn(s, t))},
	          inputs);
	checkRows(stage,
	          std::vector {CSTRING_ROW(int32_t, sign(strcmp(s, t))), CSTRING_ROW(int32_t, sign(strcmp(t, s))),
	                       CSTRING_ROW(int32_t, sign(strncmp(s, t, n))), CSTRING_ROW(int32_t, sign(strcoll(s, t)))},
	          inputs);
}

template <typename V>
val<V*> memchrOf(val<V*> memory, val<int> c, val<size_t> n) {
	return memchr(memory, c, n);
}

val<char*> strcpyOf(val<char*> to, val<const char*> from) {
	return strcpy(to, from);
}

val<char*> strncpyOf(val<char*> to, val<const char*> from, val<size_t> n) {
	return strncpy(to, from, n);
}

val<char*> strcatOf(val<char*> to, val<const char*> from) {
	return strcat(to, from);
}

val<char*> strncatOf(val<char*> to, val<const char*> from, val<size_t> n) {
	return strncat(to, from, n);
}

val<size_t> strxfrmOf(val<char*> to, val<const char*> from, val<size_t> n) {
	return strxfrm(to, from, n);
}

val<int> strncmpOf(val<const char*> s, val<const char*> t, val<size_t> n) {
	return strncmp(s, t, n);
}

/// Stores the tokens of @p text, and returns how many there are.
val<int32_t> tokensOf(val<char*> text, val<const char*> separators, val<char**> tokens) {
	val<int32_t> count = 0;
	val<char*> token = strtok(text, separators);
	while (token != nullptr) {
		tokens[count] = token;
		count = count + 1;
		token = strtok(val<char*>(nullptr), separators);
	}
	return count;
}

val<char*> strerrorOf(val<int> error) {
	return strerror(error);
}

} // namespace

TEST_CASE("cstring: the functions that read strings are those of C", "[std][cstring]") {
	forEachStage([](Stage& stage) {
		checkReadingFunctions<char*>(stage);
		checkReadingFunctions<const char*>(stage);
	});
}

TEST_CASE("cstring: memchr searches beyond a terminator and not beyond the size", "[std][cstring]") {
	forEachStage([](Stage& stage) {
		const auto check = [](const auto& f) {
			char memory[] = {'a', '\0', 'b', 'a', '\xFF'};
			CHECK(f(memory, 'a', 5) == memory);
			CHECK(f(memory, 'b', 5) == memory + 2);
			CHECK(f(memory, 'b', 2) == nullptr);
			CHECK(f(memory, 'a', 0) == nullptr);
			CHECK(f(memory, '\0', 5) == memory + 1);
			CHECK(f(memory, 0xFF, 5) == memory + 4);
			CHECK(f(memory, 'z', 5) == nullptr);
		};
		check(stage.registerFunction(memchrOf<void>));
		check(stage.registerFunction(memchrOf<const void>));
	});
}

PROGRAM_TEST("cstring/strcpy", strcpyOf) {
	char to[] = "0123456789";
	REQUIRE(f(to, "abc") == to);
	REQUIRE(std::string(to, sizeof(to)) == std::string("abc\0"
	                                                   "456789\0",
	                                                   sizeof(to)));
	REQUIRE(f(to, "") == to);
	REQUIRE(std::string(to, sizeof(to)) == std::string("\0bc\0"
	                                                   "456789\0",
	                                                   sizeof(to)));
}

PROGRAM_TEST("cstring/strncpy", strncpyOf) {
	const auto copied = [&f](const char* from, size_t n) {
		std::string to = "......";
		CHECK(f(to.data(), from, n) == to.data());
		return to;
	};
	REQUIRE(copied("ab", 5) == std::string("ab\0\0\0.", 6)); // the rest is filled with zeros ...
	REQUIRE(copied("abcdef", 3) == "abc...");                // ... and a longer string gets no terminator
	REQUIRE(copied("ab", 0) == "......");
	const char unterminated[] = {'x', 'y'};
	REQUIRE(copied(unterminated, 2) == "xy....");
}

PROGRAM_TEST("cstring/strcat", strcatOf) {
	char to[8] = "ab";
	REQUIRE(f(to, "cd") == to);
	REQUIRE(f(to, "") == to);
	REQUIRE(f(to, "efg") == to);
	REQUIRE(std::string(to) == "abcdefg");
}

PROGRAM_TEST("cstring/strncat", strncatOf) {
	char to[8] = {'a', '\0', 'z', 'z', 'z', 'z', 'z', 'z'};
	REQUIRE(f(to, "bcd", 2) == to);
	REQUIRE(std::string(to) == "abc"); // always with a terminator
	REQUIRE(f(to, "d", 5) == to);
	REQUIRE(std::string(to) == "abcd");
	REQUIRE(f(to, "e", 0) == to);
	REQUIRE(std::string(to) == "abcd");
	REQUIRE(to[5] == 'z');
}

PROGRAM_TEST("cstring/strncmp", strncmpOf) {
	// strings without a terminator: the size ends them
	const char s[] = {'a', 'b', 'c'}, t[] = {'a', 'b', 'd'};
	REQUIRE(f(s, t, 0) == 0);
	REQUIRE(f(s, t, 2) == 0);
	REQUIRE(f(s, t, 3) < 0);
	REQUIRE(f(t, s, 3) > 0);
}

PROGRAM_TEST("cstring/strxfrm", strxfrmOf) {
	// In the "C" locale, that of a program that sets none, the transformed string is the string itself.
	std::array<char, 8> to {};
	REQUIRE(f(to.data(), "abc", to.size()) == 3);
	REQUIRE(std::string(to.data()) == "abc");
	REQUIRE(f(nullptr, "0123456789", 0) == 10); // the size it needs
}

PROGRAM_TEST("cstring/strtok", tokensOf) {
	char text[] = ",one, two,,3 ";
	std::array<char*, 8> tokens {};
	REQUIRE(f(text, ", ", tokens.data()) == 3);
	REQUIRE(std::string(tokens[0]) == "one");
	REQUIRE(std::string(tokens[1]) == "two");
	REQUIRE(std::string(tokens[2]) == "3");
	char separatorsOnly[] = ", ,";
	REQUIRE(f(separatorsOnly, ", ", tokens.data()) == 0);
}

PROGRAM_TEST("cstring/strerror", strerrorOf) {
	for (const int error : {0, ENOENT, ERANGE, -1}) {
		// the second call may overwrite the result of the first
		const std::string expected = std::strerror(error);
		REQUIRE(std::string(f(error)) == expected);
	}
}
