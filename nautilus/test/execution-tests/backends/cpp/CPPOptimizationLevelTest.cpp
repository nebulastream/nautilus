#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace nautilus::engine {

namespace {

// Signed overflow wraps and memory is untyped in Nautilus; in C++ neither is defined, so an optimizing compiler could
// tell if the generated source relied on it.
val<bool> overflows(val<int32_t> x) {
	return x + 1 < x;
}

val<int32_t> writesThroughOtherType(val<int32_t*> memory) {
	*memory = val<int32_t>(1);
	*static_cast<val<float*>>(static_cast<val<void*>>(memory)) = val<float>(2.0f);
	return *memory;
}

val<int64_t> sum(val<int32_t*> values, val<int32_t> count) {
	val<int64_t> result = 0;
	for (val<int32_t> i = 0; i < count; i = i + 1) {
		val<int32_t> value = values[i];
		result = result + static_cast<val<int64_t>>(value);
	}
	return result;
}

// The product rounds before the addition; one fused instruction would not.
val<double> multiplyAdd(val<double> a, val<double> b, val<double> c) {
	return a * b + c;
}

Options cppOptions(std::optional<int> level, bool debug = false) {
	Options options;
	options.setOption("engine.backend", std::string("cpp"));
	options.setOption("debug", debug);
	if (level) {
		options.setOption("optimizationLevel", *level);
	}
	return options;
}

int64_t usedLevel(const Options& options) {
	NautilusEngine engine(options);
	auto function = engine.registerFunction(overflows);
	const auto* level = function.getStatistics()->find("cpp.optimizationLevel");
	REQUIRE(level != nullptr);
	return std::get<int64_t>(*level);
}

} // namespace

TEST_CASE("CPP backend optimizes unless told otherwise") {
	REQUIRE(usedLevel(cppOptions(std::nullopt)) == 1);
	REQUIRE(usedLevel(cppOptions(std::nullopt, true)) == 0);
	REQUIRE(usedLevel(cppOptions(3)) == 3);
	REQUIRE(usedLevel(cppOptions(2, true)) == 2);
}

TEST_CASE("CPP backend keeps the semantics of Nautilus at every optimization level") {
	const int level = GENERATE(0, 1, 2, 3);
	CAPTURE(level);
	NautilusEngine engine(cppOptions(level));

	auto wraps = engine.registerFunction(overflows);
	REQUIRE(wraps(std::numeric_limits<int32_t>::max()));
	REQUIRE_FALSE(wraps(1));

	alignas(8) int32_t memory = 0;
	REQUIRE(engine.registerFunction(writesThroughOtherType)(&memory) == 0x40000000);

	std::vector<int32_t> values(1000);
	int64_t expected = 0;
	for (size_t i = 0; i < values.size(); ++i) {
		values[i] = static_cast<int32_t>(i * 2654435761u);
		expected += values[i];
	}
	REQUIRE(engine.registerFunction(sum)(values.data(), static_cast<int32_t>(values.size())) == expected);

	// (1 + e)(1 - e) = 1 - e^2 rounds to 1, so the rest is 0; fused it is -e^2
	const double e = std::numeric_limits<double>::epsilon();
	REQUIRE(engine.registerFunction(multiplyAdd)(1.0 + e, 1.0 - e, -1.0) == 0.0);
}

} // namespace nautilus::engine
