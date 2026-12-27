
#include "FunctionTable.hpp"
#include "ProgramTest.hpp"
#include "nautilus/select.hpp"
#include "nautilus/std/string.h"
#include "nautilus/std/string_view.h"
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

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

val<size_t> stringMoveAssigned(val<const char*> text, val<size_t> index) {
	val<std::string> source(text);
	val<std::string> target("target");
	target = std::move(source);
	target.at(index);
	source += "??";
	return target.size() * 100 + source.size();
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

PROGRAM_TEST("string/stringMoveAssigned", stringMoveAssigned) {
	// (a string leaves the source of a move empty)
	REQUIRE(f("abc", 0) == 302);
	REQUIRE(f(LONG, 0) == LONG_SIZE * 100 + 2);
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

val<size_t> stringViewOfString(val<const char*> text, val<size_t> zeros) {
	val<std::string> str(text);
	str.append(zeros, val<char>('\0'));
	str += "!";
	val<std::string_view> view = str;
	return select(view.back() == '!', view.size(), val<size_t>(0));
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
	REQUIRE(f("abc", 0) == 4);
	REQUIRE(f("", 0) == 1);
	REQUIRE(f("abc", 2) == 6); // null characters are characters of the string
	REQUIRE(f("", 1) == 2);
}

} // namespace nautilus::engine

// Every member of the two classes: not in namespace nautilus, so that the same expression is one on vals and one on the
// objects of C++.
namespace {

using namespace nautilus::testing;
using nautilus::val;

/// The standard defines only the sign of the result of a comparison.
int32_t sign(int value) {
	return (value > 0) - (value < 0);
}
val<int32_t> sign(val<int> value) {
	return static_cast<val<int32_t>>(value > 0) - static_cast<val<int32_t>>(value < 0);
}

/// Two strings, and two numbers that are positions in both.
using TextRow = Row<int64_t, const char*, const char*, size_t, size_t>;
const std::vector<std::tuple<const char*, const char*, size_t, size_t>> textInputs {
    {"hello, world", "hello, there", 7, 5},
    {"hello, world", "hello, there", 0, 7},
    {"hello", "hello", 4, 1},
    {"hello, world", "world", 2, 0},
    {"hello, world", "hello", 5, 3},
    {"hello", "hello, world", 1, 4},
    {"a", "", 0, 0},
    {"\xFFz", "\x01", 1, 1}, // compared as unsigned characters
    {"longer than the buffer in a std::string", "\xFFz", 2, 2},
};

// `a` and `b` are the strings `s` and `t` as objects of the type Text.
#define TEXT_ROW_AS(tracedExpression, expression)                                                                      \
	TextRow {                                                                                                          \
		#expression,                                                                                                   \
		    []([[maybe_unused]] val<const char*> s, [[maybe_unused]] val<const char*> t,                               \
		       [[maybe_unused]] val<size_t> pos, [[maybe_unused]] val<size_t> count) {                                 \
			    val<Text> a(s), b(t);                                                                                  \
			    return static_cast<val<int64_t>>(tracedExpression);                                                    \
		    },                                                                                                         \
		    []([[maybe_unused]] const char* s, [[maybe_unused]] const char* t, [[maybe_unused]] size_t pos,            \
		       [[maybe_unused]] size_t count) {                                                                        \
			    Text a(s), b(t);                                                                                       \
			    return static_cast<int64_t>(expression);                                                               \
		    }                                                                                                          \
	}
#define TEXT_ROW(expression) TEXT_ROW_AS(expression, expression)

val<uint64_t> copyOfView(val<const char*> text, val<char*> to, val<size_t> count, val<size_t> pos) {
	val<std::string_view> view(text);
	return view.copy(to, count, pos);
}

/// Every function that changes a string, once.
template <typename String, typename Chars, typename ConstChars, typename Size>
void edit(String& a, String& b, Chars t, ConstChars s, Size count) {
	a.append(count, '1');
	a.append(b);
	a.append(b, count, Size(2));
	a.append(b, count); // from the position on, as in C++
	a.append(t, count);
	a.append(s);
	a += b;
	a += s;
	a += t;
	a += "|";
	a.insert(count, count, '2');
	a.insert(count, s);
}

val<std::string*> editString(val<const char*> s, val<char*> t, val<size_t> count) {
	val<std::string> a(s), b(s);
	edit(a, b, t, s, count);
	return a.release();
}

} // namespace

TEST_CASE("string_view: the members are those of std::string_view", "[std][string_view]") {
	forEachStage([](Stage& stage) {
		using Text = std::string_view;
		checkRows(stage,
		          std::vector {
		              TEXT_ROW(a.size()),
		              TEXT_ROW(a.length()),
		              TEXT_ROW(a.max_size()),
		              TEXT_ROW(a.empty()),
		              TEXT_ROW(b.empty()),
		              TEXT_ROW(a[pos]),
		              TEXT_ROW(a.at(pos)),
		              TEXT_ROW(a.front()),
		              TEXT_ROW(a.back()),
		              TEXT_ROW(a.data() == s),
		              TEXT_ROW(*a.begin()),
		              TEXT_ROW(*a.cbegin()),
		              TEXT_ROW(a.end() - a.begin()),
		              TEXT_ROW(a.cend() - a.cbegin()),
		              TEXT_ROW(sign(a.compare(b))),
		              TEXT_ROW(sign(b.compare(a))),
		              TEXT_ROW(sign(a.compare(t))),
		              TEXT_ROW(sign(a.compare(pos, count, b))),
		              TEXT_ROW(sign(a.compare(pos, count, b, count, pos))),
		              TEXT_ROW(sign(a.compare(pos, count, t))),
		              TEXT_ROW(sign(a.compare(pos, count, t, count, pos))),
		              TEXT_ROW((a.remove_prefix(pos), a.data() - s)),
		              TEXT_ROW((a.remove_prefix(pos), a.size())),
		              TEXT_ROW((a.remove_suffix(pos), a.data() - s)),
		              TEXT_ROW((a.remove_suffix(pos), a.size())),
		              TEXT_ROW((a.swap(b), a.data() == t)),
		              TEXT_ROW((a.swap(b), b.data() == s)),
		              TEXT_ROW((a.swap(b), a.size())),
		              // without the s that the functions have in C++
		              TEXT_ROW_AS(a.start_with(b), a.starts_with(b)),
		              TEXT_ROW_AS(a.start_with(t), a.starts_with(t)),
		              TEXT_ROW_AS(a.start_with(val<char>(t[0])), a.starts_with(t[0])),
		              TEXT_ROW_AS(a.end_with(b), a.ends_with(b)),
		              TEXT_ROW_AS(a.end_with(t), a.ends_with(t)),
		              TEXT_ROW_AS(a.end_with(val<char>(t[0])), a.ends_with(t[0])),
		          },
		          textInputs);
	});
}

TEST_CASE("string_view: copy stops at the end of the view", "[std][string_view]") {
	forEachStage([](Stage& stage) {
		const auto f = stage.registerFunction(copyOfView);
		const auto check = [&](size_t count, size_t pos, uint64_t copied, const std::string& expected) {
			std::string to = "......";
			CHECK(f("hello", to.data(), count, pos) == copied);
			CHECK(to == expected);
		};
		check(5, 0, 5, "hello.");
		check(2, 1, 2, "el....");
		check(6, 3, 2, "lo....");
		check(0, 0, 0, "......");
		check(1, 5, 0, "......");
	});
}

/// The sizes of a default constructed view before and after a swap, and that of a view of @p count characters.
val<size_t> sizesOfViews(val<const char*> text, val<size_t> count) {
	val<std::string_view> view(text, count), empty;
	const auto before = empty.size();
	empty.swap(view);
	return (before * size_t {10} + empty.size()) * size_t {10} + view.size();
}

PROGRAM_TEST("string/sizesOfViews", sizesOfViews) {
	REQUIRE(f("hello", 2) == 20);
	REQUIRE(f("a\0b", 3) == 30); // the size counts, not the terminator
	REQUIRE(f("", 0) == 0);
	REQUIRE(f("hello", 5) == 50); // every call makes views of its own
}

TEST_CASE("string: the members are those of std::string", "[std][string]") {
	forEachStage([](Stage& stage) {
		using Text = std::string;
		checkRows(stage,
		          std::vector {
		              TEXT_ROW(a.size()),
		              TEXT_ROW(a.length()),
		              TEXT_ROW(a.max_size()),
		              TEXT_ROW(a.empty()),
		              TEXT_ROW(b.empty()),
		              TEXT_ROW(a[pos]),
		              TEXT_ROW(a[a.size()]), // the terminator
		              TEXT_ROW(a.at(pos)),
		              TEXT_ROW(a.front()),
		              TEXT_ROW(a.back()),
		              TEXT_ROW(a.data()[pos]),
		              TEXT_ROW(a.c_str()[pos]),
		              TEXT_ROW(a.c_str()[a.size()]),
		              TEXT_ROW(a.capacity() >= a.size()),
		              TEXT_ROW((a.reserve(count + size_t {100}), a.capacity() >= count + size_t {100})),
		              TEXT_ROW((a.reserve(count + size_t {100}), a.size())),
		              TEXT_ROW((a.clear(), a.size())),
		              TEXT_ROW((a.clear(), a.empty())),
		              TEXT_ROW_AS(val<std::string_view>(a).size(), std::string_view(a).size()),
		              TEXT_ROW_AS(val<std::string_view>(a)[pos], std::string_view(a)[pos]),
		          },
		          textInputs);
	});
}

PROGRAM_TEST("string/editString", editString) {
	const std::string s = "abcde";
	char t[] = "xyz";
	for (const size_t count : {0, 1, 3}) {
		std::string expected = s, other = s;
		edit(expected, other, t, s.c_str(), count);
		const std::unique_ptr<std::string> result(f(s.c_str(), t, count));
		REQUIRE(*result == expected);
	}
}
