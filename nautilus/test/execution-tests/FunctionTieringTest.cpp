#include "catch2/catch_test_macros.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <catch2/catch_all.hpp>

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)

#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/FunctionSlice.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// The tests of function-based tiering (docs/plans/nautilus-0.4/20-function-tiering.md §8): a function is counted by
// its handles, promoted alone when it is hot, and specialized for the integer arguments it is called with. Tier 1 is a
// `tbc` wrapped in a probe that records what every promotion compiles, so a test sees which functions a compile had and
// which parameters were bound.

namespace nautilus::engine {

namespace {

using namespace std::chrono_literals;

val<int32_t> tieringAddOne(val<int32_t> x) {
	return x + 1;
}

val<int64_t> tieringSum(val<int64_t> a, val<int64_t> b) {
	return a + b;
}

/// What `mode` selects is decided once the parameter is a constant.
val<int64_t> tieringScale(val<int32_t> mode, val<int64_t> x) {
	val<int64_t> result = x;
	if (mode == 0) {
		result = x + 1;
	} else if (mode == 1) {
		result = x * 2;
	} else {
		result = x - 7;
	}
	return result;
}

int64_t scaleOf(int32_t mode, int64_t x) {
	return mode == 0 ? x + 1 : mode == 1 ? x * 2 : x - 7;
}

/// Each parameter decides a branch of its own.
val<int32_t> tieringNarrow(val<uint8_t> small, val<bool> flag, val<int16_t> negative) {
	val<int32_t> result = 0;
	if (small == 200) {
		result = result + 1;
	}
	if (flag) {
		result = result + 2;
	}
	if (negative == -3) {
		result = result + 4;
	}
	return result;
}

int32_t narrowOf(uint8_t small, bool flag, int16_t negative) {
	return (small == 200 ? 1 : 0) + (flag ? 2 : 0) + (negative == -3 ? 4 : 0);
}

/// Only both parameters together decide the branch.
val<int64_t> tieringBoth(val<int32_t> a, val<int32_t> b, val<int64_t> x) {
	val<int64_t> result = x;
	if (a == 1 && b == 2) {
		result = x * 10;
	}
	return result;
}

val<int64_t> tieringInnerBody(val<int64_t> x) {
	return x * 3;
}
auto tieringInner = NautilusFunction {"tiering_inner", tieringInnerBody};

val<int64_t> tieringOuter(val<int64_t> x) {
	return tieringInner(x) + 1;
}

// A function that calls itself with another mode than it was called with.
val<int32_t> tieringRecursiveBody(val<int32_t> mode, val<int32_t> n);
auto tieringRecursive = NautilusFunction {"tiering_recursive", tieringRecursiveBody};
val<int32_t> tieringRecursiveBody(val<int32_t> mode, val<int32_t> n) {
	val<int32_t> result = n;
	if (mode == 1) {
		result = n * 100;
	}
	if (n > 0) {
		result = result + tieringRecursive(mode - 1, n - 1);
	}
	return result;
}
int32_t recursiveOf(int32_t mode, int32_t n) {
	return (mode == 1 ? n * 100 : n) + (n > 0 ? recursiveOf(mode - 1, n - 1) : 0);
}

val<int64_t> tieringCountDownBody(val<int64_t> n);
auto tieringCountDown = NautilusFunction {"tiering_count_down", tieringCountDownBody};
val<int64_t> tieringCountDownBody(val<int64_t> n) {
	if (n <= 0) {
		return 0;
	}
	return n + tieringCountDown(n - 1);
}

// A loop that the bound mode leaves early: the block of the early return is between the blocks of the loop.
val<int64_t> tieringStrictSum(val<int32_t> mode, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		if (i == 5) {
			if (mode == 1) {
				return -1;
			}
		}
		if (i == 7) {
			sum = sum + 3;
		}
		sum = sum + i;
	}
	return sum;
}
int64_t strictSumOf(int32_t mode, int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		if (i == 5 && mode == 1) {
			return -1;
		}
		sum += (i == 7 ? 3 : 0) + i;
	}
	return sum;
}

val<double> tieringHalf(val<double> x, val<int64_t*> counter) {
	*counter = *counter + 1;
	return x / 2;
}

void tieringThrowIfNegative(int64_t value) {
	if (value < 0) {
		throw std::runtime_error("negative value");
	}
}

val<int64_t> tieringChecked(val<int64_t> x) {
	invoke(tieringThrowIfNegative, x);
	return x + 1;
}

/// Opens once; a waiter also wakes when its compile is cancelled.
class Gate {
public:
	explicit Gate(bool open) : open_(open) {
	}
	void open() {
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			open_ = true;
		}
		changed_.notify_all();
	}
	void wait(const compiler::nirbackend::CancellationToken* cancellation) {
		std::unique_lock<std::mutex> lock(mutex_);
		while (!open_ && !(cancellation != nullptr && cancellation->cancelled())) {
			changed_.wait_for(lock, 1ms);
		}
	}

private:
	std::mutex mutex_;
	std::condition_variable changed_;
	bool open_;
};

/// One compile that the probe saw.
struct SeenUnit {
	std::vector<std::string> functions;
	std::string text;
};

struct Probe {
	explicit Probe(bool open = true) : gate(open) {
	}
	std::atomic<int> entered {0};
	std::atomic<int> completed {0};
	std::atomic<int> cancelled {0};
	std::atomic<bool> fail {false};
	Gate gate;

	std::vector<SeenUnit> units() const {
		const std::lock_guard<std::mutex> lock(mutex);
		return seen;
	}
	void record(const nir::Module& module) {
		SeenUnit unit;
		for (const auto& function : module.functions) {
			unit.functions.emplace_back(module.name(function.nameId));
		}
		unit.text = nir::print(module);
		const std::lock_guard<std::mutex> lock(mutex);
		seen.push_back(std::move(unit));
	}

private:
	mutable std::mutex mutex;
	std::vector<SeenUnit> seen;
};

/// A `tbc` that records the module of every compile, can wait on a gate and can throw.
class ProbeBackend : public compiler::CompilationBackend {
public:
	explicit ProbeBackend(std::shared_ptr<Probe> probe) : probe_(std::move(probe)) {
	}

	std::unique_ptr<compiler::Executable>
	compile(const compiler::CompilationUnit& unit, const compiler::DumpHandler& dumpHandler,
	        const engine::Options& options, compiler::CompilationStatistics* statistics,
	        const compiler::nirbackend::CancellationToken* cancellation) const override {
		// read first: a test that sees this compile enter may let the next one fail
		const bool fail = probe_->fail.load();
		probe_->entered.fetch_add(1);
		probe_->record(*unit.module);
		// every unit of a promotion is checked, also where the options of a test do not ask for it
		if (const auto diagnostics = nir::verify(*unit.module); !diagnostics.empty()) {
			throw std::logic_error("the unit of a promotion does not verify: " + diagnostics.front().message + "\n" +
			                       nir::print(*unit.module));
		}
		if (fail) {
			throw std::runtime_error("injected");
		}
		probe_->gate.wait(cancellation);
		auto executable = delegate().compile(unit, dumpHandler, options, statistics, cancellation);
		(executable ? probe_->completed : probe_->cancelled).fetch_add(1);
		return executable;
	}
	[[nodiscard]] compiler::ExceptionPropagationMode getExceptionPropagationMode() const override {
		return delegate().getExceptionPropagationMode();
	}

private:
	static const compiler::CompilationBackend& delegate() {
		return *compiler::CompilationBackendRegistry::getInstance()->getBackend("tbc");
	}
	std::shared_ptr<Probe> probe_;
};

/// Registers a probe backend under a fresh name that sorts after every real backend.
std::string registerProbe(const std::shared_ptr<Probe>& probe) {
	static std::atomic<int> counter {0};
	auto name = "zz-tiering-probe-" + std::to_string(counter.fetch_add(1));
	compiler::CompilationBackendRegistry::getInstance()->registerBackend(name, std::make_unique<ProbeBackend>(probe));
	return name;
}

template <typename Predicate>
bool eventually(Predicate predicate, std::chrono::milliseconds timeout = 10s) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while (!predicate()) {
		if (std::chrono::steady_clock::now() > deadline) {
			return false;
		}
		std::this_thread::sleep_for(1ms);
	}
	return true;
}

/// The options of an engine whose tier 0 is `tbc` and whose tier 1 is the probe, with one promotion worker.
Options tieringOptions(const std::string& tier1, int hotThreshold, const std::string& tier0 = "tbc") {
	Options options;
	options.setOption("engine.tier0.backend", tier0);
	options.setOption("engine.tier1.backend", tier1);
	options.setOption("engine.tiered.promotionThreads", 1);
	options.setOption("engine.tiered.hotThreshold", hotThreshold);
	return options;
}

bool has(const SeenUnit& unit, const std::string& function) {
	return std::find(unit.functions.begin(), unit.functions.end(), function) != unit.functions.end();
}

} // namespace

TEST_CASE("Function Tiering - A Function Is Promoted When It Is Hot", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 5));
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");

	// below the threshold nothing happens: no job, no compile
	for (int i = 0; i < 4; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->entered.load() == 0);
	REQUIRE(compiled.tier() == Tier::tier0);
	REQUIRE(compiled.promotionStatus().state == PromotionState::none);
	auto status = compiled.functionStatus("add_one");
	REQUIRE(status.tier == Tier::tier0);
	REQUIRE(status.promotion.state == PromotionState::none);
	REQUIRE(status.calls == 4);

	// the fifth call makes it hot
	REQUIRE(addOne(41) == 42);
	REQUIRE(compiled.waitForPromotion(30s));
	status = compiled.functionStatus("add_one");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.promotion.state == PromotionState::done);
	REQUIRE(status.calls == 5);
	REQUIRE(addOne(1) == 2);
	REQUIRE(compiled.functionStatus("add_one").calls == 5); // promoted code is not counted

	// the other function is where it was, and so is the module as a whole
	REQUIRE(compiled.functionStatus("sum").tier == Tier::tier0);
	REQUIRE(compiled.functionStatus("sum").promotion.state == PromotionState::none);
	REQUIRE(compiled.tier() == Tier::tier0);
	REQUIRE(compiled.promotionStatus().state == PromotionState::none);
	REQUIRE(sum(3, 4) == 7);

	// one compile (the value varied, so there is no variant), of the hot function alone
	const auto units = probe->units();
	REQUIRE(units.size() == 1);
	REQUIRE(units[0].functions == std::vector<std::string> {"add_one"});
}

TEST_CASE("Function Tiering - The Module Is Tier 1 Once Every Function Is", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 3);
	options.setOption("engine.tiered.specialize", false);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");
	for (int i = 0; i < 3; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.tier() == Tier::tier0);
	for (int i = 0; i < 3; ++i) {
		REQUIRE(sum(i, 1) == i + 1);
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.tier() == Tier::tier1);
	REQUIRE(compiled.promotionStatus().state == PromotionState::done);
	REQUIRE(probe->entered.load() == 2);
	REQUIRE(addOne(7) == 8);
	REQUIRE(sum(7, 8) == 15);
}

TEST_CASE("Function Tiering - The Default Policy Promotes A Function After 32 Calls", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	Options options;
	options.setOption("engine.tier0.backend", std::string("tbc"));
	options.setOption("engine.tier1.backend", registerProbe(probe));
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	for (int i = 0; i < 31; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->entered.load() == 0);
	REQUIRE(addOne(31) == 32);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("add_one").tier == Tier::tier1);
	REQUIRE(compiled.tier() == Tier::tier1);
}

TEST_CASE("Function Tiering - The Promotion Compiles The Function And What It Calls", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 2);
	options.setOption("engine.tiered.specialize", false);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("outer", tieringOuter);
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	auto outer = compiled.getFunction<int64_t(int64_t)>("outer");
	REQUIRE(outer(1) == 4);
	REQUIRE(outer(2) == 7);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("outer").tier == Tier::tier1);
	REQUIRE(outer(5) == 16);
	const auto units = probe->units();
	REQUIRE(units.size() == 1);
	REQUIRE(units[0].functions.size() == 2);
	REQUIRE(has(units[0], "outer"));
	REQUIRE_FALSE(has(units[0], "add_one"));
	REQUIRE_FALSE(has(units[0], "sum"));
	// the functions that were left out still run
	REQUIRE(compiled.getFunction<int32_t(int32_t)>("add_one")(1) == 2);
	REQUIRE(compiled.getFunction<int64_t(int64_t, int64_t)>("sum")(1, 2) == 3);
}

TEST_CASE("Function Tiering - A Function Whose Arguments Do Not Change Gets A Specialized Variant",
          "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 4));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	for (int64_t x = 0; x < 4; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x)); // the mode is 1 on every call, the value is not
	}
	REQUIRE(compiled.waitForPromotion(30s));
	auto status = compiled.functionStatus("scale");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.promotion.state == PromotionState::done);
	REQUIRE(status.variants.size() == 1);
	REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, 1, 1}});
	REQUIRE(status.guardFailures == 0);

	// two compiles: the function as it is, and the variant, which has neither the comparisons nor the branches
	const auto units = probe->units();
	REQUIRE(units.size() == 2);
	REQUIRE(units[0].text.find("cmp.eq %0") != std::string::npos);
	REQUIRE(units[0].text.find("condbr") != std::string::npos);
	INFO(units[1].text);
	REQUIRE(units[1].text.find("cmp.eq") == std::string::npos);
	REQUIRE(units[1].text.find("condbr") == std::string::npos);
	REQUIRE(units[1].text.find("mul %1, 2:i64") != std::string::npos);
	REQUIRE(units[1].text.find("sub %1") == std::string::npos);
	const auto statistics = compiled.functionStatistics("scale");
	REQUIRE(statistics.size() == 2);
	REQUIRE(std::get<int64_t>(*statistics[1]->find("tiering.foldedBranches")) == 2);
	REQUIRE(std::get<int64_t>(*statistics[1]->find("tiering.foldedValues")) == 2);

	// the variant runs the calls it was made for, the unspecialized code every other one
	for (int64_t x = -3; x < 4; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.functionStatus("scale").guardFailures == 0);
	REQUIRE(scale(0, 10) == 11);
	REQUIRE(scale(2, 10) == 3);
	REQUIRE(compiled.functionStatus("scale").guardFailures == 2);
	REQUIRE(scale(1, 10) == 20);
}

TEST_CASE("Function Tiering - Arguments That Vary Are Not Specialized", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 4));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	for (int32_t i = 0; i < 4; ++i) {
		REQUIRE(scale(i % 3, i) == scaleOf(i % 3, i));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("scale").tier == Tier::tier1);
	REQUIRE(compiled.functionStatus("scale").variants.empty());
	REQUIRE(probe->entered.load() == 1);
	for (int32_t i = 0; i < 9; ++i) {
		REQUIRE(scale(i % 3, i) == scaleOf(i % 3, i));
	}
	REQUIRE(compiled.functionStatus("scale").guardFailures == 0);
}

TEST_CASE("Function Tiering - Arguments That Keep Missing Get A Variant Of Their Own", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 3);
	options.setOption("engine.tiered.maxVariants", 2);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	for (int64_t x = 0; x < 3; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("scale").variants.size() == 1);

	// a second mode, three times in a row: the second variant
	for (int64_t x = 0; x < 3; ++x) {
		REQUIRE(scale(0, x) == scaleOf(0, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	auto status = compiled.functionStatus("scale");
	REQUIRE(status.variants.size() == 2);
	REQUIRE(status.variants[1].constraints == std::vector<ArgumentConstraint> {{0, 0, 0}});
	REQUIRE(status.guardFailures == 3);
	REQUIRE(probe->entered.load() == 3);

	// a third mode finds no room: it runs the unspecialized code for good
	for (int64_t x = 0; x < 10; ++x) {
		REQUIRE(scale(2, x) == scaleOf(2, x));
		REQUIRE(scale(1, x) == scaleOf(1, x));
		REQUIRE(scale(0, x) == scaleOf(0, x));
	}
	REQUIRE(engine.waitForPromotions(30s));
	status = compiled.functionStatus("scale");
	REQUIRE(status.variants.size() == 2);
	REQUIRE(status.guardFailures == 13);
	REQUIRE(probe->entered.load() == 3);
}

TEST_CASE("Function Tiering - Arguments That Alternate Get No Further Variant", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 3);
	options.setOption("engine.tiered.maxVariants", 4);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	for (int64_t x = 0; x < 3; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	// never the same mode three times in a row
	for (int32_t i = 0; i < 60; ++i) {
		const int32_t mode = 2 + i % 5;
		REQUIRE(scale(mode, i) == scaleOf(mode, i));
	}
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(compiled.functionStatus("scale").variants.size() == 1);
	REQUIRE(compiled.functionStatus("scale").guardFailures == 60);
	REQUIRE(probe->entered.load() == 2);
}

TEST_CASE("Function Tiering - Narrow, Bool And Negative Arguments Are Bound As They Are", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 2));
	auto module = engine.createModule();
	module.registerFunction("narrow", tieringNarrow);
	auto compiled = module.compile();
	auto narrow = compiled.getFunction<int32_t(uint8_t, bool, int16_t)>("narrow");
	REQUIRE(narrow(200, true, -3) == 7);
	REQUIRE(narrow(200, true, -3) == 7);
	REQUIRE(compiled.waitForPromotion(30s));
	const auto status = compiled.functionStatus("narrow");
	REQUIRE(status.variants.size() == 1);
	REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, 200, 200}, {1, 1, 1}, {2, -3, -3}});
	INFO(probe->units().at(1).text);
	REQUIRE(probe->units().at(1).text.find("condbr") == std::string::npos);
	REQUIRE(narrow(200, true, -3) == 7);
	REQUIRE(compiled.functionStatus("narrow").guardFailures == 0);
	REQUIRE(narrow(200, false, -3) == 5);
	REQUIRE(narrow(201, true, -3) == 6);
	REQUIRE(narrow(200, true, 3) == 3);
	REQUIRE(narrow(56, true, -3) == narrowOf(56, true, -3));
	REQUIRE(compiled.functionStatus("narrow").guardFailures == 4);
}

TEST_CASE("Function Tiering - A Function That Calls Itself Gets No Variant", "[function-tiering]") {
	// The slice has one copy of the function. If that were specialized, the calls of the function to itself would
	// run the specialized code with arguments that no guard has seen.
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 4));
	auto module = engine.createModule();
	module.registerFunction("tiering_recursive", tieringRecursiveBody);
	module.registerFunction("tiering_count_down", tieringCountDownBody);
	auto compiled = module.compile();

	SECTION("with a mode that decides a branch") {
		auto recursive = compiled.getFunction<int32_t(int32_t, int32_t)>("tiering_recursive");
		for (int32_t n = 2; n < 6; ++n) {
			REQUIRE(recursive(1, n) == recursiveOf(1, n));
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("tiering_recursive");
		REQUIRE(status.tier == Tier::tier1);
		REQUIRE(status.variants.empty());
		for (int32_t mode = 0; mode < 3; ++mode) {
			for (int32_t n = 0; n < 6; ++n) {
				REQUIRE(recursive(mode, n) == recursiveOf(mode, n));
			}
		}
	}
	SECTION("with the argument that ends the recursion") {
		auto countDown = compiled.getFunction<int64_t(int64_t)>("tiering_count_down");
		for (int i = 0; i < 4; ++i) {
			REQUIRE(countDown(4) == 10);
		}
		REQUIRE(compiled.waitForPromotion(30s));
		REQUIRE(compiled.functionStatus("tiering_count_down").tier == Tier::tier1);
		REQUIRE(compiled.functionStatus("tiering_count_down").variants.empty());
		REQUIRE(countDown(4) == 10);
		REQUIRE(countDown(3) == 6);
	}
}

TEST_CASE("Function Tiering - A Variant That Leaves A Loop Early Is Valid Code", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto module = engine.createModule();
	module.registerFunction("strict_sum", tieringStrictSum);
	auto compiled = module.compile();
	auto strictSum = compiled.getFunction<int64_t(int32_t, int64_t)>("strict_sum");
	const int32_t mode = GENERATE(0, 1);
	for (int64_t n = 8; n < 11; ++n) {
		REQUIRE(strictSum(mode, n) == strictSumOf(mode, n));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	// the probe verifies the unit of the variant: a promotion that it refused would have failed
	const auto status = compiled.functionStatus("strict_sum");
	REQUIRE(status.promotion.state == PromotionState::done);
	REQUIRE(status.variants.size() == 1);
	REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, mode, mode}});
	for (int32_t m = 0; m < 3; ++m) {
		for (int64_t n = 0; n < 12; ++n) {
			REQUIRE(strictSum(m, n) == strictSumOf(m, n));
		}
	}
}

TEST_CASE("Function Tiering - A Variant Binds Only The Arguments That Steer The Function", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	module.registerFunction("both", tieringBoth);
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();

	SECTION("a value that was the same on every call, but is only data, stays free") {
		auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
		for (int i = 0; i < 3; ++i) {
			REQUIRE(scale(1, 5) == 10);
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("scale");
		REQUIRE(status.variants.size() == 1);
		REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, 1, 1}});
		for (int64_t x = 0; x < 10; ++x) {
			REQUIRE(scale(1, x) == scaleOf(1, x)); // every value runs the variant
		}
		REQUIRE(compiled.functionStatus("scale").guardFailures == 0);
	}
	SECTION("arguments that decide a branch only together are both bound") {
		auto both = compiled.getFunction<int64_t(int32_t, int32_t, int64_t)>("both");
		for (int i = 0; i < 3; ++i) {
			REQUIRE(both(1, 2, 4) == 40);
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("both");
		REQUIRE(status.variants.size() == 1);
		REQUIRE(status.variants[0].constraints == std::vector<ArgumentConstraint> {{0, 1, 1}, {1, 2, 2}});
		REQUIRE(both(1, 2, 5) == 50);
		REQUIRE(both(1, 3, 5) == 5);
		REQUIRE(both(0, 2, 5) == 5);
		REQUIRE(compiled.functionStatus("both").guardFailures == 2);
	}
	SECTION("a function that no argument steers gets no variant, and no compile for one") {
		auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
		for (int i = 0; i < 3; ++i) {
			REQUIRE(addOne(7) == 8);
		}
		REQUIRE(compiled.waitForPromotion(30s));
		const auto status = compiled.functionStatus("add_one");
		REQUIRE(status.tier == Tier::tier1);
		REQUIRE(status.promotion.state == PromotionState::done);
		REQUIRE(status.variants.empty());
		REQUIRE(probe->entered.load() == 1);
		for (int i = 0; i < 20; ++i) {
			REQUIRE(addOne(i) == i + 1);
		}
		REQUIRE(engine.waitForPromotions(30s));
		REQUIRE(probe->entered.load() == 1);
		REQUIRE(compiled.functionStatus("add_one").guardFailures == 0);
	}
}

TEST_CASE("Function Tiering - Only Integer Arguments Are Specialized On", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto module = engine.createModule();
	module.registerFunction("half", tieringHalf);
	auto compiled = module.compile();
	auto half = compiled.getFunction<double(double, int64_t*)>("half");
	int64_t counter = 0;
	for (int i = 0; i < 3; ++i) {
		REQUIRE(half(8.0, &counter) == 4.0); // the same double and the same pointer every time
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("half").tier == Tier::tier1);
	REQUIRE(compiled.functionStatus("half").variants.empty());
	REQUIRE(probe->entered.load() == 1);
	int64_t other = 0;
	REQUIRE(half(3.0, &other) == 1.5);
	REQUIRE(counter == 3);
	REQUIRE(other == 1);
}

TEST_CASE("Function Tiering - engine.tiered.specialize=false Makes No Variant", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 3);
	const bool byCount = GENERATE(true, false);
	if (byCount) {
		options.setOption("engine.tiered.maxVariants", 0);
	} else {
		options.setOption("engine.tiered.specialize", false);
	}
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	for (int64_t x = 0; x < 20; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("scale").tier == Tier::tier1);
	REQUIRE(compiled.functionStatus("scale").variants.empty());
	REQUIRE(probe->entered.load() == 1);
}

TEST_CASE("Function Tiering - promote(name) Promotes One Function", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 1000);
	const bool manual = GENERATE(true, false);
	if (manual) {
		options.setOption("engine.tiered.promotion", std::string("manual"));
	}
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");
	for (int i = 0; i < 10; ++i) {
		REQUIRE(sum(i, i) == 2 * i);
	}
	// the policy `manual` does not count: nothing is ever hot
	REQUIRE(compiled.functionStatus("sum").calls == (manual ? 0 : 10));
	REQUIRE_FALSE(compiled.promote("no_such_function"));
	REQUIRE(compiled.promote("sum"));
	REQUIRE_FALSE(compiled.promote("sum"));
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("sum").tier == Tier::tier1);
	REQUIRE(compiled.functionStatus("sum").promotion.state == PromotionState::done);
	REQUIRE(compiled.functionStatus("add_one").tier == Tier::tier0);
	REQUIRE(probe->entered.load() == 1);
	REQUIRE(probe->units()[0].functions == std::vector<std::string> {"sum"});
	REQUIRE(sum(20, 22) == 42);
	REQUIRE_THROWS_AS(compiled.functionStatus("no_such_function"), std::invalid_argument);
}

TEST_CASE("Function Tiering - promote() Promotes The Whole Module In One Compile", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	// one function is promoted, with a variant, before the module is
	for (int64_t x = 0; x < 3; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("scale").variants.size() == 1);
	REQUIRE(probe->entered.load() == 2);

	REQUIRE(compiled.promote());
	REQUIRE_FALSE(compiled.promote());
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.tier() == Tier::tier1);
	REQUIRE(compiled.promotionStatus().state == PromotionState::done);
	REQUIRE(probe->entered.load() == 3);
	REQUIRE(probe->units()[2].functions.size() == 3);
	for (const auto* name : {"add_one", "sum", "scale"}) {
		const auto status = compiled.functionStatus(name);
		REQUIRE(status.tier == Tier::tier1);
		REQUIRE(status.promotion.state == PromotionState::done);
		// the module's code runs every function now; a variant stays what it was
		REQUIRE(status.variants.size() == (std::string(name) == "scale" ? 1 : 0));
	}
	REQUIRE(compiled.functionStatistics("scale").size() == 2);
	REQUIRE(compiled.functionStatistics("scale")[0] == compiled.getStatistics());
	REQUIRE(scale(0, 5) == 6);
	REQUIRE(compiled.functionStatus("scale").guardFailures == 1);
	// nothing is hot any more, and nothing is promoted twice
	for (int i = 0; i < 20; ++i) {
		REQUIRE(addOne(i) == i + 1);
		REQUIRE(scale(1, i) == scaleOf(1, i));
	}
	REQUIRE_FALSE(compiled.promote("add_one"));
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->entered.load() == 3);
}

TEST_CASE("Function Tiering - The Only Function Of A Module Is Promoted As The Module", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto addOne = engine.registerFunction(tieringAddOne);
	REQUIRE(addOne.tier() == Tier::tier0);
	REQUIRE(std::get<std::string>(*addOne.getStatistics()->find("tier")) == "tier0");
	for (int i = 0; i < 3; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(addOne.waitForPromotion(30s));
	// the executable and the statistics of the function are those of tier 1, as with a promotion of the module
	REQUIRE(addOne.tier() == Tier::tier1);
	REQUIRE(addOne.promotionStatus().state == PromotionState::done);
	REQUIRE(std::get<std::string>(*addOne.getStatistics()->find("tier")) == "tier1");
	REQUIRE(addOne.getStatistics()->find("promotion.timeToTier1Ms") != nullptr);
	REQUIRE(probe->entered.load() == 1);
	REQUIRE(addOne(41) == 42);
	REQUIRE_FALSE(addOne.promote());
}

TEST_CASE("Function Tiering - The Policy eager Promotes The Module As Before", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 1);
	options.setOption("engine.tiered.promotion", std::string("eager"));
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.tier() == Tier::tier1);
	REQUIRE(probe->entered.load() == 1);
	REQUIRE(probe->units()[0].functions.size() == 2);
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	for (int i = 0; i < 10; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->entered.load() == 1);
	// the functions have the status of their module
	const auto status = compiled.functionStatus("add_one");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.promotion.state == PromotionState::done);
	REQUIRE(status.calls == 0);
	REQUIRE_FALSE(compiled.promote("add_one"));
}

TEST_CASE("Function Tiering - A Promotion That Fails Leaves The Function On Tier 0", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	probe->fail.store(true);
	auto options = tieringOptions(registerProbe(probe), 2);
	options.setOption("engine.tiered.specialize", false);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	module.registerFunction("sum", tieringSum);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	REQUIRE(addOne(1) == 2);
	REQUIRE(addOne(2) == 3);
	REQUIRE(compiled.waitForPromotion(30s));
	auto status = compiled.functionStatus("add_one");
	REQUIRE(status.tier == Tier::tier0);
	REQUIRE(status.promotion.state == PromotionState::failed);
	REQUIRE(status.promotion.error == "injected");
	REQUIRE(compiled.promotionStatus().state == PromotionState::failed);
	REQUIRE(compiled.promotionStatus().error == "injected");
	// it is not tried again, and it still runs
	probe->fail.store(false);
	for (int i = 0; i < 10; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->entered.load() == 1);
	// the other function is promoted as usual
	auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");
	REQUIRE(sum(1, 2) == 3);
	REQUIRE(sum(3, 4) == 7);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("sum").tier == Tier::tier1);
}

TEST_CASE("Function Tiering - A Variant That Fails Leaves The Promoted Function", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>(false);
	NautilusEngine engine(tieringOptions(registerProbe(probe), 2));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	REQUIRE(scale(1, 1) == 2);
	REQUIRE(scale(1, 2) == 4);
	// the compile of the function is in the gate; the variant behind it will throw
	REQUIRE(eventually([&] { return probe->entered.load() == 1; }));
	REQUIRE(compiled.promotionStatus().state == PromotionState::running);
	REQUIRE_FALSE(compiled.waitForPromotion(1ms));
	probe->fail.store(true);
	probe->gate.open();
	REQUIRE(compiled.waitForPromotion(30s));
	const auto status = compiled.functionStatus("scale");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.promotion.state == PromotionState::done);
	REQUIRE(status.variants.empty());
	REQUIRE(probe->entered.load() == 2);
	REQUIRE(scale(1, 21) == 42);
	REQUIRE(scale(0, 21) == 22);
}

TEST_CASE("Function Tiering - Dropping The Module Cancels The Promotions Of Its Functions", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>(false);
	NautilusEngine engine(tieringOptions(registerProbe(probe), 2));
	{
		auto module = engine.createModule();
		module.registerFunction("scale", tieringScale);
		auto compiled = module.compile();
		auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
		REQUIRE(scale(1, 1) == 2);
		REQUIRE(scale(1, 2) == 4);
		REQUIRE(eventually([&] { return probe->entered.load() == 1; }));
	}
	// the running compile ends at its gate, the variant behind it never starts
	REQUIRE(engine.waitForPromotions(30s));
	REQUIRE(probe->cancelled.load() == 1);
	REQUIRE(probe->completed.load() == 0);
	REQUIRE(probe->entered.load() == 1);
}

TEST_CASE("Function Tiering - The End Of The Engine Leaves The Functions Where They Are", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	std::optional<CompiledModule> compiled;
	{
		NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
		auto module = engine.createModule();
		module.registerFunction("add_one", tieringAddOne);
		compiled.emplace(module.compile());
	}
	auto addOne = compiled->getFunction<int32_t(int32_t)>("add_one");
	for (int i = 0; i < 10; ++i) {
		REQUIRE(addOne(i) == i + 1);
	}
	REQUIRE_FALSE(compiled->promote("add_one"));
	REQUIRE(compiled->waitForPromotion(30s));
	REQUIRE(compiled->functionStatus("add_one").tier == Tier::tier0);
	REQUIRE(probe->entered.load() == 0);
}

TEST_CASE("Function Tiering - Many Threads Make A Function Hot Once", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 50);
	const bool specialize = GENERATE(false, true);
	options.setOption("engine.tiered.specialize", specialize);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	auto compiled = module.compile();
	const auto shared = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	std::atomic<int> wrong {0};
	std::vector<std::thread> threads;
	threads.reserve(8);
	for (int t = 0; t < 8; ++t) {
		threads.emplace_back([&, t] {
			// a handle of its own in half of the threads, the shared one in the others
			auto own = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
			const auto& scale = t % 2 == 0 ? shared : own;
			for (int64_t x = 0; x < 2000; ++x) {
				const int32_t mode = x < 1000 ? 1 : static_cast<int32_t>((x + t) % 3);
				if (scale(mode, x) != scaleOf(mode, x)) {
					wrong.fetch_add(1);
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	REQUIRE(wrong.load() == 0);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(engine.waitForPromotions(30s));
	const auto status = compiled.functionStatus("scale");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.promotion.state == PromotionState::done);
	// one compile of the function, and at most the variants there is room for
	REQUIRE(probe->entered.load() >= 1);
	REQUIRE(probe->entered.load() <= (specialize ? 3 : 1));
	REQUIRE(status.variants.size() <= 2);
	for (int32_t mode = 0; mode < 3; ++mode) {
		REQUIRE(shared(mode, 5) == scaleOf(mode, 5));
	}
}

TEST_CASE("Function Tiering - A Function Is Promoted From The Interpreter", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3, "interpreter"));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	REQUIRE(compiled.tier() == Tier::interpreted);
	REQUIRE(compiled.functionStatus("scale").tier == Tier::interpreted);
	for (int64_t x = 0; x < 3; ++x) {
		REQUIRE(scale(1, x) == scaleOf(1, x));
	}
	REQUIRE(compiled.waitForPromotion(30s));
	const auto status = compiled.functionStatus("scale");
	REQUIRE(status.tier == Tier::tier1);
	REQUIRE(status.variants.size() == 1);
	REQUIRE(compiled.functionStatus("add_one").tier == Tier::interpreted);
	REQUIRE(compiled.tier() == Tier::interpreted);
	REQUIRE(scale(1, 4) == 8);
	REQUIRE(scale(2, 4) == -3);
	REQUIRE(compiled.getFunction<int32_t(int32_t)>("add_one")(1) == 2);
}

TEST_CASE("Function Tiering - An Exception Passes Through Every Version Of A Function", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 3));
	auto module = engine.createModule();
	module.registerFunction("checked", tieringChecked);
	auto compiled = module.compile();
	auto checked = compiled.getFunction<int64_t(int64_t)>("checked");
	REQUIRE_THROWS_AS(checked(-1), std::runtime_error); // counted like any call
	REQUIRE(checked(1) == 2);
	REQUIRE(checked(2) == 3);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("checked").tier == Tier::tier1);
	REQUIRE_THROWS_AS(checked(-1), std::runtime_error);
	REQUIRE(checked(41) == 42);
}

TEST_CASE("Function Tiering - An Importer Calls The Promoted Code Of A Function", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 2);
	options.setOption("engine.tiered.specialize", false);
	NautilusEngine engine(options);
	auto lib = engine.createModule("tiering.lib");
	lib.registerFunction("scale", tieringScale);
	lib.registerFunction("add_one", tieringAddOne);
	auto library = lib.compile();

	auto query = engine.createModule("tiering.query");
	auto imported = query.importFunction<int64_t(int32_t, int64_t)>("tiering.lib", "scale");
	query.registerFunction<val<int64_t>(val<int64_t>)>(
	    "run", [imported](val<int64_t> x) { return imported(val<int32_t>(1), x) + 1; });
	auto compiled = query.compile();
	auto run = compiled.getFunction<int64_t(int64_t)>("run");
	REQUIRE(run(5) == 11);

	// the exporter's function is promoted alone: the importer's slot follows it
	REQUIRE(library.promote("scale"));
	REQUIRE(library.waitForPromotion(30s));
	REQUIRE(library.functionStatus("scale").tier == Tier::tier1);
	REQUIRE(library.functionStatus("add_one").tier == Tier::tier0);
	REQUIRE(run(6) == 13);

	// the importer's own function is promoted alone, imports and all
	REQUIRE(run(7) == 15);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.functionStatus("run").tier == Tier::tier1);
	REQUIRE(run(8) == 17);
	REQUIRE(probe->entered.load() == 2);
}

TEST_CASE("Function Tiering - setExecutable Takes The Functions Back", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	auto options = tieringOptions(registerProbe(probe), 2);
	options.setOption("engine.tiered.specialize", false);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();
	auto addOne = compiled.getFunction<int32_t(int32_t)>("add_one");
	REQUIRE(addOne(1) == 2);
	REQUIRE(addOne(2) == 3);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(compiled.tier() == Tier::tier1);
	// interpreted from here on: the promoted code must not shadow what the caller asked for
	auto released = compiled.releaseExecutable();
	REQUIRE(compiled.tier() == Tier::interpreted);
	REQUIRE(addOne(3) == 4);
	compiled.setExecutable(released);
	REQUIRE(addOne(4) == 5);
}

TEST_CASE("Function Tiering - The Options Are Checked", "[function-tiering]") {
	Options options;
	SECTION("the threshold is at least 1") {
		options.setOption("engine.tiered.hotThreshold", 0);
		REQUIRE_THROWS(NautilusEngine(options));
	}
	SECTION("the number of variants is not negative") {
		options.setOption("engine.tiered.maxVariants", -1);
		REQUIRE_THROWS(NautilusEngine(options));
	}
	SECTION("the policies") {
		for (const auto* policy : {"hot", "eager", "manual"}) {
			options.setOption("engine.tiered.promotion", std::string(policy));
			REQUIRE_NOTHROW(NautilusEngine(options));
		}
		options.setOption("engine.tiered.promotion", std::string("lazy"));
		REQUIRE_THROWS(NautilusEngine(options));
	}
}

TEST_CASE("Function Tiering - The Statistics Of A Function's Promotion Name It", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 2));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	REQUIRE(scale(1, 1) == 2);
	REQUIRE(scale(1, 2) == 4);
	REQUIRE(compiled.waitForPromotion(30s));
	const auto statistics = compiled.functionStatistics("scale");
	REQUIRE(statistics.size() == 2);
	REQUIRE(std::get<std::string>(*statistics[0]->find("tier")) == "tier1");
	REQUIRE(std::get<std::string>(*statistics[0]->find("tiering.function")) == "scale");
	REQUIRE(std::get<int64_t>(*statistics[0]->find("tiering.calls")) == 2);
	REQUIRE(statistics[0]->find("tiering.variant") == nullptr);
	REQUIRE(std::get<std::string>(*statistics[1]->find("tiering.variant")) == "#0 == 1");
	REQUIRE(std::get<std::string>(*statistics[1]->find("promotion.status")) == "done");
	// the module's statistics are still those of the code the other functions run
	REQUIRE(std::get<std::string>(*compiled.getStatistics()->find("tier")) == "tier0");
	REQUIRE(compiled.functionStatistics("add_one").empty());
}

TEST_CASE("Function Tiering - explain() Shows The Functions", "[function-tiering]") {
	const auto probe = std::make_shared<Probe>();
	NautilusEngine engine(tieringOptions(registerProbe(probe), 2));
	auto module = engine.createModule();
	module.registerFunction("scale", tieringScale);
	module.registerFunction("add_one", tieringAddOne);
	auto compiled = module.compile();
	auto scale = compiled.getFunction<int64_t(int32_t, int64_t)>("scale");
	REQUIRE(scale(1, 1) == 2);
	REQUIRE(scale(1, 2) == 4);
	REQUIRE(compiled.waitForPromotion(30s));
	REQUIRE(scale(2, 2) == -5);
	const auto explanation = compiled.explain();
	const auto text = explanation.toString();
	INFO(text);
	REQUIRE(text.find("scale: tier1, 2 calls counted, promotion done") != std::string::npos);
	REQUIRE(text.find("variant for #0 == 1") != std::string::npos);
	REQUIRE(text.find("1 calls that no variant accepted") != std::string::npos);
	REQUIRE(text.find("add_one: tier0, 0 calls counted") != std::string::npos);
	const auto json = explanation.toJson();
	REQUIRE(json.find("\"tiering\"") != std::string::npos);
	REQUIRE(json.find("\"guardFailures\":1") != std::string::npos);
}

// ---- the slice of a function ----------------------------------------------------------------------------------------

namespace {

/// A `tbc` that keeps the module it was last given.
class KeepingBackend : public compiler::CompilationBackend {
public:
	std::unique_ptr<compiler::Executable>
	compile(const compiler::CompilationUnit& unit, const compiler::DumpHandler& dumpHandler,
	        const engine::Options& options, compiler::CompilationStatistics* statistics,
	        const compiler::nirbackend::CancellationToken* cancellation) const override {
		module = unit.module;
		return compiler::CompilationBackendRegistry::getInstance()->getBackend("tbc")->compile(
		    unit, dumpHandler, options, statistics, cancellation);
	}
	mutable std::shared_ptr<const nir::Module> module;
};

/// The SSA-level module of the functions that @p registerFunctions registers, as a backend gets it.
template <typename Register>
std::shared_ptr<const nir::Module> convertedModule(Register&& registerFunctions) {
	static std::atomic<int> counter {0};
	const auto name = "zz-tiering-keeper-" + std::to_string(counter.fetch_add(1));
	auto backend = std::make_unique<KeepingBackend>();
	const auto* kept = backend.get();
	compiler::CompilationBackendRegistry::getInstance()->registerBackend(name, std::move(backend));
	Options options;
	options.setOption("engine.backend", name);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	registerFunctions(module);
	(void) module.compile();
	return kept->module;
}

uint32_t functionNamed(const nir::Module& module, std::string_view name) {
	for (uint32_t f = 0; f < module.functions.size(); ++f) {
		if (module.name(module.functions[f].nameId) == name) {
			return f;
		}
	}
	FAIL("no function " << name);
	return 0;
}

} // namespace

TEST_CASE("Function Tiering - The Slice Of A Function Is A Valid Module Of Its Own", "[function-tiering]") {
	const auto module = convertedModule([](NautilusModule& m) {
		m.registerFunction("outer", tieringOuter);
		m.registerFunction("scale", tieringScale);
		m.registerFunction("add_one", tieringAddOne);
	});
	REQUIRE(module->functions.size() == 4);

	SECTION("a function and what it calls") {
		passes::SliceReport report;
		report.root = 99;
		const auto slice = passes::sliceFunction(*module, functionNamed(*module, "outer"), {}, &report);
		REQUIRE(nir::verify(slice).empty());
		REQUIRE(slice.functions.size() == 2);
		REQUIRE(slice.name(slice.functions[report.root].nameId) == "outer");
		REQUIRE(slice.functions[report.root].visibility == static_cast<uint8_t>(nir::Visibility::Exported));
		REQUIRE(report.folded.branches == 0);
		(void) functionNamed(slice, "tiering_inner");
	}
	SECTION("the blocks of a loop stay together when a bound parameter takes one out") {
		const auto loops =
		    convertedModule([](NautilusModule& m) { m.registerFunction("strict_sum", tieringStrictSum); });
		const auto mode = GENERATE(0, 1, 2);
		const passes::ParameterConstraint bound[] = {{0, mode, mode}};
		passes::SliceReport report;
		const auto slice = passes::sliceFunction(*loops, 0, bound, &report);
		const auto diagnostics = nir::verify(slice);
		INFO(nir::print(slice));
		INFO((diagnostics.empty() ? std::string() : diagnostics.front().message));
		REQUIRE(diagnostics.empty());
		REQUIRE(report.folded.branches >= 1);
	}
	SECTION("a function that calls itself is not specialized") {
		const auto recursive = convertedModule([](NautilusModule& m) {
			m.registerFunction("tiering_recursive", tieringRecursiveBody);
			m.registerFunction("tiering_count_down", tieringCountDownBody);
		});
		const passes::ParameterConstraint bound[] = {{0, 1, 1}};
		for (const auto* name : {"tiering_recursive", "tiering_count_down"}) {
			const auto root = functionNamed(*recursive, name);
			passes::SliceReport report;
			const auto slice = passes::sliceFunction(*recursive, root, bound, &report);
			REQUIRE(nir::verify(slice).empty());
			REQUIRE(report.folded.decisions == 0);
			REQUIRE(passes::decisiveConstraints(*recursive, root, bound) == 0);
		}
	}
	SECTION("a function that calls nothing") {
		const auto slice = passes::sliceFunction(*module, functionNamed(*module, "add_one"));
		REQUIRE(nir::verify(slice).empty());
		REQUIRE(slice.functions.size() == 1);
		REQUIRE(slice.name(slice.functions[0].nameId) == "add_one");
	}
	SECTION("a bound parameter is a constant in the root, and still a parameter") {
		const auto mode = GENERATE(0, 1, 2);
		const passes::ParameterConstraint bound[] = {{0, mode, mode}};
		passes::SliceReport report;
		const auto slice = passes::sliceFunction(*module, functionNamed(*module, "scale"), bound, &report);
		REQUIRE(nir::verify(slice).empty());
		REQUIRE(slice.functions.size() == 1);
		const auto text = nir::print(slice);
		INFO(text);
		REQUIRE(text.find("(i32 sext, i64) -> i64") != std::string::npos);
		// one block is left, with the one operation that this mode selects
		REQUIRE(slice.functions[0].blockCount == 1);
		REQUIRE(text.find("condbr") == std::string::npos);
		REQUIRE(text.find("cmp.eq") == std::string::npos);
		REQUIRE(text.find(mode == 0   ? "add %1, 1:i64"
		                  : mode == 1 ? "mul %1, 2:i64"
		                              : "sub %1, 7:i64") != std::string::npos);
		REQUIRE(report.folded.branches == 2); // (a sweep also folds the branch that the first one cut off)
		REQUIRE(nir::print(*module).find("cmp.eq %0") != std::string::npos); // the module itself is untouched
	}
	SECTION("the constraints that steer the function") {
		const auto scale = functionNamed(*module, "scale");
		const passes::ParameterConstraint constraints[] = {{1, 5, 5}, {0, 1, 1}};
		REQUIRE(passes::decisiveConstraints(*module, scale, constraints) == 0b10);
		const passes::ParameterConstraint data[] = {{1, 5, 5}};
		REQUIRE(passes::decisiveConstraints(*module, scale, data) == 0);
		REQUIRE(passes::decisiveConstraints(*module, scale, {}) == 0);
		// a range is nothing to the core without a fold that knows ranges
		const passes::ParameterConstraint range[] = {{0, 0, 100}};
		REQUIRE(passes::rangeFolder() == nullptr);
		REQUIRE(passes::decisiveConstraints(*module, scale, range) == 0);
		passes::SliceReport report;
		const auto slice = passes::sliceFunction(*module, scale, range, &report);
		REQUIRE_FALSE(report.folded.changed());
		REQUIRE(nir::print(slice).find("cmp.eq %0") != std::string::npos);
	}
	SECTION("what cannot be bound is refused") {
		const auto scale = functionNamed(*module, "scale");
		const passes::ParameterConstraint missing[] = {{2, 1, 1}};
		REQUIRE_THROWS_AS(passes::sliceFunction(*module, scale, missing), std::invalid_argument);
		REQUIRE_THROWS_AS(passes::sliceFunction(*module, 17), std::invalid_argument);
	}
}

} // namespace nautilus::engine

#endif
