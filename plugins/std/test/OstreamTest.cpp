
#include "ProgramTest.hpp"
#include "nautilus/std/iostream.h"
#include "nautilus/std/ostream.h"
#include "nautilus/std/sstream.h"
#include "nautilus/std/string.h"
#include "nautilus/std/string_view.h"

namespace nautilus::engine {

void coutTest(val<int32_t> val) {
	cout << "value:" << val << endl;
}

void cerrTest(val<int32_t> val) {
	cerr << "value:" << val << endl;
	cerr << "val" << flush;
}

/*
val<char> sstreamTest(val<int32_t> value) {
    // allocates ptr
    stringstream ss;
    ss << "val" << value << endl;
    return ss.view().data()[4];
}*/

void sstreamHexTest(val<int32_t> value) {
	// allocates a stringstream, which is managed by the runtime and freed when the object goes out of scope
	stringstream ss;
	ss << hex << value << endl;
}

void sstreamDecTest(val<int32_t> value) {
	// allocates a stringstream, which is managed by the runtime and freed when the object goes out of scope
	stringstream ss;
	ss << dec << value << endl;
}

void sstreamOctTest(val<int32_t> value) {
	// allocates a stringstream, which is managed by the runtime and freed when the object goes out of scope
	stringstream ss;
	ss << oct << value << endl;
}

val<char> sstreamToStrTest(val<int32_t> value) {
	// allocates a stringstream, which is managed by the runtime and freed when the object goes out of scope
	stringstream ss;
	ss << "val" << value << endl;
	auto str = ss.str();
	return ss.str().at(4);
}

PROGRAM_TEST("ostream/sstreamToStrTest", sstreamToStrTest) {
	auto ptr = f(42);
	[[maybe_unused]] auto _ = ptr;
}

PROGRAM_TEST("ostream/coutTest", coutTest) {
	f(42);
	f(44);
}

PROGRAM_TEST("ostream/cerrTest", cerrTest) {
	f(42);
	f(44);
}

PROGRAM_TEST("ostream/sstreamHexTest", sstreamHexTest) {
	f(42);
	f(23);
}

PROGRAM_TEST("ostream/sstreamDecTest", sstreamDecTest) {
	f(42);
	f(23);
}

PROGRAM_TEST("ostream/sstreamOctTest", sstreamOctTest) {
	f(42);
	f(23);
}

// --- Who deletes a stream, on the normal path and when a call throws (the leaks show in the sanitizer builds) ---

namespace {

val<char> sstreamAtOutOfRange(val<int32_t> value, val<size_t> index) {
	stringstream first;
	stringstream second;
	first << value;
	second << value << value;
	return second.str().at(index);
}

stringstream streamOf(val<int32_t> value) {
	stringstream positive;
	stringstream negative;
	if (value >= 0) {
		positive << "+" << value;
		return positive;
	}
	negative << value;
	return negative;
}

val<size_t> sstreamMoved(val<int32_t> value, val<size_t> index) {
	stringstream returned = streamOf(value);
	stringstream moved = std::move(returned);
	moved << "!";
	auto str = moved.str();
	str.at(index);
	return str.size();
}

} // namespace

PROGRAM_TEST("ostream/sstreamAtOutOfRange", sstreamAtOutOfRange) {
	REQUIRE(f(42, 3) == '2');
	REQUIRE_THROWS_AS(f(42, 4), std::out_of_range);
}

PROGRAM_TEST("ostream/sstreamMoved", sstreamMoved) {
	REQUIRE(f(42, 0) == 4);
	REQUIRE(f(-7, 0) == 3);
	REQUIRE_THROWS_AS(f(42, 100), std::out_of_range);
	REQUIRE_THROWS_AS(f(-7, 100), std::out_of_range);
}

} // namespace nautilus::engine
