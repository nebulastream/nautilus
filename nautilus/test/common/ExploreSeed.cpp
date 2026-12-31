#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <iostream>
#include <string>

namespace nautilus::testing {
namespace {

/// Every test process explores the branches of the functions it traces in a random order (`tracing.exploreSeed`), so
/// that each run compares other paths after a merge. The seed is the one of Catch2: `--rng-seed <n>` repeats a run,
/// and a tracing error names it. `NAUTILUS_EXPLORE_SEED` set before the run wins, 0 keeps the fixed order. A test whose
/// reference files hold the trace of the fixed order sets `tracing.exploreSeed` to 0.
class ExploreSeed : public Catch::EventListenerBase {
public:
	using EventListenerBase::EventListenerBase;

	void testRunStarting(const Catch::TestRunInfo&) override {
		const char* value = std::getenv("NAUTILUS_EXPLORE_SEED");
		if (value == nullptr || *value == '\0') {
			// a seed of 0 is the fixed order: Catch2 seeds start at 1 in practice, 0 is mapped to 1
			const auto seed = static_cast<int>(Catch::rngSeed() & 0x7fffffff);
			::setenv("NAUTILUS_EXPLORE_SEED", std::to_string(seed == 0 ? 1 : seed).c_str(), 1);
		}
		std::cerr << "Exploration seed: " << std::getenv("NAUTILUS_EXPLORE_SEED") << "\n";
	}
};

} // namespace

CATCH_REGISTER_LISTENER(ExploreSeed)

} // namespace nautilus::testing
