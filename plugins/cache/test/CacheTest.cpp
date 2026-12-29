// The caches L0, L1 and L2 (docs/plans/nautilus-0.4/08-caching.md, plan M5.7).
#include "ExecutionTest.hpp"
#include "HostFunctions.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/persist/Persistence.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_memcpy.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <fcntl.h>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <sys/file.h>
#include <sys/mount.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace nautilus::engine {

using testing::TemporaryDirectory;

namespace {

using Function = std::function<val<int64_t>(val<int64_t>)>;

int64_t addFive(int64_t x) noexcept {
	return x + 5;
}

int64_t throwIfNegative(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return x;
}

std::vector<std::string> backends() {
	return testing::availableBackends({"tbc", "asmjit", "mlir"});
}

constexpr bool HAS_PAYLOADS =
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    true;
#else
    false;
#endif

Options optionsFor(const std::string& backend, const std::string& directory = "") {
	Options options;
	if (!backend.empty()) {
		options.setOption("engine.backend", backend);
	}
	if (!directory.empty()) {
		options.setOption("engine.cache.directory", directory);
	}
	options.setOption("engine.pointers.buildId", true);
	return options;
}

struct CachedEngine {
	explicit CachedEngine(const Options& options) : engine(cache::createCompiler(options), options) {
		if (options.getOptionOrDefault("engine.pointers.buildId", false)) {
			testing::nameHostFunctions(engine);
		}
	}
	[[nodiscard]] cache::Counters counters() const {
		return cache::counters(engine.getCompiler());
	}
	CompiledModule compile(const std::string& key, Function function) {
		auto module = engine.createModule();
		if (!key.empty()) {
			module.setOption("engine.cache.key", key);
		}
		module.registerFunction("f", std::move(function));
		return module.compile();
	}
	NautilusEngine engine;
};

/// x * factor + 5, counting how often it is traced.
Function sample(std::atomic<int>& traces, int64_t factor = 3) {
	return [&traces, factor](val<int64_t> x) -> val<int64_t> {
		++traces;
		return invoke(addFive, x * val<int64_t>(factor));
	};
}

int64_t call(CompiledModule& module, int64_t x) {
	return module.getFunction<int64_t(int64_t)>("f")(x);
}

std::string statistic(const CompiledModule& module, const std::string& name) {
	const auto statistics = module.getStatistics();
	const auto* value = statistics == nullptr ? nullptr : statistics->find(name);
	if (value == nullptr) {
		return "";
	}
	if (const auto* text = std::get_if<std::string>(value)) {
		return *text;
	}
	const auto* number = std::get_if<int64_t>(value);
	return number != nullptr ? std::to_string(*number) : "?";
}

std::vector<fs::path> entriesOf(const std::string& directory, const std::string& prefix) {
	std::vector<fs::path> result;
	for (const auto& file : fs::directory_iterator(directory)) {
		if (file.path().filename().string().starts_with(prefix)) {
			result.push_back(file.path());
		}
	}
	return result;
}

std::vector<uint8_t> readFile(const fs::path& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeFile(const fs::path& path, const std::vector<uint8_t>& bytes) {
	std::ofstream(path, std::ios::binary | std::ios::trunc)
	    .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

} // namespace

// ---- L0 ------------------------------------------------------------------------------------------------------------

TEST_CASE("L0: equal modules share their code, others do not", "[cache][l0]") {
	for (const auto& backend : backends()) {
		DYNAMIC_SECTION(backend) {
			std::atomic<int> traces {0};
			CachedEngine cached(optionsFor(backend));
			auto a = cached.compile("", sample(traces));
			auto b = cached.compile("", sample(traces));
			auto c = cached.compile("", sample(traces, 4));
			CHECK(statistic(a, "cache.level") == "miss");
			CHECK(statistic(b, "cache.level") == "L0");
			CHECK(statistic(c, "cache.level") == "miss");
			CHECK(a.getExecutable() == b.getExecutable());
			CHECK(a.getExecutable() != c.getExecutable());
			CHECK(call(a, 2) == 11);
			CHECK(call(b, 2) == 11);
			CHECK(call(c, 2) == 13);
			CHECK(cached.counters().memoryHits == 1);
			CHECK(cached.counters().requests == 3);
		}
	}
}

TEST_CASE("L0: modules with other binding addresses do not share", "[cache][l0]") {
	int64_t first = 1, second = 2;
	CachedEngine cached(optionsFor(backends().front()));
	const auto compile = [&](int64_t* value) {
		RuntimeBindings bindings;
		auto state = bindings.bind<int64_t>("state", value);
		auto module = cached.engine.createModule();
		module.setRuntimeBindings(bindings);
		module.registerFunction<val<int64_t>(val<int64_t>)>(
		    "f", [state](val<int64_t> x) -> val<int64_t> { return *state.get() + x; });
		return module.compile();
	};
	auto a = compile(&first);
	auto b = compile(&second);
	auto c = compile(&first);
	CHECK(statistic(b, "cache.level") == "miss");
	CHECK(statistic(c, "cache.level") == "L0");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
	CHECK(call(c, 10) == 11);
}

TEST_CASE("L0: shared code lives until the last module and the entry are gone", "[cache][l0]") {
	std::atomic<int> traces {0};
	CachedEngine cached(optionsFor(backends().front()));
	std::weak_ptr<compiler::Executable> code;
	{
		auto a = std::make_unique<CompiledModule>(cached.compile("", sample(traces)));
		auto b = cached.compile("", sample(traces));
		code = b.getState()->executable;
		a.reset();
		CHECK(call(b, 1) == 8);
		cache::clearMemory(cached.engine.getCompiler());
		CHECK(call(b, 2) == 11);
		CHECK_FALSE(code.expired());
	}
	CHECK(code.expired());
}

TEST_CASE("L0: the number and the size of the entries are bounded", "[cache][l0]") {
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	SECTION("entries") {
		options.setOption("engine.cache.memoryEntries", 2);
	}
	SECTION("bytes") {
		options.setOption("engine.cache.memoryBytes", 40000);
	}
	CachedEngine cached(options);
	auto a = cached.compile("", sample(traces, 2));
	auto b = cached.compile("", sample(traces, 3));
	auto again = cached.compile("", sample(traces, 2)); // used: the other one is older now
	auto c = cached.compile("", sample(traces, 4));
	CHECK(cached.counters().memoryEvictions == 1);
	CHECK(statistic(cached.compile("", sample(traces, 2)), "cache.level") == "L0");
	CHECK(statistic(cached.compile("", sample(traces, 3)), "cache.level") == "miss");
	CHECK(call(b, 1) == 8); // evicted, and still in use
}

// A size or a time below zero is a mistake, and not a very large unsigned number.
TEST_CASE("Options: a bound must not be negative", "[cache][options]") {
	for (const char* name :
	     {"engine.cache.memoryEntries", "engine.cache.memoryBytes", "engine.cache.waitMs", "engine.cache.maxBytes"}) {
		CAPTURE(name);
		for (const int value : {-1, std::numeric_limits<int>::min()}) {
			auto options = optionsFor(backends().front());
			options.setOption(name, value);
			CHECK_THROWS_WITH(cache::createCompiler(options),
			                  Catch::Matchers::ContainsSubstring(std::string(name) + " must not be negative"));
		}
		// the largest value of an option is a bound like any other
		auto options = optionsFor(backends().front());
		options.setOption(name, std::numeric_limits<int>::max());
		std::atomic<int> traces {0};
		CachedEngine cached(options);
		auto module = cached.compile("", sample(traces));
		CHECK(call(module, 1) == 8);
	}
}

TEST_CASE("L0: it can be turned off", "[cache][l0]") {
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	options.setOption("engine.cache.memoryEntries", 0);
	CachedEngine cached(options);
	auto a = cached.compile("", sample(traces));
	auto b = cached.compile("", sample(traces));
	CHECK(statistic(b, "cache.l0") == "disabled");
	CHECK(a.getExecutable() != b.getExecutable());
	CHECK(call(b, 1) == 8);
}

TEST_CASE("L0: threads that miss on one key compile once", "[cache][l0][concurrency]") {
	std::atomic<int> traces {0};
	CachedEngine cached(optionsFor(backends().back()));
	std::vector<std::thread> threads;
	std::atomic<int> wrong {0};
	for (int i = 0; i < 6; ++i) {
		threads.emplace_back([&] {
			auto module = cached.compile("", sample(traces));
			wrong += call(module, 3) == 14 ? 0 : 1;
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	CHECK(wrong == 0);
	CHECK(cached.counters().memoryHits == 5);
}

TEST_CASE("L0: modules in the registry do not share", "[cache][l0][link]") {
	std::atomic<int> traces {0};
	CachedEngine cached(optionsFor(backends().front()));
	const auto compile = [&](const std::string& name) {
		auto module = cached.engine.createModule(name);
		module.setOption("engine.cache.key", std::string("key"));
		module.registerFunction("f", sample(traces));
		return module.compile();
	};
	auto a = compile("a");
	auto b = compile("b");
	for (auto* module : {&a, &b}) {
		CHECK(statistic(*module, "cache.level") == "miss");
		CHECK(statistic(*module, "cache.l1") == "disabled"); // there is no directory
		CHECK(statistic(*module, "cache.l0") == "linked");
		CHECK(call(*module, 2) == 11);
	}
	CHECK(a.getExecutable() != b.getExecutable());
}

#if defined(ENABLE_MLIR_BACKEND) && (defined(ENABLE_ASMJIT_BACKEND) || defined(ENABLE_TBC_BACKEND))
TEST_CASE("L0: a promotion happens once, for every module that shares the code", "[cache][l0][tiering]") {
	std::atomic<int> traces {0};
	auto options = optionsFor("");
	const bool manual = GENERATE(true, false);
	options.setOption("engine.tiered.promotion", std::string(manual ? "manual" : "eager"));
	CachedEngine cached(options);
	auto a = cached.compile("", sample(traces));
	auto b = cached.compile("", sample(traces));
	auto handle = b.getFunction<int64_t(int64_t)>("f");
	CHECK(handle(1) == 8);
	if (manual) {
		CHECK(a.tier() == Tier::tier0);
		CHECK(b.tier() == Tier::tier0);
		CHECK(b.promote());
		CHECK_FALSE(a.promote());
	}
	REQUIRE(a.waitForPromotion(std::chrono::seconds(60)));
	CHECK(a.promotionStatus().state == PromotionState::done);
	CHECK(b.promotionStatus().state == PromotionState::done);
	CHECK(a.tier() == Tier::tier1);
	CHECK(b.tier() == Tier::tier1);
	CHECK(a.getExecutable() == b.getExecutable());
	CHECK(handle(2) == 11);
	CHECK(call(a, 2) == 11);
	// a module that comes later starts with the optimized code
	auto c = cached.compile("", sample(traces));
	CHECK(c.tier() == Tier::tier1);
	CHECK(call(c, 2) == 11);
}

TEST_CASE("L0: modules outlive the engine and its caches", "[cache][l0][tiering]") {
	std::atomic<int> traces {0};
	std::unique_ptr<CompiledModule> module;
	{
		auto options = optionsFor("");
		options.setOption("engine.tiered.promotion", std::string("manual"));
		CachedEngine cached(options);
		module = std::make_unique<CompiledModule>(cached.compile("", sample(traces)));
	}
	CHECK_FALSE(module->promote());
	CHECK(call(*module, 2) == 11);
}
#endif

#ifdef ENABLE_TBC_BACKEND
namespace {

/// A tier 1 that blocks or fails on demand and is `tbc` otherwise.
class ProbeBackend : public compiler::CompilationBackend {
public:
	struct Control {
		std::atomic<int> entered {0}, failures {0};
		std::atomic<bool> open {true};
	};
	explicit ProbeBackend(std::shared_ptr<Control> control) : control_(std::move(control)) {
	}
	std::unique_ptr<compiler::Executable>
	compile(const compiler::CompilationUnit& unit, const compiler::DumpHandler& dumpHandler, const Options& options,
	        compiler::CompilationStatistics* statistics,
	        const compiler::nirbackend::CancellationToken* cancellation) const override {
		++control_->entered;
		while (!control_->open) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		if (control_->failures > 0) {
			--control_->failures;
			throw std::runtime_error("injected");
		}
		return tbc().compile(unit, dumpHandler, options, statistics, cancellation);
	}
	[[nodiscard]] compiler::ExceptionPropagationMode getExceptionPropagationMode() const override {
		return tbc().getExceptionPropagationMode();
	}

private:
	static const compiler::CompilationBackend& tbc() {
		return *compiler::CompilationBackendRegistry::getInstance()->getBackend("tbc");
	}
	std::shared_ptr<Control> control_;
};

/// The options of an engine with the tiers `tbc` and a probe.
Options probeOptions(const std::shared_ptr<ProbeBackend::Control>& control) {
	static std::atomic<int> counter {0};
	// sorts after the real backends, so the default of the registry stays
	const auto name = "zz-cache-probe-" + std::to_string(counter++);
	compiler::CompilationBackendRegistry::getInstance()->registerBackend(name, std::make_unique<ProbeBackend>(control));
	auto options = optionsFor("");
	options.setOption("engine.tier0.backend", std::string("tbc"));
	options.setOption("engine.tier1.backend", name);
	options.setOption("engine.tiered.promotion", std::string("eager")); // the module, as soon as it is compiled
	options.setOption("engine.tiered.promotionThreads", 1);
	return options;
}

} // namespace

TEST_CASE("L0: nobody waits for a compile that failed", "[cache][l0]") {
	const auto control = std::make_shared<ProbeBackend::Control>();
	auto options = probeOptions(control);
	options.setOption("engine.tiered.backgroundPromotion", false); // a single tier with the probe
	std::atomic<int> traces {0};
	CachedEngine cached(options);
	control->failures = 1;
	const auto start = std::chrono::steady_clock::now(); // engine.cache.waitMs is 10 s
	CHECK_THROWS(cached.compile("", sample(traces)));
	auto module = cached.compile("", sample(traces));
	CHECK(call(module, 2) == 11);
	CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(8));
}

TEST_CASE("L0: a hit queues a promotion again that was skipped", "[cache][l0][tiering]") {
	const auto control = std::make_shared<ProbeBackend::Control>();
	control->open = false;
	auto options = probeOptions(control);
	options.setOption("engine.tiered.maxQueuedPromotions", 1);
	std::atomic<int> traces {0};
	CachedEngine cached(options);
	auto running = cached.compile("", sample(traces, 2));
	while (control->entered == 0) {
		std::this_thread::yield();
	}
	auto queued = cached.compile("", sample(traces, 3));
	auto skipped = cached.compile("", sample(traces, 4)); // one runs, one waits: beyond the cap
	CHECK(skipped.promotionStatus().state == PromotionState::skipped);
	SECTION("while the queue is full it is skipped again") {
		auto again = cached.compile("", sample(traces, 4));
		CHECK(statistic(again, "cache.level") == "L0");
		CHECK(again.promotionStatus().state == PromotionState::skipped);
	}
	control->open = true;
	REQUIRE(cached.engine.waitForPromotions(std::chrono::seconds(30)));
	CHECK(skipped.tier() == Tier::tier0);
	const auto hits = cached.counters().memoryHits;
	auto again = cached.compile("", sample(traces, 4));
	CHECK(cached.counters().memoryHits == hits + 1); // the report is that of the promotion as soon as it is done
	REQUIRE(cached.engine.waitForPromotions(std::chrono::seconds(30)));
	CHECK(again.promotionStatus().state == PromotionState::done);
	CHECK(again.tier() == Tier::tier1);
	CHECK(skipped.tier() == Tier::tier1); // the modules that shared the entry before have the code too
	CHECK(call(skipped, 2) == 13);
}

TEST_CASE("L0: a function that is hot is promoted once, for every module that shares the code",
          "[cache][l0][tiering]") {
	std::atomic<int> traces {0};
	const auto control = std::make_shared<ProbeBackend::Control>();
	auto options = probeOptions(control);
	options.setOption("engine.tiered.promotion", std::string("hot"));
	options.setOption("engine.tiered.hotThreshold", 4);
	CachedEngine cached(options);
	auto a = cached.compile("", sample(traces));
	auto b = cached.compile("", sample(traces));
	REQUIRE(a.waitForPromotion(std::chrono::seconds(60))); // nothing is queued before a function is hot
	CHECK(a.tier() == Tier::tier0);
	CHECK(b.tier() == Tier::tier0);
	// the calls of both modules count for the one function they share
	CHECK(call(a, 1) == 8);
	CHECK(call(b, 1) == 8);
	CHECK(call(a, 2) == 11);
	CHECK(a.functionStatus("f").calls == 3);
	CHECK(b.functionStatus("f").calls == 3);
	CHECK(b.tier() == Tier::tier0);
	CHECK(call(b, 2) == 11);
	REQUIRE(a.waitForPromotion(std::chrono::seconds(60)));
	REQUIRE(b.waitForPromotion(std::chrono::seconds(60)));
	CHECK(a.promotionStatus().state == PromotionState::done);
	CHECK(b.promotionStatus().state == PromotionState::done);
	CHECK(a.tier() == Tier::tier1);
	CHECK(b.tier() == Tier::tier1);
	CHECK(a.getExecutable() == b.getExecutable());
	CHECK(control->entered == 1);
	CHECK(call(a, 2) == 11);
	CHECK(call(b, 3) == 14);
	// a module that comes later starts with the optimized code
	auto c = cached.compile("", sample(traces));
	CHECK(c.tier() == Tier::tier1);
	CHECK(call(c, 2) == 11);
}

TEST_CASE("L0: a hit queues a promotion again that failed, a few times", "[cache][l0][tiering]") {
	const auto control = std::make_shared<ProbeBackend::Control>();
	std::atomic<int> traces {0};
	CachedEngine cached(probeOptions(control));
	const auto compileAndWait = [&] {
		auto module = cached.compile("", sample(traces));
		REQUIRE(cached.engine.waitForPromotions(std::chrono::seconds(30)));
		return module;
	};
	SECTION("it succeeds the second time") {
		control->failures = 1;
		auto first = compileAndWait();
		CHECK(first.promotionStatus().state == PromotionState::failed);
		CHECK(first.promotionStatus().error == "injected");
		auto second = compileAndWait();
		CHECK(second.promotionStatus().state == PromotionState::done);
		CHECK(first.tier() == Tier::tier1);
		CHECK(call(first, 2) == 11);
	}
	SECTION("it never succeeds") {
		control->failures = 100;
		for (int i = 0; i < 6; ++i) {
			auto module = compileAndWait();
			CHECK(module.promotionStatus().state == PromotionState::failed);
			CHECK(module.tier() == Tier::tier0);
			CHECK(call(module, 2) == 11);
		}
		CHECK(control->entered == 3);
	}
}
#endif

// ---- L1 ------------------------------------------------------------------------------------------------------------

TEST_CASE("L1: a hit skips tracing, in another engine too", "[cache][l1]") {
	for (const auto& backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const TemporaryDirectory directory;
			std::atomic<int> traces {0};
			{
				CachedEngine cold(optionsFor(backend, directory.path()));
				auto module = cold.compile("key", sample(traces));
				CHECK(statistic(module, "cache.level") == "miss");
				CHECK(statistic(module, "cache.l1") == "absent");
				CHECK(call(module, 2) == 11);
			}
			const int before = traces;
			CachedEngine warm(optionsFor(backend, directory.path()));
			auto module = warm.compile("key", sample(traces));
			CHECK(traces == before);
			CHECK(statistic(module, "cache.level") == "L1");
			CHECK(statistic(module, "artifact.payload") == (HAS_PAYLOADS && backend == "mlir" ? "1" : ""));
			CHECK(call(module, 2) == 11);
			CHECK(warm.counters().semanticHits == 1);
			CHECK(statistic(warm.compile("", sample(traces)), "cache.l1") == "keyless");
		}
	}
}

TEST_CASE("L1: exceptions and destructors work in the code of an entry", "[cache][l1]") {
	const TemporaryDirectory directory;
	const Function function = [](val<int64_t> x) -> val<int64_t> {
		return invoke(throwIfNegative, x) + val<int64_t>(1);
	};
	for (const auto& backend : backends()) {
		for (int run = 0; run < 2; ++run) {
			CachedEngine cached(optionsFor(backend, directory.path()));
			auto module = cached.compile("key", function);
			CHECK(call(module, 2) == 3);
			CHECK_THROWS_AS(call(module, -2), std::runtime_error);
		}
	}
}

TEST_CASE("L1: everything the key covers makes another entry", "[cache][l1]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto backend = backends().front();
	{
		CachedEngine cold(optionsFor(backend, directory.path()));
		(void) cold.compile("key", sample(traces));
	}
	const auto levelWith = [&](auto&& change, const std::string& key = "key", const std::string& name = "f") {
		CachedEngine cached(optionsFor(backend, directory.path()));
		auto module = cached.engine.createModule();
		module.setOption("engine.cache.key", key);
		module.registerFunction(name, sample(traces));
		change(module);
		return statistic(module.compile(), "cache.level");
	};
	const auto nothing = [](NautilusModule&) {
	};
	CHECK(levelWith(nothing) == "L1");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("ir.runPasses", true); }) == "L1"); // the default
	CHECK(levelWith([](NautilusModule& m) { m.setOption("engine.logStatistics", false); }) == "L1");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("engine.foldStaticConstants", false); }) == "miss");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", 1); }) == "miss");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", 1); }) == "L1");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", std::string("1")); }) == "miss");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", 1.5); }) == "miss");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", 1.5); }) == "L1");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", true); }) == "miss");
	CHECK(levelWith([](NautilusModule& m) { m.setOption("application.option", false); }) == "miss");
	CHECK(levelWith(nothing, "other") == "miss");
	CHECK(levelWith(nothing, "key", "g") == "miss");
	CHECK(levelWith([](NautilusModule& m) {
		      m.registerFunction<val<int64_t>(val<int64_t>)>("g", [](val<int64_t> x) -> val<int64_t> { return x; });
	      }) == "miss");
	CHECK(levelWith([](NautilusModule& m) {
		      m.registerFunction<val<int64_t>(val<int32_t>)>("g", [](val<int32_t> x) -> val<int64_t> { return x; });
	      }) == "miss");
}

TEST_CASE("L1: an importer misses after its exporter changed", "[cache][l1][link]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto backend = backends().front();
	const auto run = [&](int64_t factor) {
		CachedEngine cached(optionsFor(backend, directory.path()));
		auto exporter = cached.engine.createModule("exporter");
		exporter.registerFunction<val<int64_t>(val<int64_t>)>(
		    "scale", [factor](val<int64_t> x) -> val<int64_t> { return x * val<int64_t>(factor); });
		const auto compiledExporter = exporter.compile();
		auto importer = cached.engine.createModule("importer");
		importer.setOption("engine.cache.key", std::string("importer"));
		auto scale = importer.importFunction<int64_t(int64_t)>("exporter", "scale");
		importer.registerFunction<val<int64_t>(val<int64_t>)>("f", [&traces, scale](val<int64_t> x) -> val<int64_t> {
			++traces;
			return scale(x) + val<int64_t>(1);
		});
		auto compiled = importer.compile();
		return std::pair {statistic(compiled, "cache.level"), call(compiled, 10)};
	};
	CHECK(run(2) == std::pair {std::string("miss"), int64_t {21}});
	const int before = traces;
	CHECK(run(2) == std::pair {std::string("L1"), int64_t {21}});
	CHECK(traces == before);
	CHECK(run(3) == std::pair {std::string("miss"), int64_t {31}});
	CHECK(run(3) == std::pair {std::string("L1"), int64_t {31}});
}

TEST_CASE("L1: the exporter of an exporter counts too", "[cache][l1][link]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto run = [&](int64_t summand) {
		CachedEngine cached(optionsFor(backends().front(), directory.path()));
		auto base = cached.engine.createModule("base");
		base.registerFunction<val<int64_t>(val<int64_t>)>(
		    "add", [summand](val<int64_t> x) -> val<int64_t> { return x + val<int64_t>(summand); });
		const auto compiledBase = base.compile();
		auto middle = cached.engine.createModule("middle");
		auto add = middle.importFunction<int64_t(int64_t)>("base", "add");
		middle.registerFunction<val<int64_t>(val<int64_t>)>(
		    "twice", [add](val<int64_t> x) -> val<int64_t> { return add(add(x)); });
		const auto compiledMiddle = middle.compile();
		auto top = cached.engine.createModule("top");
		top.setOption("engine.cache.key", std::string("top"));
		auto twice = top.importFunction<int64_t(int64_t)>("middle", "twice"); // and nothing from `base`
		top.registerFunction<val<int64_t>(val<int64_t>)>("f", [&traces, twice](val<int64_t> x) -> val<int64_t> {
			++traces;
			return twice(x) * 10;
		});
		auto compiled = top.compile();
		return std::pair {statistic(compiled, "cache.level"), call(compiled, 10)};
	};
	CHECK(run(1) == std::pair {std::string("miss"), int64_t {120}});
	CHECK(run(1) == std::pair {std::string("L1"), int64_t {120}});
	CHECK(run(2) == std::pair {std::string("miss"), int64_t {140}});
}

TEST_CASE("L1: the functions a module imports make another entry, their order does not", "[cache][l1][link]") {
	const TemporaryDirectory directory;
	const auto run = [&](const std::string& first, const std::string& second) {
		CachedEngine cached(optionsFor(backends().front(), directory.path()));
		auto library = cached.engine.createModule("library");
		for (const int64_t summand : {1, 2, 3}) {
			library.registerFunction<val<int64_t>(val<int64_t>)>(
			    "add" + std::to_string(summand),
			    [summand](val<int64_t> x) -> val<int64_t> { return x + val<int64_t>(summand); });
		}
		const auto compiledLibrary = library.compile();
		auto user = cached.engine.createModule("user");
		user.setOption("engine.cache.key", std::string("key"));
		auto f = user.importFunction<int64_t(int64_t)>("library", first);
		auto g = user.importFunction<int64_t(int64_t)>("library", second);
		user.registerFunction<val<int64_t>(val<int64_t>)>(
		    "f", [f, g](val<int64_t> x) -> val<int64_t> { return f(x) * g(x); });
		auto compiled = user.compile();
		return std::pair {statistic(compiled, "cache.level"), call(compiled, 10)};
	};
	CHECK(run("add1", "add2") == std::pair {std::string("miss"), int64_t {132}});
	CHECK(run("add1", "add2") == std::pair {std::string("L1"), int64_t {132}});
	CHECK(run("add2", "add1") == std::pair {std::string("L1"), int64_t {132}});
	CHECK(run("add1", "add3") == std::pair {std::string("miss"), int64_t {143}});
}

TEST_CASE("L1: one engine keeps modules with other options apart", "[cache][l1]") {
	std::atomic<int> traces {0};
	CachedEngine cached(optionsFor(backends().front()));
	const auto tracesWith = [&](int value) {
		auto module = cached.engine.createModule();
		module.setOption("engine.cache.key", std::string("key"));
		module.setOption("application.option", value);
		module.registerFunction("f", sample(traces));
		(void) module.compile();
		return traces.load();
	};
	CHECK(tracesWith(1) == 1);
	CHECK(tracesWith(2) == 2);
	CHECK(tracesWith(1) == 2);
}

TEST_CASE("L1: the name of a module and what its exports promise make another entry", "[cache][l1][link]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto levelWith = [&](const std::string& name, bool noUnwind) {
		CachedEngine cached(optionsFor(backends().front(), directory.path()));
		auto module = cached.engine.createModule(name);
		module.setOption("engine.cache.key", std::string("key"));
		module.registerFunction("f", sample(traces));
		if (noUnwind) {
			FunctionAttributes attributes;
			attributes.noUnwind = true;
			module.setFunctionAttributes("f", attributes);
		}
		return statistic(module.compile(), "cache.level");
	};
	CHECK(levelWith("a", false) == "miss");
	CHECK(levelWith("a", false) == "L1");
	CHECK(levelWith("b", false) == "miss");
	CHECK(levelWith("a", true) == "miss");
	CHECK(levelWith("a", true) == "L1");
}

TEST_CASE("L1: an entry that needs what this process lacks is not used", "[cache][l1]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	SECTION("a symbol") {
		const auto options = optionsFor(backends().front(), directory.path());
		const auto compile = [&](const std::string& name) {
			CachedEngine cached(options);
			SymbolTable symbols;
			symbols.add(name, &addFive);
			cached.engine.setSymbolNamer(symbols.namer());
			cached.engine.setSymbolResolver(symbols.resolver());
			auto module = cached.compile("key", sample(traces));
			CHECK(call(module, 2) == 11);
			return statistic(module, "cache.l1");
		};
		CHECK(compile("app.add") == "absent");
		CHECK(compile("app.add") == "hit");
		CHECK(compile("app.renamed") == "incompatible");
		CHECK(compile("app.renamed") == "hit"); // the entry was replaced
	}
	SECTION("a binding") {
		const auto compile = [&](const std::string& name) {
			CachedEngine cached(optionsFor(backends().front(), directory.path()));
			int64_t value = 1;
			RuntimeBindings bindings;
			auto state = bindings.bind<int64_t>(name, &value);
			auto module = cached.engine.createModule();
			module.setOption("engine.cache.key", std::string("key"));
			module.setRuntimeBindings(bindings);
			module.registerFunction<val<int64_t>(val<int64_t>)>(
			    "f", [state](val<int64_t> x) -> val<int64_t> { return *state.get() + x; });
			auto compiled = module.compile();
			CHECK(call(compiled, 2) == 3);
			return statistic(compiled, "cache.l1");
		};
		CHECK(compile("state") == "absent");
		CHECK(compile("state") == "hit");
		CHECK(compile("renamed") == "incompatible");
		CHECK(compile("renamed") == "hit");
	}
}

TEST_CASE("L1: a module that is not portable compiles and is not stored under its key", "[cache][l1]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().back(), directory.path());
	options.setOption("engine.pointers.buildId", false);
	// with native payloads the code is stored under the shape of the module, which has no raw address (L2)
	const bool shaped = HAS_PAYLOADS && backends().back() == "mlir";
	for (int i = 0; i < 2; ++i) {
		CachedEngine cached(options);
		auto module = cached.compile("key", sample(traces));
		CHECK(traces == i + 1);
		CHECK(statistic(module, "cache.l1") == "ineligible");
		if (shaped) {
			CHECK(statistic(module, "cache.level") == (i == 0 ? "miss" : "L2"));
			CHECK(statistic(module, "cache.rawAddresses") == "1");
		} else {
			CHECK(statistic(module, "cache.level") == "miss");
			CHECK(statistic(module, "cache.l2") == "ineligible");
			CHECK(statistic(module, "cache.payloadIneligible") == "pointer.processLocal");
		}
		CHECK(call(module, 2) == 11);
		CHECK(cache::waitForStores(cached.engine.getCompiler()));
	}
	CHECK(entriesOf(directory.path(), "l1-").empty());
	CHECK(entriesOf(directory.path(), "l2-").size() == (shaped ? 1 : 0));
}

TEST_CASE("L1: a damaged entry is a miss and is replaced", "[cache][l1]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor(backends().back(), directory.path());
	{
		CachedEngine cold(options);
		(void) cold.compile("key", sample(traces));
	}
	for (const auto& file : entriesOf(directory.path(), "l2-")) {
		fs::remove(file);
	}
	const auto files = entriesOf(directory.path(), "l1-");
	REQUIRE(files.size() == 1);
	auto bytes = readFile(files.front());
	SECTION("shorter") {
		bytes.resize(bytes.size() / 2);
	}
	SECTION("empty") {
		bytes.clear();
	}
	SECTION("one bit") {
		bytes[bytes.size() / 2] ^= 4;
	}
	writeFile(files.front(), bytes);
	{
		CachedEngine cached(options);
		auto module = cached.compile("key", sample(traces));
		CHECK(statistic(module, "cache.level") == "miss");
		CHECK(statistic(module, "cache.l1") == "corrupt");
		CHECK(call(module, 2) == 11);
	}
	CachedEngine cached(options);
	CHECK(statistic(cached.compile("key", sample(traces)), "cache.level") == "L1");
}

TEST_CASE("L1: an entry whose stored key differs is not used", "[cache][l1]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor(backends().front(), directory.path());
	{
		CachedEngine cold(options);
		(void) cold.compile("key", sample(traces));
	}
	const auto file = entriesOf(directory.path(), "l1-").at(0);
	auto artifact = *nir::readArtifact(readFile(file)).artifact;
	artifact.set(nir::DescriptorKey::CacheKey, std::vector<uint8_t> {'k', 'e', 'x'});
	writeFile(file, nir::writeArtifact(artifact));
	CachedEngine cached(options);
	auto module = cached.compile("key", sample(traces));
	CHECK(statistic(module, "cache.l1") == "incompatible");
	CHECK(call(module, 2) == 11);
}

// ---- L1 in memory --------------------------------------------------------------------------------------------------

TEST_CASE("L1: a key is found in memory, without a directory", "[cache][l1]") {
	for (const auto& backend : backends()) {
		DYNAMIC_SECTION(backend) {
			std::atomic<int> traces {0};
			CachedEngine cached(optionsFor(backend));
			auto first = cached.compile("key", sample(traces));
			CHECK(statistic(first, "cache.level") == "miss");
			CHECK(statistic(first, "cache.l1") == "absent");
			const int before = traces;
			auto second = cached.compile("key", sample(traces));
			CHECK(traces == before);
			CHECK(statistic(second, "cache.level") == "L1");
			CHECK(statistic(second, "cache.l0") == "hit");
			CHECK(second.getExecutable() == first.getExecutable());
			CHECK(call(second, 2) == 11);
			CHECK(cached.counters().semanticHits == 1);

			auto other = cached.compile("other", sample(traces, 4));
			CHECK(statistic(other, "cache.level") == "miss");
			CHECK(call(other, 2) == 13);

			cache::clearMemory(cached.engine.getCompiler());
			const int cleared = traces;
			CHECK(statistic(cached.compile("key", sample(traces)), "cache.level") == "miss");
			CHECK(traces > cleared);
		}
	}
}

TEST_CASE("L1: a module in memory outlives its code", "[cache][l1]") {
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	// room for the code of one module, and for what the keys of both refer to
	options.setOption("engine.cache.memoryBytes", 30000);
	CachedEngine cached(options);
	(void) cached.compile("a", sample(traces, 2));
	(void) cached.compile("b", sample(traces, 3));
	const int before = traces;
	auto again = cached.compile("a", sample(traces, 2));
	CHECK(traces == before);
	CHECK(statistic(again, "cache.level") == "L1");
	CHECK(statistic(again, "cache.l0") == "absent");
	CHECK(call(again, 1) == 7);
}

TEST_CASE("L1: the memory is turned off with that of L0", "[cache][l1]") {
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	options.setOption("engine.cache.memoryEntries", 0);
	CachedEngine cached(options);
	(void) cached.compile("key", sample(traces));
	CHECK(statistic(cached.compile("key", sample(traces)), "cache.l1") == "disabled");
}

TEST_CASE("L1: a module in memory runs with the bindings of its request", "[cache][l1]") {
	std::array<int64_t, 2> values {1, 2};
	std::atomic<int> traces {0};
	CachedEngine cached(optionsFor(backends().front()));
	const auto compile = [&](int64_t* value, const std::string& name = "state") {
		RuntimeBindings bindings;
		auto state = bindings.bind<int64_t>(name, value);
		auto module = cached.engine.createModule();
		module.setOption("engine.cache.key", std::string("key"));
		module.setRuntimeBindings(bindings);
		module.registerFunction<val<int64_t>(val<int64_t>)>("f", [state, &traces](val<int64_t> x) -> val<int64_t> {
			++traces;
			return *state.get() + x;
		});
		return module.compile();
	};
	auto a = compile(&values[0]);
	const int before = traces;
	auto b = compile(&values[1]);
	CHECK(traces == before);
	CHECK(statistic(b, "cache.level") == "L1");
	CHECK(statistic(b, "cache.l0") == "absent");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
	// the module in memory needs a binding that this request does not have
	auto c = compile(&values[1], "renamed");
	CHECK(traces > before);
	CHECK(call(c, 10) == 12);
}

TEST_CASE("L1: the module of a key is traced each time if its addresses are not portable", "[cache][l1]") {
	auto options = optionsFor(backends().front());
	options.setOption("engine.pointers.buildId", false);
	CachedEngine cached(options);
	std::array<int64_t, 2> values {1, 2};
	const auto compile = [&](int64_t* value) {
		return cached.compile("key", [value](val<int64_t> x) -> val<int64_t> { return *val<int64_t*>(value) + x; });
	};
	auto a = compile(&values[0]);
	auto b = compile(&values[1]);
	CHECK(statistic(b, "cache.level") == "miss");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
}

TEST_CASE("L1: threads with one key trace it once", "[cache][l1][concurrency]") {
	std::atomic<int> alone {0}, traces {0}, wrong {0};
	{
		CachedEngine cached(optionsFor(backends().front()));
		(void) cached.compile("key", sample(alone));
	}
	CachedEngine cached(optionsFor(backends().front()));
	std::vector<std::thread> threads;
	for (int i = 0; i < 8; ++i) {
		threads.emplace_back([&] {
			auto module = cached.compile("key", [&traces](val<int64_t> x) -> val<int64_t> {
				std::this_thread::sleep_for(std::chrono::milliseconds(5)); // so that the threads meet
				return sample(traces)(x);
			});
			wrong += call(module, 3) == 14 ? 0 : 1;
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	CHECK(wrong == 0);
	CHECK(traces == alone);
	CHECK(cached.counters().semanticHits == 7);
}

TEST_CASE("L1: nobody waits for a trace that failed or that is of no use", "[cache][l1][concurrency]") {
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	const auto start = std::chrono::steady_clock::now(); // engine.cache.waitMs is 10 s
	SECTION("the function throws") {
		CachedEngine cached(options);
		CHECK_THROWS(cached.compile("key", [](val<int64_t>) -> val<int64_t> { throw std::runtime_error("trace"); }));
		auto module = cached.compile("key", sample(traces));
		CHECK(call(module, 2) == 11);
	}
	SECTION("the module is not portable") {
		options.setOption("engine.pointers.buildId", false);
		CachedEngine cached(options);
		(void) cached.compile("key", sample(traces)); // now that is known
		auto outer = cached.compile("key", [&](val<int64_t> x) -> val<int64_t> {
			std::thread([&] {
				auto inner = cached.compile("key", sample(traces));
				CHECK(call(inner, 2) == 11);
			}).join();
			return sample(traces)(x);
		});
		CHECK(call(outer, 2) == 11);
	}
	CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(8));
}

TEST_CASE("Options: the deprecated names work and must not contradict", "[cache][options]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	auto options = optionsFor(backends().front());
	options.setOption("engine.Blob.CacheDir", directory.path());
	options.setOption("engine.Blob.CacheKey", std::string("key"));
	{
		CachedEngine cold(options);
		(void) cold.compile("", sample(traces));
	}
	CachedEngine warm(optionsFor(backends().front(), directory.path()));
	CHECK(statistic(warm.compile("key", sample(traces)), "cache.level") == "L1");

	options.setOption("engine.cache.directory", std::string("/elsewhere"));
	CHECK_THROWS_AS(cache::createCompiler(options), std::invalid_argument);
	auto wrong = optionsFor(backends().front());
	wrong.setOption("engine.cache.directory", 3);
	CHECK_THROWS_AS(cache::createCompiler(wrong), std::invalid_argument);

	CachedEngine cached(optionsFor(backends().front(), directory.path()));
	auto module = cached.engine.createModule();
	module.setOption("engine.cache.key", std::string("a"));
	module.setOption("engine.Blob.CacheKey", std::string("b"));
	module.registerFunction("f", sample(traces));
	const int before = traces;
	CHECK_THROWS_AS(module.compile(), std::invalid_argument);
	CHECK(traces == before);
}

TEST_CASE("Stores: no compile waits for the lock of the directory", "[cache][storage]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor(backends().back(), directory.path());
	{
		CachedEngine cached(options);
		const int lock = ::open((directory.path() + "/lock").c_str(), O_RDWR | O_CREAT, 0600);
		REQUIRE(::flock(lock, LOCK_EX) == 0);
		auto module = cached.compile("key", sample(traces)); // engine.cache.waitMs is 10 s
		CHECK(call(module, 2) == 11);
		CHECK_FALSE(cache::waitForStores(cached.engine.getCompiler(), std::chrono::milliseconds(20)));
		CHECK(entriesOf(directory.path(), "l1-").empty());
		// what is not in the directory yet is found all the same
		cache::clearMemory(cached.engine.getCompiler());
		const int before = traces;
		auto again = cached.compile("key", sample(traces));
		CHECK(statistic(again, "cache.level") == "L1");
		CHECK(traces == before);
		CHECK(call(again, 2) == 11);
		REQUIRE(::flock(lock, LOCK_UN) == 0);
		::close(lock);
	} // the engine writes what is left
	CHECK(entriesOf(directory.path(), "l1-").size() == 1);
	CachedEngine other(options);
	CHECK(statistic(other.compile("key", sample(traces)), "cache.level") == "L1");
}

TEST_CASE("Storage failures never fail a compile", "[cache][storage]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto check = [&](const Options& options, bool known = true) {
		CachedEngine cached(options);
		auto module = cached.compile("key", sample(traces));
		CHECK(statistic(module, "cache.level") == "miss");
		if (known) { // before the writer tries
			CHECK(statistic(module, "cache.storeFailed") == "1");
		}
		CHECK(call(module, 2) == 11);
		CHECK(cache::waitForStores(cached.engine.getCompiler()));
		CHECK(cached.counters().storeFailures > 0);
	};
	SECTION("the directory cannot be used") {
		std::ofstream(directory.path() + "/file") << "x";
		check(optionsFor(backends().back(), directory.path() + "/file"));
	}
	SECTION("an entry is larger than the bound") {
		auto options = optionsFor(backends().back(), directory.path());
		options.setOption("engine.cache.maxBytes", 16);
		check(options);
	}
	SECTION("the directory is read-only") {
		if (::geteuid() == 0) {
			SKIP("root writes to a read-only directory");
		}
		fs::permissions(directory.path(), fs::perms::owner_read | fs::perms::owner_exec);
		check(optionsFor(backends().back(), directory.path()), false);
	}
#ifdef __linux__
	SECTION("the file system is full") {
		const auto small = directory.path() + "/small";
		fs::create_directory(small);
		if (::mount("tmpfs", small.c_str(), "tmpfs", 0, "size=4k,mode=700") != 0) {
			SKIP("mounting a small tmpfs needs root");
		}
		std::ofstream(small + "/filler") << std::string(4096, 'x');
		check(optionsFor(backends().back(), small), false);
		CHECK(::umount(small.c_str()) == 0);
	}
#endif
}

// ---- payloads and L2 -----------------------------------------------------------------------------------------------

#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

TEST_CASE("L2: a structurally equal module under another key has its code", "[cache][l2]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	{
		CachedEngine cold(optionsFor("mlir", directory.path()));
		auto module = cold.compile("first", sample(traces));
		CHECK(statistic(module, "cache.l2") == "absent");
		CHECK(cold.counters().payloadsStored == 1);
	}
	CachedEngine warm(optionsFor("mlir", directory.path()));
	auto module = warm.compile("second", sample(traces));
	CHECK(statistic(module, "cache.level") == "L2");
	CHECK(statistic(module, "artifact.payload") == "1");
	CHECK(call(module, 2) == 11);
	CHECK(warm.counters().payloadsStored == 0);
	// without a key, after conversion
	cache::clearMemory(warm.engine.getCompiler());
	CHECK(statistic(warm.compile("", sample(traces)), "cache.level") == "L2");
	// and the entry of the second key has the code now
	CHECK(cache::waitForStores(warm.engine.getCompiler()));
	CachedEngine third(optionsFor("mlir", directory.path()));
	const int before = traces;
	auto again = third.compile("second", sample(traces));
	CHECK(traces == before);
	CHECK(statistic(again, "cache.level") == "L1");
	CHECK(statistic(again, "artifact.payload") == "1");
}

TEST_CASE("L2: another CPU has another entry", "[cache][l2]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	{
		CachedEngine cold(optionsFor("mlir", directory.path()));
		(void) cold.compile("", sample(traces));
	}
	auto options = optionsFor("mlir", directory.path());
	options.setOption("engine.mlir.targetCpu", std::string("generic"));
	CachedEngine cached(options);
	auto module = cached.compile("", sample(traces));
	CHECK(statistic(module, "cache.level") == "miss");
	CHECK(call(module, 2) == 11);
	CHECK(cache::waitForStores(cached.engine.getCompiler()));
	CHECK(entriesOf(directory.path(), "l2-").size() == 2);
}

TEST_CASE("L2: an entry with the image of another module is not used", "[cache][l2]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor("mlir", directory.path());
	{
		CachedEngine cold(options);
		(void) cold.compile("", sample(traces, 3));
	}
	const auto file = entriesOf(directory.path(), "l2-").at(0);
	const auto artifact = readFile(file);
	{
		CachedEngine cold(options);
		(void) cold.compile("", sample(traces, 4));
	}
	for (const auto& other : entriesOf(directory.path(), "l2-")) {
		if (other != file) {
			writeFile(other, artifact); // as if the hashes were equal
		}
	}
	CachedEngine cached(options);
	auto module = cached.compile("", sample(traces, 4));
	CHECK(statistic(module, "cache.l2") == "incompatible");
	CHECK(call(module, 2) == 13);
}

namespace {

/// *value + x: the address of @p value is in the code, as a raw address.
Function reads(const int64_t* value) {
	return [value](val<int64_t> x) -> val<int64_t> {
		return *val<const int64_t*>(value) + x;
	};
}

} // namespace

TEST_CASE("L2: modules that differ only in raw addresses have one piece of code", "[cache][l2][raw]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	const TemporaryDirectory directory;
	std::array<int64_t, 3> values {1, 2, 3};
	{
		CachedEngine cached(optionsFor("mlir", directory.path()));
		auto a = cached.compile("", reads(&values[0]));
		CHECK(statistic(a, "cache.level") == "miss");
		CHECK(statistic(a, "cache.rawAddresses") == "1");
		CHECK(cached.counters().payloadsStored == 1);
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "L2");
		CHECK(statistic(b, "artifact.payload") == "1");
		CHECK(cached.counters().payloadsStored == 1);
		CHECK(cached.counters().payloadsUsed == 1);
		// each runs with its own address
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 12);
		values[1] = 20;
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 30);
		CHECK(cache::waitForStores(cached.engine.getCompiler()));
	}
	// another engine, as another process would: it traces, and its addresses are its own
	CachedEngine other(optionsFor("mlir", directory.path()));
	auto c = other.compile("", reads(&values[2]));
	CHECK(statistic(c, "cache.level") == "L2");
	CHECK(call(c, 10) == 13);
	CHECK(other.counters().payloadsStored == 0);
	// nothing with a raw address is in the directory: one entry, found by the shape
	CHECK(entriesOf(directory.path(), "l2-").size() == 1);
	CHECK(entriesOf(directory.path(), "l1-").empty());
}

TEST_CASE("Relink: modules that differ only in raw addresses share their code without a directory", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor("mlir");
	SECTION("off, each address has its own code") {
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "miss");
		CHECK(statistic(b, "cache.l2") == "disabled");
	}
	SECTION("on, the code is linked again") {
		options.setOption("engine.cache.relink", true);
		CachedEngine cached(options);
		auto a = cached.compile("", reads(&values[0]));
		CHECK(statistic(a, "cache.level") == "miss");
		// where the time of the compile went
		const auto milliseconds = [&](const char* name) {
			CAPTURE(name);
			const auto* value = a.getStatistics()->find(name);
			REQUIRE(value != nullptr);
			return std::get<double>(*value);
		};
		CHECK(milliseconds("artifact.payloadLowering.ms") + milliseconds("artifact.payloadMlir.ms") +
		          milliseconds("artifact.payloadOptimize.ms") + milliseconds("artifact.payloadCodegen.ms") <=
		      milliseconds("artifact.payloadCompile.ms"));
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "L2");
		CHECK(statistic(b, "artifact.payload") == "1");
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 12);
		values[1] = 20;
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 30);
		// the same address again is a hit of L0, which links nothing
		CHECK(statistic(cached.compile("", reads(&values[1])), "cache.level") == "L0");
		// other code is no hit
		auto other = cached.compile(
		    "", [&values](val<int64_t> x) -> val<int64_t> { return *val<const int64_t*>(&values[0]) - x; });
		CHECK(statistic(other, "cache.level") == "miss");
		CHECK(call(other, 10) == -9);
		CHECK(cached.counters().payloadsStored == 2);
		CHECK(cached.counters().payloadsUsed == 1);
		CHECK(cached.counters().storeFailures == 0);
	}
}

TEST_CASE("Relink: the modules that are linked from one piece of code share its bytes", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 3> values {1, 2, 3};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	(void) cached.compile("", reads(&values[0]));
	auto b = cached.compile("", reads(&values[1]));
	auto c = cached.compile("", reads(&values[2]));
	const auto codeOf = [](const CompiledModule& module) {
		return module.getState()->persistence->artifact;
	};
	REQUIRE(codeOf(b) != nullptr);
	CHECK(codeOf(b) == codeOf(c));
	CHECK(codeOf(b)->image.empty());
	CHECK(b.getExecutable() != c.getExecutable()); // the machine code is linked for each
	// the modules keep the bytes when the cache drops them
	cache::clearMemory(cached.engine.getCompiler());
	CHECK(codeOf(b)->payloads.size() == 1);
	CHECK(call(b, 10) == 12);
	CHECK(call(c, 10) == 13);
}

TEST_CASE("Relink: a function that the backend expands needs no name", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	// The handler of memcpy is found by the address of the function. Without a name for it only this process knows
	// which function that is.
	static int64_t scratch = 0;
	std::array<int64_t, 3> values {1, 2, 3};
	const auto copies = [](const int64_t* value) -> Function {
		return [value](val<int64_t> x) -> val<int64_t> {
			nautilus::memcpy(val<void*>(static_cast<void*>(&scratch)),
			                 val<const void*>(static_cast<const void*>(value)), val<size_t>(sizeof(int64_t)));
			return *val<int64_t*>(&scratch) + x;
		};
	};
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	SECTION("in memory its address is its name") {
		options.setOption("engine.cache.relink", true);
		CachedEngine cached(options);
		auto a = cached.compile("", copies(&values[0]));
		auto b = cached.compile("", copies(&values[1]));
		CHECK(statistic(a, "cache.level") == "miss");
		CHECK(statistic(b, "cache.level") == "L2");
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 12);
	}
	SECTION("and such code never reaches the directory") {
		const TemporaryDirectory directory;
		options.setOption("engine.cache.directory", directory.path());
		{
			options.setOption("engine.cache.relink", true);
			CachedEngine cached(options);
			(void) cached.compile("", copies(&values[0]));
			auto b = cached.compile("", copies(&values[1]));
			CHECK(statistic(b, "cache.level") == "L2");
			CHECK(call(b, 10) == 12);
			CHECK(cached.counters().storeFailures == 0);
			CHECK(cache::waitForStores(cached.engine.getCompiler()));
		}
		CHECK(entriesOf(directory.path(), "l2-").empty());
		// a directory alone cannot tell which function it is
		options.setOption("engine.cache.relink", false);
		CachedEngine other(options);
		auto c = other.compile("", copies(&values[2]));
		CHECK(statistic(c, "cache.level") == "miss");
		CHECK(statistic(c, "cache.payloadIneligible") == "pointer.processLocal");
		CHECK(call(c, 10) == 13);
	}
}

TEST_CASE("Relink: modules with other binding addresses share their code", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	int64_t first = 1, second = 2;
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	const auto compile = [&](int64_t* value) {
		RuntimeBindings bindings;
		auto state = bindings.bind<int64_t>("state", value);
		auto module = cached.engine.createModule();
		module.setRuntimeBindings(bindings);
		module.registerFunction<val<int64_t>(val<int64_t>)>(
		    "f", [state](val<int64_t> x) -> val<int64_t> { return *state.get() + x; });
		return module.compile();
	};
	auto a = compile(&first);
	auto b = compile(&second);
	CHECK(statistic(b, "cache.l0") == "absent"); // the code of L0 has the address of the binding in it
	CHECK(statistic(b, "cache.level") == "L2");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
}

// To link a module again from the code of its shape takes a fraction of a millisecond, and most such modules are never
// asked for again: each has addresses of its own. L0 would keep the code of every one of them alive.
TEST_CASE("Relink: L0 keeps a module that can be linked again from the second request on", "[cache][relink][l0]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 6> values {1, 2, 3, 4, 5, 6};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	SECTION("the code of a module goes with it; asked for again, the module is linked and kept") {
		CachedEngine cached(options);
		std::weak_ptr<compiler::Executable> generated, linked;
		{
			auto a = cached.compile("", reads(&values[0]));
			generated = a.getState()->executable;
			CHECK(call(a, 10) == 11);
		}
		CHECK(generated.expired());
		{
			auto b = cached.compile("", reads(&values[0]));
			CHECK(statistic(b, "cache.l0") == "absent");
			CHECK(statistic(b, "cache.level") == "L2");
			linked = b.getState()->executable;
		}
		CHECK_FALSE(linked.expired());
		auto c = cached.compile("", reads(&values[0]));
		CHECK(statistic(c, "cache.level") == "L0");
		CHECK(call(c, 10) == 11);
		CHECK(cached.counters().payloadsStored == 1);
		CHECK(cached.counters().payloadsUsed == 1);
	}
	SECTION("a module that runs is shared, and kept from then on") {
		CachedEngine cached(options);
		std::weak_ptr<compiler::Executable> code;
		{
			auto a = cached.compile("", reads(&values[0]));
			auto b = cached.compile("", reads(&values[0]));
			CHECK(statistic(b, "cache.level") == "L0");
			CHECK(a.getState()->executable == b.getState()->executable);
			code = b.getState()->executable;
		}
		CHECK_FALSE(code.expired());
		CHECK(statistic(cached.compile("", reads(&values[0])), "cache.level") == "L0");
		CHECK(cached.counters().payloadsUsed == 0);
	}
	SECTION("modules that are asked for once leave no code behind and push out none that is kept") {
		options.setOption("engine.cache.memoryEntries", 2);
		CachedEngine cached(options);
		{
			auto a = cached.compile("", reads(&values[0]));
			auto b = cached.compile("", reads(&values[0])); // the second request: kept
		}
		std::vector<std::weak_ptr<compiler::Executable>> codes;
		for (size_t i = 1; i < values.size(); ++i) {
			auto module = cached.compile("", reads(&values[i]));
			CHECK(statistic(module, "cache.level") == "L2");
			CHECK(call(module, 10) == 10 + values[i]);
			codes.push_back(module.getState()->executable);
		}
		CHECK(std::all_of(codes.begin(), codes.end(), [](const auto& code) { return code.expired(); }));
		CHECK(cached.counters().memoryEvictions == 0);
		CHECK(statistic(cached.compile("", reads(&values[0])), "cache.level") == "L0");
	}
	SECTION("the memory can be cleared while such a module runs") {
		CachedEngine cached(options);
		auto a = cached.compile("", reads(&values[0]));
		cache::clearMemory(cached.engine.getCompiler());
		auto b = cached.compile("", reads(&values[0]));
		CHECK(statistic(b, "cache.level") == "miss"); // the code of the shape is gone as well
		CHECK(call(a, 10) == 11);
		CHECK(call(b, 10) == 11);
	}
	SECTION("without the option every module is kept: nothing else spares its compile") {
		options.setOption("engine.cache.relink", false);
		CachedEngine cached(options);
		std::weak_ptr<compiler::Executable> code;
		{
			auto a = cached.compile("", reads(&values[0]));
			code = a.getState()->executable;
		}
		CHECK_FALSE(code.expired());
		CHECK(statistic(cached.compile("", reads(&values[0])), "cache.level") == "L0");
	}
}

TEST_CASE("Relink: threads that ask for one module share the code of one link", "[cache][relink][l0][concurrency]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	int64_t value = 1, other = 2;
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	(void) cached.compile("", reads(&other)); // the code of the shape
	constexpr int THREADS = 8;
	std::vector<std::optional<CompiledModule>> modules(THREADS);
	{
		std::vector<std::jthread> threads;
		for (int i = 0; i < THREADS; ++i) {
			threads.emplace_back([&, i] { modules[i].emplace(cached.compile("", reads(&value))); });
		}
	}
	std::set<const compiler::Executable*> codes;
	for (auto& module : modules) {
		CHECK(call(*module, 10) == 11);
		codes.insert(module->getState()->executable.get());
	}
	// the first one links, and the others wait for it and share its code while it runs
	CHECK(codes.size() == 1);
	CHECK(cached.counters().payloadsUsed == 1);
	CHECK(cached.counters().payloadsStored == 1);
	modules.clear();
	CHECK(statistic(cached.compile("", reads(&value)), "cache.level") == "L0");
}

TEST_CASE("Relink: modules in the registry and their importers share code", "[cache][relink][link]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	const auto named = [&](const std::string& name, const int64_t* value) {
		auto module = cached.engine.createModule(name);
		module.registerFunction("f", reads(value));
		return module.compile();
	};
	auto a = named("a", &values[0]);
	auto b = named("b", &values[1]);
	CHECK(statistic(b, "cache.l0") == "linked"); // L0 leaves them alone
	CHECK(statistic(b, "cache.level") == "L2");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);

	auto exporter = cached.engine.createModule("exporter");
	exporter.registerFunction<val<int64_t>(val<int64_t>)>(
	    "scale", [](val<int64_t> x) -> val<int64_t> { return x * val<int64_t>(2); });
	const auto compiledExporter = exporter.compile();
	const auto importer = [&](const std::string& name, const int64_t* value) {
		auto module = cached.engine.createModule(name);
		auto scale = module.importFunction<int64_t(int64_t)>("exporter", "scale");
		module.registerFunction<val<int64_t>(val<int64_t>)>(
		    "f", [scale, value](val<int64_t> x) -> val<int64_t> { return scale(x) + *val<const int64_t*>(value); });
		return module.compile();
	};
	auto first = importer("first", &values[0]);
	auto second = importer("second", &values[1]);
	CHECK(statistic(second, "cache.level") == "L2");
	CHECK(call(first, 10) == 21);
	CHECK(call(second, 10) == 22);
}

TEST_CASE("Relink: exceptions pass through code that was linked again", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	const auto checked = [](const int64_t* value) -> Function {
		return [value](val<int64_t> x) -> val<int64_t> {
			return invoke(throwIfNegative, x) + *val<const int64_t*>(value);
		};
	};
	(void) cached.compile("", checked(&values[0]));
	auto b = cached.compile("", checked(&values[1]));
	CHECK(statistic(b, "cache.level") == "L2");
	CHECK(call(b, 1) == 3);
	CHECK_THROWS_AS(call(b, -1), std::runtime_error);
}

TEST_CASE("Relink: with a directory the code is found in memory first, and by other engines", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	const TemporaryDirectory directory;
	std::array<int64_t, 4> values {1, 2, 3, 4};
	auto options = optionsFor("mlir", directory.path());
	options.setOption("engine.cache.relink", true);
	{
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		CHECK(cache::waitForStores(cached.engine.getCompiler()));
		const auto entries = entriesOf(directory.path(), "l2-");
		REQUIRE(entries.size() == 1);
		// the directory may lose the entry at any time
		fs::remove(entries.front());
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "L2");
		CHECK(call(b, 10) == 12);
		CHECK(cached.counters().payloadsStored == 1);
		// and what was only in memory is not written again
		CHECK(cache::waitForStores(cached.engine.getCompiler()));
		CHECK(entriesOf(directory.path(), "l2-").empty());
	}
	{
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		CHECK(cached.counters().payloadsStored == 1);
	}
	// another engine reads the entry once, and links the next modules from its memory
	CachedEngine other(options);
	auto c = other.compile("", reads(&values[2]));
	CHECK(statistic(c, "cache.level") == "L2");
	for (const auto& entry : entriesOf(directory.path(), "l2-")) {
		fs::remove(entry);
	}
	auto d = other.compile("", reads(&values[3]));
	CHECK(statistic(d, "cache.level") == "L2");
	CHECK(call(c, 10) == 13);
	CHECK(call(d, 10) == 14);
	CHECK(other.counters().payloadsStored == 0);
	CHECK(other.counters().payloadsUsed == 2);
}

TEST_CASE("Relink: a backend without native code to store pays nothing for the option", "[cache][relink]") {
	const auto others = testing::availableBackends({"asmjit", "tbc"});
	if (others.empty()) {
		return;
	}
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor(others.front());
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	// with a key, which has an image to store if there is a directory
	(void) cached.compile("key", reads(&values[0]));
	auto b = cached.compile("key", reads(&values[1]));
	CHECK(statistic(b, "cache.level") == "miss");
	CHECK(statistic(b, "cache.l2") == "backend"); // nothing was hashed for it
	CHECK(statistic(b, "cache.payloadIneligible").empty());
	CHECK(call(b, 10) == 12);
}

TEST_CASE("Relink: which raw addresses are equal counts in memory too", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	const auto sum = [&](const int64_t* a, const int64_t* b) {
		return cached.compile("", [a, b](val<int64_t> x) -> val<int64_t> {
			return *val<const int64_t*>(a) + *val<const int64_t*>(b) * x;
		});
	};
	auto same = sum(&values[0], &values[0]);
	auto different = sum(&values[0], &values[1]);
	auto swapped = sum(&values[1], &values[0]);
	CHECK(statistic(different, "cache.level") == "miss");
	CHECK(statistic(swapped, "cache.level") == "L2");
	CHECK(call(same, 10) == 11);
	CHECK(call(different, 10) == 21);
	CHECK(call(swapped, 10) == 12);
}

TEST_CASE("Relink: a module with a key works without a directory", "[cache][l1][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::atomic<int> traces {0};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	auto a = cached.compile("first", sample(traces));
	auto b = cached.compile("first", sample(traces));
	CHECK(statistic(b, "cache.level") == "L1");
	CHECK(call(a, 2) == 11);
	CHECK(call(b, 2) == 11);
	CHECK(cached.counters().storeFailures == 0);
}

TEST_CASE("Relink: the code in memory is bounded and can be cleared", "[cache][relink]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 3> values {1, 2, 3};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	SECTION("cleared") {
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		cache::clearMemory(cached.engine.getCompiler());
		CHECK(statistic(cached.compile("", reads(&values[1])), "cache.level") == "miss");
		CHECK(statistic(cached.compile("", reads(&values[2])), "cache.level") == "L2");
	}
	SECTION("no memory") {
		options.setOption("engine.cache.memoryEntries", 0);
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "miss");
		CHECK(call(b, 10) == 12);
	}
	SECTION("one entry") {
		options.setOption("engine.cache.memoryEntries", 1);
		CachedEngine cached(options);
		const auto negated = [](const int64_t* value) -> Function {
			return [value](val<int64_t> x) -> val<int64_t> {
				return *val<const int64_t*>(value) - x;
			};
		};
		(void) cached.compile("", reads(&values[0]));
		CHECK(statistic(cached.compile("", reads(&values[1])), "cache.level") == "L2");
		const auto before = cached.counters().memoryEvictions;
		(void) cached.compile("", negated(&values[0])); // the code of another shape takes the place
		CHECK(cached.counters().memoryEvictions > before);
		auto c = cached.compile("", reads(&values[2]));
		CHECK(statistic(c, "cache.level") == "miss");
		CHECK(call(c, 10) == 13);
	}
	SECTION("code that is larger than the bound is not kept, and what is there stays") {
		options.setOption("engine.cache.memoryBytes", 1024);
		CachedEngine cached(options);
		(void) cached.compile("", reads(&values[0]));
		auto b = cached.compile("", reads(&values[1]));
		CHECK(statistic(b, "cache.level") == "miss");
		CHECK(call(b, 10) == 12);
		CHECK(cached.counters().memoryEvictions == 0);
	}
}

TEST_CASE("Relink: threads that miss with other addresses generate the code once", "[cache][relink][concurrency]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	std::array<int64_t, 8> values {0, 1, 2, 3, 4, 5, 6, 7};
	std::atomic<int> wrong {0}, misses {0}, linked {0};
	auto options = optionsFor("mlir");
	options.setOption("engine.cache.relink", true);
	CachedEngine cached(options);
	std::vector<std::thread> threads;
	for (size_t i = 0; i < values.size(); ++i) {
		threads.emplace_back([&, i] {
			auto module = cached.compile("", reads(&values[i]));
			wrong += call(module, 10) == 10 + values[i] ? 0 : 1;
			// a thread that waited for the code of another one did not miss
			const auto level = statistic(module, "cache.level");
			misses += level == "miss" ? 1 : 0;
			linked += level == "L2" ? 1 : 0;
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	CHECK(wrong == 0);
	CHECK(misses == 1);
	CHECK(linked == 7);
	CHECK(cached.counters().payloadsStored == 1);
	CHECK(cached.counters().structuralHits == 7);
}

TEST_CASE("L2: which raw addresses are equal is part of the shape", "[cache][l2][raw]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	const TemporaryDirectory directory;
	std::array<int64_t, 3> values {1, 2, 4};
	const auto sum = [](const int64_t* a, const int64_t* b) -> Function {
		return [a, b](val<int64_t> x) -> val<int64_t> {
			return *val<const int64_t*>(a) + *val<const int64_t*>(b) + x;
		};
	};
	CachedEngine cached(optionsFor("mlir", directory.path()));
	auto two = cached.compile("", sum(&values[0], &values[1]));
	auto one = cached.compile("", sum(&values[2], &values[2]));
	auto twoAgain = cached.compile("", sum(&values[1], &values[2]));
	auto twoDescending = cached.compile("", sum(&values[2], &values[0])); // the order of the addresses is not
	CHECK(statistic(one, "cache.level") == "miss");
	CHECK(statistic(twoAgain, "cache.level") == "L2");
	CHECK(statistic(twoDescending, "cache.level") == "L2");
	CHECK(call(twoDescending, 10) == 15);
	CHECK(call(two, 10) == 13);
	CHECK(call(one, 10) == 18);
	CHECK(call(twoAgain, 10) == 16);
}

TEST_CASE("L2: a key does not find a module with raw addresses, its shape does", "[cache][l1][l2][raw]") {
	if (!HAS_PAYLOADS) {
		return;
	}
	const TemporaryDirectory directory;
	std::array<int64_t, 2> values {1, 2};
	std::atomic<int> traces {0};
	const auto counted = [&](const int64_t* value) -> Function {
		return [&traces, value](val<int64_t> x) -> val<int64_t> {
			++traces;
			return *val<const int64_t*>(value) + x;
		};
	};
	CachedEngine cached(optionsFor("mlir", directory.path()));
	auto a = cached.compile("key", counted(&values[0]));
	const int before = traces;
	auto b = cached.compile("key", counted(&values[1]));
	CHECK(traces > before); // the key cannot vouch for the address
	CHECK(statistic(b, "cache.l1") == "ineligible");
	CHECK(statistic(b, "cache.level") == "L2");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
	CHECK(cache::waitForStores(cached.engine.getCompiler()));
	CHECK(entriesOf(directory.path(), "l1-").empty());
}

TEST_CASE("Tiering: a promotion stores the code of a module with raw addresses", "[cache][tiering][raw]") {
	if (!HAS_PAYLOADS || testing::availableBackends({"asmjit", "tbc"}).empty()) {
		return;
	}
	const TemporaryDirectory directory;
	std::array<int64_t, 2> values {1, 2};
	auto options = optionsFor("", directory.path());
	options.setOption("engine.tiered.promotion", std::string("eager")); // promoted without being called
	CachedEngine cached(options);
	auto a = cached.compile("", reads(&values[0]));
	REQUIRE(a.waitForPromotion(std::chrono::seconds(60)));
	CHECK(a.promotionStatus().error.empty());
	CHECK(cached.counters().payloadsStored == 1);
	auto b = cached.compile("", reads(&values[1]));
	CHECK(b.tier() == Tier::tier1);
	CHECK(statistic(b, "artifact.payload") == "1");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
}

TEST_CASE("Tiering: with relink a promotion keeps the code, and a module of its shape starts at tier 1",
          "[cache][tiering][relink]") {
	if (!HAS_PAYLOADS || testing::availableBackends({"asmjit", "tbc"}).empty()) {
		return;
	}
	std::array<int64_t, 3> values {1, 2, 3};
	auto options = optionsFor("");
	options.setOption("engine.cache.relink", true);
	const bool manual = GENERATE(false, true);
	options.setOption("engine.tiered.promotion", std::string(manual ? "manual" : "eager"));
	CachedEngine cached(options);
	auto a = cached.compile("", reads(&values[0]));
	if (manual) {
		// nothing was promoted yet, so there is no code to link: the next module starts at tier 0 as well
		auto early = cached.compile("", reads(&values[2]));
		CHECK(early.tier() == Tier::tier0);
		CHECK(a.promote());
		REQUIRE(a.waitForPromotion(std::chrono::seconds(60)));
		// and its promotion links what the first one generated
		CHECK(early.promote());
		REQUIRE(early.waitForPromotion(std::chrono::seconds(60)));
		CHECK(early.tier() == Tier::tier1);
		CHECK(statistic(early, "cache.level") == "L2");
		CHECK(call(early, 10) == 13);
	} else {
		REQUIRE(a.waitForPromotion(std::chrono::seconds(60)));
	}
	CHECK(a.promotionStatus().error.empty());
	CHECK(cached.counters().payloadsStored == 1);
	auto b = cached.compile("", reads(&values[1]));
	CHECK(b.tier() == Tier::tier1);
	CHECK(b.promotionStatus().state == PromotionState::none);
	CHECK(statistic(b, "cache.level") == "L2");
	CHECK(statistic(b, "artifact.payload") == "1");
	CHECK(call(a, 10) == 11);
	CHECK(call(b, 10) == 12);
	CHECK(cached.counters().payloadsStored == 1);
}

TEST_CASE("Tiering: with relink modules of one shape that come together are promoted with one compile",
          "[cache][tiering][relink][concurrency]") {
	if (!HAS_PAYLOADS || testing::availableBackends({"asmjit", "tbc"}).empty()) {
		return;
	}
	std::array<int64_t, 8> values {0, 1, 2, 3, 4, 5, 6, 7};
	auto options = optionsFor("");
	options.setOption("engine.cache.relink", true);
	// the promotions that come together are those that `compile()` queues, not those of functions that got hot
	options.setOption("engine.tiered.promotion", std::string("eager"));
	CachedEngine cached(options);
	std::vector<CompiledModule> modules;
	for (const auto& value : values) {
		modules.push_back(cached.compile("", reads(&value)));
	}
	for (size_t i = 0; i < modules.size(); ++i) {
		REQUIRE(modules[i].waitForPromotion(std::chrono::seconds(60)));
		CHECK(modules[i].promotionStatus().error.empty());
		CHECK(modules[i].tier() == Tier::tier1);
		CHECK(call(modules[i], 10) == 10 + values[i]);
	}
	// one of them generated the code; the others linked it, at the start or in their promotion
	const auto counters = cached.counters();
	CHECK(counters.payloadsStored == 1);
	CHECK(counters.payloadsUsed == 7);
	CHECK(counters.structuralHits == 7);
}

TEST_CASE("Payloads: that of another build is not run, its image is used", "[cache][l1][payload]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor("mlir", directory.path());
	{
		CachedEngine cold(options);
		(void) cold.compile("key", sample(traces));
	}
	const char* reason = "buildId";
	std::function<void(nir::Artifact&)> change;
	SECTION("the core") {
		change = [](nir::Artifact& a) {
			a.set(nir::DescriptorKey::CoreBuildId, std::vector<uint8_t>(20, 3));
		};
	}
	SECTION("the plugin") {
		reason = "providerBuildId";
		change = [](nir::Artifact& a) {
			a.set(nir::DescriptorKey::CacheProviderBuild, std::vector<uint8_t>(20, 3));
		};
	}
	SECTION("the CPU") {
		reason = "cpu: other-cpu";
		change = [](nir::Artifact& a) {
			a.payloads.at(0).cpu = "other-cpu";
		};
	}
	for (const auto* prefix : {"l1-", "l2-"}) {
		const auto file = entriesOf(directory.path(), prefix).at(0);
		auto artifact = *nir::readArtifact(readFile(file)).artifact;
		change(artifact);
		writeFile(file, nir::writeArtifact(artifact));
	}
	const int before = traces;
	{
		CachedEngine cached(options);
		auto module = cached.compile("key", sample(traces));
		CHECK(traces == before); // the image spares the trace
		CHECK(statistic(module, "cache.level") == "L1");
		INFO(module.getStatistics()->formatReport("rejected", "mlir"));
		CHECK(statistic(module, "cache.payloadRejected") == reason);
		CHECK(cached.counters().payloadsStored == 1);
		CHECK(call(module, 2) == 11);
		CHECK(cached.counters().payloadsRejected > 0);
	}
	// the entry has a payload of this build again
	CachedEngine cached(options);
	auto module = cached.compile("key", sample(traces));
	INFO(module.getStatistics()->formatReport("again", "mlir"));
	CHECK(statistic(module, "artifact.payload") == "1");
}

TEST_CASE("Tiering: a promotion stores the code, and a hit starts at tier 1", "[cache][tiering]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	{
		auto options = optionsFor("", directory.path());
		options.setOption("engine.tiered.promotion", std::string("eager")); // promoted without being called
		CachedEngine cold(options);
		auto module = cold.compile("key", sample(traces));
		REQUIRE(module.waitForPromotion(std::chrono::seconds(60)));
		CHECK(module.promotionStatus().error.empty());
		CHECK(call(module, 2) == 11);
		CHECK(cold.counters().payloadsStored == 1);
	}
	const int before = traces;
	CachedEngine warm(optionsFor("", directory.path()));
	auto module = warm.compile("key", sample(traces));
	CHECK(traces == before);
	CHECK(module.tier() == Tier::tier1);
	CHECK(module.promotionStatus().state == PromotionState::none);
	CHECK(statistic(module, "artifact.payload") == "1");
	CHECK(call(module, 2) == 11);
}

TEST_CASE("Tiering: a hit skips tracing even if nothing was ever promoted", "[cache][tiering]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	auto options = optionsFor("", directory.path());
	options.setOption("engine.tiered.promotion", std::string("manual"));
	{
		CachedEngine cold(options);
		(void) cold.compile("key", sample(traces));
	}
	const int before = traces;
	CachedEngine warm(options);
	auto module = warm.compile("key", sample(traces));
	CHECK(traces == before);
	CHECK(statistic(module, "cache.level") == "L1");
	CHECK(module.tier() == Tier::tier0);
	CHECK(module.promote());
	REQUIRE(module.waitForPromotion(std::chrono::seconds(60)));
	CHECK(module.tier() == Tier::tier1);
	CHECK(call(module, 2) == 11);
}

TEST_CASE("L2: threads that miss with other bindings generate the code once", "[cache][l2][concurrency]") {
	const TemporaryDirectory directory;
	CachedEngine cached(optionsFor("mlir", directory.path()));
	std::vector<std::thread> threads;
	std::vector<int64_t> values(4, 100);
	std::atomic<int> wrong {0};
	for (size_t i = 0; i < values.size(); ++i) {
		threads.emplace_back([&, i] {
			RuntimeBindings bindings;
			auto state = bindings.bind<int64_t>("state", &values[i]);
			auto module = cached.engine.createModule();
			module.setRuntimeBindings(bindings);
			module.registerFunction<val<int64_t>(val<int64_t>)>("f", [state](val<int64_t> x) -> val<int64_t> {
				*state.get() += x;
				return *state.get();
			});
			auto compiled = module.compile();
			wrong += call(compiled, static_cast<int64_t>(i)) == 100 + static_cast<int64_t>(i) ? 0 : 1;
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	CHECK(wrong == 0);
	CHECK(cached.counters().payloadsStored == 1);
}

#endif

TEST_CASE("NAUTILUS_OPTIONS applies to an engine with caches", "[cache]") {
	struct Guard {
		explicit Guard(const std::string& value) {
			setenv("NAUTILUS_OPTIONS", value.c_str(), 1);
		}
		~Guard() {
			unsetenv("NAUTILUS_OPTIONS");
		}
	};
	const auto backend = backends().front();
	const Guard guard("engine.backend=" + backend);
	const CachedEngine cached(Options {});
	CHECK(cached.engine.getNameOfBackend() == backend);
}

TEST_CASE("Cached modules are saved like others", "[cache][artifact]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};
	const auto options = optionsFor(backends().back(), directory.path());
	std::vector<uint8_t> image;
	{
		CachedEngine cold(options);
		image = saveModule(cold.compile("key", sample(traces)));
	}
	CachedEngine warm(options);
	auto module = warm.compile("key", sample(traces));
	REQUIRE(statistic(module, "cache.level") == "L1");
	CHECK(saveModule(module) == image);
	auto loaded = loadModule(warm.engine, image);
	CHECK(call(loaded, 2) == 11);
}

} // namespace nautilus::engine
