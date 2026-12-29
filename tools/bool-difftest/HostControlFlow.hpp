// Untraced host state derived from a traced condition, in many control-flow shapes. Tests the lint rule
// "C++ state derived from a traced condition must not live across a traced operation".
// Each comment ends with the rule's prediction: [rule: bug] or [rule: ok].
#pragma once
#include "Common.hpp"
#include <array>
#include <nautilus/static.hpp>
#include <optional>

namespace bdt::controlflow {
using namespace bdt;

// ---- nested ifs, else-if chains, arms ----

/// write in the inner arm of a nested traced if, traced op after the outer if, then read [rule: bug]
BDT_CASE(cf_nestedInnerWriteReadAfterOuter) {
	bool flag = false;
	if (a > b) {
		if (a > I(0)) {
			flag = true;
		}
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

/// write in the inner arm, read right after the inner if, inside the outer arm [rule: ok]
BDT_CASE(cf_nestedInnerWriteReadAfterInner) {
	bool flag = false;
	I r = b;
	if (a > b) {
		if (a > I(0)) {
			flag = true;
		}
		if (flag) {
			r = a * I(10);
		}
	}
	return r + I(1);
}

/// write in the outer arm, a nested traced if (with a traced op) inside the arm, then read in the arm [rule: bug]
BDT_CASE(cf_outerWriteInnerIfReadInArm) {
	bool flag = false;
	if (a > b) {
		flag = true;
		if (b > I(0)) {
			bump(out, 1);
		}
		if (flag) {
			return a * I(10);
		}
	}
	return a + I(100);
}

enum class Mode { A, B, C };

/// else-if chain assigns an enum in each arm, traced op, then read [rule: bug]
BDT_CASE(cf_elseIfEnumThenOp) {
	Mode m = Mode::A;
	if (a > b) {
		m = Mode::A;
	} else if (a < b) {
		m = Mode::B;
	} else {
		m = Mode::C;
	}
	bump(out, 1);
	return m == Mode::A ? a * I(10) : (m == Mode::B ? a + I(100) : a - I(7));
}

/// else-if chain, read right after the chain [rule: ok]
BDT_CASE(cf_elseIfEnumReadFirst) {
	Mode m = Mode::A;
	if (a > b) {
		m = Mode::A;
	} else if (a < b) {
		m = Mode::B;
	} else {
		m = Mode::C;
	}
	return m == Mode::A ? a * I(10) : (m == Mode::B ? a + I(100) : a - I(7));
}

/// flag set only in the else arm [rule: bug]
BDT_CASE(cf_writeInElseArm) {
	bool flag = false;
	if (a > b) {
		bump(out, 1); // only a traced op in the then arm
	} else {
		flag = true;
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

/// write, then return in the same arm: the state does not reach the merge [rule: ok]
BDT_CASE(cf_earlyReturnAfterWrite) {
	bool flag = false;
	if (a > b) {
		flag = true;
		return a * I(10);
	}
	I y = a + I(1);
	return flag ? y * I(3) : y + I(100);
}

/// write, traced op, read, all inside the arm [rule: bug]
BDT_CASE(cf_tracedOpInArmReadInArm) {
	bool flag = false;
	if (a > b) {
		flag = true;
		I t = a + I(1);
		return flag ? t * I(10) : t;
	}
	return a + I(100);
}

/// write, traced op inside the arm, read after the if [rule: bug]
BDT_CASE(cf_tracedOpInArmThenReadAfter) {
	bool flag = false;
	if (a > b) {
		flag = true;
		bump(out, 1);
	}
	return flag ? a * I(10) : a + I(100);
}

/// traced op first, then the write, at the end of the arm; read after a traced op [rule: bug]
BDT_CASE(cf_writeAfterOpInArm) {
	bool flag = false;
	if (a > b) {
		bump(out, 1);
		flag = true;
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

// ---- goto ----

/// write, goto over a traced op, traced op, read [rule: bug]
BDT_CASE(cf_gotoOverOp) {
	bool flag = false;
	if (a > b) {
		flag = true;
		goto done;
	}
	bump(out, 2);
done:
	bump(out, 3);
	return flag ? a * I(10) : a + I(100);
}

/// write, goto straight to the read [rule: ok]
BDT_CASE(cf_gotoReadFirst) {
	bool flag = false;
	if (a > b) {
		flag = true;
		goto done;
	}
	bump(out, 2);
done:
	if (flag) {
		return a * I(10);
	}
	return a + I(100);
}

// ---- loops ----

/// static_val loop: write, continue; the next iteration's traced ops come before the read after the loop [rule: bug]
BDT_CASE(cf_continueAfterWrite) {
	bool flag = false;
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		if (a > I(static_cast<int>(i))) {
			flag = true;
			continue;
		}
		bump(out, 1);
	}
	return flag ? a * I(10) : a + I(100);
}

/// static_val loop: a flag local to the body, read right after the traced if [rule: ok]
BDT_CASE(cf_staticLoopLocalFlagReadFirst) {
	I acc = I(0);
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		bool hit = false;
		if (a > I(static_cast<int>(i))) {
			hit = true;
		}
		if (hit) {
			acc = acc + I(static_cast<int>(i) + 1);
		}
	}
	return acc;
}

/// static_val loop, the flag in the loop condition (read first); read again after the loop [rule: ok]
BDT_CASE(cf_staticLoopFlagInCondition) {
	bool found = false;
	for (nautilus::static_val<int> i = 0; i < 3 && !found; ++i) {
		if (a > I(static_cast<int>(i))) {
			found = true;
		}
	}
	return found ? a * I(10) : a + I(100);
}

/// traced loop: flag set in the body, read after the loop [rule: bug]
BDT_CASE(cf_tracedLoopFlag) {
	bool seen = false;
	for (I i = I(0); i < I(3); i = i + I(1)) {
		if (i == a) {
			seen = true;
		}
	}
	return seen ? a * I(10) : a + I(100);
}

/// traced loop: flag local to the body, read right after the traced if [rule: ok]
BDT_CASE(cf_tracedLoopLocalFlagReadFirst) {
	I acc = I(0);
	for (I i = I(0); i < I(3); i = i + I(1)) {
		bool hit = false;
		if (i < a) {
			hit = true;
		}
		if (hit) {
			acc = acc + i;
		}
	}
	return acc;
}

/// traced loop: host counter incremented in a traced branch [rule: bug]
BDT_CASE(cf_tracedLoopCounter) {
	int n = 0;
	for (I i = I(0); i < I(3); i = i + I(1)) {
		if (a > i) {
			++n;
		}
	}
	return I(n);
}

/// do-while with a traced condition, flag set in the body [rule: bug]
BDT_CASE(cf_doWhileFlag) {
	bool any = false;
	I i = I(0);
	do {
		if (i == b) {
			any = true;
		}
		i = i + I(1);
	} while (i < I(3));
	return any ? a * I(10) : a + I(100);
}

/// static_iterable over a std::array, flag without break, read after the loop [rule: bug]
BDT_CASE(cf_staticIterableNoBreak) {
	std::array<int, 3> ks {-1, 0, 1};
	bool flag = false;
	for (auto& k : nautilus::static_iterable(ks)) {
		if (a > I(k)) {
			flag = true;
		}
	}
	return flag ? a * I(10) : a + I(100);
}

/// static_iterable, flag then break, read right after the loop [rule: ok]
BDT_CASE(cf_staticIterableBreak) {
	std::array<int, 3> ks {1, 0, -1};
	bool flag = false;
	I r = I(0);
	for (auto& k : nautilus::static_iterable(ks)) {
		if (a > I(k)) {
			r = I(k) + I(10);
			flag = true;
			break;
		}
	}
	if (!flag) {
		r = b + I(100);
	}
	return r;
}

/// C++ while loop on the flag, a traced op in the body; the flag is read by the loop condition [rule: ok]
BDT_CASE(cf_hostWhileDone) {
	bool done = false;
	I acc = I(0);
	while (!done) {
		acc = acc + I(1);
		if (acc > a) {
			done = true;
		}
	}
	return acc;
}

/// C++ while loop on the flag and a host guard, no traced op but the compare [rule: ok]
BDT_CASE(cf_hostWhileGuard) {
	bool done = false;
	int guard = 0;
	while (!done && guard < 4) {
		++guard;
		if (a < I(guard - 2)) {
			done = true;
		}
	}
	return I(guard);
}

// ---- read in the same expression as a traced op ----

/// ternary: the flag is the condition, read before the traced op of the arm [rule: ok]
BDT_CASE(cf_ternaryReadFirst) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	return flag ? a + I(1) : b;
}

/// the flag selects a constant operand of a traced op [rule: ok]
BDT_CASE(cf_flagInConstantOperand) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	I r = a + I(flag ? 1 : 2);
	return r;
}

/// traced op and flag read in one expression, operands unsequenced: (a + 1) * I(flag ? 10 : 1) [rule: depends on order]
BDT_CASE(cf_opAndFlagSameExpr) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	return (a + I(1)) * I(flag ? 10 : 1);
}

/// cmp || flag right after the if: the traced compare is evaluated first [rule: bug]
BDT_CASE(cf_cmpOrFlag) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	if ((a > I(0)) || flag) {
		return a * I(10);
	}
	return a + I(100);
}

/// flag && cmp after a traced op [rule: bug]
BDT_CASE(cf_flagAndCmpAfterOp) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	bump(out, 1);
	if (flag && (a > I(0))) {
		return a * I(10);
	}
	return a + I(100);
}

/// flag && cmp right after the if: the flag is evaluated first [rule: ok]
BDT_CASE(cf_flagAndCmpReadFirst) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	if (flag && (a > I(0))) {
		return a * I(10);
	}
	return a + I(100);
}

// ---- what counts as a traced op ----

/// only a constant (traceConstant) between the write and the read [rule: bug if constants count]
BDT_CASE(cf_constantBetween) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	I k = I(7);
	return flag ? a * k : a + k;
}

/// only a val copy (traceCopy) between the write and the read [rule: bug if copies count]
BDT_CASE(cf_valCopyBetween) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	I c = a;
	return flag ? c * I(10) : c + I(100);
}

/// read first, then a traced op, then read again [rule as stated ("a read first is fine"): ok]
BDT_CASE(cf_readTwice) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	if (flag) {
		bump(out, 1);
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

// ---- callees, lambdas, classes ----

template <class I>
I addThenPick(I x, bool flag) {
	I y = x + I(1);
	return flag ? y * I(10) : y + I(100);
}
template <class I>
I pickThenAdd(I x, bool flag) {
	if (flag) {
		return x * I(10);
	}
	return x + I(100);
}

/// flag passed by value to a callee that traces an op before it reads [rule: bug]
BDT_CASE(cf_calleeReadsAfterOp) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	return addThenPick(a, flag);
}

/// flag passed by value to a callee that reads it first [rule: ok]
BDT_CASE(cf_calleeReadsFirst) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	return pickThenAdd(a, flag);
}

/// flag captured by copy in a lambda, traced op, lambda called [rule: bug]
BDT_CASE(cf_lambdaCopyCapture) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	auto f = [flag](I x) { return flag ? x * I(10) : x + I(100); };
	I y = a + I(1);
	return f(y);
}

/// lambda captures the flag by reference before the if, traced op, lambda called [rule: bug]
BDT_CASE(cf_lambdaRefCapture) {
	bool flag = false;
	auto f = [&flag](I x) { return flag ? x * I(10) : x + I(100); };
	if (a > b) {
		flag = true;
	}
	I y = a + I(1);
	return f(y);
}

/// lambda by reference, called right after the if [rule: ok]
BDT_CASE(cf_lambdaCalledFirst) {
	bool flag = false;
	auto f = [&flag](I x) { return flag ? x * I(10) : x + I(100); };
	if (a > b) {
		flag = true;
	}
	return f(a);
}

template <class I>
struct Res {
	I v;
	bool hit;
};
template <class I>
Res<I> classify(I x, I y) {
	Res<I> r {x, false};
	if (x > y) {
		r.hit = true;
	}
	return r;
}

/// helper with a traced branch returns a struct with a host flag; caller traces an op, then reads [rule: bug]
BDT_CASE(cf_helperReturnsStructThenOp) {
	Res<I> r = classify(a, b);
	I y = r.v + I(1);
	return r.hit ? y * I(10) : y + I(100);
}

/// same, the caller reads the flag first [rule: ok]
BDT_CASE(cf_helperReturnsStructReadFirst) {
	Res<I> r = classify(a, b);
	if (r.hit) {
		return r.v * I(10);
	}
	return r.v + I(100);
}

template <class I>
struct Marker {
	bool hit = false;
	void mark(I x, I y) {
		if (x > y) {
			hit = true;
		}
	}
	I finishAfterOp(I v) {
		I y = v + I(1);
		return hit ? y * I(10) : y + I(100);
	}
	I finishFirst(I v) {
		if (hit) {
			return v * I(10);
		}
		return v + I(100);
	}
};

/// member of this written in one method, read in another after a traced op [rule: bug]
BDT_CASE(cf_memberThenOp) {
	Marker<I> m;
	m.mark(a, b);
	return m.finishAfterOp(a);
}

/// member of this written in one method, read first in another [rule: ok]
BDT_CASE(cf_memberReadFirst) {
	Marker<I> m;
	m.mark(a, b);
	return m.finishFirst(a);
}

template <class I>
void markIfGreater(I x, I y, bool& flag) {
	if (x > y) {
		flag = true;
	}
}

/// flag written through a bool& parameter, caller reads right after the call [rule: ok]
BDT_CASE(cf_refParamReadFirst) {
	bool flag = false;
	markIfGreater(a, b, flag);
	if (flag) {
		return a * I(10);
	}
	return a + I(100);
}

// ---- overwrites, both arms, switch, data flow ----

/// overwritten on all paths before the traced op [rule: ok]
BDT_CASE(cf_overwriteAllPaths) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	flag = S1;
	bump(out, 1);
	return flag ? a * I(10) : a + I(100);
}

/// both arms write the same value [rule: bug, unless the lint sees the value is the same]
BDT_CASE(cf_sameValueBothArms) {
	bool flag = false;
	if (a > b) {
		flag = true;
	} else {
		flag = true;
	}
	bump(out, 1);
	return flag ? a * I(10) : a + I(100);
}

/// both arms write different ints, traced op, int used as a constant [rule: bug]
BDT_CASE(cf_differentIntsBothArms) {
	int k = 0;
	if (a > b) {
		k = 3;
	} else {
		k = 5;
	}
	bump(out, 1);
	return a * I(k);
}

/// switch on a host int derived from traced conditions, after a traced op [rule: bug]
BDT_CASE(cf_switchThenOp) {
	int mode = 0;
	if (a > b) {
		mode = 1;
	} else if (a == b) {
		mode = 2;
	}
	bump(out, 1);
	switch (mode) {
	case 1:
		return a * I(10);
	case 2:
		return a + I(100);
	default:
		return a - I(7);
	}
}

/// switch right after the chain [rule: ok]
BDT_CASE(cf_switchReadFirst) {
	int mode = 0;
	if (a > b) {
		mode = 1;
	} else if (a == b) {
		mode = 2;
	}
	switch (mode) {
	case 1:
		return a * I(10);
	case 2:
		return a + I(100);
	default:
		return a - I(7);
	}
}

/// flag copied to another host variable, the original overwritten, traced op, copy read [rule: bug]
BDT_CASE(cf_copiedFlagThenOp) {
	bool flag = false;
	if (a > b) {
		flag = true;
	}
	bool f2 = flag;
	flag = false;
	bump(out, 1);
	return f2 ? a * I(10) : a + I(100);
}

/// flag from static_cast<bool>(cmp) (no if), traced op, read [rule: bug]
BDT_CASE(cf_castFlagThenOp) {
	bool flag = static_cast<bool>(a > b);
	bump(out, 1);
	return flag ? a * I(10) : a + I(100);
}

/// control: flag set unconditionally before a traced if, traced op, read [rule: ok (not derived)]
BDT_CASE(cf_unconditionalFlag) {
	bool flag = S1;
	if (a > b) {
		bump(out, 1);
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

// ---- snapshot differs between the paths ----

/// a val that is alive only on the write path (std::optional) until after the read [rule: bug]
BDT_CASE(cf_liveValInArm) {
	bool flag = false;
	std::optional<I> keep;
	if (a > b) {
		flag = true;
		keep.emplace(b);
	}
	I y = a + I(1);
	I r = flag ? y * I(10) : y + I(100);
	return r;
}

/// a static_val written together with the flag in the arm [rule: bug]
BDT_CASE(cf_flagWithStaticVal) {
	bool flag = false;
	nautilus::static_val<int> tag = 0;
	if (a > b) {
		flag = true;
		tag = 1;
	}
	I y = a + I(1);
	return flag ? y * I(10) : y + I(100);
}

#define BDT_HOST_CONTROLFLOW_CASES(X)                                                                                          \
	X(cf_nestedInnerWriteReadAfterOuter)                                                                                       \
	X(cf_nestedInnerWriteReadAfterInner)                                                                                       \
	X(cf_outerWriteInnerIfReadInArm)                                                                                           \
	X(cf_elseIfEnumThenOp)                                                                                                     \
	X(cf_elseIfEnumReadFirst)                                                                                                  \
	X(cf_writeInElseArm)                                                                                                       \
	X(cf_earlyReturnAfterWrite)                                                                                                \
	X(cf_tracedOpInArmReadInArm)                                                                                               \
	X(cf_tracedOpInArmThenReadAfter)                                                                                           \
	X(cf_writeAfterOpInArm)                                                                                                    \
	X(cf_gotoOverOp)                                                                                                           \
	X(cf_gotoReadFirst)                                                                                                        \
	X(cf_continueAfterWrite)                                                                                                   \
	X(cf_staticLoopLocalFlagReadFirst)                                                                                         \
	X(cf_staticLoopFlagInCondition)                                                                                            \
	X(cf_tracedLoopFlag)                                                                                                       \
	X(cf_tracedLoopLocalFlagReadFirst)                                                                                         \
	X(cf_tracedLoopCounter)                                                                                                    \
	X(cf_doWhileFlag)                                                                                                          \
	X(cf_staticIterableNoBreak)                                                                                                \
	X(cf_staticIterableBreak)                                                                                                  \
	X(cf_hostWhileDone)                                                                                                        \
	X(cf_hostWhileGuard)                                                                                                       \
	X(cf_ternaryReadFirst)                                                                                                     \
	X(cf_flagInConstantOperand)                                                                                                \
	X(cf_opAndFlagSameExpr)                                                                                                    \
	X(cf_cmpOrFlag)                                                                                                            \
	X(cf_flagAndCmpAfterOp)                                                                                                    \
	X(cf_flagAndCmpReadFirst)                                                                                                  \
	X(cf_constantBetween)                                                                                                      \
	X(cf_valCopyBetween)                                                                                                       \
	X(cf_readTwice)                                                                                                            \
	X(cf_calleeReadsAfterOp)                                                                                                   \
	X(cf_calleeReadsFirst)                                                                                                     \
	X(cf_lambdaCopyCapture)                                                                                                    \
	X(cf_lambdaRefCapture)                                                                                                     \
	X(cf_lambdaCalledFirst)                                                                                                    \
	X(cf_helperReturnsStructThenOp)                                                                                            \
	X(cf_helperReturnsStructReadFirst)                                                                                         \
	X(cf_memberThenOp)                                                                                                         \
	X(cf_memberReadFirst)                                                                                                      \
	X(cf_refParamReadFirst)                                                                                                    \
	X(cf_overwriteAllPaths)                                                                                                    \
	X(cf_sameValueBothArms)                                                                                                    \
	X(cf_differentIntsBothArms)                                                                                                \
	X(cf_switchThenOp)                                                                                                         \
	X(cf_switchReadFirst)                                                                                                      \
	X(cf_copiedFlagThenOp)                                                                                                     \
	X(cf_castFlagThenOp)                                                                                                       \
	X(cf_unconditionalFlag)                                                                                                    \
	X(cf_liveValInArm)                                                                                                         \
	X(cf_flagWithStaticVal)

} // namespace bdt::controlflow
