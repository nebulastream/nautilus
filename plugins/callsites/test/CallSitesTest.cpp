#include <catch2/catch_test_macros.hpp>
#include <set>

/// Every call of the source has a return address of its own.
namespace nautilus {

namespace {

std::set<const void*> sites;

__attribute__((noinline)) void note(int& sum, int value) {
	sites.insert(__builtin_return_address(0));
	sum += value;
}

/// The return address of the caller, which a tail call of the caller would drop.
__attribute__((noinline)) void noteCaller(int& sum, int value) {
	auto* const callerFrame = *static_cast<void***>(__builtin_frame_address(0));
	sites.insert(callerFrame[1]);
	sum += value;
}

__attribute__((noinline)) void atTheEnd(int condition, int& sum) {
	if (condition == 0) {
		note(sum, 2);
	} else {
		note(sum, 5);
	}
}

__attribute__((noinline)) void beforeOtherCode(int condition, int& sum) {
	switch (condition) {
	case 0:
		note(sum, 1);
		break;
	case 1:
		note(sum, 2);
		break;
	default:
		note(sum, 3);
		break;
	}
	sum *= 2;
}

struct Doubles {
	int& sum;
	__attribute__((noinline)) ~Doubles() {
		sum *= 2;
	}
};

/// The calls may throw, so they are `invoke`s of LLVM.
__attribute__((noinline)) void withDestructor(int condition, int& sum) {
	Doubles doubles {sum};
	if (condition == 0) {
		note(sum, 2);
	} else {
		note(sum, 5);
	}
}

__attribute__((noinline)) void forward(int& sum, int value) {
	noteCaller(sum, value + 1);
}

__attribute__((noinline)) void throughAnotherFunction(int condition, int& sum) {
	if (condition == 0) {
		forward(sum, 2);
	} else {
		forward(sum, 5);
	}
}

template <auto Function>
size_t sitesOf(int paths) {
	sites.clear();
	int sum = 0;
	for (int i = 0; i < paths; ++i) {
		Function(i, sum);
	}
	return sites.size();
}

} // namespace

TEST_CASE("call sites at the end of a function") {
	CHECK(sitesOf<atTheEnd>(2) == 2);
}

TEST_CASE("call sites before other code") {
	CHECK(sitesOf<beforeOtherCode>(3) == 3);
}

TEST_CASE("call sites with a destructor") {
	CHECK(sitesOf<withDestructor>(2) == 2);
}

TEST_CASE("call sites through another function") {
	CHECK(sitesOf<throughAnotherFunction>(2) == 2);
}

} // namespace nautilus
