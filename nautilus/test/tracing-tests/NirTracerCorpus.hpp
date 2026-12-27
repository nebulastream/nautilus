// Traced functions of the tests of the direct NIR tracer. What a function computes and its whole trace are tested by
// program-tests/TracerTest.cpp.
#pragma once

#include "DistinctSitesFunctions.hpp"
#include "NirTestUtil.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/function.hpp"
#include "nautilus/tracing/TracingUtil.hpp"

using namespace nautilus;
using namespace nautilus::engine;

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

// An extension operation recorded through traceExtOp. The registry is the process-wide one; the operation is
// target-restricted so that it needs no fallback.
inline uint16_t testOpcode() {
	static const uint16_t opcode = [] {
		ext::ExtOpInfo info;
		info.name = "test.fma";
		info.shape.a = ext::FieldKind::Value;
		info.shape.b = ext::FieldKind::Value;
		info.shape.c = ext::FieldKind::Value;
		info.sig.operands = 3;
		info.sig.result = nir::TypeId::I32;
		info.traits = ext::TraitPure;
		info.targets = 1;
		return ext::ExtensionRegistry::instance().registerOp(info, ext::Owner::Plugin);
	}();
	return opcode;
}

inline val<int32_t> extensionOperation(val<int32_t> a, val<int32_t> b) {
	return val<int32_t>(
	    tracing::traceExtOp(testOpcode(), static_cast<uint8_t>(nir::TypeId::I32), {a.state, b.state, a.state}));
}

} // namespace nautilus::testing::nirtracer
