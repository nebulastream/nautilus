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

/// The first branch leaves host state behind that no static_val tracks, so the path through its false side does
/// something else than the recording it merges with: it has nothing to follow there, and is paused.
val<int64_t> leavesRecording(val<int64_t> x) {
	bool doubled = false;
	val<int64_t> r = x;
	if (x > 10) {
		doubled = true;
		r = r + 1;
	}
	r = r + 5;
	if (doubled) {
		r = r * 2;
	}
	if (x > 20) {
		r = r + 100;
	}
	return r + 1;
}

val<int64_t> leavesRecordingSwallowing(val<int64_t> x) {
	bool doubled = false;
	val<int64_t> r = x;
	if (x > 10) {
		doubled = true;
		r = r + 1;
	}
	r = r + 5;
	if (doubled) {
		r = r * 2;
	}
	try {
		if (x > 20) {
			r = r + 100;
		}
	} catch (...) {
		// the traced code swallows whatever the tracer throws to leave a finished pass
	}
	return r + 1;
}

/// The same, and then a loop that ends by its true side only, which a paused pass does not take.
val<int64_t> leavesRecordingBeforeLoop(val<int64_t> x) {
	val<int64_t> r = leavesRecording(x);
	while (true) {
		if (r > 200) {
			break;
		}
		r = r + 7;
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

struct RerunRun {
	int64_t paused = 0, unwound = 0, fallbacks = 0, iterations = 0, replayed = 0, snapshots = 0;
	int64_t result = 0;
};

template <typename F>
RerunRun runWith(bool unwind, F fn, int64_t argument) {
	auto engine = testing::makeEngine(pinnedBackend(), [&](Options& options) {
		options.setOption("tracing.unwindPausedPasses", unwind);
		options.setOption("tracing.checkOperands", false); // which would reject the function (NAUT-T006)
	});
	auto function = engine.registerFunction(fn);
	RerunRun run;
	run.result = function(argument);
	auto stats = function.getStatistics();
	REQUIRE(stats != nullptr);
	run.paused = counter(*stats, "tracing.pausedOperations");
	run.unwound = counter(*stats, "tracing.unwoundPasses");
	run.fallbacks = counter(*stats, "tracing.unwindFallbacks");
	run.iterations = counter(*stats, "tracing.iterations");
	run.replayed = counter(*stats, "tracing.replayedOperations");
	run.snapshots = counter(*stats, "tracing.snapshots");
	return run;
}

} // namespace

TEST_CASE("Paused passes: a pass that has something to follow runs to its end without being paused") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto run = runWith(true, rerunChain, 10);
	CHECK(run.result == 10);
	CHECK(run.iterations == 2);
	CHECK(run.paused == 0);
	CHECK(run.unwound == 0);
}

TEST_CASE("Paused passes: the rest of a finished pass costs nothing with tracing.unwindPausedPasses (R3, R4)") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto off = runWith(false, leavesRecording, 15);
	const auto on = runWith(true, leavesRecording, 15);
	CHECK(off.result == 43);
	CHECK(on.result == 43);
	// the same paths are explored with and without unwinding
	CHECK(on.iterations == off.iterations);
	CHECK(on.replayed == off.replayed);
	CHECK(off.paused > 0);
	CHECK(off.unwound == 0);
	CHECK(on.paused == 0);
	CHECK(on.unwound > 0);
	CHECK(on.fallbacks == 0);
}

TEST_CASE("Paused passes: a body that catches everything falls back to the paused path") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto off = runWith(false, leavesRecordingSwallowing, 15);
	const auto on = runWith(true, leavesRecordingSwallowing, 15);
	CHECK(off.result == 43);
	CHECK(on.result == 43);
	CHECK(on.iterations == off.iterations);
	// the exception is swallowed where it is thrown: the scope notices that the body returned, and does not throw again
	CHECK(on.unwound > 0);
	CHECK(on.fallbacks > 0);
	CHECK(on.paused > 0);
}

TEST_CASE("Paused passes: a pass that left its recording and does not end is an error (NAUT-T007)", "[diagnostics]") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	CHECK_THROWS_WITH(runWith(false, leavesRecordingBeforeLoop, 15),
	                  Catch::Matchers::StartsWith("NAUT-T007 path leaves its recording at "));
	// an exception ends the pass
	CHECK(runWith(true, leavesRecordingBeforeLoop, 15).result == 204);
}

namespace {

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

/// The arms leave host state behind that no static_val tracks: the code after the first `if` depends on which arm was
/// traced last. Without `tracing.checkOperands`, which rejects it, the tracer keeps what it recorded first.
val<int64_t> untrackedHostState(val<int64_t> x) {
	bool doubled = false;
	val<int64_t> r = x;
	if (x > 10) {
		doubled = true;
		r = r + 1;
	}
	r = r + 5;
	if (doubled) {
		r = r * 2;
	}
	if (x > 20) {
		r = r + 100;
	}
	return r;
}

struct ContinueRun {
	int64_t iterations, replayed, operations;
	std::vector<int64_t> results;
};

template <typename F>
ContinueRun runContinuing(bool continueAfterMerge, F fn, bool checkOperands = true) {
	auto engine = testing::makeEngine(pinnedBackend(), [&](Options& options) {
		options.setOption("tracing.continueAfterMerge", continueAfterMerge);
		options.setOption("tracing.checkOperands", checkOperands);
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

TEST_CASE("Passes that go on after a merge explore several branches (tracing.continueAfterMerge)") {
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
		const auto each = runContinuing(false, function);
		const auto several = runContinuing(true, function);
		CHECK(several.results == each.results);
		// everything is recorded once, however many passes it takes
		CHECK(several.operations == each.operations);
		if (passes != 0) {
			CHECK(several.iterations == passes);
		}
		CHECK(several.iterations <= each.iterations);
	}
}

TEST_CASE("The passes over a chain of branches do not grow with its length") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const int before = chainLength;
	chainLength = 50;
	const auto shorter = runContinuing(true, rerunChain);
	chainLength = 400;
	const auto longer = runContinuing(true, rerunChain);
	const auto longerNested = runContinuing(true, nestedBranches);
	chainLength = before;
	const auto shorterNested = runContinuing(true, nestedBranches);
	CHECK(shorter.iterations == 2);
	CHECK(longer.iterations == 2);
	// a side with open branches inside is preferred, so the depth of the nesting counts and not the length
	CHECK(shorterNested.iterations == 5);
	CHECK(longerNested.iterations == 5);
	// linear: 8 times the branches, 8 times the operations to step over
	CHECK(longer.replayed < 9 * shorter.replayed);
}

TEST_CASE("A pass that goes on after a merge survives host state that differs between the arms") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto each = runContinuing(false, untrackedHostState, false);
	const auto several = runContinuing(true, untrackedHostState, false);
	CHECK(several.results == each.results);
	CHECK(several.operations == each.operations);
}

TEST_CASE("Paused passes: a region in a re-run is found without a snapshot of its call site (R2)") {
	if (pinnedBackend().empty()) {
		SKIP("No compilation backend available");
	}
	for (const bool unwind : {false, true}) {
		DYNAMIC_SECTION("unwindPausedPasses=" << unwind) {
			auto engine = testing::makeEngine(
			    pinnedBackend(), [&](Options& options) { options.setOption("tracing.unwindPausedPasses", unwind); });
			auto function = engine.registerFunction(rerunRegionsAfterBranch);
			CHECK(function(3, 0) == 3);
			CHECK(function(3, 9) == 1003);
			CHECK(function(100, 0) == 6);
			CHECK(function(-1, 9) == 1000);
		}
	}
}

} // namespace nautilus::engine

#endif // ENABLE_TRACING
