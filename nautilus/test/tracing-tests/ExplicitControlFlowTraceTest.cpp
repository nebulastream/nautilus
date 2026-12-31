// How the tracer records explicit control flow (nautilus/control_flow.hpp): its single-pass guarantees
// (docs/plans/nautilus-0.4/01-tracing-frontend.md §5.1, M2.5) through the tracing statistics, and the attributes of
// loops. What the functions compute is in program-tests/ExplicitControlFlowTest.cpp.
#include "ExplicitControlFlowFunctions.hpp"
#include "NirTestUtil.hpp"
#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

Options withRestarts(bool restarts) {
	Options options;
	options.setOption("tracing.forceConstructRestarts", restarts);
	return options;
}

template <typename F>
tracing::TracingStatistics statisticsOf(F function, const Options& options = {}) {
	common::Arena arena;
	return traceFunction(details::createFunctionWrapper(function), arena, options).statistics;
}

/// The NIR of @p function after the conversion, as text.
std::string nirOf(val<int64_t> (*function)(val<int64_t>), bool restarts = false) {
	return nir::print(traceToSsa(details::createFunctionWrapper(function), withRestarts(restarts)));
}

/// The loop attributes of the block labels of @p nir, in the order of the blocks.
std::vector<std::string> loopLabels(const std::string& nir) {
	std::vector<std::string> labels;
	for (auto at = nir.find(" loop("); at != std::string::npos; at = nir.find(" loop(", at + 1)) {
		labels.push_back(nir.substr(at + 1, nir.find(')', at) - at));
	}
	return labels;
}

} // namespace

TEST_CASE("Native loops: what the body says about its loop is in the NIR, with the header of that loop",
          "[explicit-control-flow]") {
	SECTION("for, while and do have their own, and a loop that says nothing has none") {
		const auto nir = nirOf(nativeAnnotatedLoops);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)", "loop(nooverlap)",
		                                                   "loop(novectorize, unroll 1)", "loop(unroll 2)"});
		CHECK(nir.find("loop.attributes") == std::string::npos);
	}
	SECTION("the later of two calls decides what both say") {
		const auto nir = nirOf(nativeAnnotatedLoopWithExits);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(novectorize, nooverlap, unroll 8)"});
	}
	SECTION("a call speaks about the innermost loop its place is in") {
		const auto nir = nirOf(nativeAnnotatedPlaces);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(nooverlap, unroll 3)"});
	}
	SECTION("a call in an explicit loop adds to what the loop was given") {
		const auto nir = nirOf(annotatedExplicitLoop);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(nooverlap, unroll 3)"});
		CHECK(nirOf(annotatedExplicitLoop, true) == nir);
	}
}

TEST_CASE("Explicit control flow: the attributes of a loop are in the NIR, with its header",
          "[explicit-control-flow]") {
	SECTION("each loop has its own, and a loop without has none") {
		const auto nir = nirOf(cfAttributedLoops);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)", "loop(nooverlap)",
		                                                   "loop(novectorize, unroll 1)", "loop(unroll 2)"});
	}
	SECTION("a body that is traced more than once") {
		const auto nir = nirOf(cfAttributedLoopWithExits);
		INFO(nir);
		CHECK(loopLabels(nir) == std::vector<std::string> {"loop(vectorize, nooverlap, unroll 4)"});
	}
	SECTION("a scope that starts over records them once more, with the same block") {
		CHECK(nirOf(cfAttributedLoops, true) == nirOf(cfAttributedLoops));
		CHECK(nirOf(cfAttributedLoopWithExits, true) == nirOf(cfAttributedLoopWithExits));
	}
	SECTION("a loop that folds away takes them with it") {
		const auto nir = nirOf(cfAttributedLoopThatNeverRuns);
		INFO(nir);
		CHECK(loopLabels(nir).empty());
	}
	SECTION("a loop without attributes is the NIR it was") {
		CHECK(loopLabels(nirOf(cfSumFor)).empty());
	}
}

TEMPLATE_TEST_CASE_SIG("Explicit control flow traces in one pass", "[explicit-control-flow][statistics]",
                       ((int Length), Length), 1, 10, 30) {
	const auto stats = statisticsOf(cfChainedIf<Length>);
	CHECK(stats.iterations == 1 + 2 * Length); // the function, and two arms per if
	CHECK(stats.replayedOperations == 0);
	CHECK(stats.pausedOperations == 0);
	CHECK(stats.constructs == Length);
	CHECK(stats.constructRestarts == 0);
}

TEST_CASE("Explicit control flow: snapshots are one per construct and per operation outside constructs",
          "[explicit-control-flow][statistics]") {
	const auto snapshotsOf = [](val<int64_t> (*function)(val<int64_t>)) {
		return statisticsOf(function).snapshots;
	};
	// the same function with bigger arms and a bigger loop body: the operations inside constructs take none
	const auto small = snapshotsOf(+[](val<int64_t> x) -> val<int64_t> {
		val<int64_t> r = 0;
		If(x > 0, [&] { r = r + 1; });
		return r;
	});
	const auto large = snapshotsOf(+[](val<int64_t> x) -> val<int64_t> {
		val<int64_t> r = 0;
		If(x > 0, [&] {
			r = r + 1;
			r = r * 3;
			r = r - x;
			r = r + x * 7;
			r = r ^ 5;
		});
		return r;
	});
	CHECK(small == large);
	// per construct: one snapshot; outside: one per recorded operation (the constant, the comparison, the
	// constant of the comparison's literal, the return)
	const auto none = snapshotsOf(+[](val<int64_t> x) -> val<int64_t> {
		val<int64_t> r = 0;
		if (x > 0) {
			r = r + 1;
		}
		return r;
	});
	CHECK(small < none);
}

TEST_CASE("Explicit control flow: an implicit branch in an arm restarts it once",
          "[explicit-control-flow][statistics]") {
	CHECK(statisticsOf(cfNativeIfInArm).constructRestarts == 1);
	CHECK(statisticsOf(cfNested).constructRestarts == 0);
	CHECK(statisticsOf(cfNested, withRestarts(true)).constructRestarts > 0);
}

TEST_CASE("Explicit control flow: the explicit twin of an implicit chain replays nothing",
          "[explicit-control-flow][statistics]") {
	const auto implicitChain = +[](val<int64_t> x) -> val<int64_t> {
		val<int64_t> r = 0;
		for (static_val<int> i = 0; i < 20; i++) {
			if (x > i) {
				r = r + 1;
			}
		}
		return r;
	};
	CHECK(statisticsOf(implicitChain).replayedOperations > 0);
	CHECK(statisticsOf(cfChainedIf<20>).replayedOperations == 0);
}

} // namespace nautilus::engine
