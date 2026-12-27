// The wrappers of <cstring> and <cstdlib>: each is a call of the C function, so a test checks that the arguments
// arrive in their order and the result comes back, at the edges of what the C function takes: the empty string, a
// character that is not there, the terminator as a character, a count of zero.

#include "ProgramTest.hpp"
#include "nautilus/std/cstdlib.h"
#include "nautilus/std/cstring.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace nautilus::engine {

namespace {

int sign(int x) {
	return (x > 0) - (x < 0);
}

val<size_t> lengthOf(val<const char*> s) {
	return strlen(s);
}
val<int> compare(val<const char*> a, val<const char*> b) {
	return strcmp(a, b);
}
val<int> compareFirst(val<const char*> a, val<const char*> b, val<size_t> n) {
	return strncmp(a, b, n);
}
val<int> collate(val<const char*> a, val<const char*> b) {
	return strcoll(a, b);
}
val<char*> copy(val<char*> to, val<const char*> from) {
	return strcpy(to, from);
}
val<char*> copyFirst(val<char*> to, val<const char*> from, val<size_t> n) {
	return strncpy(to, from, n);
}
val<char*> concatenate(val<char*> to, val<const char*> from) {
	return strcat(to, from);
}
val<char*> concatenateFirst(val<char*> to, val<const char*> from, val<size_t> n) {
	return strncat(to, from, n);
}
val<const char*> firstOf(val<const char*> s, val<int> c) {
	return strchr(s, c);
}
val<const char*> lastOf(val<const char*> s, val<int> c) {
	return strrchr(s, c);
}
val<const char*> firstOfAny(val<const char*> s, val<const char*> set) {
	return strpbrk(s, set);
}
val<const char*> find(val<const char*> s, val<const char*> what) {
	return strstr(s, what);
}
val<size_t> spanOf(val<const char*> s, val<const char*> set) {
	return strspn(s, set);
}
val<size_t> spanWithout(val<const char*> s, val<const char*> set) {
	return strcspn(s, set);
}
val<const void*> findByte(val<const void*> s, val<int> c, val<size_t> n) {
	return memchr(s, c, n);
}
// the second token: strtok keeps its position between the calls
val<char*> secondToken(val<char*> s, val<const char*> separators) {
	strtok(s, separators);
	return strtok(val<char*>(nullptr), separators);
}
val<size_t> messageLength(val<int> error) {
	return strlen(strerror(error));
}

val<double> toDouble(val<const char*> s) {
	return atof(s);
}
val<long> toLong(val<const char*> s) {
	return atol(s);
}
val<long long> toLongLong(val<const char*> s) {
	return atoll(s);
}
val<long> parseLong(val<const char*> s, val<const char**> end, val<int> base) {
	return strtol(s, end, base);
}
val<long long> parseLongLong(val<const char*> s, val<const char**> end, val<int> base) {
	return strtoll(s, end, base);
}
val<unsigned long> parseUnsigned(val<const char*> s, val<const char**> end, val<int> base) {
	return strtoul(s, end, base);
}
val<unsigned long long> parseUnsignedLongLong(val<const char*> s, val<const char**> end, val<int> base) {
	return strtoull(s, end, base);
}

val<double> parseDouble(val<const char*> s, val<const char**> end) {
	return strtod(s, end);
}
val<float> parseFloat(val<const char*> s, val<const char**> end) {
	return strtof(s, end);
}

// calloc returns zeroed memory, and realloc keeps what was written: the sum of both halves after growing
val<int64_t> allocateAndGrow(val<size_t> count) {
	val<int64_t*> block = static_cast<val<int64_t*>>(calloc(count, val<size_t>(sizeof(int64_t))));
	val<int64_t> sum = 0;
	for (val<size_t> i = 0; i < count; i = i + 1) {
		sum = sum + block[i];
		block[i] = val<int64_t>(i) + 1;
	}
	block = static_cast<val<int64_t*>>(realloc(static_cast<val<void*>>(block), count * 2 * sizeof(int64_t)));
	for (val<size_t> i = 0; i < count; i = i + 1) {
		sum = sum + block[i];
	}
	free(static_cast<val<void*>>(block));
	return sum;
}
val<bool> allocateAligned(val<size_t> alignment, val<size_t> size) {
	val<void*> block = aligned_alloc(alignment, size);
	val<bool> aligned = static_cast<val<uint64_t>>(block) % alignment == 0;
	free(block);
	return aligned;
}
val<bool> allocateNothing() {
	val<void*> block = malloc(val<size_t>(0)); // a null pointer or one that free takes
	free(block);
	free(val<void*>(nullptr)); // does nothing
	return true;
}

} // namespace

PROGRAM_TEST("cstring/strlen", lengthOf) {
	REQUIRE(f("") == 0);
	REQUIRE(f("a") == 1);
	REQUIRE(f("a\0b") == 1); // ends at the first terminator
	const std::string longText(5000, 'x');
	REQUIRE(f(longText.c_str()) == 5000);
}

PROGRAM_TEST("cstring/strcmp", compare) {
	REQUIRE(f("", "") == 0);
	REQUIRE(sign(f("", "a")) == -1);
	REQUIRE(sign(f("a", "")) == 1);
	REQUIRE(f("abc", "abc") == 0);
	REQUIRE(sign(f("abc", "abd")) == -1);
	REQUIRE(sign(f("abc", "ab")) == 1);
	// the characters compare as unsigned char
	REQUIRE(sign(f("\xff", "a")) == 1);
}

PROGRAM_TEST("cstring/strncmp", compareFirst) {
	REQUIRE(f("abc", "xyz", 0) == 0); // nothing is compared
	REQUIRE(f("abc", "abd", 2) == 0);
	REQUIRE(sign(f("abc", "abd", 3)) == -1);
	REQUIRE(f("ab", "ab", 100) == 0); // stops at the terminator
}

PROGRAM_TEST("cstring/strcoll", collate) {
	REQUIRE(f("abc", "abc") == 0);
	REQUIRE(sign(f("abc", "abd")) == sign(std::strcoll("abc", "abd")));
}

PROGRAM_TEST("cstring/strcpy", copy) {
	std::array<char, 16> buffer;
	buffer.fill('#');
	REQUIRE(f(buffer.data(), "") == buffer.data());
	REQUIRE(buffer[0] == '\0');
	REQUIRE(buffer[1] == '#');
	REQUIRE(f(buffer.data(), "hello") == buffer.data());
	REQUIRE(std::string(buffer.data()) == "hello");
	REQUIRE(buffer[6] == '#');
}

PROGRAM_TEST("cstring/strncpy", copyFirst) {
	std::array<char, 8> buffer;
	buffer.fill('#');
	f(buffer.data(), "hello", 0);
	REQUIRE(buffer[0] == '#');
	// a source as long as the count leaves the destination without a terminator
	f(buffer.data(), "hello", 5);
	REQUIRE(std::string(buffer.data(), 8) == "hello###");
	// a shorter source is padded with terminators
	f(buffer.data(), "hi", 6);
	REQUIRE(std::string(buffer.data(), 8) == std::string("hi\0\0\0\0##", 8));
}

PROGRAM_TEST("cstring/strcat", concatenate) {
	std::array<char, 16> buffer {};
	REQUIRE(f(buffer.data(), "") == buffer.data());
	REQUIRE(std::string(buffer.data()).empty());
	f(buffer.data(), "ab");
	f(buffer.data(), "cd");
	REQUIRE(std::string(buffer.data()) == "abcd");
}

PROGRAM_TEST("cstring/strncat", concatenateFirst) {
	std::array<char, 16> buffer {"ab"};
	f(buffer.data(), "cdef", 0);
	REQUIRE(std::string(buffer.data()) == "ab");
	f(buffer.data(), "cdef", 2);
	REQUIRE(std::string(buffer.data()) == "abcd"); // terminated, unlike strncpy
	f(buffer.data(), "e", 100);
	REQUIRE(std::string(buffer.data()) == "abcde");
}

PROGRAM_TEST("cstring/strchr", firstOf) {
	const char* text = "abcabc";
	REQUIRE(f(text, 'b') == text + 1);
	REQUIRE(f(text, 'x') == nullptr);
	REQUIRE(f(text, '\0') == text + 6);      // the terminator is part of the string
	REQUIRE(f(text, 'b' + 256) == text + 1); // the character is converted to char
	REQUIRE(f("", 'a') == nullptr);
}

PROGRAM_TEST("cstring/strrchr", lastOf) {
	const char* text = "abcabc";
	REQUIRE(f(text, 'b') == text + 4);
	REQUIRE(f(text, 'x') == nullptr);
	REQUIRE(f(text, '\0') == text + 6);
}

PROGRAM_TEST("cstring/strpbrk", firstOfAny) {
	const char* text = "hello, world";
	REQUIRE(f(text, " ,") == text + 5);
	REQUIRE(f(text, "xyz") == nullptr);
	REQUIRE(f(text, "") == nullptr);
	REQUIRE(f("", "abc") == nullptr);
}

PROGRAM_TEST("cstring/strstr", find) {
	const char* text = "abcabd";
	REQUIRE(f(text, "abd") == text + 3);
	REQUIRE(f(text, "") == text); // the empty string is found at the start
	REQUIRE(f(text, "abcabdx") == nullptr);
	REQUIRE(f("", "a") == nullptr);
	REQUIRE(f(text, text) == text);
}

PROGRAM_TEST("cstring/strspn", spanOf) {
	REQUIRE(f("aabbc", "ab") == 4);
	REQUIRE(f("aabbc", "") == 0);
	REQUIRE(f("", "ab") == 0);
	REQUIRE(f("abab", "ab") == 4);
}

PROGRAM_TEST("cstring/strcspn", spanWithout) {
	REQUIRE(f("aabbc", "c") == 4);
	REQUIRE(f("aabbc", "") == 5);
	REQUIRE(f("", "ab") == 0);
	REQUIRE(f("aabbc", "a") == 0);
}

PROGRAM_TEST("cstring/memchr", findByte) {
	const unsigned char bytes[] = {1, 0, 2, 0xff, 3};
	REQUIRE(f(bytes, 0, 5) == bytes + 1); // not a string: a zero is a byte like any other
	REQUIRE(f(bytes, 0xff, 5) == bytes + 3);
	REQUIRE(f(bytes, 0x1ff, 5) == bytes + 3); // the value is converted to unsigned char
	REQUIRE(f(bytes, 3, 4) == nullptr);       // outside the count
	REQUIRE(f(bytes, 1, 0) == nullptr);
}

PROGRAM_TEST("cstring/strtok", secondToken) {
	std::array<char, 16> text {"a,b;c"};
	REQUIRE(f(text.data(), ",;") == text.data() + 2);
	REQUIRE(std::string(text.data() + 2) == "b"); // the separator after the token was overwritten
	std::array<char, 16> one {"abc"};
	REQUIRE(f(one.data(), ",") == nullptr);
	std::array<char, 16> separatorsOnly {",,,"};
	REQUIRE(f(separatorsOnly.data(), ",") == nullptr);
}

PROGRAM_TEST("cstring/strerror", messageLength) {
	REQUIRE(f(0) == std::strlen(std::strerror(0)));
	REQUIRE(f(ENOENT) == std::strlen(std::strerror(ENOENT)));
	REQUIRE(f(-1) == std::strlen(std::strerror(-1))); // not an error number: a message all the same
}

PROGRAM_TEST("cstdlib/atof", toDouble) {
	REQUIRE(f("1.5") == 1.5);
	REQUIRE(f("  -2.5e3xyz") == -2500.0);
	REQUIRE(f("") == 0.0);
	REQUIRE(f("abc") == 0.0);
	REQUIRE(std::signbit(f("-0.0")));
	REQUIRE(f("inf") == std::numeric_limits<double>::infinity());
	REQUIRE(std::isnan(f("nan")));
	REQUIRE(f("0x10") == 16.0);
}

PROGRAM_TEST("cstdlib/atol", toLong) {
	REQUIRE(f("0") == 0);
	REQUIRE(f("  -42abc") == -42);
	REQUIRE(f("") == 0);
	REQUIRE(f("9223372036854775807") == std::numeric_limits<long>::max());
	REQUIRE(f("-9223372036854775808") == std::numeric_limits<long>::min());
}

PROGRAM_TEST("cstdlib/atoll", toLongLong) {
	REQUIRE(f("+7") == 7);
	REQUIRE(f("-9223372036854775808") == std::numeric_limits<long long>::min());
}

PROGRAM_TEST("cstdlib/strtol", parseLong) {
	const char* end = nullptr;
	const char* text = "  -12abc";
	REQUIRE(f(text, &end, 10) == -12);
	REQUIRE(end == text + 5);
	REQUIRE(f("ff", &end, 16) == 255);
	REQUIRE(f("0x1f", &end, 0) == 31); // base 0 reads the prefix
	REQUIRE(f("017", &end, 0) == 15);
	REQUIRE(f("z", &end, 36) == 35);
	// nothing to convert: the end is the start
	const char* nothing = "abc";
	REQUIRE(f(nothing, &end, 10) == 0);
	REQUIRE(end == nothing);
	// out of range: the limit of the type
	REQUIRE(f("99999999999999999999", &end, 10) == std::numeric_limits<long>::max());
	REQUIRE(f("-99999999999999999999", &end, 10) == std::numeric_limits<long>::min());
	// a null end pointer is allowed
	REQUIRE(f("5", nullptr, 10) == 5);
}

PROGRAM_TEST("cstdlib/strtoll", parseLongLong) {
	const char* end = nullptr;
	REQUIRE(f("-9223372036854775808", &end, 10) == std::numeric_limits<long long>::min());
	REQUIRE(*end == '\0');
	REQUIRE(f("", &end, 10) == 0);
}

PROGRAM_TEST("cstdlib/strtoul", parseUnsigned) {
	const char* end = nullptr;
	REQUIRE(f("18446744073709551615", &end, 10) == std::numeric_limits<unsigned long>::max());
	REQUIRE(f("18446744073709551616", &end, 10) == std::numeric_limits<unsigned long>::max()); // out of range
	REQUIRE(f("-1", &end, 10) == std::numeric_limits<unsigned long>::max());                   // negated, as C says
	REQUIRE(f("101", &end, 2) == 5);
}

PROGRAM_TEST("cstdlib/strtoull", parseUnsignedLongLong) {
	const char* end = nullptr;
	const char* text = "12 34";
	REQUIRE(f(text, &end, 10) == 12);
	REQUIRE(end == text + 2);
}

PROGRAM_TEST("cstdlib/strtod", parseDouble) {
	const char* end = nullptr;
	const char* text = "1.5e2 rest";
	REQUIRE(f(text, &end) == 150.0);
	REQUIRE(end == text + 5);
	REQUIRE(f("1e999", &end) == std::numeric_limits<double>::infinity()); // out of range
	REQUIRE(f("1e-999", &end) == 0.0);
	REQUIRE(std::isnan(f("nan", &end)));
	REQUIRE(f("-inf", &end) == -std::numeric_limits<double>::infinity());
	const char* nothing = "x";
	REQUIRE(f(nothing, &end) == 0.0);
	REQUIRE(end == nothing);
	REQUIRE(f("0x1p-2", nullptr) == 0.25);
}

PROGRAM_TEST("cstdlib/strtof", parseFloat) {
	const char* end = nullptr;
	REQUIRE(f("0.1", &end) == 0.1f); // rounded as a float, not as a double
	REQUIRE(f("1e39", &end) == std::numeric_limits<float>::infinity());
	REQUIRE(f("16777217", &end) == 16777216.0f);
}

PROGRAM_TEST("cstdlib/callocRealloc", allocateAndGrow) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(4) == 10);
	REQUIRE(f(1000) == 500500);
}

PROGRAM_TEST("cstdlib/alignedAlloc", allocateAligned) {
	REQUIRE(f(64, 64));
	REQUIRE(f(4096, 8192));
	REQUIRE(f(16, 16));
}

PROGRAM_TEST("cstdlib/mallocNothing", allocateNothing) {
	REQUIRE(f());
}

} // namespace nautilus::engine
