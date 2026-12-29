// Other sources of host (plain C++) values derived from a traced condition: ternaries, explicit conversions,
// helpers, std::min/max/clamp, loops, optional/variant/pair, out-parameters, returned structs, callees.
// Candidate lint rule under test: "a C++ value derived from a traced condition must not live across a traced
// operation". Names end in Op (positive: a traced operation before the read) or First (control: read first).
#pragma once
#include "Common.hpp"
#include <algorithm>
#include <functional>
#include <nautilus/select.hpp>
#include <nautilus/static.hpp>
#include <optional>
#include <utility>
#include <variant>

namespace bdt::sources {
using namespace bdt;

/// a host bool from a traced comparison; explicit conversion, so it compiles with an explicit operator bool
template <class I>
bool hostBool(const I& x, const I& y) {
	return static_cast<bool>(x > y);
}

// ---------------------------------------------------------------- ternaries

/// int from a traced ternary, traced op, then used as a constant
BDT_CASE(src_ternIntOp) {
	int k = (a > b) ? 10 : 100;
	I y = a + I(1);
	return y * I(k);
}

/// int from a traced ternary, branched on at once
BDT_CASE(src_ternIntFirst) {
	int k = (a > b) ? 10 : 100;
	if (k == 10) {
		return a * I(10);
	}
	return a + I(100);
}

/// int from a traced ternary, consumed by the next traced op (a constant) at one call site
BDT_CASE(src_ternIntConst) {
	int k = (a > b) ? 10 : 100;
	return a * I(k);
}

/// int from a traced ternary, both arms give the same value
BDT_CASE(src_ternIntSameOp) {
	int k = (a > b) ? 7 : 7;
	I y = a + I(1);
	return y * I(k);
}

/// int from a traced ternary, never read after the traced op
BDT_CASE(src_ternIntUnusedOp) {
	int k = (a > b) ? 10 : 100;
	I y = a + I(1);
	return y * I(3);
}

template <class I>
I mul10(I x) {
	return x * I(10);
}
template <class I>
I add100(I x) {
	return x + I(100);
}

/// function pointer from a traced ternary, traced op, then called
BDT_CASE(src_ternFnPtrOp) {
	I (*fn)(I) = (a > b) ? &mul10<I> : &add100<I>;
	I y = a + I(1);
	return fn(y);
}

/// function pointer from a traced ternary, called at once
BDT_CASE(src_ternFnPtrFirst) {
	I (*fn)(I) = (a > b) ? &mul10<I> : &add100<I>;
	return fn(a);
}

/// std::function from a traced ternary, traced op, then called
BDT_CASE(src_ternStdFunctionOp) {
	std::function<I(I)> fn = (a > b) ? std::function<I(I)>(mul10<I>) : std::function<I(I)>(add100<I>);
	I y = a + I(1);
	return fn(y);
}

enum class Mode { Add, Mul };

/// enum from a traced ternary, traced op, then switched on
BDT_CASE(src_ternEnumOp) {
	Mode m = (a > b) ? Mode::Mul : Mode::Add;
	bump(out, 1);
	switch (m) {
	case Mode::Mul:
		return a * I(10);
	case Mode::Add:
		return a + I(100);
	}
	return I(0);
}

/// enum from a traced ternary, switched on at once
BDT_CASE(src_ternEnumFirst) {
	Mode m = (a > b) ? Mode::Mul : Mode::Add;
	switch (m) {
	case Mode::Mul:
		return a * I(10);
	case Mode::Add:
		return a + I(100);
	}
	return I(0);
}

/// control: static_val<int> from a traced ternary (static_val is in the snapshot)
BDT_CASE(src_ternStaticValOp) {
	nautilus::static_val<int> k = (a > b) ? 10 : 100;
	I y = a + I(1);
	return y * I(static_cast<int>(k));
}

/// ternary with two val lvalues: a reference chosen by a traced condition, copied at once
BDT_CASE(src_ternValRefCopy) {
	I r = (a > b) ? a : b;
	return r + I(1);
}

/// ternary with two val lvalues bound to a reference, traced op, then read
BDT_CASE(src_ternValRefHeldOp) {
	const I& r = (a > b) ? a : b;
	I y = a + I(1);
	return r * y;
}

// ---------------------------------------------------------------- explicit conversions

/// bool c = static_cast<bool>(a > b), traced op, then read
BDT_CASE(src_staticCastOp) {
	bool c = static_cast<bool>(a > b);
	I y = a + I(1);
	if (c) {
		return y * I(10);
	}
	return y + I(100);
}

/// bool c = static_cast<bool>(a > b), read at once
BDT_CASE(src_staticCastFirst) {
	bool c = static_cast<bool>(a > b);
	if (c) {
		return a * I(10);
	}
	return a + I(100);
}

/// bool c(a > b) (direct initialization), traced op, then read
BDT_CASE(src_directInitOp) {
	bool c(a > b);
	I y = a + I(1);
	if (c) {
		return y * I(10);
	}
	return y + I(100);
}

/// control: auto c = a > b keeps val<bool>, traced op, then read
BDT_CASE(src_autoValBoolOp) {
	auto c = a > b;
	I y = a + I(1);
	if (c) {
		return y * I(10);
	}
	return y + I(100);
}

/// host arithmetic on two converted conditions: the first bool is alive while the second comparison is traced
BDT_CASE(src_boolSumOp) {
	int k = static_cast<int>(static_cast<bool>(a > b));
	k += static_cast<int>(static_cast<bool>(b > I(0)));
	if (k == 2) {
		return a * I(10);
	}
	if (k == 1) {
		return a + I(100);
	}
	return a - I(1000);
}

/// host && of two converted conditions (short-circuit in C++), read at once
BDT_CASE(src_boolAndFirst) {
	bool c = static_cast<bool>(a > b) && static_cast<bool>(b > I(0));
	if (c) {
		return a * I(10);
	}
	return a + I(100);
}

// ---------------------------------------------------------------- helpers

template <class I>
bool isPos(I x) {
	return static_cast<bool>(x > I(0));
}
template <class I>
int sign(I x) {
	if (x > I(0)) {
		return 1;
	}
	return -1;
}

/// helper returns a host bool, traced op, then read
BDT_CASE(src_helperBoolOp) {
	bool p = isPos(a);
	bump(out, 1);
	return p ? b * I(10) : b + I(100);
}

/// helper returns a host bool, read at once
BDT_CASE(src_helperBoolFirst) {
	if (isPos(a)) {
		return b * I(10);
	}
	return b + I(100);
}

/// helper returns a host int from a traced if, traced op, then used as a constant
BDT_CASE(src_helperSignOp) {
	int s = sign(a);
	I y = b + I(1);
	return y * I(s);
}

/// helper returns a host int from a traced if, branched on at once
BDT_CASE(src_helperSignFirst) {
	int s = sign(a);
	if (s > 0) {
		return b * I(10);
	}
	return b + I(100);
}

/// helper sets a host int in a traced if, then traces an op itself before it returns
template <class I, class P>
int classify(I x, P out) {
	int r = 0;
	if (x > I(0)) {
		r = 1;
	}
	bump(out, 2);
	return r;
}
BDT_CASE(src_helperOpInsideOp) {
	int r = classify(a, out);
	if (r == 1) {
		return b * I(10);
	}
	return b + I(100);
}

// ---------------------------------------------------------------- std::min / max / clamp

/// std::min returns a reference chosen by a traced comparison, copied at once
BDT_CASE(src_minCopy) {
	I m = std::min(a, b);
	return m + I(1);
}

/// std::min reference held across a traced op
BDT_CASE(src_minRefHeldOp) {
	const I& m = std::min(a, b);
	I y = a + I(1);
	return m * y;
}

/// std::max into a val, then a traced op (a copy, no host value alive)
BDT_CASE(src_maxCopyOp) {
	I m = std::max(a, b);
	I y = a + I(1);
	return m * y;
}

/// std::clamp: two traced comparisons choose a reference, copied at once
BDT_CASE(src_clampCopy) {
	I lo = I(-1);
	I hi = I(1);
	I c = std::clamp(a, lo, hi);
	return c * I(10) + b;
}

/// std::clamp reference held across a traced op
BDT_CASE(src_clampRefHeldOp) {
	I lo = I(-1);
	I hi = I(1);
	const I& c = std::clamp(a, lo, hi);
	I y = b + I(1);
	return c * I(10) + y;
}

/// control: nautilus::select instead of a host-chosen reference
BDT_CASE(src_selectOp) {
	I m;
	if constexpr (isTraced<I>) {
		m = nautilus::select(a < b, a, b);
	} else {
		m = a < b ? a : b;
	}
	I y = a + I(1);
	return m * y;
}

// ---------------------------------------------------------------- comparisons in Nautilus

/// a comparison through a val<int64_t&> (out[0] == a), converted to a host bool, traced op, then read
BDT_CASE(src_derefCmpOp) {
	bool eq;
	if constexpr (isTraced<I>) {
		eq = static_cast<bool>(out[I(0)] == a);
	} else {
		eq = out[0] == a;
	}
	bump(out, 1);
	return eq ? b * I(10) : b + I(100);
}

/// the same, read at once
BDT_CASE(src_derefCmpFirst) {
	bool eq;
	if constexpr (isTraced<I>) {
		eq = static_cast<bool>(out[I(0)] == a);
	} else {
		eq = out[0] == a;
	}
	return eq ? b * I(10) : b + I(100);
}

// ---------------------------------------------------------------- loops

/// host counter of a traced loop (n = a + 2 iterations)
BDT_CASE(src_loopCountOp) {
	int iterations = 0;
	for (I i = I(0); i < a + I(2); i = i + I(1)) {
		++iterations;
	}
	bump(out, 1);
	return I(iterations);
}

/// control: val counter of a traced loop
BDT_CASE(src_loopValCount) {
	I iterations = I(0);
	for (I i = I(0); i < a + I(2); i = i + I(1)) {
		iterations = iterations + I(1);
	}
	bump(out, 1);
	return iterations;
}

/// static loop (unrolled): host index of the last match, set in a traced if, read after later iterations
BDT_CASE(src_staticLoopFoundOp) {
	int found = -1;
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		if (a == I(static_cast<int>(i))) {
			found = static_cast<int>(i);
		}
	}
	return I(found) + b;
}

/// static loop: host match flag read in the same iteration right after the traced if
BDT_CASE(src_staticLoopFoundFirst) {
	I result = b;
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		bool hit = static_cast<bool>(a == I(static_cast<int>(i)));
		if (hit) {
			result = result + I(static_cast<int>(i) * 10 + 10);
		}
	}
	return result;
}

// ---------------------------------------------------------------- optional / variant / pair

/// std::optional<I> engaged on one path, read at once
BDT_CASE(src_optionalFirst) {
	std::optional<I> o;
	if (a > b) {
		o = a;
	}
	if (o.has_value()) {
		return *o + I(1);
	}
	return I(0);
}

/// std::optional<I> from a ternary, traced op, then read
BDT_CASE(src_optionalTernOp) {
	std::optional<I> o = (a > b) ? std::optional<I>(a * I(3)) : std::optional<I>();
	I y = b + I(1);
	if (o) {
		return *o + y;
	}
	return y;
}

/// std::variant emplaced per path, traced op, then visited
BDT_CASE(src_variantOp) {
	std::variant<I, int> v;
	if (a > b) {
		v.template emplace<0>(a * I(3));
	} else {
		v.template emplace<1>(5);
	}
	bump(out, 1);
	if (v.index() == 0) {
		return std::get<0>(v) + I(1);
	}
	return I(std::get<1>(v)) + b;
}

/// std::variant emplaced per path, visited at once
BDT_CASE(src_variantFirst) {
	std::variant<I, int> v;
	if (a > b) {
		v.template emplace<0>(a * I(3));
	} else {
		v.template emplace<1>(5);
	}
	if (v.index() == 0) {
		return std::get<0>(v) + I(1);
	}
	return I(std::get<1>(v)) + b;
}

template <class I>
std::pair<bool, I> tryDouble(I x) {
	if (x > I(0)) {
		return {true, x * I(2)};
	}
	return {false, I(0)};
}

/// std::pair<bool, I> returned from a helper, traced op, then read
BDT_CASE(src_pairReturnOp) {
	auto [ok, v] = tryDouble(a);
	I y = v + I(1);
	return ok ? y : y + I(100);
}

/// std::pair<bool, I> returned from a helper, read at once
BDT_CASE(src_pairReturnFirst) {
	auto [ok, v] = tryDouble(a);
	if (ok) {
		return v + I(1);
	}
	return v + I(100);
}

// ---------------------------------------------------------------- out-params, returned structs

template <class I>
void checkPos(I x, bool& result) {
	result = static_cast<bool>(x > I(0));
}

/// bool out-parameter assigned from a converted comparison, traced op, then read
BDT_CASE(src_outParamOp) {
	bool pos = false;
	checkPos(a, pos);
	bump(out, 1);
	return pos ? b * I(10) : b + I(100);
}

/// bool out-parameter, read at once
BDT_CASE(src_outParamFirst) {
	bool pos = false;
	checkPos(a, pos);
	return pos ? b * I(10) : b + I(100);
}

template <class I>
struct Result {
	bool ok;
	I value;
};
template <class I>
Result<I> parse(I x) {
	if (x > I(0)) {
		return Result<I> {true, x + I(5)};
	}
	return Result<I> {false, x - I(5)};
}

/// returned struct {bool ok; I value}, traced op, then ok read
BDT_CASE(src_structReturnOp) {
	Result<I> r = parse(a);
	bump(out, 1);
	return r.ok ? r.value * I(10) : r.value + I(100);
}

/// returned struct, ok read at once
BDT_CASE(src_structReturnFirst) {
	Result<I> r = parse(a);
	if (r.ok) {
		return r.value * I(10);
	}
	return r.value + I(100);
}

// ---------------------------------------------------------------- callees

template <class I, class P>
I applyAfterOp(bool mul, I x, P out) {
	bump(out, 3);
	if (mul) {
		return x * I(10);
	}
	return x + I(100);
}
template <class I>
I applyAtOnce(bool mul, I x) {
	if (mul) {
		return x * I(10);
	}
	return x + I(100);
}

/// host bool passed to a callee that traces an op before it branches on it
BDT_CASE(src_calleeOpFirstOp) {
	bool c = static_cast<bool>(a > b);
	return applyAfterOp(c, a, out);
}

/// host bool passed to a callee that branches on it at once
BDT_CASE(src_calleeBranchFirst) {
	bool c = static_cast<bool>(a > b);
	return applyAtOnce(c, a);
}

// ---------------------------------------------------------------- live vals in the snapshot

/// host bool set together with a val that lives only on the true path, traced op, then read
BDT_CASE(src_liveValDiffersOp) {
	bool c = false;
	std::optional<I> keep;
	if (a > b) {
		c = true;
		keep.emplace(a * I(3));
	}
	I y = a + I(1);
	if (c) {
		return y + *keep;
	}
	return y;
}

/// host bool alive across a traced op that is at a different call site on each path
BDT_CASE(src_diffSiteOp) {
	bool c = static_cast<bool>(a > b);
	I y = c ? a + I(1) : a + I(2);
	if (c) {
		return y * I(10);
	}
	return y + I(100);
}

/// std::clamp without the libstdc++ assertion (!(hi < lo)), copied at once
template <class T>
const T& clampNoAssert(const T& v, const T& lo, const T& hi) {
	return (v < lo) ? lo : (hi < v) ? hi : v;
}
BDT_CASE(src_clampLocalCopy) {
	I lo = I(-1);
	I hi = I(1);
	I c = clampNoAssert(a, lo, hi);
	return c * I(10) + b;
}

/// the same, reference held across a traced op
BDT_CASE(src_clampLocalRefHeldOp) {
	I lo = I(-1);
	I hi = I(1);
	const I& c = clampNoAssert(a, lo, hi);
	I y = b + I(1);
	return c * I(10) + y;
}

/// like src_liveValDiffersOp, but the val exists on both paths and is only assigned on the true path
BDT_CASE(src_liveValAssignOp) {
	bool c = false;
	I keep = a;
	if (a > b) {
		c = true;
		keep = a * I(3);
	}
	I y = a + I(1);
	if (c) {
		return y + keep;
	}
	return y;
}

template <class I>
std::pair<bool, I> tagSame(I x) {
	if (x > I(0)) {
		return {true, x};
	}
	return {false, x};
}

/// std::pair<bool, I> whose val is a copy of the argument on both paths, traced op, then read
BDT_CASE(src_pairSameValOp) {
	auto [ok, v] = tagSame(a);
	I y = v + I(1);
	return ok ? y : y + I(100);
}

/// struct {bool ok; I value}: only ok changes in a traced if, traced op, then read
BDT_CASE(src_structFlagOnlyOp) {
	Result<I> r {false, a};
	if (a > I(0)) {
		r.ok = true;
	}
	bump(out, 1);
	return r.ok ? r.value * I(10) : r.value + I(100);
}

#define BDT_HOST_SOURCES_CASES(X)                                                                                              \
	X(src_ternIntOp)                                                                                                           \
	X(src_ternIntFirst)                                                                                                        \
	X(src_ternIntConst)                                                                                                        \
	X(src_ternIntSameOp)                                                                                                       \
	X(src_ternIntUnusedOp)                                                                                                     \
	X(src_ternFnPtrOp)                                                                                                         \
	X(src_ternFnPtrFirst)                                                                                                      \
	X(src_ternStdFunctionOp)                                                                                                   \
	X(src_ternEnumOp)                                                                                                          \
	X(src_ternEnumFirst)                                                                                                       \
	X(src_ternStaticValOp)                                                                                                     \
	X(src_ternValRefCopy)                                                                                                      \
	X(src_ternValRefHeldOp)                                                                                                    \
	X(src_staticCastOp)                                                                                                        \
	X(src_staticCastFirst)                                                                                                     \
	X(src_directInitOp)                                                                                                        \
	X(src_autoValBoolOp)                                                                                                       \
	X(src_boolSumOp)                                                                                                           \
	X(src_boolAndFirst)                                                                                                        \
	X(src_helperBoolOp)                                                                                                        \
	X(src_helperBoolFirst)                                                                                                     \
	X(src_helperSignOp)                                                                                                        \
	X(src_helperSignFirst)                                                                                                     \
	X(src_helperOpInsideOp)                                                                                                    \
	X(src_minCopy)                                                                                                             \
	X(src_minRefHeldOp)                                                                                                        \
	X(src_maxCopyOp)                                                                                                           \
	X(src_clampCopy)                                                                                                           \
	X(src_clampRefHeldOp)                                                                                                      \
	X(src_selectOp)                                                                                                            \
	X(src_derefCmpOp)                                                                                                          \
	X(src_derefCmpFirst)                                                                                                       \
	X(src_loopCountOp)                                                                                                         \
	X(src_loopValCount)                                                                                                        \
	X(src_staticLoopFoundOp)                                                                                                   \
	X(src_staticLoopFoundFirst)                                                                                                \
	X(src_optionalFirst)                                                                                                       \
	X(src_optionalTernOp)                                                                                                      \
	X(src_variantOp)                                                                                                           \
	X(src_variantFirst)                                                                                                        \
	X(src_pairReturnOp)                                                                                                        \
	X(src_pairReturnFirst)                                                                                                     \
	X(src_outParamOp)                                                                                                          \
	X(src_outParamFirst)                                                                                                       \
	X(src_structReturnOp)                                                                                                      \
	X(src_structReturnFirst)                                                                                                   \
	X(src_calleeOpFirstOp)                                                                                                     \
	X(src_calleeBranchFirst)                                                                                                   \
	X(src_liveValDiffersOp)                                                                                                    \
	X(src_diffSiteOp)                                                                                                          \
	X(src_clampLocalCopy)                                                                                                      \
	X(src_clampLocalRefHeldOp)                                                                                                 \
	X(src_liveValAssignOp)                                                                                                     \
	X(src_pairSameValOp)                                                                                                       \
	X(src_structFlagOnlyOp)

} // namespace bdt::sources
