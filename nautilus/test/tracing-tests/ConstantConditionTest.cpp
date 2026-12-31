// An `If` (nautilus/control_flow.hpp) on a condition that is constant: both arms are traced, and the conversion to SSA
// keeps the one that is taken. A `bool` that C++ knows needs no `if` around the construct.
#include "NirTestUtil.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include <catch2/catch_all.hpp>
#include <string>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

template <bool nullable>
val<int64_t> nested(val<bool> null, val<int64_t> value) {
	val<int64_t> result = 0;
	auto store = [&] {
		result = value;
	};
	if (nullable) {
		If(null, [&] { result = -1; }, store);
	} else {
		store();
	}
	return result;
}

template <bool nullable>
val<int64_t> combined(val<bool> null, val<int64_t> value) {
	val<int64_t> result = 0;
	If(nullable && null, [&] { result = -1; }, [&] { result = value; });
	return result;
}

val<int64_t> constantVariables(val<bool> null, val<int64_t> value) {
	val<int64_t> result = 0;
	val<bool> nullable = false;
	val<bool> other = false;
	val<bool> isNull = (nullable || other) && null;
	If(isNull, [&] { result = -1; }, [&] { result = value; });
	return result;
}

/// A constant only until the loop comes back to the `If`.
val<int64_t> changesInLoop(val<bool> stop, val<int64_t> n) {
	val<bool> found = false;
	val<int64_t> times = 0;
	For(0, n, [&](val<int64_t>) {
		If(found, [&] { times = times + 1; });
		found = stop;
	});
	return times;
}

std::string nirOf(val<int64_t> (*function)(val<bool>, val<int64_t>)) {
	return nir::print(traceToSsa(details::createFunctionWrapper(function)));
}

} // namespace

TEST_CASE("If on a constant condition is the arm that is taken", "[explicit-control-flow]") {
	CHECK(nirOf(combined<false>) == nirOf(nested<false>));
	CHECK(nirOf(constantVariables) == nirOf(nested<false>));
#ifndef ENABLE_SHORT_CIRCUIT_BOOL // the built-in `&&` is a branch on `null` of its own
	CHECK(nirOf(combined<true>) == nirOf(nested<true>));
#endif
}

TEST_CASE("If on a variable that a loop changes stays a branch", "[explicit-control-flow]") {
	const auto nir = nirOf(changesInLoop);
	INFO(nir);
	size_t branches = 0;
	for (auto at = nir.find("condbr"); at != std::string::npos; at = nir.find("condbr", at + 1)) {
		++branches;
	}
	CHECK(branches == 2); // the loop and the `If`
}

} // namespace nautilus::engine
