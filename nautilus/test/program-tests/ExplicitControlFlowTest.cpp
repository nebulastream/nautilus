// Explicit control flow on region scopes (docs/plans/nautilus-0.4/01-tracing-frontend.md §5, M2.5): what the constructs
// of nautilus/control_flow.hpp compute, alone and mixed with native control flow, against a C++ oracle. How they are
// traced is in tracing-tests/ExplicitControlFlowTraceTest.cpp, the errors are in
// execution-tests/ExplicitControlFlowTest.cpp.

#include "ExplicitControlFlowFunctions.hpp"
#include "ProgramTest.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace nautilus::engine {

namespace {

/// Checks @p f against the same function written in C++. The interpreter runs the constructs too, so it is no oracle.
void checkOracle(const testing::ProgramFunction<int64_t(int64_t)>& f, int64_t (*oracle)(int64_t),
                 const std::vector<int64_t>& inputs) {
	for (const auto x : inputs) {
		INFO("input " << x);
		CHECK(f(x) == oracle(x));
	}
}

// ---- constructs -----------------------------------------------------------------------------------------------------

val<int64_t> explicitIf(val<int64_t> x) {
	val<int64_t> r = 0;
	If(x > 0, [&] { r = r + 1; }, [&] { r = r - 1; });
	return r;
}

val<int64_t> explicitValueIf(val<int64_t> a, val<int64_t> b) {
	return If(a > b, [&] { return a; }, [&] { return b; });
}

val<int64_t> cfIfElse(val<int64_t> x) {
	val<int64_t> r = 0;
	If(x > 0, [&] { r = 1; }, [&] { r = 2; });
	return r * 10 + x;
}
int64_t cfIfElseRef(int64_t x) {
	return (x > 0 ? 1 : 2) * 10 + x;
}

val<int64_t> cfValueIf(val<int64_t> x) {
	val<int64_t> a = x * 3;
	val<int64_t> b = x + 100;
	val<int64_t> m = If(a > b, [&] { return a; }, [&] { return b; });
	return m;
}
int64_t cfValueIfRef(int64_t x) {
	return std::max(x * 3, x + 100);
}

int64_t cfSumForRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		sum += i;
	}
	return sum;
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
int64_t explicitWhileBreakRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < 100; ++i) {
		if (i == n) {
			break;
		}
		sum += i;
	}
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
int64_t explicitForRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i % 2 == 0) {
			continue;
		}
		sum += i;
	}
	return sum;
}

/// Counts the code after an exit in the same lambda, which neither a trace nor the interpreter may reach. Never reset:
/// a function is traced before the body of its test runs.
int reachedAfterExit = 0;

val<int64_t> cfOpsAfterBreak(val<int64_t> n) {
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	While([&] { return i < n; },
	      [&] {
		      If(i == 3, [&] {
			      Break();
			      reachedAfterExit++;
			      sum = sum + 1000;
		      });
		      sum = sum + i;
		      i = i + 1;
	      });
	return sum;
}
int64_t cfOpsAfterBreakRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i == 3) {
			break;
		}
		sum += i;
	}
	return sum;
}

int64_t cfNestedRef(int64_t n) {
	int64_t total = 0;
	for (int64_t i = 0; i < n; ++i) {
		for (int64_t j = 0; j < i; ++j) {
			total += (i + j) % 3 == 0 ? 1 : 2;
		}
	}
	return total;
}

template <int Length>
int64_t cfChainedIfRef(int64_t x) {
	int64_t r = 0;
	for (int i = 0; i < Length; ++i) {
		r += x > i ? 1 : 0;
	}
	return r;
}

// ---- Return ---------------------------------------------------------------------------------------------------------

int64_t explicitReturnRef(int64_t x) {
	return x < 0 ? -1 : x * 2;
}

int64_t cfReturnNestedRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i == 3 && n > 4) {
			return sum * 100;
		}
		sum += i;
	}
	return sum + 7;
}

// `return Break();` spells the exit as a native one; a native `return;` ends the lambda, a Continue in a body
val<int64_t> cfReturnExits(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i == 2, [&] { return Continue(); });
		If(i == 6, [&] { return Break(); });
		If(sum > 100, [&] { return Return(val<int64_t>(-5)); });
		if (i == 4) {
			return;
		}
		sum = sum + n * i;
	});
	return sum;
}
int64_t cfReturnExitsRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i == 2) {
			continue;
		}
		if (i == 6) {
			break;
		}
		if (sum > 100) {
			return -5;
		}
		if (i == 4) {
			continue;
		}
		sum += n * i;
	}
	return sum;
}

// both arms return, out of two loops; the values are of different paths
val<int64_t> cfReturnAll(val<int64_t> n) {
	val<int64_t> sum = 0;
	While([&] { return sum < 1000; },
	      [&] {
		      sum = sum + 1;
		      For(val<int64_t>(0), n, [&](val<int64_t> i) {
			      sum = sum + i;
			      If(sum > 50, [&] { If(i > 5, [&] { Return(i); }, [&] { Return(-sum); }); });
		      });
	      });
	return sum;
}
int64_t cfReturnAllRef(int64_t n) {
	int64_t sum = 0;
	while (sum < 1000) {
		sum += 1;
		for (int64_t i = 0; i < n; ++i) {
			sum += i;
			if (sum > 50) {
				return i > 5 ? i : -sum;
			}
		}
	}
	return sum;
}

// every path returns: the code after the outer construct is not reached
val<int64_t> cfReturnEverywhere(val<int64_t> n) {
	If(
	    n > 5, [&] { Return(n + 1); },
	    [&] {
		    If(n > 2, [&] { Return(n + 2); }, [&] { Return(n + 3); });
		    reachedAfterExit++;
	    });
	reachedAfterExit++;
	return val<int64_t>(0);
}
int64_t cfReturnEverywhereRef(int64_t n) {
	return n > 5 ? n + 1 : (n > 2 ? n + 2 : n + 3);
}

// Return leaves the innermost function that is called as one, a plain helper is part of its caller
void returnFromHelper(val<int64_t> x) {
	If(x > 10, [&] { Return(x + 1000); });
}
val<int64_t> cfReturnInCallee(val<int64_t> x) {
	static auto callee = NautilusFunction {"cfCallee", +[](val<int64_t> v) {
		                                       If(v > 5, [&] { Return(v * 2); });
		                                       return val<int64_t>(1);
	                                       }};
	val<int64_t> r = callee(x);
	returnFromHelper(x);
	return r + 7;
}
int64_t cfReturnInCalleeRef(int64_t x) {
	return x > 10 ? x + 1000 : (x > 5 ? x * 2 : 1) + 7;
}

// an arm in which every path leaves: the code after the construct is unreachable
val<int64_t> cfAllArmsLeave(val<int64_t> n) {
	val<int64_t> sum = 0;
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      If(i > 2, [&] { Break(); }, [&] { Continue(); });
		      sum = sum + 1000; // unreachable
	      });
	i = i + 1;
	return sum + i;
}

// ---- mixed with native control flow ---------------------------------------------------------------------------------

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

int64_t cfNativeIfInArmRef(int64_t x) {
	int64_t r = x > 0 ? (x > 10 ? 1 : 2) : 3;
	return x == 5 ? r + 100 : r;
}

val<int64_t> cfNativeBeforeAndAfter(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 3) {
		r = r + 1;
	}
	For(val<int64_t>(0), val<int64_t>(4), [&](val<int64_t> i) { r = r + i; });
	if (x < 0) {
		r = r + 50;
	}
	If(x == 7, [&] { r = r * 2; });
	if (x > 100) {
		r = r + 1000;
	}
	return r;
}
int64_t cfNativeBeforeAndAfterRef(int64_t x) {
	int64_t r = 0;
	if (x > 3) {
		r += 1;
	}
	r += 6;
	if (x < 0) {
		r += 50;
	}
	if (x == 7) {
		r *= 2;
	}
	if (x > 100) {
		r += 1000;
	}
	return r;
}

val<int64_t> cfNativeLoopInBody(val<int64_t> n) {
	val<int64_t> i = 0;
	val<int64_t> s = 0;
	While([&] { return i < n; },
	      [&] {
		      val<int64_t> j = 0;
		      while (j < i) {
			      s = s + 1;
			      j = j + 1;
		      }
		      i = i + 1;
	      });
	return s;
}
int64_t cfNativeLoopInBodyRef(int64_t n) {
	int64_t s = 0;
	for (int64_t i = 0; i < n; ++i) {
		s += i;
	}
	return s;
}

// Break inside an implicit if, and If(c, Break) followed by recorded operations in the same body
val<int64_t> cfBreakInNativeIf(val<int64_t> n) {
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	While([&] { return i < 1000; },
	      [&] {
		      if (i >= n) {
			      Break();
		      }
		      sum = sum + i;
		      i = i + 1;
	      });
	return sum;
}
int64_t cfBreakInNativeIfRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < 1000 && i < n; ++i) {
		sum += i;
	}
	return sum;
}

val<int64_t> cfRegionInArm(val<int64_t> x) {
	val<int64_t> r = 0;
	If(x > 0, [&] {
		region([&] {
			if (x > 5) {
				r = 1;
			} else {
				r = 2;
			}
		});
		r = r + 10;
	});
	return r;
}
int64_t cfRegionInArmRef(int64_t x) {
	return x > 0 ? (x > 5 ? 1 : 2) + 10 : 0;
}

// a construct and a region recorded before the native branch that restarts the arm, in every arm of a chain
val<int64_t> cfRestartedChain(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < 20; i++) {
		If(x > i, [&] {
			If(r > 7, [&] { r = r + 1; }, [&] { r = r + 2; });
			region([&] {
				if (r > 11) {
					r = r + 3;
				}
			});
			if (r > 30) {
				r = r - 20;
			}
		});
	}
	return r;
}
int64_t cfRestartedChainRef(int64_t x) {
	int64_t r = 0;
	for (int i = 0; i < 20; ++i) {
		if (x > i) {
			r += r > 7 ? 1 : 2;
			r += r > 11 ? 3 : 0;
			r -= r > 30 ? 20 : 0;
		}
	}
	return r;
}

// ---- owned values ---------------------------------------------------------------------------------------------------

struct Tracked {
	static inline int constructed = 0;
	static inline int destroyed = 0;
	Tracked() {
		++constructed;
	}
	Tracked(const Tracked&) {
		++constructed;
	}
	~Tracked() {
		++destroyed;
	}
};

val<int64_t> cfOwnedBreak(val<int64_t> n) {
	val<Tracked> outer;
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	While([&] { return i < n; },
	      [&] {
		      val<Tracked> inner;
		      If(i == 3, [&] { Break(); });
		      sum = sum + i;
		      i = i + 1;
	      });
	return sum;
}
int64_t cfOwnedBreakRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n && i != 3; ++i) {
		sum += i;
	}
	return sum;
}

val<int64_t> cfOwnedReturn(val<int64_t> n) {
	val<Tracked> outer;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		val<Tracked> inner;
		If(i == 2, [&] { Return(i); });
	});
	return val<int64_t>(-1);
}
int64_t cfOwnedReturnRef(int64_t n) {
	return n > 2 ? 2 : -1;
}

// ---- the types that Return carries ----------------------------------------------------------------------------------

template <typename T>
val<T> cfReturnValue(val<T*> values) {
	If(values[0] == values[1], [&] { Return(values[2]); }); // an element reference: the element is returned
	val<T> last = values[3];
	If(values[0] == values[2], [&] { Return(last); });
	return values[1];
}

template <typename T>
void checkReturnType(testing::Stage& stage, T a, T b) {
	INFO(typeid(T).name());
	auto f = stage.registerFunction(cfReturnValue<T>);
	T first[] = {a, a, b, a};
	CHECK(f(first) == b);
	T second[] = {a, b, a, b};
	CHECK(f(second) == b);
	T third[] = {b, a, a, b};
	CHECK(f(third) == a);
}

enum class Color : uint8_t { Red = 1, Blue = 200 };
val<Color> cfReturnEnum(val<int64_t> x) {
	If(x > 3, [&] { Return(val<Color>(Color::Blue)); });
	return val<Color>(Color::Red);
}
// the interpreter cannot register a function that returns an enum, so it is called from one that does not
val<int64_t> cfCallsReturnEnum(val<int64_t> x) {
	static auto callee = NautilusFunction {"cfReturnEnum", cfReturnEnum};
	val<int64_t> r = 1;
	if (callee(x) == Color::Blue) {
		r = 200;
	}
	return r;
}

val<int32_t*> cfReturnPointer(val<int32_t*> values) {
	If(values[0] > 0, [&] { Return(values + 1); });
	return values;
}

void cfReturnNothing(val<int64_t*> out, val<int64_t> x) {
	If(x > 3, [&] { Return(); });
	*out = x;
}

// ---- the loops with attributes (ExplicitControlFlowFunctions.hpp), without them -------------------------------------

int64_t cfAttributedLoopsRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		sum += i;
	}
	for (int64_t i = 0; i < n; i += 2) {
		int64_t j = 0;
		while (j < i) {
			j += 3;
		}
		sum += j;
	}
	for (int64_t k = n; k > 0; --k) {
		sum += 1;
	}
	for (int64_t i = 0; i < n; ++i) {
		sum -= i;
	}
	return sum;
}

int64_t cfAttributedLoopWithExitsRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i % 3 == 0) {
			sum += 1;
		}
		if (i == 7) {
			continue;
		}
		if (sum > 40) {
			break;
		}
		sum += i;
	}
	return sum;
}

int64_t cfAttributedLoopThatNeverRunsRef(int64_t n) {
	return n;
}

int64_t nativeAnnotatedLoopsRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; i = i + 1) {
		sum = sum + i;
	}
	for (int64_t i = 0; i < n; i = i + 2) {
		int64_t j = 0;
		while (j < i) {
			j = j + 3;
		}
		sum = sum + j;
	}
	int64_t k = n;
	do {
		sum = sum + 1;
		k = k - 1;
	} while (k > 0);
	for (int64_t i = 0; i < n; i = i + 1) {
		sum = sum - i;
	}
	return sum;
}

int64_t nativeAnnotatedLoopWithExitsRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; i = i + 1) {
		if (i % 3 == 0) {
			continue;
		}
		if (i > 20) {
			break;
		}
		sum = sum + i;
	}
	return sum;
}

int64_t nativeAnnotatedPlacesRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; i = i + 1) {
		for (int64_t j = 0; j < i; j = j + 1) {
			if (j > 4) {
				break;
			}
			sum = sum + j;
		}
		sum = sum + 1;
	}
	return sum;
}

int64_t annotatedExplicitLoopRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 3; i < n; ++i) {
		sum = sum + i;
	}
	return sum;
}

} // namespace

PROGRAM_TEST("explicit-control-flow-tests/explicitIf", explicitIf) {
	REQUIRE(f(1) == 1);
	REQUIRE(f(0) == -1);
}

PROGRAM_TEST("explicit-control-flow-tests/explicitValueIf", explicitValueIf) {
	REQUIRE(f(1, 2) == 2);
	REQUIRE(f(3, 2) == 3);
}

PROGRAM_TEST("explicit-control-flow-tests/ifElse", cfIfElse) {
	checkOracle(f, cfIfElseRef, {-3, 0, 1, 2, 5, 9, 13});
}

PROGRAM_TEST("explicit-control-flow-tests/valueIf", cfValueIf) {
	checkOracle(f, cfValueIfRef, {-5, 0, 40, 50, 51, 200});
}

PROGRAM_TEST("explicit-control-flow-tests/sumFor", cfSumFor) {
	checkOracle(f, cfSumForRef, {-3, 0, 1, 2, 5, 9, 13});
}

PROGRAM_TEST("explicit-control-flow-tests/explicitWhileBreak", explicitWhileBreak) {
	REQUIRE(f(4) == 6);
	REQUIRE(f(-1) == 4950);
	checkOracle(f, explicitWhileBreakRef, {0, 1, 7, 99, 150});
}

PROGRAM_TEST("explicit-control-flow-tests/explicitFor", explicitFor) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(6) == 9);
	checkOracle(f, explicitForRef, {0, 1, 2, 10});
}

PROGRAM_TEST("explicit-control-flow-tests/opsAfterBreak", cfOpsAfterBreak) {
	checkOracle(f, cfOpsAfterBreakRef, {0, 2, 3, 4, 10});
	CHECK(reachedAfterExit == 0);
}

PROGRAM_TEST("explicit-control-flow-tests/nested", cfNested) {
	checkOracle(f, cfNestedRef, {0, 1, 2, 5, 8});
}

PROGRAM_TEST("explicit-control-flow-tests/chainedIf1", cfChainedIf<1>) {
	checkOracle(f, cfChainedIfRef<1>, {-1, 0, 3, 100});
}

PROGRAM_TEST("explicit-control-flow-tests/chainedIf10", cfChainedIf<10>) {
	checkOracle(f, cfChainedIfRef<10>, {-1, 0, 3, 100});
}

PROGRAM_TEST("explicit-control-flow-tests/chainedIf30", cfChainedIf<30>) {
	checkOracle(f, cfChainedIfRef<30>, {-1, 0, 3, 100});
}

PROGRAM_TEST("explicit-control-flow-tests/explicitReturn", explicitReturn) {
	REQUIRE(f(-5) == -1);
	REQUIRE(f(5) == 10);
	checkOracle(f, explicitReturnRef, {-4, 0, 4});
}

PROGRAM_TEST("explicit-control-flow-tests/returnNested", cfReturnNested) {
	checkOracle(f, cfReturnNestedRef, {0, 3, 4, 5, 9});
}

PROGRAM_TEST("explicit-control-flow-tests/returnAll", cfReturnAll) {
	checkOracle(f, cfReturnAllRef, {0, 1, 5, 7, 30});
}

PROGRAM_TEST("explicit-control-flow-tests/returnEverywhere", cfReturnEverywhere) {
	checkOracle(f, cfReturnEverywhereRef, {0, 2, 3, 5, 6});
	CHECK(reachedAfterExit == 0);
}

PROGRAM_TEST("explicit-control-flow-tests/returnExits", cfReturnExits) {
	checkOracle(f, cfReturnExitsRef, {0, 1, 3, 5, 7, 12, 30, 60});
}

PROGRAM_TEST("explicit-control-flow-tests/returnInCallee", cfReturnInCallee) {
	checkOracle(f, cfReturnInCalleeRef, {0, 5, 6, 10, 11, 50});
}

PROGRAM_TEST("explicit-control-flow-tests/allArmsLeave", cfAllArmsLeave) {
	// with n > 0 the first iteration goes on with the same i forever, so only the inputs that skip the loop are run
	CHECK(f(0) == 1);
	CHECK(f(-1) == 1);
}

PROGRAM_TEST("explicit-control-flow-tests/explicitMixed", explicitMixed) {
	REQUIRE(f(11) == 11);
	REQUIRE(f(5) == 101);
	REQUIRE(f(2) == 0);
	REQUIRE(f(-1) == -1);
}

PROGRAM_TEST("explicit-control-flow-tests/nativeIfInArm", cfNativeIfInArm) {
	checkOracle(f, cfNativeIfInArmRef, {-1, 0, 3, 5, 10, 11, 20, 40});
}

PROGRAM_TEST("explicit-control-flow-tests/nativeBeforeAndAfter", cfNativeBeforeAndAfter) {
	checkOracle(f, cfNativeBeforeAndAfterRef, {-10, 0, 4, 7, 50, 101, 1000});
}

PROGRAM_TEST("explicit-control-flow-tests/nativeLoopInBody", cfNativeLoopInBody) {
	checkOracle(f, cfNativeLoopInBodyRef, {0, 1, 4, 9});
}

PROGRAM_TEST("explicit-control-flow-tests/breakInNativeIf", cfBreakInNativeIf) {
	checkOracle(f, cfBreakInNativeIfRef, {0, 1, 5, 999, 2000});
}

PROGRAM_TEST("explicit-control-flow-tests/regionInArm", cfRegionInArm) {
	checkOracle(f, cfRegionInArmRef, {-2, 1, 5, 6, 30});
}

PROGRAM_TEST("explicit-control-flow-tests/restartedChain", cfRestartedChain) {
	checkOracle(f, cfRestartedChainRef, {-1, 0, 1, 4, 9, 13, 19, 20, 100});
}

// The owned values die on the exit path.
PROGRAM_TEST("explicit-control-flow-tests/ownedBreak", cfOwnedBreak) {
	Tracked::constructed = Tracked::destroyed = 0;
	CHECK(f(10) == cfOwnedBreakRef(10));
	CHECK(Tracked::constructed == Tracked::destroyed);
	CHECK(Tracked::constructed == 1 + 4); // the outer value and one inner per iteration, the last one broken
	Tracked::constructed = Tracked::destroyed = 0;
	CHECK(f(2) == cfOwnedBreakRef(2));
	CHECK(Tracked::constructed == Tracked::destroyed);
	CHECK(Tracked::constructed == 1 + 2);
}

PROGRAM_TEST("explicit-control-flow-tests/ownedReturn", cfOwnedReturn) {
	Tracked::constructed = Tracked::destroyed = 0;
	CHECK(f(10) == cfOwnedReturnRef(10));
	CHECK(Tracked::constructed == Tracked::destroyed);
	CHECK(Tracked::constructed == 1 + 3);
	Tracked::constructed = Tracked::destroyed = 0;
	CHECK(f(1) == cfOwnedReturnRef(1));
	CHECK(Tracked::constructed == Tracked::destroyed);
}

TEST_CASE("Explicit control flow: Return carries every type", "[explicit-control-flow]") {
	testing::forEachStage([](testing::Stage& stage) {
		checkReturnType<int8_t>(stage, -5, 100);
		checkReturnType<uint8_t>(stage, 5, 200);
		checkReturnType<int16_t>(stage, -5, 30000);
		checkReturnType<uint16_t>(stage, 5, 60000);
		checkReturnType<int32_t>(stage, -5, 1 << 30);
		checkReturnType<uint32_t>(stage, 5, 4000000000u);
		checkReturnType<int64_t>(stage, -5, int64_t {1} << 60);
		checkReturnType<uint64_t>(stage, 5, uint64_t {1} << 63);
		checkReturnType<float>(stage, -1.5f, 2.25f);
		checkReturnType<double>(stage, -1.5, 1e300);
	});
}

PROGRAM_TEST("explicit-control-flow-tests/returnEnum", cfCallsReturnEnum) {
	CHECK(f(4) == 200);
	CHECK(f(3) == 1);
}

PROGRAM_TEST("explicit-control-flow-tests/returnPointer", cfReturnPointer) {
	int32_t values[] = {1, 2};
	CHECK(f(values) == values + 1);
	values[0] = 0;
	CHECK(f(values) == values);
}

PROGRAM_TEST("explicit-control-flow-tests/returnNothing", cfReturnNothing) {
	int64_t out = 0;
	f(&out, 2);
	CHECK(out == 2);
	f(&out, 9);
	CHECK(out == 2);
}

// Loops with attributes compute what they compute without.
PROGRAM_TEST("explicit-control-flow-tests/attributedLoops", cfAttributedLoops) {
	checkOracle(f, cfAttributedLoopsRef, {-1, 0, 1, 2, 7, 20});
}

PROGRAM_TEST("explicit-control-flow-tests/attributedLoopWithExits", cfAttributedLoopWithExits) {
	checkOracle(f, cfAttributedLoopWithExitsRef, {0, 1, 8, 9, 30});
}

PROGRAM_TEST("explicit-control-flow-tests/attributedLoopThatNeverRuns", cfAttributedLoopThatNeverRuns) {
	checkOracle(f, cfAttributedLoopThatNeverRunsRef, {0, 5});
}

PROGRAM_TEST("explicit-control-flow-tests/nativeAnnotatedLoops", nativeAnnotatedLoops) {
	checkOracle(f, nativeAnnotatedLoopsRef, {-1, 0, 1, 2, 7, 20});
}

PROGRAM_TEST("explicit-control-flow-tests/nativeAnnotatedLoopWithExits", nativeAnnotatedLoopWithExits) {
	checkOracle(f, nativeAnnotatedLoopWithExitsRef, {0, 1, 8, 9, 30});
}

PROGRAM_TEST("explicit-control-flow-tests/nativeAnnotatedPlaces", nativeAnnotatedPlaces) {
	checkOracle(f, nativeAnnotatedPlacesRef, {0, 1, 5, 9});
}

PROGRAM_TEST("explicit-control-flow-tests/annotatedExplicitLoop", annotatedExplicitLoop) {
	checkOracle(f, annotatedExplicitLoopRef, {0, 3, 4, 11});
}

#ifdef ENABLE_TRACING
TEST_CASE("Explicit control flow: every arm restarted once gives the same results", "[explicit-control-flow]") {
	testing::checkProgramsWith("explicit-control-flow-tests",
	                           [](Options& options) { options.setOption("tracing.forceConstructRestarts", true); });
}
#endif

} // namespace nautilus::engine
