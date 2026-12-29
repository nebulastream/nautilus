
#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_memcpy.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Tests for the optional instruction-selection optimizations in the AsmJit
// lowering (asmjit.enableBranchFusion, ...). forEachBackend only exercises
// the default (all optimizations on), so this test pins two things:
//   1. Integration probe: for workloads that provably contain the target
//      patterns, `fn.getStatistics()` exposes non-zero counters under the
//      `asmjit.lowering.*` namespace, proving the optimization actually fires
//      through the Engine path.
//   2. Differential correctness: compiling the same function with each
//      optimization enabled vs. disabled must produce identical results for
//      every input we probe. This is the safety net against the optimized
//      lowering paths silently diverging from the reference paths.

namespace nautilus::engine {

#ifdef ENABLE_ASMJIT_BACKEND
#ifdef ENABLE_TRACING
namespace {

// Loop whose header compare feeds only the loop branch — the canonical
// branch-fusion candidate (mirrors the fibonacci benchmark kernel).
val<int32_t> fibLike(val<int32_t> n) {
	val<int32_t> a = 0, b = 1, c = 0;
	for (val<int32_t> i = 2; i <= n; i = i + 1) {
		c = a + b;
		a = b;
		b = c;
	}
	return b;
}

// Signed and unsigned comparators across both if-arms; every comparator kind
// must pick the correctly negated jcc when fused.
val<int32_t> compareLadder(val<int32_t> x, val<uint32_t> u) {
	val<int32_t> r = 0;
	if (x < 10) {
		r = r + 1;
	}
	if (x <= -3) {
		r = r + 2;
	}
	if (x > 100) {
		r = r + 4;
	}
	if (x >= 0) {
		r = r + 8;
	}
	if (x == 42) {
		r = r + 16;
	}
	if (x != 7) {
		r = r + 32;
	}
	if (u < val<uint32_t>(5u)) {
		r = r + 64;
	}
	if (u >= val<uint32_t>(0x80000000u)) {
		r = r + 128;
	}
	return r;
}

// The compare's boolean is consumed by two separate branches, so fusion
// must NOT fire and the materialised boolean must still be produced.
val<int32_t> compareWithTwoUses(val<int32_t> x, val<int32_t> y) {
	val<bool> c = x < y;
	val<int32_t> r = 0;
	if (c) {
		r = 10;
	}
	if (c) {
		r = r + 1;
	}
	return r;
}

// Regression pin (differential fuzzer, see test/fuzz/README.md): a wrapped
// narrow unsigned subtraction feeding an unsigned compare — the compare must
// see the re-normalised (zero-extended) value even on the fused path.
val<uint32_t> u32WrapSubCompare(val<uint32_t> x, val<uint32_t> y) {
	val<uint32_t> wrapped = x - val<uint32_t>(4279714710u);
	val<uint32_t> result = 0u;
	if (wrapped <= y) {
		result = 1u;
	}
	return result;
}

// Regression pin (issue #321 shape): merge-block parameter reusing an SSA
// identifier that one arm re-defines. Guards the isFusibleCompare bail-out
// for identifiers that double as merge parameters.
val<uint64_t> zeroTripMergeAddConstant(val<uint64_t> c, val<uint64_t> p) {
	val<uint64_t> result = p;
	if (c != val<uint64_t>(static_cast<uint64_t>(0))) {
		val<uint64_t> acc = static_cast<uint64_t>(0);
		for (val<int32_t> i = 0; i < val<int32_t>(0); i = i + 1) {
			acc = acc + val<uint64_t>(static_cast<uint64_t>(1));
		}
		result = acc;
	}
	return result + val<uint64_t>(static_cast<uint64_t>(119));
}

// Float compares must stay on the unfused path (parity-flag handling); this
// pins that they still work while fusion handles the surrounding loop.
val<int32_t> floatThreshold(val<double> x) {
	val<int32_t> n = 0;
	for (val<int32_t> i = 0; i < 4; i = i + 1) {
		if (x > 1.5) {
			n = n + 1;
		}
		x = x + 1.0;
	}
	return n;
}

// Constant-heavy arithmetic mixing every foldable immediate site (add, sub,
// imul, shift, and/or/xor, compare) across signed and unsigned widths,
// including a constant outside the sign-extended imm32 range that must be
// rematerialised instead of folded.
val<int64_t> constArithMix(val<int64_t> x, val<uint32_t> u) {
	val<int64_t> a = x + 7;
	val<int64_t> b = a * 3; // between the add and the sub, which the conversion would make one instruction
	val<int64_t> c = b - 100;
	val<int64_t> d = c ^ 0x55;
	val<int64_t> e = d & 0x0F0F;
	val<int64_t> f = e | 0x11;
	val<int64_t> g = f << 3;
	val<int64_t> h = g >> 2;
	val<int64_t> big = x + 0x123456789LL; // does not fit imm32 -> rematerialised
	val<uint32_t> uw = u * 5u + 4279714710u;
	val<int64_t> r = h + big + static_cast<val<int64_t>>(uw);
	if (r > -1000000) {
		r = r + 1;
	}
	return r;
}

// A constant LEFT operand of a fused compare (the static-loop iteration
// shape): the fused branch lowering must rematerialise the deferred constant
// instead of reading it through the frame.
val<int32_t> constLeftCompare(val<int32_t> t) {
	val<int32_t> r = 0;
	if (val<int32_t>(6) > t) {
		r = r + 1;
	}
	if (val<int32_t>(-3) <= t) {
		r = r + 2;
	}
	return r;
}

// Regression (differential fuzzer, issue #327): a BAND of two constants
// folds to a constant in the IR pass, and the cast consuming it must be
// rewired to the replacement — a stale pointer to the dead BAND used to
// make the lowering throw. Pins the pass-level fix end-to-end through the
// backend's pointer-based constant recovery.
val<int32_t> foldedConstShiftCount(val<int32_t> x) {
	val<uint8_t> shift = val<uint8_t>((uint8_t) 202) & val<uint8_t>((uint8_t) 7);
	return x >> shift;
}

// Narrow-width wrap-around with constant operands: the folded immediate must
// produce the same canonically extended register pattern as the
// materialise-then-operate path.
val<int32_t> i8ConstWrap(val<int8_t> x) {
	val<int8_t> y = x + (int8_t) 100; // wraps for x > 27
	val<int8_t> z = y - (int8_t) 5;
	val<int32_t> r = 0;
	if (z < (int8_t) 0) {
		r = 1;
	}
	return r + static_cast<val<int32_t>>(z);
}

// Integer and float selects: the integer ones take the cmov path, the float
// one must stay on the branchy path.
val<int64_t> selectMix(val<int64_t> x, val<int64_t> y) {
	val<int64_t> lo = select(x < y, x, y);
	val<int64_t> hi = select(x < y, y, x);
	return hi - lo + select(x == y, val<int64_t>(100), val<int64_t>(0));
}

val<double> selectFloatKernel(val<bool> c, val<double> a, val<double> b) {
	return select(c, a, b);
}

// ── Lazy narrowing ──────────────────────────────────────────────────────────
// Narrow loop-carried values wrap around (their registers then hold garbage
// above the stamp's width) and reach every consumer that needs the canonical
// pattern: division, right shifts, int->float and int->int casts, mixed-width
// compares, external calls with narrow arguments, and the return.

int64_t narrowSink(int8_t a, uint16_t b, int32_t c, uint32_t d) noexcept {
	return int64_t(a) * 1000003 + int64_t(b) * 1009 + int64_t(c) * 7 + int64_t(d);
}

val<int64_t> narrowWrapMix(val<int32_t> x, val<uint16_t> y, val<int8_t> z, val<uint32_t> w) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < 6; i = i + 1) {
		x = x * 1103515245 + 12345;            // wraps i32
		y = y * (uint16_t) 251 + (uint16_t) 7; // wraps ui16
		z = z + (int8_t) 77;                   // wraps i8
		w = w * 2654435761u;                   // wraps ui32
		val<int32_t> q = x / 7;
		val<int32_t> r = x % 13;
		val<int32_t> s = x >> 3;
		val<uint32_t> t = w >> 5;
		val<double> f = static_cast<val<double>>(x) + static_cast<val<double>>(w);
		val<int64_t> wide = static_cast<val<int64_t>>(x) + static_cast<val<int64_t>>(y) + static_cast<val<int64_t>>(z);
		if (z < (int8_t) 0) {
			acc = acc + 1;
		}
		if (y > (uint16_t) 30000) {
			acc = acc + 2;
		}
		if (static_cast<val<int64_t>>(x) < static_cast<val<int64_t>>(w)) {
			acc = acc + 4;
		}
		acc = acc + wide + static_cast<val<int64_t>>(q) + static_cast<val<int64_t>>(r) + static_cast<val<int64_t>>(s) +
		      static_cast<val<int64_t>>(t) + static_cast<val<int64_t>>(f);
		acc = acc + invoke(narrowSink, z, y, x, w);
	}
	return acc;
}

val<int16_t> narrowReturn(val<int16_t> a, val<int16_t> b) {
	for (val<int32_t> i = 0; i < 3; i = i + 1) {
		a = a * b + (int16_t) 12345;
	}
	return a;
}

// ── Address fusion ──────────────────────────────────────────────────────────
// Loads and stores at every scale (1/2/4/8), a constant displacement, and a
// pointer add that is also passed across blocks (so it must be materialised).

val<int64_t> addressMix(val<int8_t*> b, val<int16_t*> h, val<int32_t*> w, val<int64_t*> q, val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int8_t> bi = b[i];
		val<int16_t> hi = h[i];
		val<int32_t> wi = w[i];
		val<int64_t> qi = q[i];
		acc = acc + static_cast<val<int64_t>>(bi) + static_cast<val<int64_t>>(hi) + static_cast<val<int64_t>>(wi) + qi;
		q[i] = acc;
		w[i] = static_cast<val<int32_t>>(acc);
	}
	val<int64_t*> last = q + 3;
	if (n > 2) {
		acc = acc + *last;
	}
	return acc + *(q + 1);
}

// ── Inlining ────────────────────────────────────────────────────────────────

val<int32_t> inlineNarrowBody(val<int32_t> a, val<int8_t> b) {
	return a * 3 + static_cast<val<int32_t>>(b);
}
static auto inlineNarrow = NautilusFunction {"inlineNarrow", inlineNarrowBody};

val<double> inlineFloatBody(val<double> a, val<int64_t> b) {
	return a * 0.5 + static_cast<val<double>>(b);
}
static auto inlineFloat = NautilusFunction {"inlineFloat", inlineFloatBody};

val<int64_t> inlineSelectBody(val<int64_t> a, val<int64_t> b) {
	return select(a < b, a, b);
}
static auto inlineSelect = NautilusFunction {"inlineSelect", inlineSelectBody};

val<int64_t> inliningCaller(val<int32_t> x, val<int8_t> y, val<int32_t> n) {
	val<int64_t> acc = 0;
	val<double> f = 1.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		x = inlineNarrow(x, y); // narrow argument and result, wraps
		f = inlineFloat(f, static_cast<val<int64_t>>(i));
		acc = acc + inlineSelect(static_cast<val<int64_t>>(x), acc);
		// Constant arguments fold into the inlined body.
		acc = acc + static_cast<val<int64_t>>(inlineNarrow(x, val<int8_t>((int8_t) -7)));
		acc = acc + inlineSelect(acc, val<int64_t>(1000));
	}
	return acc + static_cast<val<int64_t>>(f);
}

// ── ARM64 extras: widened indices, tail duplication, reassociation ──────────

// i32 and ui32 indices reach their addresses through a widening cast, which
// the ARM64 lowering folds into the address as a sign/zero extension. Negative
// i32 indices (relative to a middle pointer) and ui32 indices beyond INT32_MAX
// bits pin the extension kind.
val<int64_t> widenedIndexMix(val<int64_t*> mid, val<int32_t> lo, val<int32_t> hi, val<uint32_t> u) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = lo; i < hi; i = i + 1) {
		acc = acc + mid[i];
		mid[i] = acc;
	}
	val<int64_t*> base = mid - 8;
	return acc + base[u];
}

// Address fusion defers a scaled index (`x * 2^k`, `x << k`) into the add
// that consumes it. These kernels give such adds consumers other than memory
// operands.
//
// An integer add of an index scaled by one (`x * 1`, `1 * x`, `x << 0`, and a
// constant one that reaches the multiply through a widening cast). The IR
// passes fold these scalings away, but embedders that switch the passes off
// (NebulaStream does) hand them to the lowering.
val<uint64_t> addIndexScaledByOne(val<uint64_t> base, val<uint64_t> x) {
	return base + x * val<uint64_t>(1);
}
val<uint64_t> addIndexScaledByOneOnTheLeft(val<uint64_t> base, val<uint64_t> x) {
	return base + val<uint64_t>(1) * x;
}
val<uint64_t> addIndexShiftedByZero(val<uint64_t> base, val<uint64_t> x) {
	return base + (x << val<uint64_t>(0));
}
val<uint64_t> addIndexScaledByWidenedOne(val<uint64_t> base, val<uint64_t> x) {
	return base + static_cast<val<uint64_t>>(val<int32_t>(1)) * x;
}

// Two chained adds of scaled indices on a parameter, which reassociation
// turns into `base + (4x + 8y)` and `base + (4x - 8y)`.
val<uint64_t> chainedScaledIndexAdds(val<uint64_t> base, val<uint64_t> x, val<uint64_t> y) {
	return (base + x * val<uint64_t>(4)) + y * val<uint64_t>(8);
}
val<uint64_t> chainedScaledIndexAddSub(val<uint64_t> base, val<uint64_t> x, val<uint64_t> y) {
	return (base + (x << val<uint64_t>(2))) - (y << val<uint64_t>(3));
}

// One scaled index, (i * 12) * 4, folded into two materialised address adds whose bases stay alive: the index's
// input has a single use (the deferred index), yet both adds read it, so the first may not take its register.
val<uint64_t> sharedScaledIndex(val<uint64_t> a, val<uint64_t> b, val<uint64_t> i) {
	val<uint64_t> x = i * val<uint64_t>(12);
	val<uint64_t> index = x * val<uint64_t>(4);
	val<uint64_t> first = a + index;
	val<uint64_t> second = b + index;
	return (first ^ (second << val<uint64_t>(1))) + a + b;
}

// A loop whose body is a diamond with a small merge block: the arm that does
// not fall into the merge block gets a copy of it. The positive arm also
// carries the (acc + 3x) - (x >> 1) accumulator that reassociation targets.
val<int64_t> diamondLoop(val<int64_t*> data, val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> x = data[i];
		if (x > 0) {
			acc = acc + x * 3 - (x >> 1);
		} else {
			acc = acc - x;
		}
	}
	return acc;
}

// All four reassociated shapes, with wraparound: (p+a)+b, (p+a)-b, (p-a)+b,
// (p-a)-b, each with p loop-carried.
val<int64_t> reassociationMix(val<int64_t> a, val<int64_t> b, val<int32_t> n) {
	val<int64_t> p = 1, q = 2, r = 3, s = 4;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		p = p + a + b;
		q = q + a - b;
		r = r - a + b;
		s = s - a - b;
		a = a * 3 + 1;
	}
	return p ^ (q << 1) ^ (r << 2) ^ (s << 3);
}

int64_t reassociationMixReference(int64_t a, int64_t b, int32_t n) {
	uint64_t p = 1, q = 2, r = 3, s = 4, ua = static_cast<uint64_t>(a), ub = static_cast<uint64_t>(b);
	for (int32_t i = 0; i < n; i++) {
		p = p + ua + ub;
		q = q + ua - ub;
		r = r - ua + ub;
		s = s - ua - ub;
		ua = ua * 3 + 1;
	}
	return static_cast<int64_t>(p ^ (q << 1) ^ (r << 2) ^ (s << 3));
}

// A count of the rows in one of two ranges for which two bools hold.
val<int64_t> countInRanges(val<int64_t> x, val<int64_t> count, val<bool> a, val<bool> b) {
	val<bool> passes = (x >= 0 && x <= 3) || (x >= 100 && x <= 5000);
	passes = passes && a && b;
	return count + select(passes, val<int64_t>(1), val<int64_t>(0));
}

// A select on an integer and on a float compare, and two selects on one compare.
val<double> fusedSelectMix(val<int64_t> x, val<int64_t> y, val<double> f) {
	val<bool> less = x < y;
	val<int64_t> low = select(less, x, y);
	val<int64_t> high = select(less, y, x);
	val<double> clamped = select(f > 100.0, val<double>(100.0), f);
	val<int64_t> sign = select(f < 0.0, val<int64_t>(-1), val<int64_t>(1));
	return clamped + static_cast<val<double>>(high - low * sign);
}

// Loads whose only user is an operation or a compare; the last one is separated from its user by the store.
val<int64_t> loadMix(val<int32_t*> w, val<int64_t*> q, val<double*> d, val<int32_t> n) {
	val<int32_t> a = 0;
	val<int64_t> b = 1;
	val<double> c = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> wi = w[i];
		a = a + wi;
		val<int64_t> qi = q[i];
		b = b ^ qi;
		val<double> di = d[i];
		c = c + di;
		val<int64_t> old = q[i];
		q[i] = b;
		b = b - old;
	}
	return static_cast<val<int64_t>>(a) + b + static_cast<val<int64_t>>(c);
}

// tests of a mask, of a bit of a loaded value, and of a bit that a variable amount picks; the last `and` has another
// user
val<uint64_t> bitTests(val<uint64_t> x, val<uint64_t> n, val<uint32_t*> flags) {
	val<uint64_t> r = select((x & uint64_t {6}) != uint64_t {0}, x, n);
	if ((flags[0] & uint32_t {256}) == uint32_t {0}) {
		r = r + invoke(+[](uint64_t v) noexcept { return v * 3; }, n);
	}
	r = r ^ select(((x >> n) & uint64_t {1}) == uint64_t {1}, val<uint64_t>(uint64_t {77}), x);
	val<uint64_t> kept = x & uint64_t {8};
	return r + select(kept != uint64_t {0}, n, x) + kept;
}

// tests of bits before, after and between other compares
val<int32_t> chainedBitTests(val<uint64_t> x, val<uint64_t> n) {
	val<int32_t> r = 0;
	if ((x & uint64_t {4}) != uint64_t {0} && n < uint64_t {40}) {
		r = r + invoke(+[]() noexcept { return 1; });
	}
	if (n < uint64_t {40} && ((x >> uint64_t {5}) & uint64_t {1}) == uint64_t {0}) {
		r = r + invoke(+[]() noexcept { return 2; });
	}
	if ((x & uint64_t {1}) == uint64_t {0} || (x & uint64_t {0xF0}) != uint64_t {0} || n == uint64_t {7}) {
		r = r + invoke(+[]() noexcept { return 4; });
	}
	val<bool> both = n > uint64_t {3} && (x & (val<uint64_t>(uint64_t {1}) << n)) != uint64_t {0};
	return r + select(both, val<int32_t>(8), val<int32_t>(0));
}

constexpr uint64_t FAR_FACTOR = 0x9E3779B185EBCA87ULL;
constexpr int FAR_STEPS = 2500;

// branches on a bit, forward and backward, over more code than the 32 KB that `tbz` reaches
val<uint64_t> farBitTests(val<uint64_t> x, val<uint64_t> n) {
	val<uint64_t> r = x;
	if ((x & uint64_t {4}) != uint64_t {0}) {
		for (static_val<int> i = 0; i < FAR_STEPS; i++) {
			r = r * FAR_FACTOR + n;
		}
	}
	while ((n & uint64_t {8}) == uint64_t {0}) {
		for (static_val<int> i = 0; i < FAR_STEPS; i++) {
			r = (r ^ n) * FAR_FACTOR;
		}
		n = n + uint64_t {1};
	}
	return r;
}

// The same with sides of `reachSteps` times two instructions, 8 bytes on AArch64, to end just before and just after the
// 32 KB that a `tbz` reaches.
int reachSteps = 0;
val<uint64_t> bitTestsAtReach(val<uint64_t> x, val<uint64_t> n) {
	val<uint64_t> r = x;
	if ((x & uint64_t {4}) != uint64_t {0}) {
		r = r + uint64_t {1};
	} else {
		for (static_val<int> i = 0; i < reachSteps; i++) {
			r = (r ^ n) + r;
		}
	}
	while ((n & uint64_t {8}) == uint64_t {0}) {
		for (static_val<int> i = 0; i < reachSteps; i++) {
			r = (r ^ n) + r;
		}
		n = n + uint64_t {1};
	}
	return r;
}

// two rotations, and two shifts that are none
val<uint64_t> rotations(val<uint64_t> x, val<uint32_t> y) {
	val<uint64_t> h = (x << uint64_t {31}) | (x >> uint64_t {33});
	val<uint32_t> g = (y >> uint32_t {5}) ^ (y << uint32_t {27});
	val<uint64_t> none = (x << uint64_t {29}) | (x >> uint64_t {34});
	return h + static_cast<val<uint64_t>>(g) + none + x;
}

// choices between floats by a float, an integer and a bool, with and without a zero
val<double> floatSelects(val<double> x, val<double> y, val<int32_t> k) {
	val<double> r = select(x > y, y * 2.0, x);
	r = r + select(k < 3, x, val<double>(0.0));
	val<bool> both = k > 1 && x < 4.0;
	return r + select(both, r, y);
}

// choices that a loop carries: two that are one operation on a choice, one that is only a choice, and two that are more
// than that; and one that it does not carry
val<double> carriedSelects(val<double> x, val<int32_t> n) {
	val<double> sum = -0.0, product = 1.0, last = 0.0, decayed = 1.0, capped = 0.0, other = 0.0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<double> v = x + static_cast<val<double>>(i);
		val<bool> chosen = (i & 3) != 1;
		sum = select(chosen, sum + v, sum);
		product = select(chosen, product * v, product * 0.5);
		last = select(chosen, v, last);
		decayed = select(chosen, decayed * 0.5 + v, decayed);
		capped = select(capped + v < 9.0, capped + v, capped);
		other = select(chosen, x + v, x) * 2.0;
	}
	return sum + product * last - decayed + capped * other;
}

// `if`s whose sides are a cheap operation or nothing.
val<int64_t> smallIfs(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = y;
	if (x > 0) {
		r = r + 5;
	}
	if ((x & 1) == 0) {
		r = r ^ x;
	} else {
		r = r - 1;
	}
	if (y > x) {
		r = x;
	}
	return r + y;
}

val<int64_t> divisionMix(val<int64_t> x, val<uint32_t> u, val<int16_t> s) {
	return x / 7 + x % 16 + static_cast<val<int64_t>>(u / val<uint32_t>(10u)) +
	       static_cast<val<int64_t>>(s % val<int16_t>((int16_t) -100));
}

int64_t throwsOnSeven(int64_t x) {
	if (x == 7) {
		throw std::runtime_error("seven");
	}
	return x + 1;
}

// More than one call that may throw, in a loop and after it.
val<int64_t> throwingCalls(val<int64_t> x, val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		x = invoke(throwsOnSeven, x);
	}
	return invoke(throwsOnSeven, x * 7);
}

int64_t cells[4];
int64_t* firstCell() {
	return cells;
}
int64_t* nextCell(int64_t* cell) {
	return cell + 1;
}
void addText(int64_t* cell, const char* text) {
	*cell += text[0];
}
void addNumber(int64_t* cell, int32_t number) {
	*cell += number;
}
int64_t readCell(int64_t* cell, int64_t index) {
	return cell[index];
}
void clearCell(int64_t* cell) noexcept {
	*cell = 0;
}

// The results of calls that may throw, needed by later calls in another argument position (as in the methods of
// `val<std::stringstream>`): the register allocator moves them out of the way of the arguments, into registers that no
// instruction names.
val<int64_t> resultsAcrossCalls(val<int32_t> x) {
	val<int64_t*> cell = invoke(firstCell);
	invoke(addText, cell, val<const char*>("a"));
	invoke(addNumber, cell, x);
	val<int64_t*> second = invoke(nextCell, cell);
	val<int64_t*> third = invoke(nextCell, cell);
	val<int64_t> result = invoke(readCell, third, val<int64_t>(-1));
	invoke(clearCell, third);
	invoke(clearCell, second);
	invoke(clearCell, cell);
	return result;
}

/// The callee-saved registers that @p code names, by their 64-bit names.
std::set<std::string> calleeSavedRegisters(const std::string& code) {
#if defined(__x86_64__) || defined(_M_X64)
	const std::map<std::string, std::string> names {{"rbx", "rbx"}, {"ebx", "rbx"},  {"r12", "r12"}, {"r12d", "r12"},
	                                                {"r13", "r13"}, {"r13d", "r13"}, {"r14", "r14"}, {"r14d", "r14"},
	                                                {"r15", "r15"}, {"r15d", "r15"}};
#else
	std::map<std::string, std::string> names;
	for (int i = 19; i <= 28; ++i) {
		const auto number = std::to_string(i);
		names["x" + number] = names["w" + number] = "x" + number;
	}
#endif
	std::set<std::string> found;
	std::string word;
	for (const char c : code + " ") {
		if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
			word += c;
			continue;
		}
		if (const auto it = names.find(word); it != names.end()) {
			found.insert(it->second);
		}
		word.clear();
	}
	return found;
}

engine::NautilusEngine makeAsmJitOptionEngine(const std::string& option, bool value) {
	return nautilus::testing::makeEngine("asmjit",
	                                     [option, value](engine::Options& opts) { opts.setOption(option, value); });
}

engine::NautilusEngine makeAsmJitEngine(bool enableBranchFusion, bool enableConstFolding = true,
                                        bool enableSelectCmov = true) {
	return nautilus::testing::makeEngine(
	    "asmjit", [enableBranchFusion, enableConstFolding, enableSelectCmov](engine::Options& opts) {
		    opts.setOption("asmjit.enableBranchFusion", enableBranchFusion);
		    opts.setOption("asmjit.enableConstFolding", enableConstFolding);
		    opts.setOption("asmjit.enableSelectCmov", enableSelectCmov);
		    // The explicit backend set by makeEngine forces single-tier
		    // compilation, so stats land on the same executable we query
		    // here (see PostRAPeepholeTest for details).
	    });
}

int64_t getCounter(const std::shared_ptr<const compiler::CompilationStatistics>& stats, const std::string& key) {
	REQUIRE(stats != nullptr);
	const auto* value = stats->find(key);
	if (value == nullptr) {
		return 0;
	}
	REQUIRE(std::holds_alternative<int64_t>(*value));
	return std::get<int64_t>(*value);
}

} // namespace

TEST_CASE("AsmJit branch fusion: publishes counters via CompilationStatistics") {
	auto engine = makeAsmJitEngine(true);
	auto fn = engine.registerFunction(fibLike);
	REQUIRE(fn(10) == 55);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	// The loop-header compare feeds only the loop branch, so at least one
	// compare must have been fused.
	REQUIRE(getCounter(stats, "asmjit.lowering.fusedBranches") >= 1);
}

// Four explicit `If`s in a row: each records its condition in the block before the one that branches.
val<int64_t> explicitIfChain(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < 4; i++) {
		If(x > i, [&] { r = r + 1; });
	}
	return r;
}

TEST_CASE("AsmJit branch fusion: the compare of an explicit If is fused across the jump to its branch") {
	auto engine = makeAsmJitEngine(true);
	auto fn = engine.registerFunction(explicitIfChain);
	for (int64_t x = -1; x <= 5; ++x) {
		REQUIRE(fn(x) == std::clamp<int64_t>(x, 0, 4));
	}
	REQUIRE(getCounter(fn.getStatistics(), "asmjit.lowering.fusedBranches") == 4);

	auto unfused = makeAsmJitEngine(false);
	auto plain = unfused.registerFunction(explicitIfChain);
	for (int64_t x = -1; x <= 5; ++x) {
		REQUIRE(plain(x) == std::clamp<int64_t>(x, 0, 4));
	}
}

TEST_CASE("AsmJit branch fusion: disabling suppresses counter emission") {
	auto engine = makeAsmJitEngine(false);
	auto fn = engine.registerFunction(fibLike);
	REQUIRE(fn(10) == 55);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(stats->find("asmjit.lowering.fusedBranches") == nullptr);
}

TEST_CASE("AsmJit branch fusion: differential correctness across inputs") {
	auto fibOn = makeAsmJitEngine(true).registerFunction(fibLike);
	auto fibOff = makeAsmJitEngine(false).registerFunction(fibLike);
	for (int32_t n : {0, 1, 2, 3, 10, 30, 1000}) {
		INFO("fibLike differential n=" << n);
		REQUIRE(fibOn(n) == fibOff(n));
	}

	auto ladderOn = makeAsmJitEngine(true).registerFunction(compareLadder);
	auto ladderOff = makeAsmJitEngine(false).registerFunction(compareLadder);
	for (int32_t x : {-100, -3, -1, 0, 7, 10, 42, 100, 101, INT32_MIN, INT32_MAX}) {
		for (uint32_t u : {0u, 4u, 5u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu}) {
			INFO("compareLadder differential x=" << x << " u=" << u);
			REQUIRE(ladderOn(x, u) == ladderOff(x, u));
		}
	}

	auto twoUsesOn = makeAsmJitEngine(true).registerFunction(compareWithTwoUses);
	auto twoUsesOff = makeAsmJitEngine(false).registerFunction(compareWithTwoUses);
	for (int32_t x : {-5, 0, 3}) {
		for (int32_t y : {-5, 0, 3}) {
			INFO("compareWithTwoUses differential x=" << x << " y=" << y);
			REQUIRE(twoUsesOn(x, y) == twoUsesOff(x, y));
		}
	}
}

TEST_CASE("AsmJit branch fusion: pinned fuzzer regressions stay correct") {
	auto wrapOn = makeAsmJitEngine(true).registerFunction(u32WrapSubCompare);
	auto wrapOff = makeAsmJitEngine(false).registerFunction(u32WrapSubCompare);
	for (uint32_t x : {0u, 1u, 4279714709u, 4279714710u, 4279714711u, 0xFFFFFFFFu}) {
		for (uint32_t y : {0u, 15252586u, 0xFFFFFFFFu}) {
			INFO("u32WrapSubCompare differential x=" << x << " y=" << y);
			REQUIRE(wrapOn(x, y) == wrapOff(x, y));
		}
	}

	auto mergeOn = makeAsmJitEngine(true).registerFunction(zeroTripMergeAddConstant);
	auto mergeOff = makeAsmJitEngine(false).registerFunction(zeroTripMergeAddConstant);
	for (uint64_t c : {uint64_t(0), uint64_t(1), uint64_t(42)}) {
		for (uint64_t p : {uint64_t(0), uint64_t(7), uint64_t(1) << 60}) {
			INFO("zeroTripMergeAddConstant differential c=" << c << " p=" << p);
			REQUIRE(mergeOn(c, p) == mergeOff(c, p));
			REQUIRE(mergeOn(c, p) == (c != 0 ? uint64_t(119) : p + 119));
		}
	}
}

TEST_CASE("AsmJit branch fusion: float compares keep the unfused path") {
	auto fnOn = makeAsmJitEngine(true).registerFunction(floatThreshold);
	auto fnOff = makeAsmJitEngine(false).registerFunction(floatThreshold);
	for (double x : {-2.0, 0.0, 1.5, 1.6, 100.0}) {
		INFO("floatThreshold differential x=" << x);
		REQUIRE(fnOn(x) == fnOff(x));
	}
}

TEST_CASE("AsmJit const folding: publishes counters via CompilationStatistics") {
	auto engine = makeAsmJitEngine(true, true);
	auto fn = engine.registerFunction(constArithMix);
	fn(1, 1u);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(getCounter(stats, "asmjit.lowering.foldedImmediates") >= 5);

	auto off = makeAsmJitEngine(true, false);
	auto fnOff = off.registerFunction(constArithMix);
	fnOff(1, 1u);
	auto statsOff = fnOff.getStatistics();
	REQUIRE(statsOff != nullptr);
	REQUIRE(statsOff->find("asmjit.lowering.foldedImmediates") == nullptr);
}

TEST_CASE("AsmJit const folding: differential correctness across inputs") {
	auto mixOn = makeAsmJitEngine(true, true).registerFunction(constArithMix);
	auto mixOff = makeAsmJitEngine(true, false).registerFunction(constArithMix);
	for (int64_t x : {int64_t(-1000000), int64_t(-1), int64_t(0), int64_t(1), int64_t(12345), INT64_MAX / 2}) {
		for (uint32_t u : {0u, 1u, 858993459u, 0xFFFFFFFFu}) {
			INFO("constArithMix differential x=" << x << " u=" << u);
			REQUIRE(mixOn(x, u) == mixOff(x, u));
		}
	}

	auto wrapOn = makeAsmJitEngine(true, true).registerFunction(i8ConstWrap);
	auto wrapOff = makeAsmJitEngine(true, false).registerFunction(i8ConstWrap);
	for (int32_t x = -128; x <= 127; x++) {
		INFO("i8ConstWrap differential x=" << x);
		REQUIRE(wrapOn(static_cast<int8_t>(x)) == wrapOff(static_cast<int8_t>(x)));
	}

	auto leftOn = makeAsmJitEngine(true, true).registerFunction(constLeftCompare);
	auto leftOff = makeAsmJitEngine(true, false).registerFunction(constLeftCompare);
	for (int32_t t : {-100, -3, -2, 0, 5, 6, 7, 100}) {
		INFO("constLeftCompare differential t=" << t);
		REQUIRE(leftOn(t) == leftOff(t));
		REQUIRE(leftOn(t) == ((6 > t ? 1 : 0) + (-3 <= t ? 2 : 0)));
	}

	auto staleOn = makeAsmJitEngine(true, true).registerFunction(foldedConstShiftCount);
	auto staleOff = makeAsmJitEngine(true, false).registerFunction(foldedConstShiftCount);
	for (int32_t x : {-1024, -1, 0, 1, 12345, INT32_MAX}) {
		INFO("foldedConstShiftCount differential x=" << x);
		REQUIRE(staleOn(x) == staleOff(x));
		REQUIRE(staleOn(x) == (x >> 2));
	}

	// Both optimizations off vs both on -- the full-stack differential.
	auto allOn = makeAsmJitEngine(true, true).registerFunction(fibLike);
	auto allOff = makeAsmJitEngine(false, false).registerFunction(fibLike);
	for (int32_t n : {0, 1, 2, 10, 1000}) {
		INFO("fibLike all-opts differential n=" << n);
		REQUIRE(allOn(n) == allOff(n));
	}
}

TEST_CASE("AsmJit const folding: pinned fuzzer regressions stay correct") {
	auto wrapOn = makeAsmJitEngine(true, true).registerFunction(u32WrapSubCompare);
	auto wrapOff = makeAsmJitEngine(true, false).registerFunction(u32WrapSubCompare);
	for (uint32_t x : {0u, 1u, 4279714709u, 4279714710u, 4279714711u, 0xFFFFFFFFu}) {
		for (uint32_t y : {0u, 15252586u, 0xFFFFFFFFu}) {
			INFO("u32WrapSubCompare const-fold differential x=" << x << " y=" << y);
			REQUIRE(wrapOn(x, y) == wrapOff(x, y));
		}
	}

	auto mergeOn = makeAsmJitEngine(true, true).registerFunction(zeroTripMergeAddConstant);
	auto mergeOff = makeAsmJitEngine(true, false).registerFunction(zeroTripMergeAddConstant);
	for (uint64_t c : {uint64_t(0), uint64_t(1), uint64_t(42)}) {
		for (uint64_t p : {uint64_t(0), uint64_t(7), uint64_t(1) << 60}) {
			INFO("zeroTripMergeAddConstant const-fold differential c=" << c << " p=" << p);
			REQUIRE(mergeOn(c, p) == mergeOff(c, p));
			REQUIRE(mergeOn(c, p) == (c != 0 ? uint64_t(119) : p + 119));
		}
	}
}

TEST_CASE("AsmJit select cmov: differential correctness across inputs") {
	auto mixOn = makeAsmJitEngine(true, true, true).registerFunction(selectMix);
	auto mixOff = makeAsmJitEngine(true, true, false).registerFunction(selectMix);
	for (int64_t x : {int64_t(-100), int64_t(-1), int64_t(0), int64_t(1), int64_t(42), INT64_MAX / 2}) {
		for (int64_t y : {int64_t(-100), int64_t(0), int64_t(42), int64_t(7000)}) {
			INFO("selectMix differential x=" << x << " y=" << y);
			REQUIRE(mixOn(x, y) == mixOff(x, y));
			const int64_t expected = std::abs(x - y) + (x == y ? 100 : 0);
			REQUIRE(mixOn(x, y) == expected);
		}
	}

	auto fOn = makeAsmJitEngine(true, true, true).registerFunction(selectFloatKernel);
	auto fOff = makeAsmJitEngine(true, true, false).registerFunction(selectFloatKernel);
	for (bool c : {false, true}) {
		INFO("selectFloatKernel differential c=" << c);
		REQUIRE(fOn(c, 1.5, -2.5) == fOff(c, 1.5, -2.5));
		REQUIRE(fOn(c, 1.5, -2.5) == (c ? 1.5 : -2.5));
	}
}

TEST_CASE("AsmJit lazy narrowing: differential correctness across inputs") {
	auto mixOn = makeAsmJitOptionEngine("asmjit.enableLazyNarrowing", true).registerFunction(narrowWrapMix);
	auto mixOff = makeAsmJitOptionEngine("asmjit.enableLazyNarrowing", false).registerFunction(narrowWrapMix);
	for (int32_t x : {INT32_MIN, -7, 0, 1, 123456789, INT32_MAX}) {
		for (uint16_t y : {uint16_t(0), uint16_t(300), uint16_t(65535)}) {
			for (int8_t z : {int8_t(-128), int8_t(0), int8_t(50), int8_t(127)}) {
				for (uint32_t w : {0u, 1u, 0x80000000u, 0xFFFFFFFFu}) {
					INFO("narrowWrapMix differential x=" << x << " y=" << y << " z=" << int(z) << " w=" << w);
					REQUIRE(mixOn(x, y, z, w) == mixOff(x, y, z, w));
				}
			}
		}
	}

	auto retOn = makeAsmJitOptionEngine("asmjit.enableLazyNarrowing", true).registerFunction(narrowReturn);
	auto retOff = makeAsmJitOptionEngine("asmjit.enableLazyNarrowing", false).registerFunction(narrowReturn);
	for (int16_t a : {int16_t(-32768), int16_t(-1), int16_t(0), int16_t(321), int16_t(32767)}) {
		for (int16_t b : {int16_t(-3), int16_t(0), int16_t(7), int16_t(32767)}) {
			INFO("narrowReturn differential a=" << a << " b=" << b);
			int16_t expected = a;
			for (int i = 0; i < 3; i++) {
				expected = static_cast<int16_t>(expected * b + 12345);
			}
			REQUIRE(retOn(a, b) == expected);
			REQUIRE(retOff(a, b) == expected);
		}
	}
}

TEST_CASE("AsmJit address fusion: counters and differential correctness") {
	auto engineOn = makeAsmJitOptionEngine("asmjit.enableAddressFusion", true);
	auto engineOff = makeAsmJitOptionEngine("asmjit.enableAddressFusion", false);
	auto on = engineOn.registerFunction(addressMix);
	auto off = engineOff.registerFunction(addressMix);
	for (int32_t n : {0, 1, 3, 17}) {
		int8_t b[17];
		int16_t h[17];
		int32_t wOn[17], wOff[17];
		int64_t qOn[17], qOff[17];
		for (int i = 0; i < 17; i++) {
			b[i] = static_cast<int8_t>(i * 37 - 100);
			h[i] = static_cast<int16_t>(i * 4099 - 30000);
			wOn[i] = wOff[i] = i * 1000003 - 7;
			qOn[i] = qOff[i] = (int64_t(i) << 40) - i;
		}
		INFO("addressMix differential n=" << n);
		REQUIRE(on(b, h, wOn, qOn, n) == off(b, h, wOff, qOff, n));
		for (int i = 0; i < 17; i++) {
			REQUIRE(wOn[i] == wOff[i]);
			REQUIRE(qOn[i] == qOff[i]);
		}
	}
	auto stats = on.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(getCounter(stats, "asmjit.lowering.fusedAddresses") >= 4);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.fusedAddresses") == nullptr);
}

TEST_CASE("AsmJit inlining: counters and differential correctness") {
	auto engineOn = makeAsmJitOptionEngine("asmjit.enableInlining", true);
	auto engineOff = makeAsmJitOptionEngine("asmjit.enableInlining", false);
	auto on = engineOn.registerFunction(inliningCaller);
	auto off = engineOff.registerFunction(inliningCaller);
	for (int32_t x : {INT32_MIN, -5, 0, 77, INT32_MAX}) {
		for (int8_t y : {int8_t(-128), int8_t(-1), int8_t(9), int8_t(127)}) {
			for (int32_t n : {0, 1, 9}) {
				INFO("inliningCaller differential x=" << x << " y=" << int(y) << " n=" << n);
				REQUIRE(on(x, y, n) == off(x, y, n));
			}
		}
	}
	auto stats = on.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(getCounter(stats, "asmjit.lowering.inlinedCalls") >= 3);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.inlinedCalls") == nullptr);
}

TEST_CASE("AsmJit loop rotation: counters and differential correctness") {
	auto engineOn = makeAsmJitOptionEngine("asmjit.enableLoopRotation", true);
	auto engineOff = makeAsmJitOptionEngine("asmjit.enableLoopRotation", false);
	auto fibOn = engineOn.registerFunction(fibLike);
	auto fibOff = engineOff.registerFunction(fibLike);
	for (int32_t n : {0, 1, 2, 3, 10, 1000}) {
		INFO("fibLike rotation differential n=" << n);
		REQUIRE(fibOn(n) == fibOff(n));
	}
	auto stats = fibOn.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(getCounter(stats, "asmjit.lowering.rotatedLoops") >= 1);
	REQUIRE(fibOff.getStatistics()->find("asmjit.lowering.rotatedLoops") == nullptr);

	auto mergeOn = engineOn.registerFunction(zeroTripMergeAddConstant);
	auto mergeOff = engineOff.registerFunction(zeroTripMergeAddConstant);
	for (uint64_t c : {uint64_t(0), uint64_t(1)}) {
		for (uint64_t p : {uint64_t(0), uint64_t(7)}) {
			REQUIRE(mergeOn(c, p) == mergeOff(c, p));
		}
	}
}

/// `i * cols` is constant in the inner loop, `cols * cols + 3` in both.
static val<int64_t> sumRows(val<int32_t*> m, val<int32_t> rows, val<int32_t> cols) {
	val<int64_t> sum = 0;
	for (val<int32_t> i = 0; i < rows; i = i + 1) {
		for (val<int32_t> j = 0; j < cols; j = j + 1) {
			sum = sum + m[i * cols + j] * (cols * cols + 3);
		}
	}
	return sum;
}

/// A cheap operation on values from outside of the loop, and a division that the loop may never reach.
static val<int64_t> nothingToHoist(val<int64_t> n, val<int64_t> a, val<int64_t> b) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + (a + b) + a / b;
	}
	return sum;
}

TEST_CASE("AsmJit invariant hoisting: counters and differential correctness") {
	auto engineOn = makeAsmJitOptionEngine("asmjit.enableInvariantHoisting", true);
	auto engineOff = makeAsmJitOptionEngine("asmjit.enableInvariantHoisting", false);
	auto on = engineOn.registerFunction(sumRows);
	auto off = engineOff.registerFunction(sumRows);
	std::vector<int32_t> matrix(12);
	std::iota(matrix.begin(), matrix.end(), -4);
	for (int32_t rows : {0, 1, 3}) {
		for (int32_t cols : {0, 1, 4}) {
			int64_t expected = 0;
			for (int32_t i = 0; i < rows * cols; ++i) {
				expected += matrix[i] * (cols * cols + 3);
			}
			INFO("sumRows rows=" << rows << " cols=" << cols);
			REQUIRE(on(matrix.data(), rows, cols) == expected);
			REQUIRE(off(matrix.data(), rows, cols) == expected);
		}
	}
	// i * cols, cols * cols and the sum with 3
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.hoistedInvariants") == 3);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.hoistedInvariants") == nullptr);

	auto none = engineOn.registerFunction(nothingToHoist);
	REQUIRE(none(0, 1, 0) == 0);
	REQUIRE(none(3, 12, 4) == 57);
	REQUIRE(getCounter(none.getStatistics(), "asmjit.lowering.hoistedInvariants") == 0);
}

TEST_CASE("AsmJit widened indices: sign and zero extension") {
	auto fn = makeAsmJitOptionEngine("asmjit.enableAddressFusion", true).registerFunction(widenedIndexMix);
	auto ref = makeAsmJitOptionEngine("asmjit.enableAddressFusion", false).registerFunction(widenedIndexMix);
	for (int32_t lo : {-8, -3, 0}) {
		for (int32_t hi : {-1, 0, 5, 8}) {
			for (uint32_t u : {0u, 3u, 15u}) {
				int64_t a[17], b[17], expected[17];
				for (int i = 0; i < 17; i++) {
					a[i] = b[i] = expected[i] = (int64_t(i) << 33) - i * 7;
				}
				int64_t acc = 0;
				for (int32_t i = lo; i < hi; i++) {
					acc += expected[8 + i];
					expected[8 + i] = acc;
				}
				acc += expected[u];
				INFO("widenedIndexMix lo=" << lo << " hi=" << hi << " u=" << u);
				REQUIRE(fn(a + 8, lo, hi, u) == acc);
				REQUIRE(ref(b + 8, lo, hi, u) == acc);
				for (int i = 0; i < 17; i++) {
					REQUIRE(a[i] == expected[i]);
				}
			}
		}
	}
}

TEST_CASE("AsmJit address fusion: adds of a deferred scaled index") {
	const std::vector<uint64_t> inputs = {0, 1, 7, 0x123456789, uint64_t {1} << 63, ~uint64_t {0}};
	auto withDefaults = makeAsmJitOptionEngine("asmjit.enableAddressFusion", true);
	SECTION("scaled by one") {
		for (auto* kernel :
		     {addIndexScaledByOne, addIndexScaledByOneOnTheLeft, addIndexShiftedByZero, addIndexScaledByWidenedOne}) {
			auto fn = withDefaults.registerFunction(kernel);
			for (uint64_t base : inputs) {
				for (uint64_t x : inputs) {
					INFO("base=" << base << " x=" << x);
					REQUIRE(fn(base, x) == base + x);
				}
			}
		}
	}
	SECTION("reassociated") {
		auto adds = withDefaults.registerFunction(chainedScaledIndexAdds);
		auto addSub = withDefaults.registerFunction(chainedScaledIndexAddSub);
		for (uint64_t base : inputs) {
			for (uint64_t x : inputs) {
				for (uint64_t y : inputs) {
					INFO("base=" << base << " x=" << x << " y=" << y);
					REQUIRE(adds(base, x, y) == base + 4 * x + 8 * y);
					REQUIRE(addSub(base, x, y) == base + 4 * x - 8 * y);
				}
			}
		}
	}
	SECTION("shared by two materialised adds") {
		auto fn = withDefaults.registerFunction(sharedScaledIndex);
		for (uint64_t a : inputs) {
			for (uint64_t b : inputs) {
				for (uint64_t i : inputs) {
					INFO("a=" << a << " b=" << b << " i=" << i);
					const uint64_t index = i * 12 * 4;
					REQUIRE(fn(a, b, i) == ((a + index) ^ ((b + index) << 1)) + a + b);
				}
			}
		}
	}
}

TEST_CASE("AsmJit tail duplication: counters and differential correctness") {
	auto engineOn = makeAsmJitOptionEngine("asmjit.enableTailDuplication", true);
	auto engineOff = makeAsmJitOptionEngine("asmjit.enableTailDuplication", false);
	auto on = engineOn.registerFunction(diamondLoop);
	auto off = engineOff.registerFunction(diamondLoop);
	int64_t data[64];
	for (int i = 0; i < 64; i++) {
		data[i] = (i % 3 == 0 ? -1 : 1) * ((int64_t(i) << 40) + i * 977);
	}
	for (int32_t n : {0, 1, 2, 17, 64}) {
		int64_t expected = 0;
		for (int32_t i = 0; i < n; i++) {
			const auto x = static_cast<uint64_t>(data[i]);
			expected = data[i] > 0 ? static_cast<int64_t>(static_cast<uint64_t>(expected) + x * 3 -
			                                              static_cast<uint64_t>(data[i] >> 1))
			                       : static_cast<int64_t>(static_cast<uint64_t>(expected) - x);
		}
		INFO("diamondLoop n=" << n);
		REQUIRE(on(data, n) == expected);
		REQUIRE(off(data, n) == expected);
	}
	REQUIRE(off.getStatistics()->find("asmjit.lowering.duplicatedTails") == nullptr);
#if defined(__aarch64__) || defined(_M_ARM64)
	// Tail duplication is implemented by the ARM64 lowering only.
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.duplicatedTails") >= 1);
#endif
}

TEST_CASE("AsmJit reassociation: matches the wrapping native reference") {
	auto fn = makeAsmJitOptionEngine("asmjit.enableConstFolding", true).registerFunction(reassociationMix);
	for (int64_t a : {int64_t(0), int64_t(-7), INT64_MAX, INT64_MIN + 3}) {
		for (int64_t b : {int64_t(1), int64_t(-123456789), INT64_MAX}) {
			for (int32_t n : {0, 1, 5, 40}) {
				INFO("reassociationMix a=" << a << " b=" << b << " n=" << n);
				REQUIRE(fn(a, b, n) == reassociationMixReference(a, b, n));
			}
		}
	}
}

TEST_CASE("AsmJit select fusion: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchFusion", true).registerFunction(fusedSelectMix);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchFusion", false).registerFunction(fusedSelectMix);
	const auto nan = std::numeric_limits<double>::quiet_NaN();
	for (int64_t x : {INT64_MIN / 4, int64_t(-3), int64_t(0), int64_t(9)}) {
		for (int64_t y : {int64_t(-4), int64_t(0), int64_t(9), INT64_MAX / 4}) {
			for (double f : {-1.5, 0.0, 99.0, 1e9}) {
				INFO("fusedSelectMix differential x=" << x << " y=" << y << " f=" << f);
				const double expected =
				    std::min(f, 100.0) + static_cast<double>(std::max(x, y) - std::min(x, y) * (f < 0.0 ? -1 : 1));
				REQUIRE(on(x, y, f) == expected);
				REQUIRE(off(x, y, f) == expected);
			}
			REQUIRE(std::isnan(on(x, y, nan)));
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.fusedSelects") >= 2);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.fusedSelects") == nullptr);
}

TEST_CASE("AsmJit condition chains: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchFusion", true).registerFunction(countInRanges);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchFusion", false).registerFunction(countInRanges);
	for (int64_t x : {-1, 0, 3, 4, 99, 100, 5000, 5001}) {
		for (int bools = 0; bools < 4; ++bools) {
			const bool a = (bools & 1) != 0, b = (bools & 2) != 0;
			const bool passes = ((x >= 0 && x <= 3) || (x >= 100 && x <= 5000)) && a && b;
			INFO("countInRanges x=" << x << " a=" << a << " b=" << b);
			REQUIRE(on(x, 7, a, b) == 7 + (passes ? 1 : 0));
			REQUIRE(off(x, 7, a, b) == 7 + (passes ? 1 : 0));
		}
	}
	REQUIRE(off.getStatistics()->find("asmjit.lowering.fusedIncrements") == nullptr);
#if (defined(__aarch64__) || defined(_M_ARM64)) && !defined(ENABLE_SHORT_CIRCUIT_BOOL)
	// one `ccmp` in the range that becomes a bool, one in the other, and one for each of the three bools
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.chainedCompares") == 5);
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.fusedIncrements") == 1);
#endif
}

/// The first branch knows the bool on one side, and computes it on the other.
static val<int64_t> decidedTwice(val<int64_t> x, val<int64_t> y) {
	val<bool> both = false;
	if (x > 3) {
		both = y > 3;
	}
	if (both) {
		return x * y;
	}
	return x - y * 7;
}

TEST_CASE("AsmJit branch threading: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchThreading", true).registerFunction(decidedTwice);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchThreading", false).registerFunction(decidedTwice);
	for (int64_t x : {-9, 0, 3, 4, 1000}) {
		for (int64_t y : {-9, 0, 3, 4, 1000}) {
			INFO("decidedTwice differential x=" << x << " y=" << y);
			const int64_t expected = x > 3 && y > 3 ? x * y : x - y * 7;
			REQUIRE(on(x, y) == expected);
			REQUIRE(off(x, y) == expected);
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.threadedBranches") == 2);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.threadedBranches") == nullptr);
}

/// The end of the loop decides the branch behind it: a threaded edge with copies must not cost the rotation.
static val<int64_t> searchLoop(val<int64_t*> values, val<int64_t> n, val<int64_t> key) {
	val<bool> found = false;
	val<int64_t> at = -1;
	val<int64_t> i = 0;
	val<int64_t> sum = 0;
	while (i < n) {
		val<int64_t> v = values[i];
		if (v == key) {
			found = true;
			at = i * 5;
			break;
		}
		sum = sum * 3 + v;
		i = i + 1;
	}
	if (found) {
		return sum * at;
	}
	return sum - n * 7 + at;
}

TEST_CASE("AsmJit branch threading: keeps the rotation of a loop") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchThreading", true).registerFunction(searchLoop);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchThreading", false).registerFunction(searchLoop);
	std::vector<int64_t> values = {4, 7, -2, 9, 11, 5};
	for (int64_t key : {4, -2, 5, 6}) {
		for (int64_t n : {-1, 0, 1, 3, 6}) {
			int64_t sum = 0, i = 0;
			while (i < n && values[static_cast<size_t>(i)] != key) {
				sum = sum * 3 + values[static_cast<size_t>(i++)];
			}
			INFO("searchLoop key=" << key << " n=" << n);
			REQUIRE(on(values.data(), n, key) == (i < n ? sum * i * 5 : sum - n * 7 - 1));
			REQUIRE(off(values.data(), n, key) == (i < n ? sum * i * 5 : sum - n * 7 - 1));
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.threadedBranches") > 0);
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.rotatedLoops") ==
	        getCounter(off.getStatistics(), "asmjit.lowering.rotatedLoops"));
}

TEST_CASE("AsmJit load folding: counters and differential correctness") {
	for (const char* option : {"asmjit.enableLoadFolding", "asmjit.enableCounterWidening"}) {
		auto on = makeAsmJitOptionEngine(option, true).registerFunction(loadMix);
		auto off = makeAsmJitOptionEngine(option, false).registerFunction(loadMix);
		for (int32_t n : {-1, 0, 1, 2, 9}) {
			int32_t w[9];
			int64_t qOn[9], qOff[9], q[9];
			double d[9];
			for (int i = 0; i < 9; i++) {
				w[i] = i * 1000003 - 7;
				q[i] = qOn[i] = qOff[i] = (int64_t(i) << 40) - i;
				d[i] = i * 0.5;
			}
			int32_t a = 0;
			int64_t b = 1;
			double c = 0.0;
			for (int32_t i = 0; i < n; i++) {
				a += w[i];
				b ^= q[i];
				c += d[i];
				const int64_t old = q[i];
				q[i] = b;
				b -= old;
			}
			INFO("loadMix differential " << option << " n=" << n);
			REQUIRE(on(w, qOn, d, n) == a + b + static_cast<int64_t>(c));
			REQUIRE(off(w, qOff, d, n) == a + b + static_cast<int64_t>(c));
			REQUIRE(std::equal(q, q + 9, qOn));
			REQUIRE(std::equal(q, q + 9, qOff));
		}
#if defined(__x86_64__) || defined(_M_X64)
		// AArch64 has no arithmetic on memory operands, and folds the extension into the address instead.
		REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.foldedLoads") >= 2);
		REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.wideCounters") == 1);
		const std::string counter = std::string(option) == "asmjit.enableLoadFolding" ? "foldedLoads" : "wideCounters";
		REQUIRE(off.getStatistics()->find("asmjit.lowering." + counter) == nullptr);
#endif
	}
}

// Conditions of two compares with constants, a range check each. (Not with `&&` and `||`: with
// ENABLE_SHORT_CIRCUIT_BOOL those are branches.)
val<int64_t> rangeMix(val<int32_t*> values, val<int32_t> n) {
	val<int64_t> r = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> x = values[i];
		if (nautilus::details::lAnd(x >= 10, x < 20)) {
			r = r + x;
		}
		if (nautilus::details::lOr(x < -100, x > 100)) {
			r = r * 3;
		}
		r = r + select(nautilus::details::lAnd(x > 0, x <= 5), val<int64_t>(1), val<int64_t>(0));
	}
	return r;
}

TEST_CASE("AsmJit range checks: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchFusion", true).registerFunction(rangeMix);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchFusion", false).registerFunction(rangeMix);
	int32_t values[] = {9, 10, 19, 20, -101, -100, 100, 101, 0, 1, 5, 6, INT32_MIN, INT32_MAX, 15};
	const auto count = static_cast<int32_t>(std::size(values));
	for (int32_t n = 0; n <= count; ++n) {
		int64_t r = 0;
		for (int32_t i = 0; i < n; ++i) {
			const int32_t x = values[i];
			r += x >= 10 && x < 20 ? x : 0;
			r *= x < -100 || x > 100 ? 3 : 1;
			r += x > 0 && x <= 5 ? 1 : 0;
		}
		INFO("rangeMix differential n=" << n);
		REQUIRE(on(values, n) == r);
		REQUIRE(off(values, n) == r);
	}
#if defined(__x86_64__) || defined(_M_X64)
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.rangeChecks") == 3);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.rangeChecks") == nullptr);
#endif
}

// `*p = *p op x`, and a store that depends on a value that was loaded before another store.
val<int64_t> updateMix(val<int64_t*> sums, val<int32_t*> counts, val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sums[i] = sums[i] + i;
		counts[i] = counts[i] - 1;
		val<int64_t> old = sums[0];
		sums[0] = val<int64_t>(7);
		sums[0] = old ^ i;
	}
	return sums[0];
}

TEST_CASE("AsmJit updates in place: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableLoadFolding", true).registerFunction(updateMix);
	auto off = makeAsmJitOptionEngine("asmjit.enableLoadFolding", false).registerFunction(updateMix);
	for (int32_t n : {0, 1, 2, 8}) {
		int64_t s[8], sOn[8], sOff[8];
		int32_t c[8], cOn[8], cOff[8];
		for (int i = 0; i < 8; ++i) {
			s[i] = sOn[i] = sOff[i] = (int64_t(i) << 33) - 5;
			c[i] = cOn[i] = cOff[i] = i;
		}
		for (int32_t i = 0; i < n; ++i) {
			s[i] += i;
			c[i] -= 1;
			s[0] ^= i;
		}
		INFO("updateMix differential n=" << n);
		REQUIRE(on(sOn, cOn, n) == s[0]);
		REQUIRE(off(sOff, cOff, n) == s[0]);
		REQUIRE(std::equal(s, s + 8, sOn));
		REQUIRE(std::equal(s, s + 8, sOff));
		REQUIRE(std::equal(c, c + 8, cOn));
		REQUIRE(std::equal(c, c + 8, cOff));
	}
#if defined(__x86_64__) || defined(_M_X64)
	// (AArch64 has no arithmetic on memory operands)
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.foldedUpdates") == 2);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.foldedUpdates") == nullptr);
#endif
}

#if defined(__x86_64__) || defined(_M_X64)
// More values than registers, some of them used in the outer loop only.
val<int64_t> pressuredLoop(val<int64_t*> a, val<int64_t*> b, val<int64_t*> c, val<int64_t*> d, val<int32_t> n) {
	val<int64_t> s0 = 0, s1 = 1, s2 = 2, s3 = 3, s4 = 4, s5 = 5;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int64_t> x = a[i], y = b[i], z = c[i], w = d[i];
		val<int64_t> inner = 0;
		for (val<int32_t> k = 0; k < n; k = k + 1) {
			inner = inner + (a[k] ^ x);
		}
		s0 = s0 + inner;
		s1 = s1 ^ (inner + y);
		s2 = s2 + inner * z;
		s3 = s3 - w;
		s4 = s4 + (x ^ y);
		s5 = s5 ^ (z + w);
	}
	return s0 + s1 * 3 + s2 * 5 + s3 * 7 + s4 * 11 + s5 * 13;
}

TEST_CASE("AsmJit register allocation: the innermost loop keeps its values in registers") {
	auto engine = nautilus::testing::makeEngine("asmjit", [](engine::Options& options) {
		options.setOption("dump.after_asmjit_assembly", true);
		options.setOption("dump.console", false);
	});
	auto fn = engine.registerFunction(pressuredLoop);
	int64_t a[] = {3, -1, 4}, b[] = {1, 5, -9}, c[] = {2, 6, 5}, d[] = {-3, 5, 8};
	uint64_t s[] = {0, 1, 2, 3, 4, 5};
	for (int i = 0; i < 3; ++i) {
		uint64_t inner = 0;
		for (int64_t value : a) {
			inner += static_cast<uint64_t>(value ^ a[i]);
		}
		s[0] += inner;
		s[1] ^= inner + static_cast<uint64_t>(b[i]);
		s[2] += inner * static_cast<uint64_t>(c[i]);
		s[3] -= static_cast<uint64_t>(d[i]);
		s[4] += static_cast<uint64_t>(a[i] ^ b[i]);
		s[5] ^= static_cast<uint64_t>(c[i] + d[i]);
	}
	CHECK(fn(a, b, c, d, 3) == static_cast<int64_t>(s[0] + s[1] * 3 + s[2] * 5 + s[3] * 7 + s[4] * 11 + s[5] * 13));

	// the innermost loop is the shortest stretch from a label to a branch back to it
	std::ifstream file(std::string(fn.getExecutable()->getGeneratedFile("after_asmjit_assembly")));
	const std::string code((std::istreambuf_iterator<char>(file)), {});
	std::string innermost = code;
	for (size_t at = code.find("\nL"); at != std::string::npos; at = code.find("\nL", at + 1)) {
		const auto label = code.substr(at + 1, code.find(':', at) - at - 1);
		const auto back = code.find(" " + label + "\n", at);
		if (back != std::string::npos && back - at < innermost.size()) {
			innermost = code.substr(at, back - at);
		}
	}
	INFO(code);
	INFO(innermost);
	CHECK(innermost.size() < code.size());
	CHECK(innermost.find("[rsp") == std::string::npos);
}
#endif

TEST_CASE("AsmJit if conversion: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableIfConversion", true).registerFunction(smallIfs);
	auto off = makeAsmJitOptionEngine("asmjit.enableIfConversion", false).registerFunction(smallIfs);
	for (int64_t x : {INT64_MIN, int64_t(-3), int64_t(0), int64_t(1), int64_t(4), INT64_MAX - 5}) {
		for (int64_t y : {int64_t(-4), int64_t(0), int64_t(1), int64_t(1000)}) {
			int64_t r = y;
			r = x > 0 ? r + 5 : r;
			r = (x & 1) == 0 ? r ^ x : r - 1;
			// (unsigned: the smallest x plus a negative y wraps around)
			r = static_cast<int64_t>(static_cast<uint64_t>(y > x ? x : r) + static_cast<uint64_t>(y));
			INFO("smallIfs differential x=" << x << " y=" << y);
			REQUIRE(on(x, y) == r);
			REQUIRE(off(x, y) == r);
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.convertedIfs") == 3);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.convertedIfs") == nullptr);
}

TEST_CASE("AsmJit bit tests: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchFusion", true).registerFunction(bitTests);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchFusion", false).registerFunction(bitTests);
	for (uint64_t x : {uint64_t {0}, uint64_t {1}, uint64_t {4}, uint64_t {8}, uint64_t {1} << 63, ~uint64_t {0}}) {
		for (uint64_t n : {uint64_t {0}, uint64_t {2}, uint64_t {63}}) {
			for (uint32_t flag : {0u, 256u, ~256u}) {
				uint64_t r = (x & 6) != 0 ? x : n;
				r += (flag & 256) == 0 ? n * 3 : 0;
				r ^= ((x >> n) & 1) == 1 ? 77 : x;
				r += ((x & 8) != 0 ? n : x) + (x & 8);
				INFO("bitTests x=" << x << " n=" << n << " flag=" << flag);
				REQUIRE(on(x, n, &flag) == r);
				REQUIRE(off(x, n, &flag) == r);
			}
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.bitTests") == 3);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.bitTests") == nullptr);
}

TEST_CASE("AsmJit bit tests: in chains of compares") {
	auto on = makeAsmJitOptionEngine("asmjit.enableBranchFusion", true).registerFunction(chainedBitTests);
	auto off = makeAsmJitOptionEngine("asmjit.enableBranchFusion", false).registerFunction(chainedBitTests);
	for (uint64_t x : {uint64_t {0}, uint64_t {1}, uint64_t {4}, uint64_t {0x25}, uint64_t {0x90}, ~uint64_t {0}}) {
		for (uint64_t n : {uint64_t {0}, uint64_t {2}, uint64_t {5}, uint64_t {7}, uint64_t {39}, uint64_t {63}}) {
			int32_t r = (x & 4) != 0 && n < 40 ? 1 : 0;
			r += n < 40 && ((x >> 5) & 1) == 0 ? 2 : 0;
			r += (x & 1) == 0 || (x & 0xF0) != 0 || n == 7 ? 4 : 0;
			r += n > 3 && ((x >> n) & 1) != 0 ? 8 : 0;
			INFO("chainedBitTests x=" << x << " n=" << n);
			REQUIRE(on(x, n) == r);
			REQUIRE(off(x, n) == r);
		}
	}
}

TEST_CASE("AsmJit bit tests: a branch further than tbz reaches") {
	for (bool peephole : {true, false}) {
		auto f = makeAsmJitOptionEngine("asmjit.enablePostRAPeephole", peephole).registerFunction(farBitTests);
		for (uint64_t x : {uint64_t {0}, uint64_t {4}, ~uint64_t {0}}) {
			for (uint64_t n : {uint64_t {5}, uint64_t {8}}) {
				uint64_t r = x;
				for (int i = 0; (x & 4) != 0 && i < FAR_STEPS; i++) {
					r = r * FAR_FACTOR + n;
				}
				for (uint64_t k = n; (k & 8) == 0; k++) {
					for (int i = 0; i < FAR_STEPS; i++) {
						r = (r ^ k) * FAR_FACTOR;
					}
				}
				INFO("farBitTests x=" << x << " n=" << n << " peephole=" << peephole);
				REQUIRE(f(x, n) == r);
			}
		}
#if defined(__aarch64__) || defined(_M_ARM64)
		REQUIRE(getCounter(f.getStatistics(), "asmjit.legalizedBranches") >= 2);
#endif
	}
}

TEST_CASE("AsmJit bit tests: branches as far as tbz reaches") {
	for (reachSteps = 4084; reachSteps <= 4098; reachSteps += 2) {
		auto f = makeAsmJitOptionEngine("asmjit.enablePostRAPeephole", true).registerFunction(bitTestsAtReach);
		for (uint64_t x : {uint64_t {3}, uint64_t {4}}) {
			uint64_t r = x;
			const uint64_t n = 6;
			if ((x & 4) != 0) {
				r++;
			} else {
				for (int i = 0; i < reachSteps; i++) {
					r = (r ^ n) + r;
				}
			}
			for (uint64_t k = n; (k & 8) == 0; k++) {
				for (int i = 0; i < reachSteps; i++) {
					r = (r ^ k) + r;
				}
			}
			INFO("bitTestsAtReach x=" << x << " steps=" << reachSteps);
			REQUIRE(f(x, n) == r);
		}
#if defined(__aarch64__) || defined(_M_ARM64)
		const auto statistics = f.getStatistics();
		const bool rewritten = statistics->find("asmjit.legalizedBranches") != nullptr;
		INFO("steps=" << reachSteps);
		if (reachSteps == 4084) {
			REQUIRE(!rewritten);
		} else if (reachSteps == 4098) {
			REQUIRE(getCounter(statistics, "asmjit.legalizedBranches") == 3);
		}
#endif
	}
}

TEST_CASE("AsmJit rotations: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableConstFolding", true).registerFunction(rotations);
	auto off = makeAsmJitOptionEngine("asmjit.enableConstFolding", false).registerFunction(rotations);
	for (uint64_t x : {uint64_t {0}, uint64_t {1}, uint64_t {0x123456789abcdef1}, ~uint64_t {0}}) {
		for (uint32_t y : {0u, 1u, 0x80000001u, ~0u}) {
			const uint64_t r = std::rotl(x, 31) + std::rotr(y, 5) + ((x << 29) | (x >> 34)) + x;
			INFO("rotations x=" << x << " y=" << y);
			REQUIRE(on(x, y) == r);
			REQUIRE(off(x, y) == r);
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.rotations") == 2);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.rotations") == nullptr);
}

TEST_CASE("AsmJit float selects: differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableSelectCmov", true).registerFunction(floatSelects);
	auto off = makeAsmJitOptionEngine("asmjit.enableSelectCmov", false).registerFunction(floatSelects);
	const double nan = std::numeric_limits<double>::quiet_NaN();
	for (double x : {-1.5, 0.0, 3.0, 5.0, nan}) {
		for (double y : {-2.0, 3.0, 8.0}) {
			for (int32_t k : {-1, 2, 3}) {
				double r = x > y ? y * 2.0 : x;
				r += k < 3 ? x : 0.0;
				r += k > 1 && x < 4.0 ? r : y;
				INFO("floatSelects x=" << x << " y=" << y << " k=" << k);
				const double a = on(x, y, k), b = off(x, y, k);
				REQUIRE((std::isnan(r) ? std::isnan(a) : a == r));
				REQUIRE((std::isnan(r) ? std::isnan(b) : b == r));
			}
		}
	}
}

TEST_CASE("AsmJit float selects that a loop carries") {
	auto on = makeAsmJitOptionEngine("asmjit.enableSelectCmov", true).registerFunction(carriedSelects);
	auto off = makeAsmJitOptionEngine("asmjit.enableSelectCmov", false).registerFunction(carriedSelects);
	for (double x : {-3.0, 0.25, 7.0}) {
		for (int32_t n : {0, 1, 2, 9}) {
			double sum = -0.0, product = 1.0, last = 0.0, decayed = 1.0, capped = 0.0, other = 0.0;
			for (int32_t i = 0; i < n; i++) {
				const double v = x + i;
				const bool chosen = (i & 3) != 1;
				sum = chosen ? sum + v : sum;
				product = product * (chosen ? v : 0.5);
				last = chosen ? v : last;
				decayed = chosen ? decayed * 0.5 + v : decayed;
				capped = capped + v < 9.0 ? capped + v : capped;
				other = (chosen ? x + v : x) * 2.0;
			}
			INFO("carriedSelects x=" << x << " n=" << n);
			const double expected = sum + product * last - decayed + capped * other;
			REQUIRE(on(x, n) == expected);
			REQUIRE(off(x, n) == expected);
		}
	}
	REQUIRE(off.getStatistics()->find("asmjit.lowering.factoredSelects") == nullptr);
#if defined(__x86_64__) || defined(_M_X64)
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.factoredSelects") == 3);
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.branchedSelects") == 2);
#else
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.factoredSelects") ==
	        2); // the one that is not carried is not
#endif
}

TEST_CASE("AsmJit division by constants: counters and differential correctness") {
	auto on = makeAsmJitOptionEngine("asmjit.enableConstantDivision", true).registerFunction(divisionMix);
	auto off = makeAsmJitOptionEngine("asmjit.enableConstantDivision", false).registerFunction(divisionMix);
	for (int64_t x : {INT64_MIN, int64_t(-15), int64_t(0), int64_t(48), INT64_MAX}) {
		for (uint32_t u : {0u, 9u, 10u, ~0u}) {
			for (int16_t s : {int16_t(-32768), int16_t(-1), int16_t(99), int16_t(32767)}) {
				INFO("divisionMix differential x=" << x << " u=" << u << " s=" << s);
				const int64_t expected = x / 7 + x % 16 + u / 10 + s % -100;
				REQUIRE(on(x, u, s) == expected);
				REQUIRE(off(x, u, s) == expected);
			}
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.constantDivisions") == 4);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.constantDivisions") == nullptr);
}

TEST_CASE("AsmJit calls that may throw: the exception frame is read once") {
	auto fn = makeAsmJitOptionEngine("asmjit.enableInlining", true).registerFunction(throwingCalls);
	REQUIRE(fn(0, 3) == 22);
	REQUIRE_THROWS_WITH(fn(5, 3), "seven"); // in the loop
	REQUIRE_THROWS_WITH(fn(1, 0), "seven"); // after it
	REQUIRE(fn(8, 2) == 71);                // and the next activation is clean
}

TEST_CASE("AsmJit calls: the epilog restores every callee-saved register that the code uses") {
	auto engine = nautilus::testing::makeEngine("asmjit", [](engine::Options& options) {
		options.setOption("dump.after_asmjit_assembly", true);
		options.setOption("dump.console", false);
	});
	auto fn = engine.registerFunction(resultsAcrossCalls);
	CHECK(fn(3) == 'a' + 3);

	std::ifstream file(std::string(fn.getExecutable()->getGeneratedFile("after_asmjit_assembly")));
	const std::string code((std::istreambuf_iterator<char>(file)), {});
	const auto exit = code.rfind("\nL0:");
	REQUIRE(exit != std::string::npos);
	INFO(code);
	const auto used = calleeSavedRegisters(code);
	const auto restored = calleeSavedRegisters(code.substr(exit));
	CHECK(!used.empty());
	CHECK(restored == used);
}

// ---- copies of a constant size ------------------------------------------------------------------------------------

template <size_t Size, bool Move>
val<void*> copyOf(val<void*> to, val<const void*> from) {
	return Move ? nautilus::memmove(to, from, Size) : nautilus::memcpy(to, from, Size);
}

/// @p function compiled with `asmjit`, and the number of calls in its code.
template <typename Function>
auto compileAndCountCalls(Function* function, bool intrinsics = true) {
	auto engine = nautilus::testing::makeEngine("asmjit", [&](engine::Options& options) {
		options.setOption("asmjit.enableIntrinsics", intrinsics);
		options.setOption("dump.after_asmjit_assembly", true);
		options.setOption("dump.console", false);
	});
	auto fn = engine.registerFunction(function);
	std::ifstream file(std::string(fn.getExecutable()->getGeneratedFile("after_asmjit_assembly")));
	size_t calls = 0;
	for (std::string line; std::getline(file, line);) {
		std::istringstream words(line);
		std::string mnemonic;
		words >> mnemonic;
		calls += mnemonic == "blr" || mnemonic == "bl" || mnemonic == "call" ? 1 : 0;
	}
	return std::pair(std::move(fn), calls);
}

template <size_t Size, bool Move>
void checkCopyOfSize() {
	CAPTURE(Size, Move);
	auto [copy, calls] = compileAndCountCalls(copyOf<Size, Move>);
	CHECK(calls == (Size <= 64 ? 0 : 1));
	std::array<uint8_t, 160> source;
	std::iota(source.begin(), source.end(), uint8_t {1});
	auto target = source;
	std::reverse(target.begin(), target.end());
	auto expected = target;
	std::memcpy(expected.data() + 3, source.data() + 5, Size);
	CHECK(copy(target.data() + 3, source.data() + 5) == target.data() + 3);
	CHECK(target == expected);
	if constexpr (Move) {
		for (const auto& [to, from] : {std::pair {9, 5}, std::pair {5, 9}, std::pair {5, 5}}) {
			CAPTURE(to, from);
			target = source;
			expected = source;
			std::memmove(expected.data() + to, expected.data() + from, Size);
			CHECK(copy(target.data() + to, target.data() + from) == target.data() + to);
			CHECK(target == expected);
		}
	}
}

TEST_CASE("AsmJit copies: up to 64 bytes of a constant size are no call") {
	[]<size_t... Size>(std::index_sequence<Size...>) {
		(checkCopyOfSize<Size, false>(), ...);
		(checkCopyOfSize<Size, true>(), ...);
	}(std::make_index_sequence<67> {});
}

TEST_CASE("AsmJit copies: a traced size and disabled intrinsics stay calls") {
	auto [copy, calls] = compileAndCountCalls(
	    +[](val<void*> to, val<const void*> from, val<size_t> size) { return nautilus::memcpy(to, from, size); });
	CHECK(calls == 1);
	int64_t from = 7, to = 0;
	CHECK(copy(&to, &from, sizeof(to)) == &to);
	CHECK(to == 7);
	CHECK(compileAndCountCalls(copyOf<8, false>, false).second == 1);
}

// The only user of the result computes in place, which must not change `to`.
val<int64_t> usesResultAndTarget(val<int8_t*> to, val<int8_t*> from) {
	val<int8_t*> copied = static_cast<val<int8_t*>>(nautilus::memcpy(to, from, 16));
	copied = copied + 8;
	val<int64_t> behind = *static_cast<val<int64_t*>>(static_cast<val<void*>>(copied));
	val<int64_t> first = *static_cast<val<int64_t*>>(static_cast<val<void*>>(to));
	return behind * 100 + first;
}

// (without address fusion the sum gets a register, the one of the result)
TEST_CASE("AsmJit copies: the result has a register of its own") {
	for (const bool fusion : {true, false}) {
		CAPTURE(fusion);
		auto engine = nautilus::testing::makeEngine(
		    "asmjit", [&](engine::Options& options) { options.setOption("asmjit.enableAddressFusion", fusion); });
		auto fn = engine.registerFunction(usesResultAndTarget);
		std::array<int64_t, 2> from {3, 4}, to {0, 0};
		CHECK(fn(reinterpret_cast<int8_t*>(to.data()), reinterpret_cast<int8_t*>(from.data())) == 403);
		CHECK(to == from);
	}
}

// ---- if conversion of an operation on what a loop carries, and of sides that load ---------------------------------

// `if (c) s = s op x`: the amount is chosen, not the result, so no `csel` stands between two iterations.
val<int64_t> conditionalOperations(val<int32_t*> a, val<int32_t> n, val<int32_t> limit) {
	val<int32_t> count = 0;
	val<int64_t> sum = 0, rest = 1000, bits = 0, parity = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> x = a[i];
		if (x != 0) {
			count = count + 1;
		}
		if (x > limit) {
			sum = sum + val<int64_t>(x);
		}
		if (x < limit) {
			rest = rest - val<int64_t>(x);
		}
		if ((x & 1) != 0) {
			bits = bits | val<int64_t>(x);
		}
		if (x <= 3) {
			parity = parity ^ val<int64_t>(x);
		}
	}
	return val<int64_t>(count) + sum * 3 + rest * 5 + bits * 7 + parity * 11;
}

TEST_CASE("AsmJit if conversion: an operation on what a loop carries") {
	auto engineOn = nautilus::testing::makeEngine("asmjit", [](engine::Options& options) {
		options.setOption("dump.after_asmjit_assembly", true);
		options.setOption("dump.console", false);
	});
	auto on = engineOn.registerFunction(conditionalOperations);
	auto off = makeAsmJitOptionEngine("asmjit.enableIfConversion", false).registerFunction(conditionalOperations);
	std::vector<int32_t> values = {0, 1, -1, 2, 3, 4, 0, INT32_MAX, INT32_MIN, 7, -8, 0, 100, 3, 5};
	for (int32_t limit : {INT32_MIN, -1, 0, 3, 50, INT32_MAX}) {
		for (int32_t n : {0, 1, 2, static_cast<int32_t>(values.size())}) {
			uint64_t count = 0, sum = 0, rest = 1000, bits = 0, parity = 0;
			for (int32_t i = 0; i < n; ++i) {
				const int32_t x = values[i];
				const auto wide = static_cast<uint64_t>(static_cast<int64_t>(x));
				count += x != 0 ? 1 : 0;
				sum += x > limit ? wide : 0;
				rest -= x < limit ? wide : 0;
				bits |= (x & 1) != 0 ? wide : 0;
				parity ^= x <= 3 ? wide : 0;
			}
			const auto expected = static_cast<int64_t>(count + sum * 3 + rest * 5 + bits * 7 + parity * 11);
			INFO("conditionalOperations limit=" << limit << " n=" << n);
			REQUIRE(on(values.data(), n, limit) == expected);
			REQUIRE(off(values.data(), n, limit) == expected);
		}
	}
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.convertedIfs") == 5);
#if defined(__aarch64__) || defined(_M_ARM64)
	// `count + 1` behind a condition is one instruction
	std::ifstream file(std::string(on.getExecutable()->getGeneratedFile("after_asmjit_assembly")));
	const std::string code((std::istreambuf_iterator<char>(file)), {});
	INFO(code);
	CHECK(code.find("csinc") != std::string::npos);
#endif
}

// The sides read memory that must not be read when the condition fails: with no flag set, `data` is no address.
val<int64_t> loadsBehindConditions(val<uint8_t*> flags, val<int64_t*> data, val<int32_t> n, val<int64_t> weight) {
	val<int64_t> sum = 0, weighted = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (flags[i] != 0) {
			sum = sum + data[i];
		}
		if (flags[i] > 1) {
			weighted = weighted + data[i] * weight;
		}
	}
	return sum * 31 + weighted;
}

TEST_CASE("AsmJit if conversion: a side that loads does not read its address when the condition fails") {
	auto on = makeAsmJitOptionEngine("asmjit.enableIfConversion", true).registerFunction(loadsBehindConditions);
	auto off = makeAsmJitOptionEngine("asmjit.enableIfConversion", false).registerFunction(loadsBehindConditions);
	constexpr int32_t count = 64;
	std::vector<uint8_t> flags(count);
	std::vector<int64_t> data(count);
	for (int32_t i = 0; i < count; ++i) {
		data[i] = (static_cast<int64_t>(i) * 0x9E3779B97F4A7C15LL) ^ (i << 7);
	}
	for (int32_t pattern = 0; pattern < 4; ++pattern) {
		for (const int64_t weight : {int64_t {0}, int64_t {-3}, INT64_MAX}) {
			uint64_t sum = 0, weighted = 0;
			for (int32_t i = 0; i < count; ++i) {
				flags[i] = static_cast<uint8_t>(pattern == 0 ? 0 : pattern == 1 ? 1 + i % 2 : (i * 7 + pattern) % 3);
				sum += flags[i] != 0 ? static_cast<uint64_t>(data[i]) : 0;
				weighted += flags[i] > 1 ? static_cast<uint64_t>(data[i]) * static_cast<uint64_t>(weight) : 0;
			}
			const auto expected = static_cast<int64_t>(sum * 31 + weighted);
			INFO("loadsBehindConditions pattern=" << pattern << " weight=" << weight);
			REQUIRE(on(flags.data(), data.data(), count, weight) == expected);
			REQUIRE(off(flags.data(), data.data(), count, weight) == expected);
			if (pattern == 0) {
				for (const uintptr_t nowhere : {uintptr_t {0}, uintptr_t {8}, ~uintptr_t {0} - 4095}) {
					REQUIRE(on(flags.data(), reinterpret_cast<int64_t*>(nowhere), count, weight) == 0);
					REQUIRE(off(flags.data(), reinterpret_cast<int64_t*>(nowhere), count, weight) == 0);
				}
			}
		}
	}
#if defined(__aarch64__) || defined(_M_ARM64)
	// (x86-64 leaves a side that loads behind its branch)
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.convertedIfs") == 2);
	REQUIRE(getCounter(on.getStatistics(), "asmjit.lowering.guardedLoads") == 2);
	REQUIRE(off.getStatistics()->find("asmjit.lowering.guardedLoads") == nullptr);
#endif
}

// ---- products by 2^k + 1 and 2^k - 1 ------------------------------------------------------------------------------

template <typename T>
val<T> productsByConstants(val<T> x) {
	val<T> r = x * T(3);
	r = r ^ (x * T(5));
	r = r + (x * T(7));
	r = r ^ (x * T(9));
	r = r + (x * T(15));
	r = r ^ (x * T(17));
	r = r + (x * T(31));
	r = r ^ (x * T(127));
	r = r + (x * T(129));
	r = r ^ (x * T(255));
	r = r + (x * T(257));
	r = r ^ (x * static_cast<T>(0x7FFFFFFFU));
	r = r + (x * static_cast<T>(0x80000001U));
	r = r ^ (x * static_cast<T>(0xFFFFFFFFU));
	r = r + (x * static_cast<T>(0x7FFFFFFFFFFFFFFFULL));
	r = r ^ (x * static_cast<T>(0x8000000000000001ULL));
	r = r + (x * static_cast<T>(0xFFFFFFFFFFFFFFFFULL));
	return r;
}

TEMPLATE_TEST_CASE("AsmJit products by 2^k + 1 and 2^k - 1", "", uint8_t, uint16_t, uint32_t, uint64_t) {
	using T = TestType;
	auto f = nautilus::testing::makeEngine("asmjit").registerFunction(productsByConstants<T>);
	const uint64_t inputs[] = {0,
	                           1,
	                           2,
	                           3,
	                           0x7F,
	                           0x80,
	                           0xFF,
	                           0x7FFF,
	                           0x8000,
	                           0xFFFF,
	                           0x7FFFFFFF,
	                           0x80000000,
	                           0xFFFFFFFF,
	                           0x12345678,
	                           0xDEADBEEF,
	                           UINT64_MAX,
	                           uint64_t {1} << 63,
	                           0x0123456789ABCDEF};
	for (const uint64_t input : inputs) {
		const T x = static_cast<T>(input);
		// (in 64 bits and cut to T: a product of two uint16_t is one of int, which overflows)
		const auto times = [x](uint64_t c) {
			return static_cast<T>(uint64_t {x} * c);
		};
		T r = times(3);
		r = static_cast<T>(r ^ times(5));
		r = static_cast<T>(r + times(7));
		r = static_cast<T>(r ^ times(9));
		r = static_cast<T>(r + times(15));
		r = static_cast<T>(r ^ times(17));
		r = static_cast<T>(r + times(31));
		r = static_cast<T>(r ^ times(127));
		r = static_cast<T>(r + times(129));
		r = static_cast<T>(r ^ times(255));
		r = static_cast<T>(r + times(257));
		r = static_cast<T>(r ^ times(0x7FFFFFFFU));
		r = static_cast<T>(r + times(0x80000001U));
		r = static_cast<T>(r ^ times(0xFFFFFFFFU));
		r = static_cast<T>(r + times(0x7FFFFFFFFFFFFFFFULL));
		r = static_cast<T>(r ^ times(0x8000000000000001ULL));
		r = static_cast<T>(r + times(0xFFFFFFFFFFFFFFFFULL));
		INFO("productsByConstants x=" << static_cast<uint64_t>(x));
		REQUIRE(f(x) == r);
	}
}

// ---- values that their load extended ------------------------------------------------------------------------------

val<int64_t> loadedNarrowValues(val<int8_t*> s8, val<uint8_t*> u8, val<int16_t*> s16, val<uint16_t*> u16,
                                val<int32_t*> index, val<int64_t*> data, val<int32_t> n) {
	val<int64_t> r = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		// compares in the order of the type: -1 is below 1 as a signed byte, and above it as an unsigned one
		if (s8[i] < s8[i + 1]) {
			r = r + 1;
		}
		if (u8[i] < u8[i + 1]) {
			r = r + 16;
		}
		if (s16[i] >= s16[i + 1]) {
			r = r + 256;
		}
		if (u16[i] >= u16[i + 1]) {
			r = r + 4096;
		}
		// extensions by zeros and by the sign
		r = r + val<int64_t>(val<uint64_t>(u8[i])) * 3 + val<int64_t>(s8[i]) * 5;
		r = r + val<int64_t>(val<uint32_t>(u16[i])) * 7 + val<int64_t>(s16[i]) * 11;
		// an index that is loaded by its sign, also a negative one
		r = r ^ data[index[i]];
	}
	return r;
}

TEST_CASE("AsmJit narrow values: what a load extended is not extended again") {
	auto f = nautilus::testing::makeEngine("asmjit").registerFunction(loadedNarrowValues);
	const std::vector<int8_t> s8 = {0, 1, -1, 127, -128, 5, -5, 100, -100, 1, 0};
	const std::vector<uint8_t> u8 = {0, 1, 255, 127, 128, 5, 251, 100, 156, 1, 0};
	const std::vector<int16_t> s16 = {0, 1, -1, 32767, -32768, 300, -300, 255, 256, -256, 0};
	const std::vector<uint16_t> u16 = {0, 1, 65535, 32767, 32768, 300, 65236, 255, 256, 65280, 0};
	const std::vector<int32_t> index = {0, -1, 1, -8, 7, 3, -3, 2, -2, 5};
	std::vector<int64_t> data(16);
	for (size_t i = 0; i < data.size(); ++i) {
		data[i] = static_cast<int64_t>(0x0101010101010101ULL * (i + 1));
	}
	const int64_t* middle = data.data() + 8;
	const auto n = static_cast<int32_t>(index.size());
	uint64_t r = 0;
	for (int32_t i = 0; i < n; ++i) {
		r += s8[i] < s8[i + 1] ? 1 : 0;
		r += u8[i] < u8[i + 1] ? 16 : 0;
		r += s16[i] >= s16[i + 1] ? 256 : 0;
		r += u16[i] >= u16[i + 1] ? 4096 : 0;
		r += uint64_t {u8[i]} * 3 + static_cast<uint64_t>(int64_t {s8[i]}) * 5;
		r += uint64_t {u16[i]} * 7 + static_cast<uint64_t>(int64_t {s16[i]}) * 11;
		r ^= static_cast<uint64_t>(middle[index[i]]);
	}
	REQUIRE(f(const_cast<int8_t*>(s8.data()), const_cast<uint8_t*>(u8.data()), const_cast<int16_t*>(s16.data()),
	          const_cast<uint16_t*>(u16.data()), const_cast<int32_t*>(index.data()), const_cast<int64_t*>(middle),
	          n) == static_cast<int64_t>(r));
}

val<double> integersToFloats(val<int32_t*> s32, val<uint32_t*> u32, val<int32_t> n) {
	val<double> sum = 0.0;
	val<float> single = 0.0F;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sum = sum + val<double>(s32[i]) + val<double>(u32[i]) * 0.5;
		single = single + val<float>(s32[i]) - val<float>(u32[i]);
	}
	return sum + val<double>(single);
}

TEST_CASE("AsmJit conversions: a 32-bit integer to a float, by its sign and without") {
	auto f = nautilus::testing::makeEngine("asmjit").registerFunction(integersToFloats);
	std::vector<int32_t> s32 = {0, 1, -1, INT32_MAX, INT32_MIN, 1 << 24, -(1 << 24) - 1, 123456789};
	std::vector<uint32_t> u32 = {0, 1, UINT32_MAX, 0x80000000U, 0x7FFFFFFFU, 1U << 24, (1U << 24) + 1, 4000000000U};
	for (int32_t n : {0, 1, 3, static_cast<int32_t>(s32.size())}) {
		double sum = 0.0;
		float single = 0.0F;
		for (int32_t i = 0; i < n; ++i) {
			sum = sum + static_cast<double>(s32[i]) + static_cast<double>(u32[i]) * 0.5;
			single = single + static_cast<float>(s32[i]) - static_cast<float>(u32[i]);
		}
		INFO("integersToFloats n=" << n);
		REQUIRE(f(s32.data(), u32.data(), n) == sum + static_cast<double>(single));
	}
}

#endif // ENABLE_TRACING
#endif // ENABLE_ASMJIT_BACKEND

} // namespace nautilus::engine
