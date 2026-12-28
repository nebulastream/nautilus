#include "AssumptionPass.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include <catch2/catch_all.hpp>

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)

#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/FunctionSlice.hpp"
#include <atomic>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// The variants of a hot function that rely on the sign of an argument (docs/plans/nautilus-0.4/20-function-tiering.md
// §5.4): the engine proposes the range, and the assumption pass of this plugin folds what it decides.

namespace nautilus::engine {

namespace {

using namespace std::chrono_literals;

/// The branch goes with an `n` that is not negative.
val<int64_t> variantStep(val<int64_t> n, val<int64_t> x) {
	val<int64_t> result = x;
	if (n < 0) {
		result = 0 - x;
	}
	return result + n;
}

int64_t stepOf(int64_t n, int64_t x) {
	return (n < 0 ? -x : x) + n;
}

/// The division needs no check of a divisor that is positive.
val<int64_t> variantRatio(val<int64_t> x, val<int64_t> divisor) {
	return x / divisor;
}

/// No sign decides anything here.
val<int64_t> variantSum(val<int64_t> a, val<int64_t> b) {
	return a + b;
}

/// A `tbc` under a second name, so that an engine has two tiers in every build, which keeps the modules it compiles.
class SecondTier : public compiler::CompilationBackend {
public:
	std::unique_ptr<compiler::Executable>
	compile(const compiler::CompilationUnit& unit, const compiler::DumpHandler& dumpHandler,
	        const engine::Options& options, compiler::CompilationStatistics* statistics,
	        const compiler::nirbackend::CancellationToken* cancellation) const override {
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			texts_.push_back(nir::print(*unit.module));
			module_ = unit.module;
		}
		return delegate().compile(unit, dumpHandler, options, statistics, cancellation);
	}
	[[nodiscard]] compiler::ExceptionPropagationMode getExceptionPropagationMode() const override {
		return delegate().getExceptionPropagationMode();
	}
	std::vector<std::string> texts() const {
		const std::lock_guard<std::mutex> lock(mutex_);
		return texts_;
	}
	std::shared_ptr<const nir::Module> lastModule() const {
		const std::lock_guard<std::mutex> lock(mutex_);
		return module_;
	}

private:
	static const compiler::CompilationBackend& delegate() {
		return *compiler::CompilationBackendRegistry::getInstance()->getBackend("tbc");
	}
	mutable std::mutex mutex_;
	mutable std::vector<std::string> texts_;
	mutable std::shared_ptr<const nir::Module> module_;
};

struct Tier1 {
	std::string name;
	const SecondTier* backend;
};

Tier1 registerSecondTier() {
	static std::atomic<int> counter {0};
	auto name = "zz-variant-tier-" + std::to_string(counter.fetch_add(1));
	auto backend = std::make_unique<SecondTier>();
	const auto* registered = backend.get();
	compiler::CompilationBackendRegistry::getInstance()->registerBackend(name, std::move(backend));
	return {name, registered};
}

Options variantOptions(const std::string& tier1, int hotThreshold) {
	Options options;
	options.setOption("engine.tier0.backend", std::string("tbc"));
	options.setOption("engine.tier1.backend", tier1);
	options.setOption("engine.tiered.promotionThreads", 1);
	options.setOption("engine.tiered.hotThreshold", hotThreshold);
	return options;
}

constexpr int64_t MAX = std::numeric_limits<int64_t>::max();

} // namespace

TEST_CASE("A hot function gets a variant for the sign its arguments have in common", "[specialization][variants]") {
	specialization::registerAssumptionPass();
	REQUIRE(passes::rangeFolder() != nullptr);
	const auto tier1 = registerSecondTier();
	NautilusEngine engine(variantOptions(tier1.name, 4));
	auto module = engine.createModule();
	module.registerFunction("step", variantStep);
	module.registerFunction("ratio", variantRatio);
	module.registerFunction("sum", variantSum);
	auto compiled = module.compile();

	SECTION("a branch on the sign") {
		auto step = compiled.getFunction<int64_t(int64_t, int64_t)>("step");
		for (int64_t i = 1; i <= 4; ++i) {
			REQUIRE(step(i, -i) == stepOf(i, -i)); // n is positive on every call, x is negative
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("step");
		REQUIRE(status.tier == Tier::tier1);
		REQUIRE(status.variants.size() == 1);
		// only the sign of n steers the function
		REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, 1, MAX}});
		const auto statistics = compiled.functionStatistics("step");
		REQUIRE(statistics.size() == 2);
		REQUIRE(std::get<std::string>(*statistics[1]->find("tiering.variant")) ==
		        "#0 in [1, 9223372036854775807]");
		REQUIRE(std::get<int64_t>(*statistics[1]->find("tiering.foldedBranches")) == 1);
		const auto texts = tier1.backend->texts();
		REQUIRE(texts.size() == 2);
		INFO(texts[1]);
		REQUIRE(texts[0].find("condbr") != std::string::npos);
		REQUIRE(texts[1].find("condbr") == std::string::npos);

		// the variant runs the calls it was made for, the unspecialized code the others
		REQUIRE(step(1000, 5) == 1005);
		REQUIRE(step(MAX - 1, 1) == MAX);
		REQUIRE(compiled.functionStatus("step").guardFailures == 0);
		REQUIRE(step(-5, 7) == -12);
		REQUIRE(step(0, 7) == 7);
		REQUIRE(compiled.functionStatus("step").guardFailures == 2);
		// (a range is not a constant: the calls that miss it get no variant of their own)
		for (int i = 0; i < 20; ++i) {
			REQUIRE(step(-1, i) == stepOf(-1, i));
		}
		REQUIRE(engine.waitForPromotions(30s));
		REQUIRE(compiled.functionStatus("step").variants.size() == 1);
	}
	SECTION("the check of a divisor") {
		auto ratio = compiled.getFunction<int64_t(int64_t, int64_t)>("ratio");
		const int64_t values[] = {-40, 60, -80, 100};
		for (int64_t i = 0; i < 4; ++i) {
			REQUIRE(ratio(values[i], i + 2) == values[i] / (i + 2));
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("ratio");
		REQUIRE(status.variants.size() == 1);
		REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{1, 1, MAX}});
		REQUIRE(ratio(-9, 3) == -3);
		REQUIRE(compiled.functionStatus("ratio").guardFailures == 0);
		// what the variant does not check, the guard keeps away from it
		REQUIRE_THROWS_AS(ratio(1, 0), ArithmeticException);
		REQUIRE_THROWS_AS(ratio(std::numeric_limits<int64_t>::min(), -1), ArithmeticException);
		REQUIRE(ratio(9, -3) == -3);
		REQUIRE(compiled.functionStatus("ratio").guardFailures == 3);
	}
	SECTION("a sign that decides nothing makes no variant") {
		auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");
		for (int64_t i = 1; i <= 4; ++i) {
			REQUIRE(sum(i, i) == 2 * i);
		}
		REQUIRE(compiled.waitForPromotion(30s));
		REQUIRE(compiled.functionStatus("sum").tier == Tier::tier1);
		REQUIRE(compiled.functionStatus("sum").variants.empty());
		REQUIRE(tier1.backend->texts().size() == 1);
	}
}

TEST_CASE("The slice of a function folds what the range of a parameter decides", "[specialization][variants]") {
	specialization::registerAssumptionPass();
	const auto tier1 = registerSecondTier();
	Options options;
	options.setOption("engine.backend", tier1.name);
	NautilusEngine engine(options);
	auto built = engine.createModule();
	built.registerFunction("step", variantStep);
	(void) built.compile();
	const auto module = tier1.backend->lastModule();
	REQUIRE(module != nullptr);

	const passes::ParameterConstraint notNegative[] = {{0, 0, MAX}};
	passes::SliceReport report;
	const auto slice = passes::sliceFunction(*module, 0, notNegative, &report);
	REQUIRE(nir::verify(slice).empty());
	INFO(nir::print(slice));
	REQUIRE(report.folded.branches == 1);
	REQUIRE(nir::print(slice).find("condbr") == std::string::npos);
	REQUIRE(passes::decisiveConstraints(*module, 0, notNegative) == 1);

	// a range that leaves both sides of the branch open decides nothing
	const passes::ParameterConstraint open[] = {{0, -10, 10}};
	REQUIRE(passes::decisiveConstraints(*module, 0, open) == 0);
	const passes::ParameterConstraint data[] = {{1, 0, MAX}};
	REQUIRE(passes::decisiveConstraints(*module, 0, data) == 0);
	// together with a constant: each is kept for what it decides
	const passes::ParameterConstraint negative[] = {{1, 7, 7}, {0, std::numeric_limits<int64_t>::min(), -1}};
	REQUIRE(passes::decisiveConstraints(*module, 0, negative) == 0b10);
}

} // namespace nautilus::engine

#endif
