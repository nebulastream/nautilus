#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <functional>
#include <stdexcept>
#if defined(__linux__) || defined(__APPLE__)
#include <pthread.h>
#endif

// The tbc backend's copy-and-patch JIT (tbc.mode=jit) must produce results
// identical to the interpreter on the same bytecode — the strongest oracle
// available, since both modes execute the exact same TBCProgram. This test
// pins the JIT against a de-optimized switch-dispatch interpreter reference
// on the default pipeline and, with the 0.3 lowering, across its options (so superinstruction and
// immediate-folded opcodes hit their stencils), and covers the paths the
// generic suite exercises less directly: internal Nautilus-to-Nautilus
// calls, external calls, and C++ exceptions traversing stitched frames.
//
// The whole execution suite additionally runs on stitched code via the
// "tbc-jit" pseudo-backend in testing::availableBackends().
#ifdef ENABLE_TBC_JIT

namespace nautilus::engine {

namespace {

val<int64_t> jitArith(val<int64_t> a, val<int64_t> b) {
	return (a + b) * (a - b) + (a * b) - (b + 7);
}

val<int64_t> jitFib(val<int64_t> n) {
	val<int64_t> a = 0;
	val<int64_t> b = 1;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> t = a + b;
		a = b;
		b = t;
	}
	return a;
}

val<int64_t> jitSumSquares(val<int32_t> n) {
	val<int64_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i++) {
		val<int64_t> v = i;
		sum += v * v;
	}
	return sum;
}

val<int64_t> jitBranchy(val<int64_t> x) {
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

val<int32_t> jitCasts(val<int64_t> x) {
	val<int32_t> a = static_cast<val<int32_t>>(x);
	val<float> f = static_cast<val<float>>(a);
	val<double> d = static_cast<val<double>>(f);
	val<int64_t> back = static_cast<val<int64_t>>(d);
	return static_cast<val<int32_t>>(back + a);
}

val<int64_t> jitModBit(val<int64_t> a, val<int64_t> b) {
	val<int64_t> m = a % (b + 1);
	return m + (a & b) + (a | b) + (a ^ b);
}

val<double> jitFloats(val<double> x, val<float> y) {
	val<double> acc = 0.0;
	for (val<int32_t> i = 0; i < 8; i++) {
		acc = acc * 1.5 + x - val<double>(y);
	}
	return -acc;
}

val<int64_t> jitSelect(val<int64_t> a, val<int64_t> b) {
	val<int64_t> lo = a < b ? a : b;
	val<int64_t> hi = a < b ? b : a;
	return hi * 1000 + lo;
}

// Internal Nautilus-to-Nautilus calls (CALL opcode + stitched entries).
val<int64_t> jitCalleeHelper(val<int64_t> x, val<int64_t> y) {
	return x * 2 + y;
}
static auto jitCallee = NautilusFunction {"jitCallee", jitCalleeHelper};

val<int64_t> jitCaller(val<int64_t> a, val<int64_t> b) {
	val<int64_t> first = jitCallee(a, b);
	val<int64_t> second = jitCallee(first, a);
	return first + second;
}

void jitVoidHelperBody(val<int64_t*> p) {
	*p = *p + val<int64_t>(41);
}
static auto jitVoidCallee = NautilusFunction {"jitVoidCallee", jitVoidHelperBody};

val<int64_t> jitVoidCaller(val<int64_t*> p) {
	jitVoidCallee(p);
	return *p;
}

// External calls (CALL_EXT opcode via the dyncall helper).
int64_t nativeMix(int32_t a, int64_t b, double c) noexcept {
	return a + b + static_cast<int64_t>(c * 10);
}

val<int64_t> jitExternal(val<int32_t> a, val<int64_t> b, val<double> c) {
	return invoke(nativeMix, a, b, c) + 1;
}

// A nested Nautilus call (same module) whose callee throws: the caller must
// run its CHECK_PENDING after the internal CALL and abandon the post-call
// store, so the exception propagates instead of silently skipping cleanup.
void jitThrowNative() {
	throw std::runtime_error("jit internal call throw");
}

void jitThrowCalleeBody(val<int64_t*>) {
	invoke(jitThrowNative);
}
static auto jitThrowCallee = NautilusFunction {"jitThrowCallee", jitThrowCalleeBody};

val<int64_t> jitCallerInternalThrow(val<int64_t*> cell) {
	jitThrowCallee(cell);
	*cell = 42;
	return 0;
}

// Note on exceptions: a C++ exception thrown by an invoke() target dies in
// dyncall's assembly (no unwind info) on EVERY tbc mode — interpreter
// included — so that is not part of the engine's contract. Exceptions that
// arise in the JIT's own helpers (e.g. VM stack overflow during an internal
// CALL) are bridged through VMContext::pendingException and rethrown by the
// entry shim; TBCJitWhiteBoxTest.cpp exercises that path.

/// Without the NIR tracer, whose lowering does not read the three options: every combination emits other opcodes.
NautilusEngine jitEngine(const std::string& mode, bool superinstructions, bool immediates, bool coalescing,
                         const std::string& dispatch = "auto") {
	engine::Options options;
	options.setOption("tracing.nirTracer", false);
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", mode);
	options.setOption("tbc.dispatch", dispatch);
	options.setOption("tbc.superinstructions", superinstructions);
	options.setOption("tbc.immediates", immediates);
	options.setOption("tbc.coalescing", coalescing);
	return NautilusEngine(options);
}

/// The default pipeline.
NautilusEngine nirEngine(const std::string& mode, int stackSizeKb = 1024) {
	engine::Options options;
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", mode);
	options.setOption("tbc.stackSizeKb", stackSizeKb);
	return NautilusEngine(options);
}

val<int64_t> jitDescendBody(val<int64_t> depth);
auto jitDescend = NautilusFunction {"jitDescend", jitDescendBody};
val<int64_t> jitDescendBody(val<int64_t> depth) {
	if (depth <= 0) {
		return 0;
	}
	return jitDescend(depth - 1) + 1;
}

bool jitAvailable() {
	return compiler::tbc::jit::jitRuntimeAvailable();
}

} // namespace

TEST_CASE("TBC copy-and-patch JIT matches the interpreter") {
	if (!jitAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	// Reference: portable switch skin with every lowering optimization off.
	auto reference = jitEngine("interp", false, false, false, "switch");

	struct Variant {
		bool super;
		bool imm;
		bool coalesce;
		std::string name() const {
			return std::string("jit") + (super ? "_superinstructions" : "") + (imm ? "_immediates" : "") +
			       (coalesce ? "_coalescing" : "");
		}
	};
	// The lowering options change which opcodes are emitted (fused
	// compare-and-branch, immediate-folded arithmetic, LOAD_off/STORE_off),
	// so each combination exercises a different stencil population.
	const std::vector<Variant> variants = {
	    {false, false, false},
	    {true, false, false},
	    {false, true, false},
	    {true, true, true},
	};
	const auto check = [&](NautilusEngine jit) {
		auto cArith = reference.registerFunction(jitArith);
		auto jArith = jit.registerFunction(jitArith);
		auto cFib = reference.registerFunction(jitFib);
		auto jFib = jit.registerFunction(jitFib);
		auto cSum = reference.registerFunction(jitSumSquares);
		auto jSum = jit.registerFunction(jitSumSquares);
		auto cBranch = reference.registerFunction(jitBranchy);
		auto jBranch = jit.registerFunction(jitBranchy);
		auto cCast = reference.registerFunction(jitCasts);
		auto jCast = jit.registerFunction(jitCasts);
		auto cMod = reference.registerFunction(jitModBit);
		auto jMod = jit.registerFunction(jitModBit);
		auto cFloat = reference.registerFunction(jitFloats);
		auto jFloat = jit.registerFunction(jitFloats);
		auto cSel = reference.registerFunction(jitSelect);
		auto jSel = jit.registerFunction(jitSelect);

		for (int64_t a = -20; a <= 20; a += 3) {
			REQUIRE(jFib(a) == cFib(a));
			REQUIRE(jBranch(a) == cBranch(a));
			REQUIRE(jCast(a * 1000003) == cCast(a * 1000003));
			for (int64_t b = -20; b <= 20; b += 5) {
				REQUIRE(jArith(a, b) == cArith(a, b));
				REQUIRE(jMod(a, b) == cMod(a, b));
				REQUIRE(jSel(a, b) == cSel(a, b));
				REQUIRE(jFloat(static_cast<double>(a), static_cast<float>(b)) ==
				        cFloat(static_cast<double>(a), static_cast<float>(b)));
			}
		}
		for (int32_t n = 0; n <= 5000; n += 777) {
			REQUIRE(jSum(n) == cSum(n));
		}
	};
	for (const auto& variant : variants) {
		DYNAMIC_SECTION(variant.name()) {
			check(jitEngine("jit", variant.super, variant.imm, variant.coalesce));
		}
	}
	SECTION("the default pipeline") {
		check(nirEngine("jit"));
	}
}

namespace {

// the outer function keeps values across a native call that enters the leaf, and may throw afterwards
std::function<int64_t(int64_t)> enterLeaf;
int64_t callLeaf(int64_t x) {
	const int64_t result = enterLeaf(x);
	if (result < 0) {
		throw std::runtime_error("negative");
	}
	return result;
}
val<int64_t> jitLeafLoop(val<int64_t> x) {
	val<int64_t> sum = x;
	for (val<int64_t> i = 0; i < 4; i = i + 1) {
		sum = sum * 3 - i;
	}
	return sum;
}
val<int64_t> callsLeafTwice(val<int64_t> x) {
	val<int64_t> first = invoke(callLeaf, x);
	val<int64_t> second = invoke(callLeaf, first - x);
	return first * 1000 + second * x;
}

} // namespace

// A function that calls nothing is entered without most of what the others need. What the function around it needs must
// still be there afterwards.
TEST_CASE("TBC JIT a leaf runs inside of a native call") {
	if (!jitAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto engine = nirEngine("jit");
	auto leaf = engine.registerFunction(jitLeafLoop);
	auto outer = engine.registerFunction(callsLeafTwice);
	auto descend = engine.registerFunction(jitDescendBody);
	const auto native = [](int64_t x) {
		return ((((x * 3) - 0) * 3 - 1) * 3 - 2) * 3 - 3;
	};
	enterLeaf = [&](int64_t x) {
		return leaf(x);
	};
	for (int64_t x = 2; x < 6; ++x) {
		REQUIRE(outer(x) == native(x) * 1000 + native(native(x) - x) * x);
		REQUIRE_THROWS_AS(outer(-x), std::runtime_error);
	}
	enterLeaf = nullptr;
	// and the limit of the machine stack is still the one of the function that recurses
	REQUIRE_THROWS_AS(descend(int64_t {1} << 40), RuntimeException);
	REQUIRE(descend(500) == 500);
	REQUIRE(leaf(7) == native(7));
}

TEST_CASE("TBC JIT internal and external calls") {
	if (!jitAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto reference = jitEngine("interp", false, false, false, "switch");
	auto jit = jitEngine("jit", true, true, true);

	SECTION("internal calls run through stitched entries") {
		auto cCaller = reference.registerFunction(jitCaller);
		auto jCaller = jit.registerFunction(jitCaller);
		for (int64_t a = -5; a <= 5; ++a) {
			REQUIRE(jCaller(a, a + 3) == cCaller(a, a + 3));
		}
	}

	SECTION("internal void calls") {
		auto cVoid = reference.registerFunction(jitVoidCaller);
		auto jVoid = jit.registerFunction(jitVoidCaller);
		int64_t cell = 1;
		REQUIRE(jVoid(&cell) == 42);
		cell = 1;
		REQUIRE(cVoid(&cell) == 42);
	}

	SECTION("external calls") {
		auto cExt = reference.registerFunction(jitExternal);
		auto jExt = jit.registerFunction(jitExternal);
		REQUIRE(jExt(3, 100, 2.5) == cExt(3, 100, 2.5));
		REQUIRE(jExt(-7, 0, -0.5) == cExt(-7, 0, -0.5));
	}
}

// Calls of stitched code are machine calls: they must fail before the machine stack overflows, too.
TEST_CASE("TBC recursion that is too deep throws") {
	const std::string mode = GENERATE("interp", "jit");
	CAPTURE(mode);
	if (mode == "jit" && !jitAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	constexpr int64_t kEndless = int64_t {1} << 40;

	SECTION("on the stack of the test") {
		// 256 MiB is more than the machine stack can follow
		const int stackSizeKb = GENERATE(64, 1024, 256 * 1024);
		CAPTURE(stackSizeKb);
		auto engine = nirEngine(mode, stackSizeKb);
		auto descend = engine.registerFunction(jitDescendBody);
		REQUIRE(descend(500) == 500);
		REQUIRE_THROWS_AS(descend(kEndless), RuntimeException);
		REQUIRE(descend(500) == 500); // the context is as before
	}
#if defined(__linux__) || defined(__APPLE__)
	SECTION("on a thread with a small stack") {
		auto engine = nirEngine(mode);
		auto descend = engine.registerFunction(jitDescendBody);
		struct Result {
			std::function<int64_t(int64_t)> call;
			int64_t shallow = 0;
			bool threw = false;
		} result {[&](int64_t depth) { return descend(depth); }};
		pthread_attr_t attributes;
		pthread_t thread;
		REQUIRE(pthread_attr_init(&attributes) == 0);
		REQUIRE(pthread_attr_setstacksize(&attributes, 256 * 1024) == 0);
		REQUIRE(pthread_create(
		            &thread, &attributes,
		            [](void* argument) -> void* {
			            auto& r = *static_cast<Result*>(argument);
			            r.shallow = r.call(500);
			            try {
				            r.call(kEndless);
			            } catch (const RuntimeException&) {
				            r.threw = true;
			            }
			            return nullptr;
		            },
		            &result) == 0);
		REQUIRE(pthread_join(thread, nullptr) == 0);
		pthread_attr_destroy(&attributes);
		REQUIRE(result.shallow == 500);
		REQUIRE(result.threw);
	}
#endif
}

TEST_CASE("TBC JIT exception through an internal call") {
	if (!jitAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	// The JIT path exercises the stencil_CHECK_PENDING inserted by the
	// lowering after same-module CALLs. The interpreter path (switch, low
	// optimisation) confirms CHECK_PENDING works in the interpreted mode.
	for (const std::string mode : {"jit", "interp"}) {
		DYNAMIC_SECTION("mode=" + mode) {
			auto engine = jitEngine(mode, false, false, false);
			auto caller = engine.registerFunction(jitCallerInternalThrow);
			int64_t cell = 0;
			REQUIRE_THROWS_AS(caller(&cell), std::runtime_error);
			// The store *cell = 42 after the internal call must be
			// skipped — the pending-exception check must branch past
			// it before the exception rethrows at the Invocable level.
			REQUIRE(cell == 0);
		}
	}
}

TEST_CASE("TBC tbc.mode=auto degrades, tbc.mode=jit is strict") {
	// auto must work on every build: jit when available, interpreter
	// otherwise.
	auto autoEngine = jitEngine("auto", true, true, true);
	auto fn = autoEngine.registerFunction(jitFib);
	REQUIRE(fn(30) == 832040);

	if (!jitAvailable()) {
		// Strict mode must fail loudly instead of silently testing the
		// interpreter. Depending on the engine's compilation settings the
		// throw can surface at registration or at first call, so the whole
		// sequence goes inside the assertion.
		REQUIRE_THROWS([&] {
			auto strict = jitEngine("jit", true, true, true);
			auto strictFn = strict.registerFunction(jitFib);
			return strictFn(1);
		}());
	}
}

} // namespace nautilus::engine

#endif // ENABLE_TBC_JIT
