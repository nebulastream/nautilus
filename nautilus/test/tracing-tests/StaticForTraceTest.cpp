// How the tracer records `StaticFor` and `StaticForEach` (nautilus/control_flow.hpp): iteration by iteration. What they
// compute is in program-tests/StaticForTest.cpp.
#include "NirTestUtil.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/static.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

constexpr std::array<int64_t, 3> weights {2, 3, 5};

val<int64_t> nativeLoop(val<int64_t*> row) {
	val<int64_t> sum = 0;
	for (static_val<int> i = 0; i < 3; ++i) {
		sum = sum + row[i] * weights[i];
	}
	return sum;
}

val<int64_t> staticFor(val<int64_t*> row) {
	val<int64_t> sum = 0;
	StaticFor(0, 3, [&](int i) { sum = sum + row[i] * weights[i]; });
	return sum;
}

val<int64_t> staticForEach(val<int64_t*> row) {
	val<int64_t> sum = 0;
	StaticForEach(static_enumerable(weights), [&](auto entry) { sum = sum + row[entry.index] * entry.element; });
	return sum;
}

val<int64_t> noIteration(val<int64_t*> row) {
	StaticForEach(std::vector<int> {}, [&](int i) { row[i] = 0; });
	return 1;
}

/// A branch in every iteration, one that ends the iteration early.
val<int64_t> branches(val<int64_t*> row) {
	val<int64_t> sum = 0;
	StaticFor(0, 20, [&](int i) {
		If(row[i] < 0, [&] { Continue(); });
		sum = sum + row[i];
	});
	return sum;
}

template <typename F>
std::string nirOf(F function) {
	return nir::print(traceToSsa(details::createFunctionWrapper(function)));
}

template <typename F>
tracing::TracingStatistics statisticsOf(F function, const Options& options = {}) {
	common::Arena arena;
	return traceFunction(details::createFunctionWrapper(function), arena, options).statistics;
}

size_t count(const std::string& text, const std::string& what) {
	size_t found = 0;
	for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
		++found;
	}
	return found;
}

} // namespace

TEST_CASE("StaticFor is the unrolled loop, without a block per iteration", "[explicit-control-flow]") {
	const auto expected = nirOf(nativeLoop);
	INFO(expected);
	CHECK(count(expected, "br") == 0);
	CHECK(nirOf(staticFor) == expected);
	CHECK(nirOf(staticForEach) == expected);
	CHECK(count(nirOf(noIteration), "br") == 0);
}

TEST_CASE("StaticFor is recorded once", "[explicit-control-flow]") {
	const auto statistics = statisticsOf(staticFor);
	CHECK(statistics.constructs == 1);
	CHECK(statistics.iterations == 1 + 3); // the function, and one pass per iteration
	CHECK(statistics.replayedOperations == 0);
	CHECK(statistics.pausedOperations == 0);
}

TEST_CASE("StaticFor is explicit control flow: a native branch in the function is an error",
          "[explicit-control-flow]") {
	const auto inBody = +[](val<int64_t*> row) -> val<int64_t> {
		val<int64_t> sum = 0;
		StaticFor(0, 3, [&](int i) {
			if (row[i] > 0) {
				sum = sum + row[i];
			}
		});
		return sum;
	};
	const auto inFront = +[](val<int64_t*> row) -> val<int64_t> {
		val<int64_t> sum = 0;
		if (row[0] > 0) {
			sum = 1;
		}
		StaticForEach(weights, [&](int64_t weight) { sum = sum * weight; });
		return sum;
	};
	CHECK_THROWS_WITH(statisticsOf(inBody), Catch::Matchers::StartsWith("NAUT-T010 mixed control flow"));
	CHECK_THROWS_WITH(statisticsOf(inFront), Catch::Matchers::StartsWith("NAUT-T010 mixed control flow"));
}

TEST_CASE("StaticFor needs no native branch and no static_val", "[explicit-control-flow]") {
	Options options;
	options.setOption("tracing.requireExplicitControlFlow", true);
	CHECK(statisticsOf(staticFor, options).snapshots == 1); // the key of the construct
}

TEST_CASE("A val that is created in StaticFor must not outlive the iteration", "[explicit-control-flow]") {
	const auto collect = +[](val<int64_t*> row) -> val<int64_t> {
		std::vector<val<int64_t>> values;
		StaticFor(0, 3, [&](int i) { values.emplace_back(row[i]); });
		return values[0];
	};
	CHECK_THROWS_WITH(statisticsOf(collect), Catch::Matchers::StartsWith("NAUT-T004"));
}

TEST_CASE("The check of whole paths finds C++ state that the iterations of StaticFor pass on",
          "[explicit-control-flow]") {
	Options options;
	options.setOption("tracing.checkPaths", true);
	CHECK(statisticsOf(branches, options).checkedPaths > 0);

	const auto counts = +[](val<int64_t*> row) -> val<int64_t> {
		val<int64_t> sum = 0;
		int negative = 0; // differs between the paths, so it has to be a val
		StaticFor(0, 2, [&](int i) { If(row[i] < 0, [&] { ++negative; }); });
		StaticFor(0, negative, [&](int i) { sum = sum + row[i]; });
		return sum;
	};
	CHECK_THROWS_WITH(statisticsOf(counts, options), Catch::Matchers::StartsWith("NAUT-T00"));
}

} // namespace nautilus::engine
