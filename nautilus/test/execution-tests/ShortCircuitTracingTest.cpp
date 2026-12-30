// How the tracer records `&&` and `||` (NirTracer::traceShortCircuitEnd): in the pass that reaches them, as a branch
// where the right operand has to be skipped and as an `and` or `or` where it does not. What the compiled code computes
// is in program-tests/ShortCircuitTest.cpp.

#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

// with ENABLE_SHORT_CIRCUIT_BOOL the operators are the built-in ones, which the tracer sees as branches
#if defined(ENABLE_TRACING) && !defined(ENABLE_SHORT_CIRCUIT_BOOL)

namespace nautilus::engine {

namespace {

/// A backend that takes the NIR pipeline: the statistics of the tracer do not depend on it.
std::string pinnedBackend() {
	const auto backends = testing::availableBackends({"tbc", "asmjit", "cpp", "mlir"});
	return backends.empty() ? std::string() : backends.front();
}

int64_t counter(const compiler::CompilationStatistics& stats, const char* key) {
	const auto* value = stats.find(key);
	REQUIRE(value != nullptr);
	return std::get<int64_t>(*value);
}

constexpr int CHAIN = 24;

// One `if` per iteration, with a condition that is one comparison, an `&` or a `&&`.
val<int64_t> plainChain(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < CHAIN; i++) {
		if (x > i) {
			r += y;
		}
	}
	return r;
}

val<int64_t> cheapChain(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < CHAIN; i++) {
		if (x > i && y != i) {
			r += y;
		}
	}
	return r;
}

val<int64_t> guardedChain(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < CHAIN; i++) {
		if (y != i && x / (y - i) > 1) {
			r += y;
		}
	}
	return r;
}

val<int64_t> longOperand(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	// more operations than are worth evaluating without need
	if (x > 0 && ((x + y) * (x - y) + (x ^ y) * 3 - (y << 2) + (x >> 1)) * (x | y) - (x & y) > 100) {
		r = 1;
	}
	return r;
}

int64_t calls = 0;

bool counted(int64_t value) {
	++calls;
	return value > 0;
}

val<int64_t> guardedCall(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 10 && invoke(counted, x - 20)) {
		r = 1;
	}
	return r;
}

// In the scopes of explicit constructs and regions, which record without snapshots until they meet a native branch.
val<int64_t> inConstructs(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	If(
	    x != 0 && y / x > 2, [&] { r += 1; },
	    [&] {
		    val<bool> inner = y != 0 && x / y > 2;
		    If(inner || (x != 1 && y / (x - 1) == 4), [&] { r += 2; });
	    });
	val<int64_t> i = 0;
	While([&] { return i < 4 && (i == 0 || y / i != 3); },
	      [&] {
		      if (x > i && (y != i && x / (y - i) > 0)) {
			      r += 10;
		      }
		      i += 1;
	      });
	region([&] {
		if (y != 0 && x / y == 1) {
			r += 100;
		}
	});
	return r;
}

int64_t inConstructsExpected(int64_t x, int64_t y) {
	int64_t r = 0;
	if (x != 0 && y / x > 2) {
		r += 1;
	} else {
		const bool inner = y != 0 && x / y > 2;
		if (inner || (x != 1 && y / (x - 1) == 4)) {
			r += 2;
		}
	}
	for (int64_t i = 0; i < 4 && (i == 0 || y / i != 3); ++i) {
		if (x > i && (y != i && x / (y - i) > 0)) {
			r += 10;
		}
	}
	if (y != 0 && x / y == 1) {
		r += 100;
	}
	return r;
}

struct Traced {
	int64_t passes, operations, branches;
	std::vector<int64_t> results;
};

template <typename F>
Traced trace(F function, bool shortCircuit = true, bool fixedOrder = false) {
	auto engine = testing::makeEngine(pinnedBackend(), [&](Options& options) {
		options.setOption("tracing.shortCircuit", shortCircuit);
		if (fixedOrder) {
			// the passes that are counted are those of the fixed order; another order takes more
			options.setOption("tracing.exploreSeed", 0);
		}
	});
	auto compiled = engine.registerFunction(function);
	Traced traced {};
	for (int64_t x = -2; x < 30; x += 3) {
		for (int64_t y = 1; y < 40; y += 7) {
			traced.results.push_back(compiled(x, y));
		}
	}
	const auto stats = compiled.getStatistics();
	REQUIRE(stats != nullptr);
	traced.passes = counter(*stats, "tracing.iterations");
	traced.operations = counter(*stats, "tracing.operations");
	traced.branches = counter(*stats, "tracing.shortCircuits");
	return traced;
}

} // namespace

TEST_CASE("&& and || cost no pass of the tracer") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto plain = trace(plainChain, true, true);
	const auto cheap = trace(cheapChain, true, true);
	const auto guarded = trace(guardedChain, true, true);
	// another order of the passes computes the same
	CHECK(trace(plainChain).results == plain.results);
	CHECK(trace(cheapChain).results == cheap.results);
	CHECK(trace(guardedChain).results == guarded.results);
	// a pass per side of the `if`s, whatever their conditions are
	CHECK(plain.passes == 2);
	CHECK(cheap.passes == 2);
	CHECK(guarded.passes == 2);
	// a comparison is evaluated with the left operand, a division is not
	CHECK(cheap.branches == 0);
	CHECK(guarded.branches == CHAIN);
	CHECK(trace(longOperand).branches == 1);
}

TEST_CASE("tracing.shortCircuit=false evaluates both operands of && and ||") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	// where nothing has to be skipped the option changes the result of nothing, and adds the mark of each operator
	const auto cheap = trace(cheapChain);
	const auto cheapBoth = trace(cheapChain, false);
	CHECK(cheapBoth.results == cheap.results);
	CHECK(cheapBoth.operations < cheap.operations);
	CHECK(trace(longOperand, false).branches == 0);
	CHECK(trace(longOperand, false).results == trace(longOperand).results);

	for (const bool shortCircuit : {true, false}) {
		auto engine = testing::makeEngine(
		    pinnedBackend(), [&](Options& options) { options.setOption("tracing.shortCircuit", shortCircuit); });
		auto compiled = engine.registerFunction(guardedCall);
		calls = 0;
		CHECK(compiled(3) == 0);
		CHECK(calls == (shortCircuit ? 0 : 1));
		CHECK(compiled(30) == 1);
		CHECK(calls == (shortCircuit ? 1 : 2));
	}
}

TEST_CASE("&& and || in explicit constructs and regions") {
	// with and without a restart of every scope that records without snapshots, which takes back a split block
	const bool restarts = GENERATE(false, true);
	testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    auto compiled = engine.registerFunction(inConstructs);
		    for (int64_t x = -3; x < 12; ++x) {
			    for (int64_t y = -3; y < 12; ++y) {
				    CAPTURE(x, y);
				    REQUIRE(compiled(x, y) == inConstructsExpected(x, y));
			    }
		    }
	    },
	    false,
	    [&](Options& options) {
		    options.setOption("tracing.shortCircuit", true);
		    options.setOption("tracing.forceConstructRestarts", restarts);
	    });
}

} // namespace nautilus::engine

#endif
