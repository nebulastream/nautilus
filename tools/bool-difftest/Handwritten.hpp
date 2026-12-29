// Hand-written cases: one shape each. The comment says what the case tests.
#pragma once
#include "Common.hpp"
#include <nautilus/static.hpp>

namespace bdt::hand {
using namespace bdt;

/// static && traced: the traced operand (with a side effect) is evaluated although S1 is false
BDT_CASE(staticAndTracedEffect) {
	I acc = I(0);
	if (S1 && effCmp(out, 0, a, 0)) {
		acc = acc + I(1);
	}
	return acc;
}

/// static || traced: the traced operand (with a side effect) is evaluated although S1 is true
BDT_CASE(staticOrTracedEffect) {
	I acc = I(0);
	if (S1 || effCmp(out, 0, a, 0)) {
		acc = acc + I(1);
	}
	return acc;
}

/// traced && traced with a side effect on the right
BDT_CASE(tracedAndTracedEffect) {
	I acc = I(0);
	if (a > I(0) && effCmp(out, 0, b, 0)) {
		acc = acc + I(1);
	}
	return acc;
}

/// traced || runtime call with a side effect on the right
BDT_CASE(tracedOrCallEffect) {
	I acc = I(0);
	if (a > I(0) || callCmp(out, 0, b, 0)) {
		acc = acc + I(1);
	}
	return acc;
}

/// guarded load: `a > 0 && out[a] > 0` reads out[a] only for 0 < a < 8 in C++
BDT_CASE(guardedIndex) {
	I acc = I(0);
	if constexpr (isTraced<I>) {
		if (a > I(0) && a < I(8) && out[a] > I(0)) {
			acc = I(1);
		}
	} else {
		if (a > 0 && a < 8 && out[a] > 0) {
			acc = 1;
		}
	}
	return acc;
}

/// a traced condition stored in a C++ bool, used twice; a common store between the uses
BDT_CASE(storedBoolTwice) {
	bool c = static_cast<bool>(a > b);
	if (c) {
		bump(out, 0);
	}
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// like storedBoolTwice, but the uses assign the accumulator (the paths keep different values alive)
BDT_CASE(storedBoolTwiceAcc) {
	bool c = static_cast<bool>(a > b);
	I acc = I(0);
	if (c) {
		acc = acc + I(1);
	}
	bump(out, 1);
	if (c) {
		acc = acc + I(10);
	}
	return acc;
}

/// a traced condition stored in a C++ bool, both paths of the first use end in the same store
BDT_CASE(storedBoolSameTail) {
	bool c = static_cast<bool>(a > b);
	if (c) {
		bump(out, 0);
	} else {
		bump(out, 3);
	}
	bump(out, 1);
	if (!c) {
		bump(out, 2);
	}
	return I(0);
}

/// stored C++ bool only used after a common runtime call
BDT_CASE(storedBoolAfterCall) {
	bool c = static_cast<bool>(a > b);
	callBump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// stored C++ bool, no use between the conversion and the common store
BDT_CASE(storedBoolNoUseBetween) {
	bool c = static_cast<bool>(a > b);
	bump(out, 1);
	bump(out, 4);
	if (c) {
		bump(out, 2);
	}
	return load(out, 1);
}

/// stored C++ bool feeds a static condition together with S1
BDT_CASE(storedBoolAndStatic) {
	bool c = static_cast<bool>(a > b);
	bump(out, 1);
	if (c && S1) {
		bump(out, 2);
	}
	if (S2 || c) {
		bump(out, 3);
	}
	return I(0);
}

/// stored C++ bool from a call with a side effect, used after a common store
BDT_CASE(storedBoolFromCall) {
	bool c = static_cast<bool>(callCmp(out, 0, a, 0));
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// two stored C++ bools combined later
BDT_CASE(twoStoredBools) {
	bool c1 = static_cast<bool>(a > I(0));
	bool c2 = static_cast<bool>(b > I(0));
	bump(out, 1);
	if (c1 && !c2) {
		bump(out, 2);
	}
	if (c1 != c2) {
		bump(out, 3);
	}
	return I(0);
}

/// stored C++ bool used in a traced loop
BDT_CASE(storedBoolInLoop) {
	bool c = static_cast<bool>(a > b);
	I acc = I(0);
	for (I i = I(0); i < I(3); i = i + I(1)) {
		bump(out, 1);
		if (c) {
			acc = acc + i;
		}
	}
	return acc;
}

/// traced loop exit decided through a C++ bool flag
BDT_CASE(boolFlagLoopExit) {
	bool done = false;
	I i = I(0);
	while (!done) {
		bump(out, 1);
		i = i + I(1);
		if (i > a) {
			done = true;
		}
		if (i > I(4)) {
			done = true;
		}
	}
	return i;
}

/// stored val<bool> (auto) used twice; with short-circuit bools it may become a C++ bool
BDT_CASE(storedAutoTwice) {
	auto c = a > I(0) && b > I(0);
	if (c) {
		bump(out, 0);
	}
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// stored val<bool> from a mixed static/traced expression
BDT_CASE(storedAutoMixed) {
	auto c = S1 || a > I(0);
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// val<bool> built from && with a side effect, stored as I through a ternary
BDT_CASE(ternaryOfAnd) {
	I r = (a > I(0) && effCmp(out, 0, b, 0)) ? I(1) : I(2);
	bump(out, 1);
	return r;
}

/// ternary on a traced condition with the same tail
BDT_CASE(ternarySameTail) {
	I r = (a > b) ? a : b;
	bump(out, 1);
	return r + I(1);
}

/// negation of a stored C++ bool and of a val<bool>
BDT_CASE(notStoredAndVal) {
	bool c = static_cast<bool>(!(a > b));
	auto v = !(a == b);
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	if (v) {
		bump(out, 3);
	}
	return I(0);
}

/// equality of val<bool> with a C++ bool
BDT_CASE(boolEquality) {
	I acc = I(0);
	if ((a > b) == S1) {
		acc = acc + I(1);
	}
	if ((a > I(0)) != (b > I(0))) {
		acc = acc + I(10);
	}
	return acc;
}

/// && chain of three with side effects in the middle and at the end
BDT_CASE(andChainEffects) {
	I acc = I(0);
	if (a > I(-1) && effCmp(out, 0, b, -1) && callCmp(out, 1, a, 0)) {
		acc = I(1);
	}
	return acc;
}

/// || inside && with a static operand
BDT_CASE(mixedNested) {
	I acc = I(0);
	if ((S1 || a > I(0)) && (b > I(0) || S2)) {
		acc = I(1);
	}
	bump(out, 1);
	return acc;
}

/// early return from a stored C++ bool after a common store
BDT_CASE(storedBoolEarlyReturn) {
	bool c = static_cast<bool>(a > b);
	bump(out, 1);
	if (c) {
		return I(7);
	}
	bump(out, 2);
	return I(8);
}

/// result of && returned through a C++ bool function
template <class I>
bool bothPositive(I x, I y) {
	return static_cast<bool>(x > I(0) && y > I(0));
}
BDT_CASE(boolHelperFunction) {
	bool c = bothPositive(a, b);
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// C++ bool helper with an early return
template <class I>
bool helperEarly(I x, I y) {
	if (x > I(0)) {
		return true;
	}
	return static_cast<bool>(y > I(0));
}
BDT_CASE(boolHelperEarlyReturn) {
	I acc = I(0);
	if (helperEarly(a, b)) {
		acc = I(1);
	}
	bump(out, 1);
	return acc;
}

/// fix for storedBoolTwice: keep the condition as val<bool>; each use is a traced branch of its own
BDT_CASE(storedValBoolTwice) {
	auto c = a > b; // val<bool> in the traced instantiation
	if (c) {
		bump(out, 0);
	}
	bump(out, 1);
	if (c) {
		bump(out, 2);
	}
	return I(0);
}

/// fix for storedBoolTwice: keep the decided condition in a static_val (part of the snapshot)
BDT_CASE(storedStaticValTwice) {
	nautilus::static_val<int> c = (a > b) ? 1 : 0;
	if (c == 1) {
		bump(out, 0);
	}
	bump(out, 1);
	if (c == 1) {
		bump(out, 2);
	}
	return I(0);
}

/// fix for boolFlagLoopExit: the flag is a val<bool>
BDT_CASE(valFlagLoopExit) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B done = false;
	I i = I(0);
	while (!done) {
		bump(out, 1);
		i = i + I(1);
		if (i > a) {
			done = true;
		}
		if (i > I(4)) {
			done = true;
		}
	}
	return i;
}

/// val<bool> assigned from && (a C++ bool with short-circuit bools), used in a ternary
BDT_CASE(valFromAndTernary) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B v = (a > I(0)) && (b > I(0));
	return (!v) ? a : b;
}

/// val<bool> assigned from &&, used after a common store
BDT_CASE(valFromAndLater) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B v = (a > I(0)) && (b > I(0));
	bump(out, 1);
	if (v) {
		bump(out, 2);
	}
	return I(0);
}

/// val<bool> assigned from ||, used right away
BDT_CASE(valFromOrNow) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B v = (a > I(0)) || (b > I(0));
	if (v) {
		bump(out, 2);
	}
	return I(0);
}

/// val<bool> assigned from && with a side effect on the right
BDT_CASE(valFromAndEffect) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B v = (a > I(0)) && effCmp(out, 3, b, 0);
	if (v) {
		bump(out, 2);
	}
	return I(0);
}

/// val<bool> assigned from a single comparison, used after a common store (control)
BDT_CASE(valFromCmpLater) {
	using B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;
	B v = (a > I(0));
	bump(out, 1);
	if (v) {
		bump(out, 2);
	}
	return I(0);
}

/// result of && returned as I through select-like arithmetic, no stored bool
BDT_CASE(andInConditionOnly) {
	I acc = I(0);
	if ((a > I(0)) && (b > I(0))) {
		acc = I(1);
	}
	bump(out, 1);
	return acc;
}

/// reduced from gen_val_1_30: with short-circuit bools, (x || y) is a C++ bool that is still alive while b < 0 is traced
BDT_CASE(orResultEqTraced) {
	I acc = I(0);
	if (((a < I(0)) || (a >= b)) == (b < I(0))) {
		bump(out, 4);
	}
	return acc;
}

/// operands swapped: b < 0 is traced before the || paths split
BDT_CASE(tracedEqOrResult) {
	I acc = I(0);
	if ((b < I(0)) == ((a < I(0)) || (a >= b))) {
		bump(out, 4);
	}
	return acc;
}

/// || result passed to a function together with a traced argument computed after it
template <class I>
auto sameTruth(bool x, decltype(I(0) > I(0)) y) {
	return y == x;
}
BDT_CASE(orResultAsArgument) {
	I acc = I(0);
	if constexpr (isTraced<I>) {
		bool x = static_cast<bool>((a < I(0)) || (a >= b)); // explicit C++ bool, as short-circuit bools produce implicitly
		if (sameTruth<I>(x, b < I(0))) {
			bump(out, 4);
		}
	} else {
		if (sameTruth<I>((a < 0) || (a >= b), b < 0)) {
			bump(out, 4);
		}
	}
	return acc;
}

#define BDT_HANDWRITTEN_CASES(X)                                                                                               \
	X(orResultEqTraced)                                                                                                        \
	X(tracedEqOrResult)                                                                                                        \
	X(orResultAsArgument)                                                                                                      \
	X(valFromAndTernary)                                                                                                       \
	X(valFromAndLater)                                                                                                         \
	X(valFromOrNow)                                                                                                            \
	X(valFromAndEffect)                                                                                                        \
	X(valFromCmpLater)                                                                                                         \
	X(andInConditionOnly)                                                                                                      \
	X(storedValBoolTwice)                                                                                                      \
	X(storedStaticValTwice)                                                                                                    \
	X(valFlagLoopExit)                                                                                                         \
	X(staticAndTracedEffect)                                                                                                   \
	X(staticOrTracedEffect)                                                                                                    \
	X(tracedAndTracedEffect)                                                                                                   \
	X(tracedOrCallEffect)                                                                                                      \
	X(guardedIndex)                                                                                                            \
	X(storedBoolTwice)                                                                                                         \
	X(storedBoolTwiceAcc)                                                                                                      \
	X(storedBoolSameTail)                                                                                                      \
	X(storedBoolAfterCall)                                                                                                     \
	X(storedBoolNoUseBetween)                                                                                                  \
	X(storedBoolAndStatic)                                                                                                     \
	X(storedBoolFromCall)                                                                                                      \
	X(twoStoredBools)                                                                                                          \
	X(storedBoolInLoop)                                                                                                        \
	X(boolFlagLoopExit)                                                                                                        \
	X(storedAutoTwice)                                                                                                         \
	X(storedAutoMixed)                                                                                                         \
	X(ternaryOfAnd)                                                                                                            \
	X(ternarySameTail)                                                                                                         \
	X(notStoredAndVal)                                                                                                         \
	X(boolEquality)                                                                                                            \
	X(andChainEffects)                                                                                                         \
	X(mixedNested)                                                                                                             \
	X(storedBoolEarlyReturn)                                                                                                   \
	X(boolHelperFunction)                                                                                                      \
	X(boolHelperEarlyReturn)

} // namespace bdt::hand
