#include "nautilus/config.hpp"

#ifdef ENABLE_TRACING

#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace nautilus::engine {

namespace {

val<int64_t> srSumInt64(val<int64_t*> array, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + array[i];
	}
	return sum;
}

// A 32-bit induction variable: the index is cast before it is scaled.
val<int32_t> srSumInt32(val<int32_t*> array, val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sum = sum + array[i];
	}
	return sum;
}

// Two arrays indexed in one loop: two rewrites on the same loop header.
val<int64_t> srDotProduct(val<int64_t*> a, val<int64_t*> b, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + a[i] * b[i];
	}
	return sum;
}

std::vector<std::string> backends() {
	std::vector<std::string> result;
#ifdef ENABLE_BC_BACKEND
	result.emplace_back("bc");
#endif
#ifdef ENABLE_TBC_BACKEND
	result.emplace_back("tbc");
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	result.emplace_back("asmjit");
#endif
#ifdef ENABLE_MLIR_BACKEND
	result.emplace_back("mlir");
#endif
	return result;
}

Options strengthReductionOptions(const std::string& backend) {
	Options options;
	options.setOption("engine.backend", backend);
	options.setOption("ir.enableStrengthReduction", true);
	// The pass shares its rewriter with the rest of the cleanup group, so a
	// change it makes behind the rewriter's back surfaces in a later pass.
	options.setOption("ir.verifyAfterEachPass", true);
	options.setOption("ir.failOnVerifyError", true);
	options.setOption("ir.passStatistics", true);
	return options;
}

int64_t strengthReductionChanges(const compiler::CompilationStatistics& statistics) {
	const auto* changes = statistics.find("irPasses.StrengthReduction.changes");
	return changes == nullptr ? 0 : std::get<int64_t>(*changes);
}

} // namespace

TEST_CASE("Strength reduction rewrites array loops correctly inside the cleanup group") {
	for (const auto& backend : backends()) {
		DYNAMIC_SECTION(backend) {
			NautilusEngine engine(strengthReductionOptions(backend));

			SECTION("64-bit index") {
				auto fn = engine.registerFunction(srSumInt64);
				int64_t data[] = {1, 2, 3, 4, 5, 6, 7};
				REQUIRE(fn(data, 7) == 28);
				REQUIRE(fn(data, 0) == 0);
				REQUIRE(strengthReductionChanges(*fn.getStatistics()) > 0);
			}
			SECTION("32-bit index") {
				auto fn = engine.registerFunction(srSumInt32);
				int32_t data[] = {10, -3, 7, 1};
				REQUIRE(fn(data, 4) == 15);
				REQUIRE(strengthReductionChanges(*fn.getStatistics()) > 0);
			}
			SECTION("two arrays in one loop") {
				auto fn = engine.registerFunction(srDotProduct);
				int64_t a[] = {1, 2, 3, 4};
				int64_t b[] = {5, 6, 7, 8};
				REQUIRE(fn(a, b, 4) == 70);
				REQUIRE(strengthReductionChanges(*fn.getStatistics()) > 0);
			}
		}
	}
}

} // namespace nautilus::engine

#endif
