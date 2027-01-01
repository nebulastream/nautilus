#include "ProgramTest.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>

/// The same function called on both sides of a branch with other C++ arguments. The tracer tells the calls apart by
/// their return address, and an optimizing compiler makes one call of them: it lets both sides jump to it (tail
/// merging), or calls it behind the branch (sinking), or returns from it to the caller of the caller (a sibling call).
/// The flags of the target `nautilus` prevent that (docs/tracing.md, "Compiler Flags").
namespace nautilus::engine {

namespace {

__attribute__((noinline)) void addUpTo(val<int32_t>& x, int32_t n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		x = x + i;
	}
}

__attribute__((noinline)) void multiply(val<int32_t>& x, int32_t times) {
	for (static_val<int32_t> i = 0; i < times; ++i) {
		x = x * 3;
	}
}

template <auto Callee>
__attribute__((noinline)) void callAtTheEnd(val<int32_t>& condition, val<int32_t>& x) {
	if (condition > 0) {
		Callee(x, 2);
	} else {
		Callee(x, 5);
	}
}

template <auto Callee>
auto sharedAtTheEnd(val<int32_t> condition, val<int32_t> x) {
	callAtTheEnd<Callee>(condition, x);
	return x;
}

template <auto Callee>
auto sharedBeforeOtherCode(val<int32_t> condition, val<int32_t> x) {
	if (condition > 0) {
		Callee(x, 2);
		x = x + condition;
	} else if (condition < -5) {
		Callee(x, 5);
		x = x + condition;
	} else {
		Callee(x, 1);
		x = x + condition;
	}
	return x * 2;
}

__attribute__((noinline)) int32_t boundOf(int32_t n) {
	return n;
}

/// The caller of the call is a sibling call itself.
__attribute__((noinline)) void forward(val<int32_t>& x, int32_t n) {
	addUpTo(x, boundOf(n) + 1);
}

auto sharedThroughAnotherFunction(val<int32_t> condition, val<int32_t> x) {
	callAtTheEnd<forward>(condition, x);
	callAtTheEnd<forward>(x, condition);
	return x * 100 + condition;
}

} // namespace

PROGRAM_TEST("shared-call-tests/loopAtTheEnd", sharedAtTheEnd<addUpTo>) {
	CHECK(f(1, 7) == 8);
	CHECK(f(0, 7) == 17);
}

PROGRAM_TEST("shared-call-tests/unrolledAtTheEnd", sharedAtTheEnd<multiply>) {
	CHECK(f(1, 7) == 7 * 9);
	CHECK(f(0, 7) == 7 * 243);
}

PROGRAM_TEST("shared-call-tests/loopBeforeOtherCode", sharedBeforeOtherCode<addUpTo>) {
	CHECK(f(1, 7) == (8 + 1) * 2);
	CHECK(f(-6, 7) == (17 - 6) * 2);
	CHECK(f(0, 7) == 7 * 2);
}

PROGRAM_TEST("shared-call-tests/unrolledBeforeOtherCode", sharedBeforeOtherCode<multiply>) {
	CHECK(f(1, 7) == (63 + 1) * 2);
	CHECK(f(-6, 7) == (7 * 243 - 6) * 2);
	CHECK(f(0, 7) == 21 * 2);
}

PROGRAM_TEST("shared-call-tests/throughAnotherFunction", sharedThroughAnotherFunction) {
	CHECK(f(1, 7) == 10 * 100 + 4);
	CHECK(f(0, -30) == -15 * 100 + 15);
}

} // namespace nautilus::engine
