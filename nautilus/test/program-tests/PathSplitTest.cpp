#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>

/// Paths that merge although their C++ state differs, which the tracer notices behind the merge: it traces the function
/// again and keeps the paths of the branch that separated them apart (`tracing.maxPathSplits`).
namespace nautilus::engine {

namespace {

using Int = val<int32_t>;

/// A traced branch sets a plain C++ variable that is an operand later.
Int constantOperand(Int condition, Int x) {
	int32_t factor = 2;
	if (condition > 0) {
		factor = 5;
	}
	x = x + 1;
	return x * factor;
}

/// The variable is a `val` of its own later.
Int constantValue(Int condition, Int x) {
	int32_t start = 2;
	if (condition > 0) {
		start = 5;
	}
	x = x + 1;
	Int sum = start;
	for (Int i = 0; i < 3; i = i + 1) {
		sum = sum + x;
	}
	return sum;
}

/// The variable decides which code follows, on one path a longer one.
Int otherOperations(Int condition, Int x) {
	bool negate = false;
	if (condition > 0) {
		negate = true;
	}
	x = x + 1;
	if (negate) {
		x = -x;
		x = x * 3;
	}
	return x + condition;
}

/// The variable decides whether another branch follows.
Int otherBranches(Int condition, Int x) {
	bool clamp = false;
	if (condition > 0) {
		clamp = true;
	}
	x = x + 1;
	if (clamp) {
		if (x > 10) {
			x = 10;
		}
	}
	return x * 2;
}

/// The variable decides whether the function returns.
Int earlyReturn(Int condition, Int x) {
	bool done = false;
	if (condition > 0) {
		done = true;
	}
	x = x + 1;
	if (done) {
		return x;
	}
	x = x * 7;
	return x;
}

/// Several such branches, one after the other.
Int severalBranches(Int a, Int b, Int c) {
	int32_t weight = 1;
	if (a > 0) {
		weight += 1;
	}
	if (b > 0) {
		weight += 10;
	}
	if (c > 0) {
		weight += 100;
	}
	Int sum = a + b + c;
	return sum * weight;
}

/// The same with `val`s that are made of the variables.
Int severalValues(Int a, Int b) {
	int32_t start = 1;
	int32_t step = 10;
	if (a > 0) {
		start = 2;
	}
	if (b > 0) {
		step = 20;
	}
	Int x = start;
	Int y = step;
	return x + y + a * b;
}

/// The branch is in another one, and only one of its sides changes the variable.
Int nestedBranch(Int a, Int b, Int x) {
	int32_t weight = 1;
	if (a > 0) {
		x = x + 1;
		if (b > 0) {
			weight = 3;
		}
		x = x * 2;
	} else {
		x = x - 1;
	}
	return x * weight;
}

/// Branches that change no C++ state surround the one that does.
Int amongOtherBranches(Int a, Int b, Int x) {
	int32_t weight = 1;
	if (x > 5) {
		x = x - 5;
	}
	if (a > 0) {
		weight = 3;
	}
	if (b > 0) {
		x = x + 1;
	}
	x = x * weight;
	if (x > 20) {
		x = x - 20;
	}
	return x;
}

/// All of it is in a region, whose code is traced on its own.
Int inRegion(Int condition, Int x) {
	region([&] {
		int32_t factor = 2;
		if (condition > 0) {
			factor = 5;
		}
		x = x + 1;
		x = x * factor;
	});
	return x + 1;
}

/// All of it is in an explicit loop.
Int inExplicitLoop(Int n, Int x) {
	For(Int(0), n, Int(1), [&](const Int& i) {
		int32_t factor = 2;
		if (i > 1) {
			factor = 3;
		}
		x = x + 1;
		x = x * factor;
	});
	return x;
}

/// One of two values is used without a copy of it.
Int pickedReference(Int condition, Int x, Int y) {
	const auto& picked = condition > 0 ? x : y;
	Int z = x * y;
	z = z - x;
	return z + picked;
}

int32_t weigh(int32_t value, int32_t weight) {
	return value * weight;
}

/// The variable is an argument of a runtime call.
Int argumentOfCall(Int condition, Int x) {
	int32_t weight = 2;
	if (condition > 0) {
		weight = 5;
	}
	x = x + 1;
	return invoke(weigh, x, Int(weight)) + invoke(weigh, x, Int(1));
}

__attribute__((noinline)) void addUpTo(Int& x, int32_t n) {
	for (Int i = 0; i < n; i = i + 1) {
		x = x + i;
	}
}

/// The compiler may make one call of the two.
__attribute__((noinline)) void addInBothArms(Int& condition, Int& x) {
	if (condition > 0) {
		addUpTo(x, 2);
	} else {
		addUpTo(x, 5);
	}
}

Int sharedCall(Int condition, Int x) {
	addInBothArms(condition, x);
	return x;
}

} // namespace

PROGRAM_TEST("path-split-tests/constantOperand", constantOperand) {
	CHECK(f(1, 7) == 40);
	CHECK(f(0, 7) == 16);
}

PROGRAM_TEST("path-split-tests/constantValue", constantValue) {
	CHECK(f(1, 7) == 29);
	CHECK(f(0, 7) == 26);
}

PROGRAM_TEST("path-split-tests/otherOperations", otherOperations) {
	CHECK(f(1, 7) == -23);
	CHECK(f(0, 7) == 8);
}

PROGRAM_TEST("path-split-tests/otherBranches", otherBranches) {
	CHECK(f(1, 7) == 16);
	CHECK(f(1, 70) == 20);
	CHECK(f(0, 70) == 142);
}

PROGRAM_TEST("path-split-tests/earlyReturn", earlyReturn) {
	CHECK(f(1, 7) == 8);
	CHECK(f(0, 7) == 56);
}

PROGRAM_TEST("path-split-tests/severalBranches", severalBranches) {
	for (const int32_t a : {-1, 1}) {
		for (const int32_t b : {-2, 2}) {
			for (const int32_t c : {-4, 4}) {
				CHECK(f(a, b, c) == (a + b + c) * (1 + (a > 0 ? 1 : 0) + (b > 0 ? 10 : 0) + (c > 0 ? 100 : 0)));
			}
		}
	}
}

PROGRAM_TEST("path-split-tests/severalValues", severalValues) {
	CHECK(f(0, 0) == 11);
	CHECK(f(0, 3) == 21);
	CHECK(f(3, 0) == 12);
	CHECK(f(3, 3) == 31);
}

PROGRAM_TEST("path-split-tests/nestedBranch", nestedBranch) {
	CHECK(f(1, 1, 7) == 48);
	CHECK(f(1, 0, 7) == 16);
	CHECK(f(0, 1, 7) == 6);
}

PROGRAM_TEST("path-split-tests/amongOtherBranches", amongOtherBranches) {
	CHECK(f(1, 1, 7) == 9);
	CHECK(f(1, 0, 30) == 55);
	CHECK(f(0, 1, 30) == 6);
	CHECK(f(0, 0, 3) == 3);
}

PROGRAM_TEST("path-split-tests/inRegion", inRegion) {
	CHECK(f(1, 7) == 41);
	CHECK(f(0, 7) == 17);
}

PROGRAM_TEST("path-split-tests/inExplicitLoop", inExplicitLoop) {
	CHECK(f(0, 7) == 7);
	CHECK(f(2, 7) == 34);
	CHECK(f(4, 7) == 318);
}

PROGRAM_TEST("path-split-tests/pickedReference", pickedReference) {
	CHECK(f(1, 10, 20) == 200);
	CHECK(f(0, 10, 20) == 210);
}

PROGRAM_TEST("path-split-tests/argumentOfCall", argumentOfCall) {
	CHECK(f(1, 7) == 48);
	CHECK(f(0, 7) == 24);
}

PROGRAM_TEST("path-split-tests/sharedCall", sharedCall) {
	CHECK(f(1, 7) == 8);
	CHECK(f(0, 7) == 17);
}

} // namespace nautilus::engine
