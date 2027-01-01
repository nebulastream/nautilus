// How the tracer records `ForEach` (nautilus/control_flow.hpp): once, as the loop it stands for. What it computes is in
// program-tests/ForEachTest.cpp.
#include "ForEachFunctions.hpp"
#include "NirTestUtil.hpp"
#include "nautilus/control_flow.hpp"
#include <catch2/catch_all.hpp>
#include <string>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

val<int64_t> nativeSum(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	for (auto element : column) {
		sum = sum + element;
	}
	return sum;
}

val<int64_t> forEachSum(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	ForEach(column, [&](val<int64_t> element) { sum = sum + element; });
	return sum;
}

val<int64_t> attributes(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	ForEach(column, [&](val<int64_t> element) { sum = sum + element; }, {.noOverlap = true, .unroll = 2});
	ForEach(column.begin(), column.end(), [&](auto& iterator) { sum = sum + *iterator; }, {.unroll = 3});
	return sum;
}

template <typename F>
tracing::TracingStatistics statisticsOf(F function) {
	common::Arena arena;
	return traceFunction(details::createFunctionWrapper(function), arena).statistics;
}

} // namespace

TEST_CASE("ForEach is recorded once, a native loop over the range is not", "[explicit-control-flow]") {
	const auto native = statisticsOf(nativeSum);
	CHECK(native.replayedOperations > 0);

	const auto forEach = statisticsOf(forEachSum);
	CHECK(forEach.constructs == 1);
	CHECK(forEach.replayedOperations == 0);
	CHECK(forEach.pausedOperations == 0);
	CHECK(forEach.constructRestarts == 0);
}

TEST_CASE("ForEach passes on the attributes of its loop", "[explicit-control-flow]") {
	const auto nir = nir::print(traceToSsa(details::createFunctionWrapper(attributes)));
	INFO(nir);
	CHECK(nir.find("loop(nooverlap, unroll 2)") != std::string::npos);
	CHECK(nir.find("loop(unroll 3)") != std::string::npos);
}

} // namespace nautilus::engine
