#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/specialization/profile.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>

// A ConditionProfile is not an operation of its own: once it has counts, they are the probability of the branch that
// tests the condition (docs/plans/nautilus-0.4/04-extensions.md §4), which NIR keeps in the `prob` word of the `condbr`.

namespace nautilus::engine {
namespace {

#ifdef ENABLE_TRACING
/// The probabilities of the conditional branches of a module, as numbers from 0 to 1.
std::vector<double> branchProbabilities(const CompiledModule& compiled) {
	const auto loaded = nir::loadImage(saveModule(compiled));
	REQUIRE(loaded.module);
	const auto text = nir::print(*loaded.module);
	INFO(text);
	std::vector<double> result;
	for (size_t at = text.find(" prob "); at != std::string::npos; at = text.find(" prob ", at + 1)) {
		result.push_back(static_cast<double>(std::stoull(text.substr(at + 6))) / 0xFFFFFFFEull);
	}
	return result;
}

TEST_CASE("a condition profile becomes the probability of the branch", "[specialization][profile]") {
	ConditionProfile profile;
	for (int i = 0; i < 100; ++i) {
		ConditionProfile::profile(&profile, i < 90);
	}
	REQUIRE(profile.isValid());
	for (const auto& backend : nautilus::testing::availableBackends()) {
		if (backend.starts_with("legacy-") || backend.starts_with("nir-")) {
			continue; // the 0.3 tracer keeps no NIR to save
		}
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend, [](Options&) {});
			auto module = engine.createModule();
			module.registerFunction<val<int64_t>(val<int64_t>)>("f", [&](val<int64_t> x) {
				val<int64_t> result = x;
				if (profile.eval(x > 10)) {
					result = x * 3;
				}
				return result;
			});
			auto compiled = module.compile();
			auto f = compiled.getFunction<int64_t(int64_t)>("f");
			CHECK(f(11) == 33);
			CHECK(f(10) == 10);
			const auto probabilities = branchProbabilities(compiled);
			REQUIRE(probabilities.size() == 1);
			CHECK_THAT(probabilities[0], Catch::Matchers::WithinAbs(0.9, 1e-6));
		}
	}
}
#endif

} // namespace
} // namespace nautilus::engine
