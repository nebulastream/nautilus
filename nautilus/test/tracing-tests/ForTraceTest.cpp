// What the tracer records for a counted `For` (nautilus/control_flow.hpp) with converted bounds. What such loops
// compute is in program-tests/ForTest.cpp.
#include "NirTestUtil.hpp"
#include "nautilus/control_flow.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

constexpr uint64_t entries = 21;

val<uint64_t> withVals(val<uint64_t> n) {
	val<uint64_t> sum = 0;
	For(val<uint64_t>(0), val<uint64_t>(2 * entries), [&](val<uint64_t> i) { sum = sum + i * n; });
	For(val<uint64_t>(0), n, [&](val<uint64_t> i) { sum = sum + i; });
	return sum;
}

val<uint64_t> withNumbers(val<uint64_t> n) {
	val<uint64_t> sum = 0;
	For(0, 2 * entries, [&](val<uint64_t> i) { sum = sum + i * n; });
	For(0, n, [&](val<uint64_t> i) { sum = sum + i; });
	return sum;
}

} // namespace

TEST_CASE("For with numbers as bounds is the For with vals of them", "[explicit-control-flow]") {
	const auto nirOf = [](val<uint64_t> (*function)(val<uint64_t>)) {
		return nir::print(traceToSsa(details::createFunctionWrapper(function)));
	};
	CHECK(nirOf(withNumbers) == nirOf(withVals));
}

} // namespace nautilus::engine
