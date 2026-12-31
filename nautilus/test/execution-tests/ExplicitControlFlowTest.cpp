// Explicit control flow (nautilus/control_flow.hpp): an exit without a place to go is an error on every engine, which
// goes on after it. What the constructs compute is in program-tests/ExplicitControlFlowTest.cpp.

#include "ExecutionTest.hpp"
#include "ExplicitControlFlowFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/region.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>

namespace nautilus::engine {

namespace {

val<int64_t> cfBreakThroughRegion(val<int64_t> n) {
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      region([&] { Break(); });
		      i = i + 1;
	      });
	return i;
}

val<int64_t> cfReturnThroughRegion(val<int64_t> n) {
	region([&] { If(n > 0, [&] { Return(n); }); });
	return n;
}

val<int64_t> cfBreakOutsideLoop(val<int64_t> n) {
	If(n > 0, [&] { Break(); });
	return n;
}

val<int64_t> cfContinueOutsideLoop(val<int64_t> n) {
	If(n > 0, [&] { Continue(); });
	return n;
}

val<int64_t> cfContinueThroughRegion(val<int64_t> n) {
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      i = i + 1;
		      region([&] { Continue(); });
	      });
	return i;
}

// the loop is left from its body: its condition is evaluated before every iteration, also the one that ends it
val<int64_t> cfBreakInCondition(val<int64_t> n) {
	val<int64_t> i = 0;
	While(
	    [&] {
		    If(i > 1, [&] { Break(); });
		    return i < n;
	    },
	    [&] { i = i + 1; });
	return i;
}

val<int64_t> cfContinueInCondition(val<int64_t> n) {
	val<int64_t> i = 0;
	While(
	    [&] {
		    If(i > 1, [&] { Continue(); });
		    return i < n;
	    },
	    [&] { i = i + 1; });
	return i;
}

// a loop of another function is not the loop of this one
void cfBreaks() {
	Break();
}

val<int64_t> cfBreakInHelperWithoutLoop(val<int64_t> n) {
	If(n > 0, [&] { cfBreaks(); });
	return n;
}

val<int64_t> cfReturnNarrow(val<int64_t> x) {
	If(x > 0, [&] { Return(val<int32_t>(-7)); });
	return x;
}

val<int64_t> cfReturnNothingForValue(val<int64_t> x) {
	If(x > 0, [&] { Return(); });
	return x;
}

val<uint8_t> cfReturnOtherSign(val<int64_t> x) {
	If(x > 0, [&] { Return(val<int8_t>(static_cast<int8_t>(-1))); });
	return val<uint8_t>(static_cast<uint8_t>(1));
}

/// The error of running @p function: a tracer reports it when it compiles, the interpreter when the exit is reached.
template <typename Result>
std::string exitError(const NautilusEngine& engine, val<Result> (*function)(val<int64_t>)) {
	try {
		auto compiled = engine.registerFunction(function);
		compiled(3);
	} catch (const std::exception& e) {
		return e.what();
	}
	return "";
}

} // namespace

TEST_CASE("Explicit control flow: an exit without a place to go is an error", "[explicit-control-flow]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		using Catch::Matchers::ContainsSubstring;
		using Catch::Matchers::StartsWith;
		const auto file = ContainsSubstring("ExplicitControlFlowTest.cpp:");
		CHECK_THAT(exitError(engine, cfBreakThroughRegion), StartsWith("NAUT-T005") && ContainsSubstring("region()"));
		CHECK_THAT(exitError(engine, cfReturnThroughRegion), StartsWith("NAUT-T005") && ContainsSubstring("region()"));
		CHECK_THAT(exitError(engine, cfBreakOutsideLoop), StartsWith("NAUT-T005") && ContainsSubstring("loop"));
		CHECK_THAT(exitError(engine, cfBreakInHelperWithoutLoop), StartsWith("NAUT-T005") && ContainsSubstring("loop"));
		CHECK_THAT(exitError(engine, cfContinueOutsideLoop),
		           StartsWith("NAUT-T005") && ContainsSubstring("Continue()") && ContainsSubstring("loop"));
		CHECK_THAT(exitError(engine, cfContinueThroughRegion),
		           StartsWith("NAUT-T005") && ContainsSubstring("Continue()") && ContainsSubstring("region()"));
		// a value of another type is not converted silently
		CHECK_THAT(exitError(engine, cfReturnNarrow),
		           StartsWith("NAUT-T005") && file &&
		               ContainsSubstring("Return() of an i32 in a function that returns an i64"));
		CHECK_THAT(exitError(engine, cfReturnNothingForValue),
		           StartsWith("NAUT-T005") && file &&
		               ContainsSubstring("Return() of nothing in a function that returns an i64"));
		CHECK_THAT(exitError(engine, cfReturnOtherSign), StartsWith("NAUT-T005") && file);
	});
}

// The interpreter has no loop header to tell from the body, so only the tracer reports these.
TEST_CASE("Explicit control flow: an exit in the condition of a loop is an error", "[explicit-control-flow]") {
	testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    using Catch::Matchers::ContainsSubstring;
		    using Catch::Matchers::StartsWith;
		    CHECK_THAT(exitError(engine, cfBreakInCondition),
		               StartsWith("NAUT-T005") && ContainsSubstring("Break() in the condition of a loop"));
		    CHECK_THAT(exitError(engine, cfContinueInCondition),
		               StartsWith("NAUT-T005") && ContainsSubstring("Continue() in the condition of a loop"));
	    },
	    false);
}

// Without an engine there is no function to return from.
TEST_CASE("Explicit control flow: Return() outside of an engine is an error", "[explicit-control-flow]") {
	using Catch::Matchers::ContainsSubstring;
	CHECK_THROWS_WITH(explicitReturn(val<int64_t>(-4)),
	                  ContainsSubstring("NAUT-T005") &&
	                      ContainsSubstring("Return() outside of a function that the engine runs"));
	// the path without a Return() is an ordinary call
	CHECK(nautilus::details::RawValueResolver<int64_t>::getRawValue(explicitReturn(val<int64_t>(4))) == 8);
}

TEST_CASE("Explicit control flow: an engine works on after an exit failed", "[explicit-control-flow]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		CHECK_THROWS(engine.registerFunction(cfReturnNarrow)(3));
		auto compiled = engine.registerFunction(cfReturnNested);
		CHECK(compiled(9) == 300);
	});
}

} // namespace nautilus::engine
