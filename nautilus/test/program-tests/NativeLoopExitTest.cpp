// Native loops that end by `break`, `return` or `Return()` instead of their condition. The tracer runs the body of a
// function again for every path that is missing, and each time the C++ loops in it have to come to an end: what the
// branches of a pass answer must lead out of them, also where everything is recorded already (`PathExplorer`).
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include <array>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

val<int32_t> breakAtStart(val<int32_t> n) {
	val<int32_t> i = 0;
	while (true) {
		if (i >= n) {
			break;
		}
		i = i + 1;
	}
	return i;
}

val<int32_t> breakAtEnd(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		if (i % 2 == 0) {
			sum = sum + i;
		}
		i = i + 1;
		if (i >= n) {
			break;
		}
	}
	return sum;
}

/// The pass that records the body of the outer loop goes through the condition of the inner one a third time.
val<int32_t> nestedBreaks(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		val<int32_t> j = 0;
		while (true) {
			if (j >= i) {
				break;
			}
			j = j + 1;
			sum = sum + 1;
		}
		if (i >= n) {
			break;
		}
		i = i + 1;
	}
	return sum;
}

val<int32_t> threeNestedBreaks(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		while (true) {
			val<int32_t> k = i + sum;
			while (true) {
				if (k % 4 == 0) {
					break;
				}
				k = k + 1;
				sum = sum + 1;
			}
			if (sum % 5 == 0) {
				break;
			}
			sum = sum + 1;
		}
		if (i >= n) {
			break;
		}
		i = i + 1;
		sum = sum + 1;
	}
	return sum;
}

/// The way out is behind the true side of another branch.
val<int32_t> breakInArm(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		if (i % 3 == 0) {
			if (i >= n) {
				break;
			}
			sum = sum + 1;
		}
		i = i + 1;
	}
	return sum;
}

/// When the first pass has taken both sides of the outer branch, the only way out is behind the open inner one.
val<int32_t> breakBehindContinue(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		if (i % 3 == 0) {
			if (i < n) {
				i = i + 1;
				sum = sum + 1;
				continue;
			}
			break;
		}
		i = i + 1;
		sum = sum + 2;
	}
	return sum;
}

val<int32_t> returnFromLoops(val<int32_t> n) {
	val<int32_t> i = 0;
	while (true) {
		val<int32_t> j = i;
		while (true) {
			if (j > n) {
				return i * 100 + j;
			}
			if (j % 4 == 3) {
				break;
			}
			j = j + 1;
		}
		i = i + 1;
	}
}

val<int32_t> loopInRegion(val<int32_t> n) {
	val<int32_t> result = 0;
	for (static_val<int> i = 0; i < 2; ++i) {
		region([&] { result = result + nestedBreaks(n + i); });
	}
	return result;
}

/// An arm is recorded without snapshots until it meets a native branch, and then starts over.
val<int32_t> loopInIf(val<int32_t> n) {
	val<int32_t> i = 0;
	If(n > 2, [&] {
		i = i + 1;
		while (true) {
			if (i >= n) {
				break;
			}
			// the pass that is thrown away does not trace these
			If(i % 2 == 0, [&] { i = i + 1; });
			region([&] { i = i + 1; });
		}
	});
	return i;
}

val<int32_t> loopInWhile(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	While([&] { return i < n; },
	      [&] {
		      i = i + 1;
		      while (true) {
			      if ((i + n) % 3 == 0) {
				      break;
			      }
			      i = i + 1;
			      sum = sum + i;
		      }
		      If(sum > 40, [&] { Break(); });
	      });
	return sum;
}

/// The arm is recorded without snapshots up to the first branch, and the way out of the loop is a chain of true sides.
val<int32_t> deepBreakInIf(val<int32_t> n) {
	val<int32_t> i = 0;
	If(n > 2, [&] {
		while (true) {
			bool found = true;
			for (static_val<int> bit = 0; bit < 5; ++bit) {
				i = i + 1;
				if ((i + bit) % 7 < 6) {
					continue;
				}
				found = false;
				break;
			}
			if (found) {
				break;
			}
		}
	});
	return i;
}

/// A pass that took both sides of the outer loop has open branches ahead of it in the inner ones.
val<int32_t> branchesInLoops(val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		for (static_val<int> k = 0; k < 3; ++k) {
			for (val<int32_t> j = 0; j < i; j = j + 1) {
				if (j > k) {
					if (j % 2 == 0) {
						continue;
					}
					sum = sum + j;
				} else if (j % 3 == 1) {
					break;
				}
				sum = sum + 1;
			}
		}
	}
	return sum;
}

val<int32_t> loopInCondition(val<int32_t> n) {
	val<int32_t> i = 0;
	While(
	    [&] {
		    while (true) {
			    if (i % 3 == 1) {
				    break;
			    }
			    i = i + 1;
		    }
		    return i < n;
	    },
	    [&] { i = i + 1; });
	return i;
}

/// The flag that ends the loop is a val, behind the merge of a loop with a branch.
val<int32_t> bubbleSort(val<int32_t*> values, val<int32_t> count) {
	val<int32_t> rounds = 0;
	while (true) {
		val<bool> swapped = false;
		for (val<int32_t> i = 0; i < count - 1; i = i + 1) {
			val<int32_t> a = values[i];
			val<int32_t> b = values[i + 1];
			if (a > b) {
				values[i] = b;
				values[i + 1] = a;
				swapped = true;
			}
		}
		rounds = rounds + 1;
		if (!swapped) {
			break;
		}
	}
	return rounds;
}

val<int32_t> gotoOutOfTwoLoops(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	while (true) {
		val<int32_t> j = 0;
		while (true) {
			if (j > i) {
				break;
			}
			if (sum > n + 9) {
				goto out;
			}
			sum = sum + j;
			j = j + 1;
		}
		i = i + 1;
	}
out:
	return sum * 10 + i;
}

val<int32_t> loopInNativeCondition(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	auto nextMultiple = [&] {
		val<int32_t> k = i;
		while (true) {
			if (k % 3 == 0) {
				break;
			}
			k = k + 1;
		}
		return k;
	};
	while (nextMultiple() < n) {
		i = i + 1;
		sum = sum + 2;
	}
	return sum;
}

#ifdef ENABLE_TRACING
/// No branch ends the C++ loop: only the exception of `Return()` does, which the arm catches while it is traced.
val<int32_t> explicitReturn(val<int32_t> n) {
	val<int32_t> i = 0;
	while (true) {
		i = i + 1;
		If(i > n, [&] { Return(i * 2); });
	}
}

val<int32_t> explicitReturnBehindBranch(val<int32_t> n) {
	val<int32_t> i = 0;
	while (true) {
		if (i % 3 == 0) {
			i = i + 2;
		} else {
			i = i + 1;
		}
		If(i > n, [&] { Return(i * 2); });
	}
}

/// Every path through the construct leaves the function, so the body ends there.
val<int32_t> everyArmReturns(val<int32_t> n) {
	val<int32_t> i = n;
	while (true) {
		if (i % 3 == 0) {
			i = i + 2;
		}
		If(i > 5, [&] { Return(i * 2); }, [&] { Return(i); });
	}
}

/// The same loop in an arm that starts over: no branch ends the pass that is thrown away.
val<int32_t> explicitReturnInArm(val<int32_t> n) {
	val<int32_t> i = 0;
	If(n < 50, [&] {
		if (n > 3) {
			i = i + 1;
		}
		while (true) {
			i = i + 1;
			If(i > n, [&] { Return(i * 2); });
		}
	});
	return i;
}

/// No native branch: the arm is recorded without tags until the tracer meets the inner `If` a second time.
val<int32_t> onlyExplicitReturnInArm(val<int32_t> n) {
	val<int32_t> i = 0;
	If(n < 50, [&] {
		while (true) {
			i = i + 1;
			If(i > n, [&] { Return(i * 2); });
		}
	});
	return i;
}

val<int32_t> onlyExplicitBreakInBody(val<int32_t> n) {
	val<int32_t> i = 0;
	For(val<int32_t>(0), val<int32_t>(3), [&](val<int32_t>&) {
		while (true) {
			i = i + 1;
			If(i > n, [&] { Break(); });
		}
	});
	return i;
}

val<int32_t> onlyExplicitContinueInBody(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> round = 0;
	While([&] { return round < 3; },
	      [&] {
		      round = round + 1;
		      while (true) {
			      i = i + 1;
			      If(i > n, [&] { Continue(); });
		      }
	      });
	return i;
}

/// The construct that repeats is not the one that leaves the loop.
val<int32_t> otherConstructsInLoop(val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> sum = 0;
	If(n < 50, [&] {
		while (true) {
			region([&] { sum = sum + i; });
			val<int32_t> j = 0;
			While([&] { return j < 2; }, [&] { j = j + 1; });
			i = i + j;
			If(i > n, [&] { Return(sum); });
		}
	});
	return i;
}
#endif

} // namespace

PROGRAM_TEST("native-loop-exit-tests/breakAtStart", breakAtStart) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/breakAtEnd", breakAtEnd) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/nestedBreaks", nestedBreaks) {
	REQUIRE(f(4) == 10);
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/threeNestedBreaks", threeNestedBreaks) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/breakInArm", breakInArm) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/breakBehindContinue", breakBehindContinue) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/returnFromLoops", returnFromLoops) {
	f.matchesInterpreter(smallInts);
}
PROGRAM_TEST("native-loop-exit-tests/loopInRegion", loopInRegion) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/loopInIf", loopInIf) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/loopInWhile", loopInWhile) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/deepBreakInIf", deepBreakInIf) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/branchesInLoops", branchesInLoops) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/loopInCondition", loopInCondition) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/bubbleSort", bubbleSort) {
	std::array<int32_t, 6> values {5, 1, 4, 1, 9, 2};
	REQUIRE(f(values.data(), 6) == 4); // three rounds that swap, and one that does not
	REQUIRE(values == std::array<int32_t, 6> {1, 1, 2, 4, 5, 9});
	REQUIRE(f(values.data(), 6) == 1);
	REQUIRE(f(values.data(), 0) == 1);
}
PROGRAM_TEST("native-loop-exit-tests/gotoOutOfTwoLoops", gotoOutOfTwoLoops) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/loopInNativeCondition", loopInNativeCondition) {
	f.matchesInterpreter(someInts);
}
#ifdef ENABLE_TRACING
PROGRAM_TEST("native-loop-exit-tests/everyArmReturns", everyArmReturns) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/explicitReturnInArm", explicitReturnInArm) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/onlyExplicitReturnInArm", onlyExplicitReturnInArm) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/onlyExplicitBreakInBody", onlyExplicitBreakInBody) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/onlyExplicitContinueInBody", onlyExplicitContinueInBody) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/otherConstructsInLoop", otherConstructsInLoop) {
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/explicitReturn", explicitReturn) {
	REQUIRE(f(9) == 20);
	f.matchesInterpreter(someInts);
}
PROGRAM_TEST("native-loop-exit-tests/explicitReturnBehindBranch", explicitReturnBehindBranch) {
	f.matchesInterpreter(someInts);
}

TEST_CASE("Native loops end whatever the passes of the tracer do after a merge") {
	for (const char* option : {"tracing.continueAfterMerge", "tracing.checkOperands"}) {
		DYNAMIC_SECTION(option << "=false") {
			checkProgramsWith("native-loop-exit-tests",
			                  [&](engine::Options& options) { options.setOption(option, false); });
		}
	}
	for (const char* option : {"tracing.unwindPausedPasses", "tracing.forceConstructRestarts"}) {
		DYNAMIC_SECTION(option << "=true") {
			checkProgramsWith("native-loop-exit-tests",
			                  [&](engine::Options& options) { options.setOption(option, true); });
		}
	}
}
#endif

} // namespace nautilus::engine
