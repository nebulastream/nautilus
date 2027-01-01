// Explicit control flow on region scopes (docs/plans/nautilus-0.4/01-tracing-frontend.md §5, M2.5): the constructs of
// nautilus/control_flow.hpp, alone and mixed with native control flow, against a C++ oracle on every backend, and the
// single-pass guarantees through the tracing statistics.

#include "ExecutionTest.hpp"
#include "Golden.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace nautilus::engine {

namespace {

// ---- functions with an oracle ---------------------------------------------------------------------------------------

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

val<int64_t> cfSumFor(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum + i; });
	return sum;
}
int64_t cfSumForRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		sum += i;
	}
	return sum;
}

val<int64_t> cfWhileBreak(val<int64_t> n) {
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
int64_t cfWhileBreakRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < 100; ++i) {
		if (i == n) {
			break;
		}
		sum += i;
	}
	return sum;
}

val<int64_t> cfForContinue(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i % 2 == 0, [&] { Continue(); });
		sum = sum + i;
	});
	return sum;
}
int64_t cfForContinueRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i % 2 == 0) {
			continue;
		}
		sum += i;
	}
	return sum;
}

// the code after a Break in the same lambda is not reached
int hostEffects = 0;
val<int64_t> cfOpsAfterBreak(val<int64_t> n) {
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	While([&] { return i < n; },
	      [&] {
		      If(i == 3, [&] {
			      Break();
			      hostEffects++;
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

val<int64_t> cfReturnInArm(val<int64_t> x) {
	If(x < 0, [&] { Return(val<int64_t>(-1)); });
	return x * 2;
}
int64_t cfReturnInArmRef(int64_t x) {
	return x < 0 ? -1 : x * 2;
}

val<int64_t> cfReturnNested(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i == 3, [&] { If(n > 4, [&] { Return(sum * 100); }); });
		sum = sum + i;
	});
	return sum + 7;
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
		    hostEffects++;
	    });
	hostEffects++;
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
int64_t cfAllArmsLeaveRef(int64_t n) {
	// the loop never advances i inside the body: Continue re-checks i < n forever for n > 0, so the oracle runs only n
	// <= 0
	(void) n;
	return 1;
}

val<int64_t> cfNested(val<int64_t> n) {
	val<int64_t> total = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		For(val<int64_t>(0), i,
		    [&](val<int64_t> j) { If((i + j) % 3 == 0, [&] { total = total + 1; }, [&] { total = total + 2; }); });
	});
	return total;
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

// ---- mixed with native control flow --------------------------------------------------------------------------------

val<int64_t> cfNativeIfInArm(val<int64_t> x) {
	val<int64_t> r = 0;
	If(
	    x > 0,
	    [&] {
		    if (x > 10) {
			    r = 1;
		    } else {
			    r = 2;
		    }
	    },
	    [&] { r = 3; });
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

// the explicit twin of the corpus' chainedIf
int chainLength = 30;
[[maybe_unused]] val<int64_t> cfChainedIf(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < chainLength; i++) {
		If(x > i, [&] { r = r + 1; });
	}
	return r;
}
[[maybe_unused]] int64_t cfChainedIfRef(int64_t x) {
	int64_t r = 0;
	for (int i = 0; i < chainLength; ++i) {
		r += x > i ? 1 : 0;
	}
	return r;
}

// ---- owned values
// -----------------------------------------------------------------------------------------------------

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

/// The same for the iterations of an unrolled loop.
val<int64_t> cfOwnedStaticBreak(val<int64_t> n) {
	val<Tracked> outer;
	val<int64_t> sum = 0;
	StaticFor(0, 5, [&](int i) {
		val<Tracked> inner;
		If(n == i, [&] { Break(); });
		If(n == i + 10, [&] { Continue(); });
		sum = sum + i;
	});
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

// ---- errors
// -------------------------------------------------------------------------------------------------------------

[[maybe_unused]] val<int64_t> cfBreakThroughRegion(val<int64_t> n) {
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      region([&] { Break(); });
		      i = i + 1;
	      });
	return i;
}

[[maybe_unused]] val<int64_t> cfReturnThroughRegion(val<int64_t> n) {
	region([&] { If(n > 0, [&] { Return(n); }); });
	return n;
}

[[maybe_unused]] val<int64_t> cfBreakOutsideLoop(val<int64_t> n) {
	If(n > 0, [&] { Break(); });
	return n;
}

[[maybe_unused]] val<int64_t> cfContinueOutsideLoop(val<int64_t> n) {
	If(n > 0, [&] { Continue(); });
	return n;
}

[[maybe_unused]] val<int64_t> cfContinueThroughRegion(val<int64_t> n) {
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      i = i + 1;
		      region([&] { Continue(); });
	      });
	return i;
}

// the loop is left from its body: its condition is evaluated before every iteration, also the one that ends it
[[maybe_unused]] val<int64_t> cfBreakInCondition(val<int64_t> n) {
	val<int64_t> i = 0;
	While(
	    [&] {
		    If(i > 1, [&] { Break(); });
		    return i < n;
	    },
	    [&] { i = i + 1; });
	return i;
}

[[maybe_unused]] val<int64_t> cfContinueInCondition(val<int64_t> n) {
	val<int64_t> i = 0;
	While(
	    [&] {
		    If(i > 1, [&] { Continue(); });
		    return i < n;
	    },
	    [&] { i = i + 1; });
	return i;
}

// a loop of another function is not the loop of this one
[[maybe_unused]] void cfBreaks() {
	Break();
}
[[maybe_unused]] val<int64_t> cfBreakInHelperWithoutLoop(val<int64_t> n) {
	If(n > 0, [&] { cfBreaks(); });
	return n;
}

// ---- the harness
// ---------------------------------------------------------------------------------------------------------

/// Every way to run a function: interpreted, and compiled by every backend.
std::vector<std::string> allEngines() {
	std::vector<std::string> names {"interpreter"};
#ifdef ENABLE_TRACING
	const auto backends = testing::availableBackends();
	names.insert(names.end(), backends.begin(), backends.end());
#endif
	return names;
}

/// The engines that compile.
std::vector<std::string> tracedEngines() {
	auto names = allEngines();
	names.erase(names.begin());
	return names;
}

void checkAgainstOracle(const std::vector<std::string>& engines, val<int64_t> (*function)(val<int64_t>),
                        int64_t (*oracle)(int64_t), const std::vector<int64_t>& inputs,
                        const testing::OptionsTweak& tweak = {}) {
	for (const auto& name : engines) {
		DYNAMIC_SECTION(name) {
			auto engine = testing::makeEngine(name, tweak);
			auto compiled = engine.registerFunction(function);
			for (const auto x : inputs) {
				INFO("input " << x);
				CHECK(compiled(x) == oracle(x));
			}
		}
	}
}

// ---- loops with attributes ------------------------------------------------------------------------------------------

constexpr LoopAttributes HINTED {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true, .unroll = 4};
constexpr LoopAttributes SCALAR {.vectorize = LoopAttributes::Vectorize::Disable, .unroll = 1};

/// Every form of a loop with attributes, one nested in another, and one loop without.
val<int64_t> cfAttributedLoops(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum + i; }, HINTED);
	For(
	    val<int64_t>(0), n, val<int64_t>(2),
	    [&](val<int64_t> i) {
		    val<int64_t> j = 0;
		    While([&] { return j < i; }, [&] { j = j + 3; }, SCALAR);
		    sum = sum + j;
	    },
	    LoopAttributes {.noOverlap = true});
	val<int64_t> k = n;
	For([&] {}, [&] { return k > 0; }, [&] { k = k - 1; }, [&] { sum = sum + 1; }, LoopAttributes {.unroll = 2});
	For(val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum - i; });
	return sum;
}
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

/// A native branch in the body makes the tracer run the body again; `Break` and `Continue` give the header more than
/// one way in and the loop more than one way out.
val<int64_t> cfAttributedLoopWithExits(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(
	    val<int64_t>(0), n,
	    [&](val<int64_t> i) {
		    if (i % 3 == 0) {
			    sum = sum + 1;
		    }
		    If(i == 7, [&] { Continue(); });
		    If(sum > 40, [&] { Break(); });
		    sum = sum + i;
	    },
	    HINTED);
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

/// The condition of the loop is a constant: the loop goes, and what was said about it goes with it.
val<int64_t> cfAttributedLoopThatNeverRuns(val<int64_t> n) {
	val<int64_t> sum = n;
	While([&] { return val<bool>(false); }, [&] { sum = sum + 1; }, HINTED);
	return sum;
}
int64_t cfAttributedLoopThatNeverRunsRef(int64_t n) {
	return n;
}

// ---- native loops that say their attributes in the body -------------------------------------------------------------

/// A `for`, a `while` in a `for`, a `do` and a loop that says nothing.
val<int64_t> nativeAnnotatedLoops(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		annotateLoop(HINTED);
		sum = sum + i;
	}
	for (val<int64_t> i = 0; i < n; i = i + 2) {
		annotateLoop({.noOverlap = true});
		val<int64_t> j = 0;
		while (j < i) {
			annotateLoop(SCALAR);
			j = j + 3;
		}
		sum = sum + j;
	}
	val<int64_t> k = n;
	do {
		annotateLoop({.unroll = 2});
		sum = sum + 1;
		k = k - 1;
	} while (k > 0);
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum - i;
	}
	return sum;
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

/// Two calls about one loop with `continue` and `break` between them: the later one decides what both say.
val<int64_t> nativeAnnotatedLoopWithExits(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		annotateLoop({.vectorize = LoopAttributes::Vectorize::Enable, .unroll = 8});
		if (i % 3 == 0) {
			continue;
		}
		if (i > 20) {
			break;
		}
		annotateLoop({.vectorize = LoopAttributes::Vectorize::Disable, .noOverlap = true});
		sum = sum + i;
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

/// A call in front of a `break` is on a path that leaves the inner loop: it speaks about the loop around it. A call in
/// a loop over a `static_val`, which tracing unrolls, speaks about the loop of `val`s around that, and calls outside
/// every loop say nothing.
val<int64_t> nativeAnnotatedPlaces(val<int64_t> n) {
	val<int64_t> sum = 0;
	annotateLoop(HINTED);
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		for (val<int64_t> j = 0; j < i; j = j + 1) {
			if (j > 4) {
				annotateLoop({.unroll = 3});
				break;
			}
			sum = sum + j;
		}
		for (static_val<int> k = 0; k < 2; ++k) {
			annotateLoop({.noOverlap = true});
			sum = sum + static_cast<int>(k);
		}
	}
	annotateLoop(SCALAR);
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

/// In the body of an explicit loop the call adds to what the loop was given.
val<int64_t> annotatedExplicitLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(
	    val<int64_t>(0), n,
	    [&](val<int64_t> i) {
		    annotateLoop({.unroll = 3});
		    If(i > 2, [&] { sum = sum + i; });
	    },
	    LoopAttributes {.noOverlap = true, .unroll = 2});
	return sum;
}

int64_t annotatedExplicitLoopRef(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 3; i < n; ++i) {
		sum = sum + i;
	}
	return sum;
}

#ifdef ENABLE_TRACING
/// The NIR of @p function after the conversion, as text.
std::string nirOf(val<int64_t> (*function)(val<int64_t>), const std::string& backend, bool restarts = false,
                  bool requireExplicit = false) {
	// the dump of the conversion is not among the files of the executable, which are those of its backend
	const testing::ProcessTemporaryDirectory temporary;
	auto engine = testing::makeEngine(backend, [&](Options& options) {
		options.setOption("dump.after_nir_conversion", true);
		options.setOption("dump.console", false);
		options.setOption("tracing.forceConstructRestarts", restarts);
		options.setOption("tracing.requireExplicitControlFlow", requireExplicit);
	});
	engine.registerFunction(function)(0);
	std::string nir;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(temporary.path())) {
		if (entry.path().filename() == "after_nir_conversion.nir") {
			nir += testing::readFile(entry.path());
		}
	}
	return nir;
}

/// The loop attributes of the block labels of @p nir, in the order of the blocks.
std::vector<std::string> loopLabels(const std::string& nir) {
	std::vector<std::string> labels;
	for (auto at = nir.find(" loop("); at != std::string::npos; at = nir.find(" loop(", at + 1)) {
		labels.push_back(nir.substr(at + 1, nir.find(')', at) - at));
	}
	return labels;
}
#endif

[[maybe_unused]] int64_t counter(const compiler::CompilationStatistics& stats, const char* key) {
	const auto* value = stats.find(key);
	REQUIRE(value != nullptr);
	return std::get<int64_t>(*value);
}

} // namespace

TEST_CASE("Explicit control flow: If, value If, For, While with Break and Continue", "[explicit-control-flow]") {
	const std::vector<int64_t> small {-3, 0, 1, 2, 5, 9, 13};
	SECTION("If") {
		checkAgainstOracle(allEngines(), cfIfElse, cfIfElseRef, small);
	}
	SECTION("value If") {
		checkAgainstOracle(allEngines(), cfValueIf, cfValueIfRef, {-5, 0, 40, 50, 51, 200});
	}
	SECTION("For") {
		checkAgainstOracle(allEngines(), cfSumFor, cfSumForRef, small);
	}
	SECTION("While with Break in an If") {
		checkAgainstOracle(allEngines(), cfWhileBreak, cfWhileBreakRef, {0, 1, 7, 99, 150});
	}
	SECTION("For with Continue") {
		checkAgainstOracle(allEngines(), cfForContinue, cfForContinueRef, {0, 1, 2, 10});
	}
	SECTION("operations after Break in the same lambda") {
		hostEffects = 0;
		checkAgainstOracle(allEngines(), cfOpsAfterBreak, cfOpsAfterBreakRef, {0, 2, 3, 4, 10});
		CHECK(hostEffects == 0);
	}
	SECTION("nested loops and arms") {
		checkAgainstOracle(allEngines(), cfNested, cfNestedRef, {0, 1, 2, 5, 8});
	}
}

TEST_CASE("Explicit control flow: loops with attributes compute what they compute without", "[explicit-control-flow]") {
	SECTION("every form") {
		checkAgainstOracle(allEngines(), cfAttributedLoops, cfAttributedLoopsRef, {-1, 0, 1, 2, 7, 20});
	}
	SECTION("Break, Continue and a native branch in the body") {
		checkAgainstOracle(allEngines(), cfAttributedLoopWithExits, cfAttributedLoopWithExitsRef, {0, 1, 8, 9, 30});
	}
	SECTION("a loop that never runs") {
		checkAgainstOracle(allEngines(), cfAttributedLoopThatNeverRuns, cfAttributedLoopThatNeverRunsRef, {0, 5});
	}
}

TEST_CASE("Native loops that say their attributes compute what they compute without", "[explicit-control-flow]") {
	SECTION("for, while and do") {
		checkAgainstOracle(allEngines(), nativeAnnotatedLoops, nativeAnnotatedLoopsRef, {-1, 0, 1, 2, 7, 20});
	}
	SECTION("continue and break in the body") {
		checkAgainstOracle(allEngines(), nativeAnnotatedLoopWithExits, nativeAnnotatedLoopWithExitsRef,
		                   {0, 1, 8, 9, 30});
	}
	SECTION("calls in other places") {
		checkAgainstOracle(allEngines(), nativeAnnotatedPlaces, nativeAnnotatedPlacesRef, {0, 1, 5, 9});
	}
	SECTION("in the body of an explicit loop") {
		checkAgainstOracle(allEngines(), annotatedExplicitLoop, annotatedExplicitLoopRef, {0, 3, 4, 11});
	}
}

#ifdef ENABLE_TRACING
TEST_CASE("Native loops: what the body says about its loop is in the NIR, with the header of that loop",
          "[explicit-control-flow][nir]") {
	const auto engines = tracedEngines();
	if (engines.empty()) {
		SKIP("No compilation backend available");
	}
	const auto& backend = engines.front();
	SECTION("for, while and do have their own, and a loop that says nothing has none") {
		const auto nir = nirOf(nativeAnnotatedLoops, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)", "loop(nooverlap)",
		                                                   "loop(novectorize, unroll 1)", "loop(unroll 2)"});
		CHECK(nir.find("loop.attributes") == std::string::npos);
	}
	SECTION("the later of two calls decides what both say") {
		const auto nir = nirOf(nativeAnnotatedLoopWithExits, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(novectorize, nooverlap, unroll 8)"});
	}
	SECTION("a call speaks about the innermost loop its place is in") {
		const auto nir = nirOf(nativeAnnotatedPlaces, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(nooverlap, unroll 3)"});
	}
	SECTION("a call in an explicit loop adds to what the loop was given") {
		const auto nir = nirOf(annotatedExplicitLoop, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(nooverlap, unroll 3)"});
		CHECK(nirOf(annotatedExplicitLoop, backend, true) == nir);
	}
}

TEST_CASE("Explicit control flow: the attributes of a loop are in the NIR, with its header",
          "[explicit-control-flow][nir]") {
	const auto engines = tracedEngines();
	if (engines.empty()) {
		SKIP("No compilation backend available");
	}
	const auto& backend = engines.front();
	SECTION("each loop has its own, and a loop without has none") {
		const auto nir = nirOf(cfAttributedLoops, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)", "loop(nooverlap)",
		                                                   "loop(novectorize, unroll 1)", "loop(unroll 2)"});
	}
	SECTION("a body that is traced more than once") {
		const auto nir = nirOf(cfAttributedLoopWithExits, backend);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)"});
	}
	SECTION("a scope that starts over records them once more, with the same block") {
		CHECK(nirOf(cfAttributedLoops, backend, true) == nirOf(cfAttributedLoops, backend));
		CHECK(nirOf(cfAttributedLoopWithExits, backend, true) == nirOf(cfAttributedLoopWithExits, backend));
	}
	SECTION("a loop that folds away takes them with it") {
		const auto nir = nirOf(cfAttributedLoopThatNeverRuns, backend);
		INFO(nir);
		CHECK(loopLabels(nir).empty());
	}
	SECTION("a loop without attributes is the NIR it was") {
		CHECK(loopLabels(nirOf(cfSumFor, backend)).empty());
	}
}
#endif

TEST_CASE("Explicit control flow: Return from nested arms", "[explicit-control-flow]") {
	SECTION("Return in an arm") {
		checkAgainstOracle(allEngines(), cfReturnInArm, cfReturnInArmRef, {-4, 0, 4});
	}
	SECTION("Return in a nested arm of a loop") {
		checkAgainstOracle(allEngines(), cfReturnNested, cfReturnNestedRef, {0, 3, 4, 5, 9});
	}
	SECTION("Return in both arms, out of nested loops") {
		checkAgainstOracle(allEngines(), cfReturnAll, cfReturnAllRef, {0, 1, 5, 7, 30});
	}
	SECTION("Return on every path") {
		hostEffects = 0;
		checkAgainstOracle(allEngines(), cfReturnEverywhere, cfReturnEverywhereRef, {0, 2, 3, 5, 6});
		CHECK(hostEffects == 0);
	}
	SECTION("the exits as the operand of a native return") {
		checkAgainstOracle(allEngines(), cfReturnExits, cfReturnExitsRef, {0, 1, 3, 5, 7, 12, 30, 60});
	}
	SECTION("Return in a NautilusFunction and in a plain helper") {
		checkAgainstOracle(allEngines(), cfReturnInCallee, cfReturnInCalleeRef, {0, 5, 6, 10, 11, 50});
	}
}

TEST_CASE("Explicit control flow: an arm whose paths all leave makes the rest unreachable", "[explicit-control-flow]") {
	for (const auto& name : tracedEngines()) {
		DYNAMIC_SECTION(name) {
			auto engine = testing::makeEngine(name);
			auto compiled = engine.registerFunction(cfAllArmsLeave);
			// n <= 0 skips the loop; with n > 0 the first iterations Continue (i stays 0 > 2 is false) forever, so only
			// the loop-free input is run
			CHECK(compiled(0) == cfAllArmsLeaveRef(0));
			CHECK(compiled(-1) == cfAllArmsLeaveRef(-1));
		}
	}
}

TEST_CASE("Explicit control flow mixed with native control flow", "[explicit-control-flow]") {
	SECTION("a native if inside an arm") {
		checkAgainstOracle(allEngines(), cfNativeIfInArm, cfNativeIfInArmRef, {-1, 0, 3, 5, 10, 11, 40});
	}
	SECTION("arms that restart after they recorded constructs and regions") {
		checkAgainstOracle(allEngines(), cfRestartedChain, cfRestartedChainRef, {-1, 0, 1, 4, 9, 13, 19, 20, 100});
	}
	SECTION("native ifs before and after a construct") {
		checkAgainstOracle(allEngines(), cfNativeBeforeAndAfter, cfNativeBeforeAndAfterRef,
		                   {-10, 0, 4, 7, 50, 101, 1000});
	}
	SECTION("a native loop in a loop body") {
		checkAgainstOracle(allEngines(), cfNativeLoopInBody, cfNativeLoopInBodyRef, {0, 1, 4, 9});
	}
	SECTION("Break inside a native if of a While body") {
		checkAgainstOracle(allEngines(), cfBreakInNativeIf, cfBreakInNativeIfRef, {0, 1, 5, 999, 2000});
	}
	SECTION("a region() inside an arm") {
		checkAgainstOracle(allEngines(), cfRegionInArm, cfRegionInArmRef, {-2, 1, 5, 6, 30});
	}
}

TEST_CASE("Explicit control flow: owned values die on the exit path", "[explicit-control-flow]") {
	for (const auto& name : allEngines()) {
		DYNAMIC_SECTION(name) {
			auto engine = testing::makeEngine(name);
			{
				auto compiled = engine.registerFunction(cfOwnedBreak);
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(10) == cfOwnedBreakRef(10));
				CHECK(Tracked::constructed == Tracked::destroyed);
				CHECK(Tracked::constructed ==
				      1 + 4); // the outer value and one inner per iteration, the last one broken
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(2) == cfOwnedBreakRef(2));
				CHECK(Tracked::constructed == Tracked::destroyed);
				CHECK(Tracked::constructed == 1 + 2);
			}
			{
				auto compiled = engine.registerFunction(cfOwnedReturn);
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(10) == cfOwnedReturnRef(10));
				CHECK(Tracked::constructed == Tracked::destroyed);
				CHECK(Tracked::constructed == 1 + 3);
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(1) == cfOwnedReturnRef(1));
				CHECK(Tracked::constructed == Tracked::destroyed);
			}
			{
				auto compiled = engine.registerFunction(cfOwnedStaticBreak);
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(2) == 0 + 1);
				CHECK(Tracked::constructed == Tracked::destroyed);
				CHECK(Tracked::constructed == 1 + 3);
				Tracked::constructed = Tracked::destroyed = 0;
				CHECK(compiled(12) == 0 + 1 + 3 + 4); // one iteration skipped
				CHECK(Tracked::constructed == Tracked::destroyed);
				CHECK(Tracked::constructed == 1 + 5);
			}
		}
	}
}

namespace {

/// The error of running @p function: a tracer reports it when it compiles, the interpreter when the exit is reached.
template <typename Result>
std::string exitError(const std::string& name, val<Result> (*function)(val<int64_t>)) {
	try {
		auto engine = testing::makeEngine(name);
		auto compiled = engine.registerFunction(function);
		compiled(3);
	} catch (const std::exception& e) {
		return e.what();
	}
	return "";
}

template <typename T>
val<T> cfReturnValue(val<T*> values) {
	If(values[0] == values[1], [&] { Return(values[2]); }); // an element reference: the element is returned
	val<T> last = values[3];
	If(values[0] == values[2], [&] { Return(last); });
	return values[1];
}

template <typename T>
void checkReturnType(const std::string& name, T a, T b) {
	INFO(name << " " << typeid(T).name());
	auto engine = testing::makeEngine(name);
	auto compiled = engine.registerFunction(cfReturnValue<T>);
	T first[] = {a, a, b, a};
	CHECK(compiled(first) == b);
	T second[] = {a, b, a, b};
	CHECK(compiled(second) == b);
	T third[] = {b, a, a, b};
	CHECK(compiled(third) == a);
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

val<int64_t> cfReturnNarrow(val<int64_t> x) {
	If(x > 0, [&] { Return(val<int32_t>(-7)); });
	return x;
}
val<int64_t> cfReturnNothingForValue(val<int64_t> x) {
	If(x > 0, [&] { Return(); });
	return x;
}
val<uint8_t> cfReturnOtherSign(val<int64_t> x) {
	If(x > 0, [&] { Return(val<int8_t>(static_cast<int8_t>(-1))); });
	return val<uint8_t>(static_cast<uint8_t>(1));
}

} // namespace

TEST_CASE("Explicit control flow: Return carries every type", "[explicit-control-flow]") {
	for (const auto& name : allEngines()) {
		DYNAMIC_SECTION(name) {
			checkReturnType<int8_t>(name, -5, 100);
			checkReturnType<uint8_t>(name, 5, 200);
			checkReturnType<int16_t>(name, -5, 30000);
			checkReturnType<uint16_t>(name, 5, 60000);
			checkReturnType<int32_t>(name, -5, 1 << 30);
			checkReturnType<uint32_t>(name, 5, 4000000000u);
			checkReturnType<int64_t>(name, -5, int64_t {1} << 60);
			checkReturnType<uint64_t>(name, 5, uint64_t {1} << 63);
			checkReturnType<float>(name, -1.5f, 2.25f);
			checkReturnType<double>(name, -1.5, 1e300);

			auto engine = testing::makeEngine(name);
			auto ofEnum = engine.registerFunction(cfCallsReturnEnum);
			CHECK(ofEnum(4) == 200);
			CHECK(ofEnum(3) == 1);
			auto ofPointer = engine.registerFunction(cfReturnPointer);
			int32_t values[] = {1, 2};
			CHECK(ofPointer(values) == values + 1);
			values[0] = 0;
			CHECK(ofPointer(values) == values);
			auto ofNothing = engine.registerFunction(cfReturnNothing);
			int64_t out = 0;
			ofNothing(&out, 2);
			CHECK(out == 2);
			ofNothing(&out, 9);
			CHECK(out == 2);
		}
	}
}

TEST_CASE("Explicit control flow: an exit without a place to go is an error", "[explicit-control-flow]") {
	for (const auto& name : allEngines()) {
		DYNAMIC_SECTION(name) {
			using Catch::Matchers::ContainsSubstring;
			using Catch::Matchers::StartsWith;
			const auto file = ContainsSubstring("ExplicitControlFlowTest.cpp:");
			CHECK_THAT(exitError(name, cfBreakThroughRegion), StartsWith("NAUT-T005") && ContainsSubstring("region()"));
			CHECK_THAT(exitError(name, cfReturnThroughRegion),
			           StartsWith("NAUT-T005") && ContainsSubstring("region()"));
			CHECK_THAT(exitError(name, cfBreakOutsideLoop), StartsWith("NAUT-T005") && ContainsSubstring("loop"));
			CHECK_THAT(exitError(name, cfBreakInHelperWithoutLoop),
			           StartsWith("NAUT-T005") && ContainsSubstring("loop"));
			CHECK_THAT(exitError(name, cfContinueOutsideLoop),
			           StartsWith("NAUT-T005") && ContainsSubstring("Continue()") && ContainsSubstring("loop"));
			CHECK_THAT(exitError(name, cfContinueThroughRegion),
			           StartsWith("NAUT-T005") && ContainsSubstring("Continue()") && ContainsSubstring("region()"));
			// a value of another type is not converted silently
			CHECK_THAT(exitError(name, cfReturnNarrow),
			           StartsWith("NAUT-T005") && file &&
			               ContainsSubstring("Return() of an i32 in a function that returns an i64"));
			CHECK_THAT(exitError(name, cfReturnNothingForValue),
			           StartsWith("NAUT-T005") && file &&
			               ContainsSubstring("Return() of nothing in a function that returns an i64"));
			CHECK_THAT(exitError(name, cfReturnOtherSign), StartsWith("NAUT-T005") && file);
		}
	}
}

// The interpreter has no loop header to tell from the body, so only the tracer reports these.
TEST_CASE("Explicit control flow: an exit in the condition of a loop is an error", "[explicit-control-flow]") {
	for (const auto& name : tracedEngines()) {
		DYNAMIC_SECTION(name) {
			using Catch::Matchers::ContainsSubstring;
			using Catch::Matchers::StartsWith;
			CHECK_THAT(exitError(name, cfBreakInCondition),
			           StartsWith("NAUT-T005") && ContainsSubstring("Break() in the condition of a loop"));
			CHECK_THAT(exitError(name, cfContinueInCondition),
			           StartsWith("NAUT-T005") && ContainsSubstring("Continue() in the condition of a loop"));
		}
	}
}

// Without an engine there is no function to return from.
TEST_CASE("Explicit control flow: Return() outside of an engine is an error", "[explicit-control-flow]") {
	using Catch::Matchers::ContainsSubstring;
	CHECK_THROWS_WITH(cfReturnInArm(val<int64_t>(-4)),
	                  ContainsSubstring("NAUT-T005") &&
	                      ContainsSubstring("Return() outside of a function that the engine runs"));
	// the path without a Return() is an ordinary call
	CHECK(nautilus::details::RawValueResolver<int64_t>::getRawValue(cfReturnInArm(val<int64_t>(4))) == 8);
}

TEST_CASE("Explicit control flow: an engine works on after an exit failed", "[explicit-control-flow]") {
	for (const auto& name : allEngines()) {
		DYNAMIC_SECTION(name) {
			auto engine = testing::makeEngine(name);
			CHECK_THROWS(engine.registerFunction(cfReturnNarrow)(3));
			auto compiled = engine.registerFunction(cfReturnNested);
			CHECK(compiled(9) == cfReturnNestedRef(9));
		}
	}
}

#ifdef ENABLE_TRACING
TEST_CASE("Explicit control flow traces in one pass", "[explicit-control-flow][statistics]") {
	for (const auto& name : tracedEngines()) {
		DYNAMIC_SECTION(name) {
			for (const int length : {1, 10, 30}) {
				chainLength = length;
				DYNAMIC_SECTION("chainedIf " << length) {
					auto engine = testing::makeEngine(name);
					auto compiled = engine.registerFunction(cfChainedIf);
					for (const int64_t x : {-1, 0, 3, 100}) {
						CHECK(compiled(x) == cfChainedIfRef(x));
					}
					auto stats = compiled.getStatistics();
					REQUIRE(stats != nullptr);
					CHECK(counter(*stats, "tracing.iterations") == 1 + 2 * length); // the function, and two arms per if
					CHECK(counter(*stats, "tracing.replayedOperations") == 0);
					CHECK(counter(*stats, "tracing.pausedOperations") == 0);
					CHECK(counter(*stats, "tracing.constructs") == length);
					CHECK(counter(*stats, "tracing.constructRestarts") == 0);
				}
			}
			chainLength = 30;
		}
	}
}

TEST_CASE("Explicit control flow: snapshots are one per construct and per operation outside constructs",
          "[explicit-control-flow][statistics]") {
	auto snapshotsOf = [&](const std::string& name, auto function) {
		auto engine = testing::makeEngine(name);
		auto compiled = engine.registerFunction(function);
		compiled(1);
		auto stats = compiled.getStatistics();
		REQUIRE(stats != nullptr);
		return counter(*stats, "tracing.snapshots");
	};
	for (const auto& name : tracedEngines()) {
		DYNAMIC_SECTION(name) {
			// the same function with bigger arms and a bigger loop body: the operations inside constructs take none
			const auto small = snapshotsOf(
			    name, +[](val<int64_t> x) -> val<int64_t> {
				    val<int64_t> r = 0;
				    If(x > 0, [&] { r = r + 1; });
				    return r;
			    });
			const auto large = snapshotsOf(
			    name, +[](val<int64_t> x) -> val<int64_t> {
				    val<int64_t> r = 0;
				    If(x > 0, [&] {
					    r = r + 1;
					    r = r * 3;
					    r = r - x;
					    r = r + x * 7;
					    r = r ^ 5;
				    });
				    return r;
			    });
			CHECK(small == large);
			// per construct: one snapshot; outside: one per recorded operation (the constant, the comparison, the
			// constant of the comparison's literal, the return)
			const auto none = snapshotsOf(
			    name, +[](val<int64_t> x) -> val<int64_t> {
				    val<int64_t> r = 0;
				    if (x > 0) {
					    r = r + 1;
				    }
				    return r;
			    });
			CHECK(small < none);
		}
	}
}

TEST_CASE("Explicit control flow: required, the same code is recorded with a snapshot per construct",
          "[explicit-control-flow][statistics]") {
	const auto engines = tracedEngines();
	if (engines.empty()) {
		SKIP("No compilation backend available");
	}
	const auto require = [](Options& options) {
		options.setOption("tracing.requireExplicitControlFlow", true);
	};
	SECTION("results") {
		checkAgainstOracle(engines, cfNested, cfNestedRef, {0, 1, 5}, require);
		checkAgainstOracle(engines, cfWhileBreak, cfWhileBreakRef, {0, 7, 150}, require);
		checkAgainstOracle(engines, cfForContinue, cfForContinueRef, {0, 1, 10}, require);
		checkAgainstOracle(engines, cfOpsAfterBreak, cfOpsAfterBreakRef, {0, 3, 10}, require);
		checkAgainstOracle(engines, cfAttributedLoops, cfAttributedLoopsRef, {0, 1, 7}, require);
		checkAgainstOracle(engines, cfReturnNested, cfReturnNestedRef, {0, 3, 9}, require);
		checkAgainstOracle(engines, cfReturnAll, cfReturnAllRef, {0, 1, 7, 30}, require);
		checkAgainstOracle(engines, cfChainedIf, cfChainedIfRef, {-1, 0, 3, 100}, require);
	}
	SECTION("the NIR is the same") {
		for (auto* function : {cfIfElse, cfValueIf, cfSumFor, cfWhileBreak, cfForContinue, cfNested, cfReturnNested,
		                       cfReturnAll, cfChainedIf}) {
			const auto nir = nirOf(function, engines.front(), false, true);
			CHECK_FALSE(nir.empty());
			CHECK(nir == nirOf(function, engines.front()));
		}
	}
	SECTION("snapshots") {
		auto engine = testing::makeEngine(engines.front(), require);
		auto compiled = engine.registerFunction(cfChainedIf);
		CHECK(compiled(3) == cfChainedIfRef(3));
		auto stats = compiled.getStatistics();
		REQUIRE(stats != nullptr);
		CHECK(counter(*stats, "tracing.snapshots") == counter(*stats, "tracing.constructs"));
		CHECK(counter(*stats, "tracing.replayedOperations") == 0);
	}
}

TEST_CASE("Explicit control flow: restarts roll back what an arm recorded", "[explicit-control-flow][statistics]") {
	// an implicit branch inside an arm restarts the arm with snapshots
	for (const auto& name : tracedEngines()) {
		DYNAMIC_SECTION(name) {
			auto engine = testing::makeEngine(name);
			auto compiled = engine.registerFunction(cfNativeIfInArm);
			CHECK(compiled(20) == cfNativeIfInArmRef(20));
			CHECK(compiled(5) == cfNativeIfInArmRef(5));
			CHECK(compiled(-1) == cfNativeIfInArmRef(-1));
			auto stats = compiled.getStatistics();
			REQUIRE(stats != nullptr);
			CHECK(counter(*stats, "tracing.constructRestarts") == 1);
		}
	}
}

TEST_CASE("Explicit control flow: every arm restarted once gives the same results", "[explicit-control-flow]") {
	const auto force = [](Options& options) {
		options.setOption("tracing.forceConstructRestarts", true);
	};
	const auto engines = tracedEngines();
	SECTION("If and loops") {
		checkAgainstOracle(engines, cfNested, cfNestedRef, {0, 1, 5}, force);
		checkAgainstOracle(engines, cfWhileBreak, cfWhileBreakRef, {0, 7, 150}, force);
		checkAgainstOracle(engines, cfForContinue, cfForContinueRef, {0, 1, 10}, force);
		checkAgainstOracle(engines, cfOpsAfterBreak, cfOpsAfterBreakRef, {0, 3, 10}, force);
		checkAgainstOracle(engines, cfAttributedLoops, cfAttributedLoopsRef, {0, 1, 7}, force);
		checkAgainstOracle(engines, cfAttributedLoopWithExits, cfAttributedLoopWithExitsRef, {0, 9, 30}, force);
	}
	SECTION("Return and mixed") {
		checkAgainstOracle(engines, cfReturnNested, cfReturnNestedRef, {0, 3, 9}, force);
		checkAgainstOracle(engines, cfReturnAll, cfReturnAllRef, {0, 1, 7, 30}, force);
		checkAgainstOracle(engines, cfReturnExits, cfReturnExitsRef, {0, 5, 12, 30}, force);
		checkAgainstOracle(engines, cfReturnEverywhere, cfReturnEverywhereRef, {0, 3, 6}, force);
		checkAgainstOracle(engines, cfNativeIfInArm, cfNativeIfInArmRef, {-1, 5, 11}, force);
		checkAgainstOracle(engines, cfRegionInArm, cfRegionInArmRef, {-2, 5, 6}, force);
		checkAgainstOracle(engines, cfBreakInNativeIf, cfBreakInNativeIfRef, {0, 5, 2000}, force);
	}
	SECTION("a restart is counted") {
		auto engine = testing::makeEngine(engines.front(), force);
		auto compiled = engine.registerFunction(cfNested);
		CHECK(compiled(4) == cfNestedRef(4));
		auto stats = compiled.getStatistics();
		REQUIRE(stats != nullptr);
		CHECK(counter(*stats, "tracing.constructRestarts") > 0);
	}
}

TEST_CASE("Explicit control flow: the explicit twin is traced in fewer passes than the implicit chain",
          "[explicit-control-flow][statistics]") {
	const auto engines = tracedEngines();
	if (engines.empty()) {
		SKIP("No compilation backend available");
	}
	chainLength = 20;
	auto implicitChain = +[](val<int64_t> x) -> val<int64_t> {
		val<int64_t> r = 0;
		for (static_val<int> i = 0; i < chainLength; i++) {
			if (x > i) {
				r = r + 1;
			}
		}
		return r;
	};
	auto engine = testing::makeEngine(engines.front());
	auto implicit = engine.registerFunction(implicitChain);
	auto explicitChain = engine.registerFunction(cfChainedIf);
	implicit(5);
	explicitChain(5);
	auto implicitStats = implicit.getStatistics();
	auto explicitStats = explicitChain.getStatistics();
	REQUIRE(implicitStats != nullptr);
	REQUIRE(explicitStats != nullptr);
	CHECK(counter(*implicitStats, "tracing.replayedOperations") > 0);
	CHECK(counter(*explicitStats, "tracing.replayedOperations") == 0);
	chainLength = 30;
}
#endif

} // namespace nautilus::engine
