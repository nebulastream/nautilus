#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/function.hpp"
#include "nautilus/static.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

// A function that is larger than a backend can encode: it compiles and computes the right result, or the compilation
// fails with what is too large. tbc numbers registers and call sites with 16 bits.

namespace nautilus::engine {

namespace {

int64_t addOne(int64_t x) {
	return x + 1;
}

/// `count` values that are all alive at once, then their sum.
template <int count>
val<int64_t> manyLiveValues(val<int64_t> x) {
	std::vector<val<int64_t>> values;
	values.reserve(count);
	for (static_val<int> i = 0; i < count; ++i) {
		values.push_back(x + static_cast<int64_t>(i));
	}
	val<int64_t> sum = 0;
	for (static_val<int> i = 0; i < count; ++i) {
		sum = sum + values[i];
	}
	return sum;
}

/// `count` calls of a native function, each a call site of its own.
template <int count>
val<int64_t> manyCalls(val<int64_t> x) {
	for (static_val<int> i = 0; i < count; ++i) {
		x = invoke(addOne, x);
	}
	return x;
}

int64_t sumOfLiveValues(int64_t x, int64_t count) {
	return count * x + count * (count - 1) / 2;
}

template <typename Compile>
void compilesOrSaysWhy(const std::string& backend, const char* limit, int64_t expected, Compile&& compile) {
	auto engine = testing::makeEngine(backend);
	try {
		auto function = compile(engine);
		// a backend without that limit, or one that got along with less
		CHECK(function(3) == expected);
	} catch (const std::exception& e) {
		CHECK_THAT(e.what(), Catch::Matchers::ContainsSubstring(limit));
	}
	// and the engine goes on
	CHECK(engine.registerFunction(manyCalls<2>)(1) == 3);
}

} // namespace

#ifdef ENABLE_TRACING
TEST_CASE("Backend limits: within the limits of tbc", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			CHECK(engine.registerFunction(manyLiveValues<5000>)(3) == sumOfLiveValues(3, 5000));
			CHECK(engine.registerFunction(manyCalls<5000>)(3) == 5003);
		}
	}
}

TEST_CASE("Backend limits: more registers than tbc can number", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			compilesOrSaysWhy(backend, "tbc: function requires more than 65534 registers", sumOfLiveValues(3, 70000),
			                  [](NautilusEngine& engine) { return engine.registerFunction(manyLiveValues<70000>); });
		}
	}
}

TEST_CASE("Backend limits: more call sites than tbc can number", "[limits]") {
	for (const auto& backend : testing::availableBackends({"tbc"})) {
		DYNAMIC_SECTION(backend) {
			compilesOrSaysWhy(backend, "tbc: too many call sites in program", 70003,
			                  [](NautilusEngine& engine) { return engine.registerFunction(manyCalls<70000>); });
		}
	}
}
#endif

} // namespace nautilus::engine
