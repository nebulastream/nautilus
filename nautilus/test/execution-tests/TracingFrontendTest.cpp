// Frontend work packages of M2 (docs/plans/nautilus-0.4/16-implementation-plan.md §8): cheaper paused passes (M2.2),
// the copy counters (M2.3), tracing diagnostics (M2.4), explicit control flow (M2.5) and constant data (M2.6).

#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

#ifdef ENABLE_TRACING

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

int chainLength = 24;

val<int64_t> rerunChain(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < chainLength; i++) {
		if (x > i) {
			r = r + 1;
		}
	}
	return r;
}

val<int64_t> rerunRegionsAfterBranch(val<int64_t> x, val<int64_t> y) {
	val<int64_t> r = 0;
	if (y > 5) {
		r = 1000;
	}
	for (static_val<int> i = 0; i < 6; i++) {
		region([&]() {
			if (x > i) {
				r = r + 1;
			}
		});
	}
	return r;
}

val<int64_t> nestedBranches(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < chainLength; i++) {
		if (x > i) {
			if (x % 2 == 0) {
				r = r + 2;
			} else {
				r = r * 3;
			}
		} else {
			r = r - static_cast<int>(i);
			if (r < -20) {
				r = 5;
			}
		}
	}
	return r;
}

val<int64_t> branchesInLoops(val<int64_t> n) {
	val<int64_t> r = 1;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> j = i;
		while (j > 0) {
			if (r > 1000) {
				r = r - 999;
			} else {
				r = r * 2;
			}
			j = j - 2;
		}
		if (i % 3 == 0) {
			r = r + i;
		}
	}
	if (r > 100) {
		r = r + 7;
	}
	return r;
}

val<int64_t> earlyReturns(val<int64_t> x) {
	for (static_val<int> i = 0; i < 10; i++) {
		if (x == i) {
			return x * static_cast<int>(i);
		}
	}
	return x;
}

val<int64_t> branchesAroundRegions(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < 8; i++) {
		if (x > i) {
			region([&]() {
				if (x > 2 * static_cast<int>(i)) {
					r = r + 10;
				}
			});
		}
		If(x == i, [&] { r = r + 1; });
		if (r > 30) {
			r = r - 1;
		}
	}
	return r;
}

struct ContinueRun {
	int64_t iterations, replayed, operations;
	std::vector<int64_t> results;
};

template <typename F>
ContinueRun runContinuing(F fn, bool fixedOrder = false) {
	auto engine = testing::makeEngine(pinnedBackend(), [&](Options& options) {
		if (fixedOrder) {
			// the passes that are counted are those of the fixed order; another order takes more
			options.setOption("tracing.exploreSeed", 0);
		}
	});
	auto function = engine.registerFunction(fn);
	ContinueRun run {};
	for (int64_t x = -3; x < 30; ++x) {
		run.results.push_back(function(x));
	}
	auto stats = function.getStatistics();
	REQUIRE(stats != nullptr);
	run.iterations = counter(*stats, "tracing.iterations");
	run.replayed = counter(*stats, "tracing.replayedOperations");
	run.operations = counter(*stats, "tracing.operations");
	return run;
}

} // namespace

TEST_CASE("Passes that go on after a merge explore several branches") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	struct Case {
		const char* name;
		val<int64_t> (*function)(val<int64_t>);
		int64_t passes;
	};
	// a chain takes a pass per side, whatever its length, and a loop ends in the pass that ran its body
	const auto [name, function, passes] =
	    GENERATE(Case {"chain", rerunChain, 2}, Case {"nested", nestedBranches, 5}, Case {"loops", branchesInLoops, 2},
	             Case {"returns", earlyReturns, 11}, Case {"regions", branchesAroundRegions, 0});
	DYNAMIC_SECTION(name) {
		const auto several = runContinuing(function, true);
		// another order of the passes computes the same
		CHECK(runContinuing(function).results == several.results);
		if (passes != 0) {
			CHECK(several.iterations == passes);
		}
	}
}

TEST_CASE("The passes over a chain of branches do not grow with its length") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const int before = chainLength;
	chainLength = 50;
	const auto shorter = runContinuing(rerunChain, true);
	chainLength = 400;
	const auto longer = runContinuing(rerunChain, true);
	const auto longerNested = runContinuing(nestedBranches, true);
	CHECK(runContinuing(rerunChain).results == longer.results);
	CHECK(runContinuing(nestedBranches).results == longerNested.results);
	chainLength = before;
	const auto shorterNested = runContinuing(nestedBranches, true);
	CHECK(shorter.iterations == 2);
	CHECK(longer.iterations == 2);
	// a side with open branches inside is preferred, so the depth of the nesting counts and not the length
	CHECK(shorterNested.iterations == 5);
	CHECK(longerNested.iterations == 5);
	// linear: 8 times the branches, 8 times the operations to step over
	CHECK(longer.replayed < 9 * shorter.replayed);
}

TEST_CASE("A region in a re-run is found without a snapshot of its call site (R2)") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	auto engine = testing::makeEngine(pinnedBackend());
	auto function = engine.registerFunction(rerunRegionsAfterBranch);
	CHECK(function(3, 0) == 3);
	CHECK(function(3, 9) == 1003);
	CHECK(function(100, 0) == 6);
	CHECK(function(-1, 9) == 1000);
}

} // namespace nautilus::engine

#endif // ENABLE_TRACING
