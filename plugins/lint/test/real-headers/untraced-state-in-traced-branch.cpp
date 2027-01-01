// Cases of nautilus-untraced-state-in-traced-branch against the real Nautilus headers. Lines that must produce a
// warning end with `// WARN`; a variable is reported once, at its first write. Measured with tools/bool-difftest
// (branch claude/bool-semantics-difftest, run B4) at host -O0 and -O2: every reported case gave wrong compiled results
// in all backends, except optionalOnOnePath (see there); every case without a warning was correct.
#include <cstdint>
#include <functional>
#include <nautilus/control_flow.hpp>
#include <nautilus/core.hpp>
#include <nautilus/function.hpp>
#include <nautilus/region.hpp>
#include <nautilus/select.hpp>
#include <nautilus/static.hpp>
#include <optional>
#include <vector>

namespace nautilus::lint::test {

void touch(val<int64_t*> out) {
	*out = *out + val<int64_t>(1);
}

// A host bool set in a traced branch, a traced operation before it is read
val<int64_t> flagThenTracedOp(val<int64_t> a, val<int64_t> b) {
	bool useMul = false;
	if (a > b) {
		useMul = true; // WARN
	}
	val<int64_t> y = a + val<int64_t>(1);
	if (useMul) {
		return y * val<int64_t>(10);
	}
	return y + val<int64_t>(100);
}

// The flag is read before any traced operation
val<int64_t> flagReadFirst(val<int64_t> a, val<int64_t> b) {
	bool useMul = false;
	if (a > b) {
		useMul = true;
	}
	if (useMul) {
		return a * val<int64_t>(10);
	}
	return a + val<int64_t>(100);
}

struct Handle {
	val<int64_t> data;
	std::function<val<int64_t>(val<int64_t>)> op;
};

// A val and a std::function, assigned on both paths, a traced operation before the call
val<int64_t> functionThenTracedOp(val<int64_t> a, val<int64_t> b) {
	Handle h {a, [](val<int64_t> v) { return v + val<int64_t>(100); }};
	if (a > b) {
		h = Handle {a, [](val<int64_t> v) { return v * val<int64_t>(10); }}; // WARN
	} else {
		h = Handle {a, [](val<int64_t> v) { return v + val<int64_t>(100); }}; // one finding per variable
	}
	val<int64_t> arg = h.data + val<int64_t>(1);
	return h.op(arg);
}

// The std::function is called before any traced operation
val<int64_t> functionCalledFirst(val<int64_t> a, val<int64_t> b) {
	Handle h {a, [](val<int64_t> v) { return v + val<int64_t>(100); }};
	if (a > b) {
		h = Handle {a, [](val<int64_t> v) { return v * val<int64_t>(10); }};
	} else {
		h = Handle {a, [](val<int64_t> v) { return v + val<int64_t>(100); }};
	}
	return h.op(h.data);
}

// NebulaStream's ConditionalPhysicalFunction: flag set, then break; read right after the loop
val<int64_t> flagBreakReadAfterLoop(val<int64_t> a, val<int64_t> b) {
	val<int64_t> result = 0;
	bool matched = false;
	for (static_val<int> i = 0; i < 3; ++i) {
		if (a > val<int64_t>(static_cast<int>(i))) {
			result = val<int64_t>(static_cast<int>(i)) + val<int64_t>(10);
			matched = true;
			break;
		}
	}
	if (!matched) {
		result = b + val<int64_t>(100);
	}
	return result;
}

// Without the break, the next iteration traces operations before the read
val<int64_t> flagNoBreakReadAfterLoop(val<int64_t> a, val<int64_t> b) {
	val<int64_t> result = 0;
	bool matched = false;
	for (static_val<int> i = 0; i < 3; ++i) {
		if (a > val<int64_t>(static_cast<int>(i))) {
			result = val<int64_t>(static_cast<int>(i)) + val<int64_t>(10);
			matched = true; // WARN
		}
	}
	if (!matched) {
		result = b + val<int64_t>(100);
	}
	return result;
}

val<int64_t> counterThenTracedOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	int hits = 0;
	if (a > val<int64_t>(0)) {
		++hits; // WARN
	}
	if (b > val<int64_t>(0)) {
		hits += 2; // one finding per variable
	}
	touch(out);
	return val<int64_t>(hits);
}

// Correct in the measurement: assigning engages the optional with a new live val, so the snapshots of the two paths
// differ. The check cannot see live values and reports it.
val<int64_t> optionalOnOnePath(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	std::optional<val<int64_t>> o;
	if (a > b) {
		o = a; // WARN
	}
	touch(out);
	if (o.has_value()) {
		return *o + val<int64_t>(1);
	}
	return val<int64_t>(0);
}

enum class Mode { Add, Mul };
val<int64_t> enumThenTracedOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	Mode m = Mode::Add;
	if (a > b) {
		m = Mode::Mul; // WARN
	} else {
		m = Mode::Add; // one finding per variable
	}
	touch(out);
	return m == Mode::Mul ? a * val<int64_t>(10) : a + val<int64_t>(100);
}

struct Pair {
	val<int64_t> x;
	val<int64_t> y;
};

// Only traced state: a struct of vals
val<int64_t> valStructThenTracedOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	Pair p {a, b};
	if (a > b) {
		p = Pair {b, a};
	}
	touch(out);
	return p.x - p.y;
}

// The flag outlives the helper: the caller traces an operation before it reads the flag
void markIfGreater(val<int64_t> x, val<int64_t> y, bool& flag) {
	if (x > y) {
		flag = true; // WARN
	}
}
val<int64_t> flagThroughReference(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	bool flag = false;
	markIfGreater(a, b, flag);
	touch(out);
	return flag ? val<int64_t>(1) : val<int64_t>(2);
}

// Cases measured by agents (tools/bool-difftest, HostSources.hpp / HostObjects.hpp / HostControlFlow.hpp)

// int from a traced ?:, a traced operation, then read (src_ternIntOp: wrong)
val<int64_t> ternaryIntThenOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	int k = (a > b) ? 10 : 100; // WARN
	touch(out);
	return a * val<int64_t>(k);
}

// read right away (src_ternIntFirst: correct)
val<int64_t> ternaryIntReadFirst(val<int64_t> a, val<int64_t> b) {
	int k = (a > b) ? 10 : 100;
	if (k == 10) {
		return a * val<int64_t>(10);
	}
	return a + val<int64_t>(100);
}

// an explicit conversion, a traced operation, then read (src_staticCastOp: wrong)
val<int64_t> staticCastThenOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	bool c = static_cast<bool>(a > b); // WARN
	touch(out);
	return c ? a : b;
}

// a helper that returns a plain bool from a traced condition (src_helperBoolOp: wrong)
bool isPositive(val<int64_t> x) {
	return static_cast<bool>(x > val<int64_t>(0));
}
val<int64_t> helperBoolThenOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	bool positive = isPositive(a); // WARN
	touch(out);
	return positive ? a : b;
}

// a vector<int> changed on one path (obj_vecIntPush: wrong)
val<int64_t> vectorPushThenOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	std::vector<int> v;
	if (a > b) {
		v.push_back(1); // WARN
	}
	touch(out);
	return val<int64_t>(static_cast<int64_t>(v.size()));
}

// read before the traced operation and again after it (cf_readTwice: wrong)
val<int64_t> readTwice(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	bool flag = false;
	if (a > b) {
		flag = true; // WARN
	}
	val<int64_t> r = flag ? a : b;
	touch(out);
	return flag ? r : r + val<int64_t>(1);
}

// a lambda that captures the flag by reference, called after a traced operation (cf_lambdaRefCapture: wrong)
val<int64_t> lambdaRefCaptureThenOp(val<int64_t> a, val<int64_t> b, val<int64_t*> out) {
	bool flag = false;
	auto choose = [&flag](val<int64_t> x, val<int64_t> y) {
		return flag ? x : y;
	};
	if (a > b) {
		flag = true; // WARN
	}
	touch(out);
	return choose(a, b);
}

// a flag declared in the body of a traced loop, read in the same iteration (cf_tracedLoopLocalFlagReadFirst: correct)
val<int64_t> loopLocalFlagReadFirst(val<int64_t> a) {
	val<int64_t> acc = 0;
	for (val<int64_t> i = 0; i < val<int64_t>(3); i = i + val<int64_t>(1)) {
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

// The plain operand of an operation is a part of it: the paths get here with different ones and are kept apart, so each
// computes with its own (correct, measured like the explicit constructs below)
val<int64_t> plainOperand(val<int64_t> x) {
	int64_t k = 3;
	if (x > 10) {
		k = 2;
	}
	return x + k;
}
val<int64_t> plainArgument(val<int64_t> x) {
	int64_t k = 3;
	if (x > 10) {
		k = 2;
	}
	return invoke(+[](int64_t a, int64_t b) { return a * 3 + b; }, x, k);
}
void plainStored(val<int64_t> x, val<int64_t*> out) {
	int64_t k = 3;
	if (x > 10) {
		k = 2;
	}
	*out = k;
}

// the second operation with it is behind the one the paths merge at (rejected with NAUT-T007)
val<int64_t> plainOperandTwice(val<int64_t> x) {
	int64_t k = 3;
	if (x > 10) {
		k = 2; // WARN
	}
	val<int64_t> y = x + k;
	return y * k;
}

// The explicit constructs run each arm and body once. Measured with the asmjit backend and the default options of the
// tracer: what is marked compiled to a wrong result without a diagnostic (`tracing.checkPaths` reports it), and the
// rest was correct.

// a flag set in an arm (wrong)
val<int64_t> explicitIfFlag(val<int64_t> x) {
	val<int64_t> r = x;
	bool large = false;
	If(x > 5, [&] {
		large = true; // WARN
		r = r + 1;
	});
	return large ? r * 7 : r * 3;
}

// a static_val set in an arm (wrong)
val<int64_t> explicitIfStaticVal(val<int64_t> x) {
	val<int64_t> r = x;
	static_val<int> large = 0;
	If(x > 5, [&] {
		large = 1; // WARN
		r = r + 1;
	});
	return large == 1 ? r * 7 : r * 3;
}

// set in one If, read in the arm of the next (wrong)
val<int64_t> explicitTwoIfs(val<int64_t> x) {
	val<int64_t> r = x;
	int64_t k = 0;
	If(x > 10, [&] {
		k = 100; // WARN
	});
	If(x < 15, [&] { r = r + k; });
	return r;
}

// a counter in the body of a loop (wrong)
val<int64_t> explicitWhileCounter(val<int64_t> x) {
	val<int64_t> r = 0;
	int64_t k = 0;
	While([&] { return r < x; },
	      [&] {
		      ++k; // WARN
		      r = r + k;
	      });
	return r;
}

// set where the loop is left (wrong)
val<int64_t> explicitForBreak(val<int64_t> x) {
	val<int64_t> r = 0;
	bool found = false;
	For(val<int64_t>(0), val<int64_t>(20), [&](val<int64_t> i) {
		If(i == x, [&] {
			found = true; // WARN
			Break();
		});
		r = r + i;
	});
	return found ? r : r + 1000;
}

// a flag set on one path through a region (wrong)
val<int64_t> explicitRegionFlag(val<int64_t> x) {
	val<int64_t> r = x;
	bool large = false;
	region([&] {
		if (x > 5) {
			large = true; // WARN
			r = r + 1;
		}
	});
	return large ? r * 7 : r * 3;
}

// the same with a val (correct)
val<int64_t> explicitIfVal(val<int64_t> x) {
	val<int64_t> r = x;
	val<bool> large = false;
	If(x > 5, [&] {
		large = true;
		r = r + 1;
	});
	return select(large, r * 7, r * 3);
}

// plain state that stays in the arm or the iteration (correct)
val<int64_t> explicitLocalState(val<int64_t> x) {
	val<int64_t> r = x;
	int64_t k = 0;
	If(x > 5, [&] {
		k = 3;
		r = r + k;
	});
	For(val<int64_t>(0), x, [&](val<int64_t> i) {
		k = 4;
		r = r + i * k;
	});
	return r;
}

// every path runs the region and each iteration of the unrolled loop (correct)
val<int64_t> explicitEveryPathWrites(val<int64_t> x) {
	val<int64_t> r = x;
	int64_t k = 0;
	region([&] {
		r = r + 1;
		k = 5;
	});
	StaticFor(0, 3, [&](int i) { k += i; });
	return r * k;
}

} // namespace nautilus::lint::test
