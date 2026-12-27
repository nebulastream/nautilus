// The operations of the tracer one by one, and its frontend features: constant data and explicit control flow.
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/data.hpp"
#include "nautilus/select.hpp"

namespace nautilus::testing {

namespace {

val<int32_t> linearSum(val<int32_t> a, val<int32_t> b) {
	return (a + b) * a - b;
}

val<int32_t> ifElse(val<int32_t> a, val<int32_t> b) {
	val<int32_t> r = 0;
	if (a < b) {
		r = a;
	} else {
		r = b;
	}
	return r;
}

val<int32_t> countedLoop(val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sum = sum + i;
	}
	return sum;
}

// a val initialised from a constant and assigned later, in a loop
val<int32_t> constantAssignedInLoop(val<int32_t> n) {
	val<int32_t> k = 5;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		k = k + 1;
	}
	return k;
}

// a copy that is assigned later, in a loop
val<int32_t> copyAssignedInLoop(val<int32_t> a, val<int32_t> n) {
	val<int32_t> c = a;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		c = c + a;
	}
	return c;
}

// #95: a copy constructed from different sources on the two arms of a native ternary
val<int32_t> copyFromTwoSources(val<int32_t> a, val<int32_t> b) {
	val<int32_t> c = (a < b) ? a : b;
	return c + 1;
}

val<int32_t> selectOperation(val<bool> condition, val<int32_t> a, val<int32_t> b) {
	return select(condition, a, b);
}

val<int32_t> checkedDivision(val<int32_t> a, val<int32_t> b) {
	return a / b + a % b;
}

// a zero-trip loop in an if-arm, merged after the if: the constant after the merge is declared on one path only
val<float> zeroTripLoopMerge(val<float> p) {
	val<float> result = 0.0f;
	if (p != 0.0f) {
		val<float> acc = 0.0f;
		for (val<int32_t> i = 0; i < val<int32_t>(0); i = i + 1) {
			acc = 0.0f;
		}
		result = acc;
	}
	return select(result != 0.0f, val<float>(1.0f), val<float>(0.0f));
}

/// Both arms of the `if` and the back edge merge at the header of the inner loop.
val<int32_t> loopAfterBranchInLoop(val<int32_t> n) {
	val<int32_t> r = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (i % 3 == 0) {
			r = r + i;
		}
		val<int32_t> j = i;
		while (j > 0) {
			r = r + 1;
			j = j - 2;
		}
	}
	return r;
}

/// Two ways back to the header of the loop.
val<int32_t> loopWithContinue(val<int32_t> n) {
	val<int32_t> r = 0;
	val<int32_t> i = 0;
	while (i < n) {
		i = i + 1;
		if (r > 100) {
			continue;
		}
		r = r + i;
	}
	return r;
}

val<int32_t> nestedIf(val<int32_t> a, val<int32_t> b) {
	val<int32_t> r = a;
	if (a > 0) {
		if (b > 0) {
			r = a + b;
		} else {
			r = a - b;
		}
	}
	return r * 2;
}

const int32_t kTable[6] = {11, 22, 33, 44, 55, 66};

val<int32_t> constDataFixed() {
	val<const int32_t*> table = constData(kTable);
	return table[1] + table[4];
}

val<int32_t> constDataLookup(val<int32_t> i) {
	val<const int32_t*> table = constData(kTable);
	return table[i];
}

val<char> constDataString(val<int32_t> i) {
	val<const char*> text = constData("hello");
	val<char> c = text[i];
	return c;
}

val<int64_t> explicitIf(val<int64_t> x) {
	val<int64_t> r = 0;
	If(x > 0, [&] { r = r + 1; }, [&] { r = r - 1; });
	return r;
}

val<int64_t> explicitValueIf(val<int64_t> a, val<int64_t> b) {
	return If(a > b, [&] { return a; }, [&] { return b; });
}

val<int64_t> explicitWhileBreak(val<int64_t> n) {
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	While([&] { return i < 100; },
	      [&] {
		      If(i == n, [&] { Break(); });
		      sum = sum + i;
		      i = i + 1;
	      });
	return sum;
}

val<int64_t> explicitFor(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i % 2 == 0, [&] { Continue(); });
		sum = sum + i;
	});
	return sum;
}

val<int64_t> explicitReturn(val<int64_t> x) {
	If(x < 0, [&] { Return(val<int64_t>(-1)); });
	return x * 2;
}

val<int64_t> explicitMixed(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 3) {
		r = 1;
	}
	If(
	    x > 0,
	    [&] {
		    if (x > 10) {
			    r = r + 10;
		    }
	    },
	    [&] { r = r - 1; });
	if (x == 5) {
		r = r + 100;
	}
	return r;
}

} // namespace

PROGRAM_TEST("nir-trace/linearSum", linearSum) {
	REQUIRE(f(2, 3) == 7);
	f.matchesInterpreter(someIntPairs);
}
PROGRAM_TEST("nir-trace/ifElse", ifElse) {
	REQUIRE(f(1, 2) == 1);
	REQUIRE(f(2, 1) == 1);
	f.matchesInterpreter(someIntPairs);
}
PROGRAM_TEST("nir-trace/countedLoop", countedLoop) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 10);
}
PROGRAM_TEST("nir-trace/constantAssignedInLoop", constantAssignedInLoop) {
	REQUIRE(f(0) == 5);
	REQUIRE(f(3) == 8);
}
PROGRAM_TEST("nir-trace/copyAssignedInLoop", copyAssignedInLoop) {
	REQUIRE(f(7, 0) == 7);
	REQUIRE(f(7, 2) == 21);
}
PROGRAM_TEST("nir-trace/copyFromTwoSources", copyFromTwoSources) {
	REQUIRE(f(1, 2) == 2);
	REQUIRE(f(9, 3) == 4);
}
PROGRAM_TEST("nir-trace/selectOperation", selectOperation) {
	REQUIRE(f(true, 1, 2) == 1);
	REQUIRE(f(false, 1, 2) == 2);
}
PROGRAM_TEST("nir-trace/checkedDivision", checkedDivision) {
	REQUIRE(f(17, 5) == 5);
	REQUIRE(f(-17, 5) == -5);
}
PROGRAM_TEST("nir-trace/zeroTripLoopMerge", zeroTripLoopMerge) {
	REQUIRE(f(0.0f) == 0.0f);
	REQUIRE(f(3.0f) == 0.0f);
}
PROGRAM_TEST("nir-trace/loopAfterBranchInLoop", loopAfterBranchInLoop) {
	REQUIRE(f(1) == 0);
	REQUIRE(f(4) == 7);
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("nir-trace/loopWithContinue", loopWithContinue) {
	REQUIRE(f(4) == 10);
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("nir-trace/nestedIf", nestedIf) {
	REQUIRE(f(1, 2) == 6);
	REQUIRE(f(1, -2) == 6);
	REQUIRE(f(-1, 2) == -2);
}

PROGRAM_TEST("nir-trace/constDataFixed", constDataFixed) {
	REQUIRE(f() == 77);
}
PROGRAM_TEST("nir-trace/constDataLookup", constDataLookup) {
	for (int32_t i = 0; i < 6; i++) {
		REQUIRE(f(i) == kTable[i]);
	}
}
// the dump is that of a target with a signed char, which the result extends the sign of
PROGRAM_TEST_WITH("nir-trace/constDataString",
                  ({.referenceDump = std::is_signed_v<char> ? ProgramOptions::Dump::IfPresent
                                                            : ProgramOptions::Dump::No}),
                  constDataString) {
	REQUIRE(f(0) == 'h');
	REQUIRE(f(4) == 'o');
}

PROGRAM_TEST("nir-trace/explicitIf", explicitIf) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(0) == -1);
}
PROGRAM_TEST("nir-trace/explicitValueIf", explicitValueIf) {
	REQUIRE(f(1, 2) == 2);
	REQUIRE(f(3, 2) == 3);
}
PROGRAM_TEST("nir-trace/explicitWhileBreak", explicitWhileBreak) {
	REQUIRE(f(4) == 6);
	REQUIRE(f(-1) == 4950);
}
PROGRAM_TEST("nir-trace/explicitFor", explicitFor) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(6) == 9);
}
PROGRAM_TEST("nir-trace/explicitReturn", explicitReturn) {
	REQUIRE(f(-5) == -1);
	REQUIRE(f(5) == 10);
}
PROGRAM_TEST("nir-trace/explicitMixed", explicitMixed) {
	REQUIRE(f(11) == 11);
	REQUIRE(f(5) == 101);
	REQUIRE(f(2) == 0);
	REQUIRE(f(-1) == -1);
}

} // namespace nautilus::testing
