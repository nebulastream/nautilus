// Untraced host state written in a traced branch: the cases of the summary for NebulaStream PR #2599, the
// ConditionalPhysicalFunction shape (flag set, then break) and other host types.
#pragma once
#include "Common.hpp"
#include <functional>
#include <nautilus/static.hpp>
#include <optional>

namespace bdt::host {
using namespace bdt;

/// summary case 1: host bool set in a traced branch, a traced operation before it is read
BDT_CASE(flagThenTracedOp) {
	bool useMul = false;
	if (a > b) {
		useMul = true;
	}
	I y = a + I(1);
	if (useMul) {
		return y * I(10);
	}
	return y + I(100);
}

/// summary case 4: the flag is read before any traced operation
BDT_CASE(flagReadFirst) {
	bool useMul = false;
	if (a > b) {
		useMul = true;
	}
	if (useMul) {
		return a * I(10);
	}
	return a + I(100);
}

template <class I>
struct Handle {
	I data;
	std::function<I(I)> op;
};

/// summary case 2: a struct with a val and a std::function, assigned on both paths, a traced operation before the call
BDT_CASE(functionThenTracedOp) {
	Handle<I> h {a, [](I v) { return v + I(100); }};
	if (a > b) {
		h = Handle<I> {a, [](I v) { return v * I(10); }};
	} else {
		h = Handle<I> {a, [](I v) { return v + I(100); }};
	}
	I arg = h.data + I(1);
	return h.op(arg);
}

/// summary case 3: the std::function is called first
BDT_CASE(functionCalledFirst) {
	Handle<I> h {a, [](I v) { return v + I(100); }};
	if (a > b) {
		h = Handle<I> {a, [](I v) { return v * I(10); }};
	} else {
		h = Handle<I> {a, [](I v) { return v + I(100); }};
	}
	return h.op(h.data);
}

/// ConditionalPhysicalFunction: flag set, then break; read right after the loop
BDT_CASE(flagBreakReadAfterLoop) {
	I result = I(0);
	bool matched = false;
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		if (a > I(static_cast<int>(i))) {
			result = I(static_cast<int>(i)) + I(10);
			matched = true;
			break;
		}
	}
	if (!matched) {
		result = b + I(100);
	}
	return result;
}

/// like flagBreakReadAfterLoop, without the break: the next iteration traces operations before the read
BDT_CASE(flagNoBreakReadAfterLoop) {
	I result = I(0);
	bool matched = false;
	for (nautilus::static_val<int> i = 0; i < 3; ++i) {
		if (a > I(static_cast<int>(i))) {
			result = I(static_cast<int>(i)) + I(10);
			matched = true;
		}
	}
	if (!matched) {
		result = b + I(100);
	}
	return result;
}

/// a host counter incremented in a traced branch
BDT_CASE(counterThenTracedOp) {
	int hits = 0;
	if (a > I(0)) {
		++hits;
	}
	if (b > I(0)) {
		hits += 2;
	}
	bump(out, 1);
	return I(hits);
}

/// std::optional<val>: the engaged flag is host state
BDT_CASE(optionalThenTracedOp) {
	std::optional<I> o;
	if (a > b) {
		o = a;
	}
	bump(out, 1);
	if (o.has_value()) {
		return *o + I(1);
	}
	return I(0);
}

/// enum mode set in both arms
enum class Mode { Add, Mul };
BDT_CASE(enumThenTracedOp) {
	Mode m = Mode::Add;
	if (a > b) {
		m = Mode::Mul;
	} else {
		m = Mode::Add;
	}
	bump(out, 1);
	return m == Mode::Mul ? a * I(10) : a + I(100);
}

/// control: a struct of vals only, assigned in a traced branch
template <class I>
struct Pair {
	I x;
	I y;
};
BDT_CASE(valStructThenTracedOp) {
	Pair<I> p {a, b};
	if (a > b) {
		p = Pair<I> {b, a};
	}
	bump(out, 1);
	return p.x - p.y;
}

/// a host flag written through a reference parameter of a helper
template <class I>
void markIfGreater(I x, I y, bool& flag) {
	if (x > y) {
		flag = true;
	}
}
BDT_CASE(flagThroughReference) {
	bool flag = false;
	markIfGreater(a, b, flag);
	bump(out, 1);
	return flag ? I(1) : I(2);
}

#define BDT_HOST_STATE_CASES(X)                                                                                                \
	X(flagThenTracedOp)                                                                                                        \
	X(flagReadFirst)                                                                                                           \
	X(functionThenTracedOp)                                                                                                    \
	X(functionCalledFirst)                                                                                                     \
	X(flagBreakReadAfterLoop)                                                                                                  \
	X(flagNoBreakReadAfterLoop)                                                                                                \
	X(counterThenTracedOp)                                                                                                     \
	X(optionalThenTracedOp)                                                                                                    \
	X(enumThenTracedOp)                                                                                                        \
	X(valStructThenTracedOp)                                                                                                   \
	X(flagThroughReference)

} // namespace bdt::host
