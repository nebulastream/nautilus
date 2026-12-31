#pragma once

// Functions with explicit control flow (nautilus/control_flow.hpp) that more than one test traces: what they compute is
// in program-tests/ExplicitControlFlowTest.cpp, how they are traced in tracing-tests/ExplicitControlFlowTraceTest.cpp,
// and what an exit without a place to go does in execution-tests/ExplicitControlFlowTest.cpp.

#include "nautilus/control_flow.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <cstdint>

namespace nautilus::engine {

inline val<int64_t> cfSumFor(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum + i; });
	return sum;
}

inline val<int64_t> explicitReturn(val<int64_t> x) {
	If(x < 0, [&] { Return(val<int64_t>(-1)); });
	return x * 2;
}

inline val<int64_t> cfReturnNested(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i == 3, [&] { If(n > 4, [&] { Return(sum * 100); }); });
		sum = sum + i;
	});
	return sum + 7;
}

inline val<int64_t> cfNested(val<int64_t> n) {
	val<int64_t> total = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		For(val<int64_t>(0), i,
		    [&](val<int64_t> j) { If((i + j) % 3 == 0, [&] { total = total + 1; }, [&] { total = total + 2; }); });
	});
	return total;
}

inline val<int64_t> cfNativeIfInArm(val<int64_t> x) {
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

/// A chain of independent branches, each a construct of its own.
template <int Length>
val<int64_t> cfChainedIf(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < Length; i++) {
		If(x > i, [&] { r = r + 1; });
	}
	return r;
}

// ---- loops with attributes ------------------------------------------------------------------------------------------

inline constexpr LoopAttributes HINTED {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true, .unroll = 4};
inline constexpr LoopAttributes SCALAR {.vectorize = LoopAttributes::Vectorize::Disable, .unroll = 1};

/// Every form of a loop with attributes, one nested in another, and one loop without.
inline val<int64_t> cfAttributedLoops(val<int64_t> n) {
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

/// A native branch in the body makes the tracer run the body again; `Break` and `Continue` give the header more than
/// one way in and the loop more than one way out.
inline val<int64_t> cfAttributedLoopWithExits(val<int64_t> n) {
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

/// The condition of the loop is a constant: the loop goes, and what was said about it goes with it.
inline val<int64_t> cfAttributedLoopThatNeverRuns(val<int64_t> n) {
	val<int64_t> sum = n;
	While([&] { return val<bool>(false); }, [&] { sum = sum + 1; }, HINTED);
	return sum;
}

// ---- native loops that say their attributes in the body -------------------------------------------------------------

/// A `for`, a `while` in a `for`, a `do` and a loop that says nothing.
inline val<int64_t> nativeAnnotatedLoops(val<int64_t> n) {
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

/// Two calls about one loop with `continue` and `break` between them: the later one decides what both say.
inline val<int64_t> nativeAnnotatedLoopWithExits(val<int64_t> n) {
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

/// A call in front of a `break` is on a path that leaves the inner loop: it speaks about the loop around it. A call in
/// a loop over a `static_val`, which tracing unrolls, speaks about the loop of `val`s around that, and calls outside
/// every loop say nothing.
inline val<int64_t> nativeAnnotatedPlaces(val<int64_t> n) {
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

/// In the body of an explicit loop the call adds to what the loop was given.
inline val<int64_t> annotatedExplicitLoop(val<int64_t> n) {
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

} // namespace nautilus::engine
