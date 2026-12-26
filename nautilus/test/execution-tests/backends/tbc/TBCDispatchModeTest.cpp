#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>

// The tbc interpreter offers three dispatch skins selected via the
// "tbc.dispatch" option: "tailcall" (musttail threading, Clang), "goto"
// (computed goto, GCC/Clang) and "switch" (portable). "auto" — the default —
// picks the strongest one the build supports, and unavailable requests
// silently degrade. forEachBackend only exercises the default, so this test
// pins that every skin produces results identical to the switch skin across a
// range of inputs and opcode families.
#ifdef ENABLE_TBC_BACKEND

namespace nautilus::engine {

namespace {

val<int64_t> tbcArith(val<int64_t> a, val<int64_t> b) {
	return (a + b) * (a - b) + (a * b) - (b + 7);
}

val<int64_t> tbcFib(val<int64_t> n) {
	val<int64_t> a = 0;
	val<int64_t> b = 1;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> t = a + b;
		a = b;
		b = t;
	}
	return a;
}

val<int64_t> tbcSumSquares(val<int32_t> n) {
	val<int64_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i++) {
		val<int64_t> v = i;
		sum += v * v;
	}
	return sum;
}

val<int64_t> tbcBranchy(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 10) {
		r = x * 2;
	} else if (x < -5) {
		r = x - 100;
	} else {
		r = x + 1;
	}
	return r;
}

val<int32_t> tbcCasts(val<int64_t> x) {
	val<int32_t> a = static_cast<val<int32_t>>(x);
	val<float> f = static_cast<val<float>>(a);
	val<double> d = static_cast<val<double>>(f);
	val<int64_t> back = static_cast<val<int64_t>>(d);
	return static_cast<val<int32_t>>(back + a);
}

val<int64_t> tbcModBit(val<int64_t> a, val<int64_t> b) {
	val<int64_t> m = a % (b + 1);
	return m + (a & b) + (a | b) + (a ^ b);
}

engine::NautilusEngine tbcEngine(const std::string& dispatch) {
	engine::Options options;
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", std::string("interp")); // stitched code does not dispatch
	options.setOption("tbc.dispatch", dispatch);
	return engine::NautilusEngine(options);
}

} // namespace

TEST_CASE("TBC dispatch modes produce identical results") {
	auto reference = tbcEngine("switch");
	for (const std::string dispatch : {"goto", "tailcall", "auto"}) {
		DYNAMIC_SECTION(dispatch) {
			auto alt = tbcEngine(dispatch);

			auto cArith = reference.registerFunction(tbcArith);
			auto aArith = alt.registerFunction(tbcArith);
			auto cFib = reference.registerFunction(tbcFib);
			auto aFib = alt.registerFunction(tbcFib);
			auto cSum = reference.registerFunction(tbcSumSquares);
			auto aSum = alt.registerFunction(tbcSumSquares);
			auto cBranch = reference.registerFunction(tbcBranchy);
			auto aBranch = alt.registerFunction(tbcBranchy);
			auto cCast = reference.registerFunction(tbcCasts);
			auto aCast = alt.registerFunction(tbcCasts);
			auto cMod = reference.registerFunction(tbcModBit);
			auto aMod = alt.registerFunction(tbcModBit);

			for (int64_t a = -20; a <= 20; a += 3) {
				REQUIRE(aFib(a) == cFib(a));
				REQUIRE(aBranch(a) == cBranch(a));
				REQUIRE(aCast(a * 1000003) == cCast(a * 1000003));
				for (int64_t b = -20; b <= 20; b += 5) {
					REQUIRE(aArith(a, b) == cArith(a, b));
					REQUIRE(aMod(a, b) == cMod(a, b));
				}
			}
			for (int32_t n = 0; n <= 5000; n += 777) {
				REQUIRE(aSum(n) == cSum(n));
			}
		}
	}
}

} // namespace nautilus::engine

#endif // ENABLE_TBC_BACKEND
