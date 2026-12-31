#pragma once

// Functions whose trace the tests of the tracer look at (tracing-tests/). What they compute is tested by
// program-tests/TracerTest.cpp.

#include "nautilus/data.hpp"
#include "nautilus/function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstdint>

namespace nautilus::testing::nirtracer {

inline val<int32_t> linearSum(val<int32_t> a, val<int32_t> b) {
	return (a + b) * a - b;
}

extern "C" inline int64_t nirTracerCorpusFirst(int64_t a, int64_t b) noexcept {
	return a ^ (b + 1);
}
extern "C" inline int32_t nirTracerCorpusSecond(int32_t a) noexcept {
	return a + 1;
}

/// Runtime calls: the same function twice in a row and again after another, with other argument values, so that the
/// callee, signature and pointer entries are interned once and every later call finds them.
inline val<int64_t> runtimeCalls(val<int64_t> x) {
	val<int64_t> r = invoke(nirTracerCorpusFirst, x, val<int64_t>(1));
	r = invoke(nirTracerCorpusFirst, r, val<int64_t>(2));
	val<int32_t> small = invoke(nirTracerCorpusSecond, val<int32_t>(7));
	r = invoke(nirTracerCorpusFirst, r, val<int64_t>(small));
	val<int32_t> other = invoke(nirTracerCorpusSecond, small);
	return r + val<int64_t>(other);
}

extern "C" inline int32_t nirTracerCorpusDivideTenBy(int32_t a) noexcept {
	return a == 0 ? 0 : 10 / a;
}

/// The short-circuit guard written out: constants returned on several paths (the ones the tracer reaches again and
/// hoists) in a function whose calls have arguments.
inline val<int32_t> guardedCalls(val<int32_t> x) {
	if (x != 0) {
		if (invoke(nirTracerCorpusDivideTenBy, x) > 1) {
			return invoke(nirTracerCorpusDivideTenBy, x);
		}
	}
	return val<int32_t>(0);
}

inline int32_t nirTracerCorpusDefault = 7;

/// The same with a pointer constant, which is declared by its ptr.const and not by a var.
inline val<int32_t> guardedPointer(val<int32_t> x, val<int32_t*> values) {
	auto pick = [&]() -> val<int32_t*> {
		if (x != 0) {
			if (invoke(nirTracerCorpusDivideTenBy, x) > 1) {
				return values;
			}
		}
		return val<int32_t*>(&nirTracerCorpusDefault);
	};
	val<int32_t> value = *pick();
	return value + x;
}

inline constexpr int32_t kTable[6] = {11, 22, 33, 44, 55, 66};

inline val<int32_t> constDataFixed() {
	val<const int32_t*> table = constData(kTable);
	return table[1] + table[4];
}

inline val<int32_t> constDataLookup(val<int32_t> i) {
	val<const int32_t*> table = constData(kTable);
	return table[i];
}

} // namespace nautilus::testing::nirtracer
