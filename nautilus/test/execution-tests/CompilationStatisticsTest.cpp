#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/tbc/TBCBackend.hpp"
#endif

namespace nautilus::engine {

namespace {

/// Returns the first compilation backend actually linked into this build.
/// Matches ModuleTest.cpp's fallback ordering so the integration test runs
/// wherever any backend is available.
std::string getAnyBackend() {
#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)
	return "mlir";
#elif defined(ENABLE_TRACING) && defined(ENABLE_C_BACKEND)
	return "cpp";
#elif defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
	return "tbc";
#else
	return "";
#endif
}

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
/// tbc as a backend without a NIR port, which still compiles the 0.3 IR.
class BridgedBackend final : public compiler::tbc::TBCBackend {
public:
	[[nodiscard]] bool compilesNir() const override {
		return false;
	}
};
#endif

/// The name of a backend that gets its input through the bridge (the NIR-to-0.3-IR conversion, `compiler/NirToIR.hpp`),
/// or "" if the build has none. Every built-in backend has a NIR port, so the tests of the bridge register one without.
std::string getBridgedBackend() {
#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
	static const std::string name = [] {
		compiler::CompilationBackendRegistry::getInstance()->registerBackend("bridged-tbc",
		                                                                     std::make_unique<BridgedBackend>());
		return "bridged-tbc";
	}();
	return name;
#else
	return "";
#endif
}

val<int32_t> statsAddOne(val<int32_t> x) {
	return x + 1;
}

[[maybe_unused]] val<int32_t> statsAddTwo(val<int32_t> x) {
	return x + 2;
}

} // namespace

TEST_CASE("CompilationStatistics: compiled module exposes pipeline stats of the 0.3 pipeline") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}

	Options options;
	// An explicit backend forces single-tier compilation, so the stats on
	// the active executable carry both frontend and backend keys in the
	// same report.
	options.setOption("engine.backend", backend);
	options.setOption("tracing.nirTracer", false);

	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);

	// Sanity-check: compiled function still works.
	REQUIRE(fn(41) == 42);

	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);

	// Frontend stage timings are always recorded.
	for (const auto* key : {"tracing.ms", "irGeneration.ms", "frontend.totalMs"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<double>(*value));
		REQUIRE(std::get<double>(*value) >= 0.0);
	}

	// What tracing counted (M2.0): counters and the first-run/re-run times.
	for (const auto* key :
	     {"tracing.iterations", "tracing.replayedOperations", "tracing.snapshots", "tracing.operations",
	      "tracing.pausedOperations", "tracing.copies", "tracing.copies.construct", "tracing.copies.assign",
	      "tracing.copies.explicit", "tracing.scopes", "tracing.maxScopeIterations"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<int64_t>(*value));
	}
	REQUIRE(std::get<int64_t>(*stats->find("tracing.iterations")) == 1);
	for (const auto* key : {"tracing.firstRun.ms", "tracing.rerun.ms", "tracing.rerun.follow.ms",
	                        "tracing.rerun.record.ms", "tracing.rerun.paused.ms"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<double>(*value));
	}

	// IR entity counts appear after IR generation.
	const auto* operations = stats->find("ir.operations");
	REQUIRE(operations != nullptr);
	REQUIRE(std::get<int64_t>(*operations) > 0);

	// IR pass manager registers totals + at least the exception-region pass,
	// which every backend needs; the optimization passes depend on the
	// backend (see the policy test below).
	REQUIRE(stats->contains("irPasses.totalMs"));
	REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.ms"));

	// Backend recorded its own total.
	REQUIRE(stats->contains("backend.totalMs"));
	REQUIRE(stats->contains("backend.name"));
	REQUIRE(std::get<std::string>(*stats->find("backend.name")) == backend);

	// The explicit backend runs as the single (tier-1) tier.
	REQUIRE(stats->contains("tier"));
	REQUIRE(std::get<std::string>(*stats->find("tier")) == "tier1");

	// End-to-end total covers everything.
	REQUIRE(stats->contains("compilation.totalMs"));
	REQUIRE(stats->contains("compilation.unitId"));
}

TEST_CASE("CompilationStatistics: compiled module exposes pipeline stats of the NIR pipeline") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}

	Options options;
	options.setOption("engine.backend", backend);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);
	REQUIRE(fn(41) == 42);

	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);

	// The stages of the NIR pipeline: the tracer, the conversion, and for a backend without a NIR port the bridge.
	for (const auto* key : {"tracing.ms", "conversion.ms", "frontend.totalMs"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<double>(*value));
		REQUIRE(std::get<double>(*value) >= 0.0);
	}
	REQUIRE_FALSE(stats->contains("irGeneration.ms"));
	for (const auto* key : {"tracing.iterations", "tracing.operations", "tracing.copies", "tracing.scopes",
	                        "conversion.instructions", "conversion.phis"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<int64_t>(*value));
	}
	REQUIRE(std::get<int64_t>(*stats->find("tracing.iterations")) == 1);

	// tbc, cpp and mlir compile the NIR as it is; the other backends get the 0.3 IR built from it
	if (backend == "tbc" || backend == "cpp" || backend == "mlir") {
		REQUIRE_FALSE(stats->contains("bridge.ms"));
		REQUIRE_FALSE(stats->contains("ir.operations"));
		if (backend == "mlir") {
			REQUIRE(stats->contains("mlir.loweringFromNir.ms"));
			REQUIRE_FALSE(stats->contains("mlir.loweringFromIR.ms"));
		}
	} else {
		REQUIRE(stats->contains("bridge.ms"));
		REQUIRE(std::get<int64_t>(*stats->find("ir.operations")) > 0);
		REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.ms"));
		// the conversion has done what the optimization passes do
		REQUIRE_FALSE(stats->contains("irPasses.ConstantFoldingAndCopyPropagation.ms"));
	}
	REQUIRE(std::get<std::string>(*stats->find("backend.name")) == backend);
	REQUIRE(stats->contains("backend.totalMs"));
	REQUIRE(stats->contains("compilation.totalMs"));
}

namespace {

/// Whether the module's statistics show the full IR optimization pipeline
/// ran: the pass manager records a timing per pass it ran, and constant
/// folding is only ever registered as part of the full pipeline.
[[maybe_unused]] bool ranIROptimizationPasses(const compiler::CompilationStatistics& stats) {
	return stats.contains("irPasses.ConstantFoldingAndCopyPropagation.ms");
}

[[maybe_unused]] bool ranBlockArgumentPruning(const compiler::CompilationStatistics& stats) {
	return stats.contains("irPasses.BlockArgumentPruning.ms");
}

} // namespace

TEST_CASE("CompilationStatistics: per-pass IR counts are opt-in via ir.passStatistics") {
	auto backend = getBridgedBackend();
	if (backend.empty()) {
		SKIP("No backend that executes the IR is available");
	}

	// Timing keys are always recorded; the IR walks behind the entity counts
	// only run when asked for, so the default compile does not pay for them.
	{
		Options options;
		options.setOption("engine.backend", backend);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(stats->contains("irPasses.totalMs"));
		REQUIRE_FALSE(stats->contains("irPasses.baseline.operations"));
		REQUIRE_FALSE(stats->contains("irPasses.exceptionRegionPreparation.operationsDelta"));
	}
	{
		Options options;
		options.setOption("engine.backend", backend);
		options.setOption("ir.passStatistics", true);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(stats->contains("irPasses.baseline.operations"));
		REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.operationsDelta"));
	}
}

TEST_CASE("CompilationStatistics: the NIR conversion reports its counters when the NIR is built") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}
	Options options;
	options.setOption("engine.backend", backend);
	options.setOption("tracing.verifyNir", true);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);
	REQUIRE(fn(41) == 42);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	REQUIRE(std::holds_alternative<double>(*stats->find("conversion.ms")));
	for (const auto* key :
	     {"conversion.instructions", "conversion.phis", "conversion.removedPhis", "conversion.folded", "conversion.cse",
	      "conversion.deadBlocks", "conversion.deadValues", "conversion.foldedBranches", "conversion.loops"}) {
		INFO("missing key: " << key);
		const auto* value = stats->find(key);
		REQUIRE(value != nullptr);
		REQUIRE(std::holds_alternative<int64_t>(*value));
	}
}

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
namespace {

/// A lower-bound search: its loop is traced with two headers, one where `lo`
/// changes and one where `hi` changes, the first holding nothing but a jump
/// to the second.
val<int32_t> statsLowerBound(val<int32_t*> sorted, val<int32_t> length, val<int32_t> needle) {
	val<int32_t> lo = 0;
	val<int32_t> hi = length;
	while (lo < hi) {
		val<int32_t> mid = lo + (hi - lo) / 2;
		if (sorted[mid] < needle) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo;
}

/// Blocks and block arguments left once the IR passes are done, from the
/// baseline counts and every pass's delta.
std::pair<int64_t, int64_t> blocksAndArgumentsAfterPasses(const compiler::CompilationStatistics& stats) {
	int64_t blocks = std::get<int64_t>(*stats.find("irPasses.baseline.blocks"));
	int64_t arguments = std::get<int64_t>(*stats.find("irPasses.baseline.blockArguments"));
	for (const auto& [key, value] : stats) {
		if (key.ends_with(".blocksDelta")) {
			blocks -= std::get<int64_t>(value);
		} else if (key.ends_with(".blockArgumentsDelta")) {
			arguments -= std::get<int64_t>(value);
		}
	}
	return {blocks, arguments};
}

} // namespace

TEST_CASE("CompilationStatistics: a loop traced with two headers compiles to one") {
	std::vector<int32_t> sorted {1, 3, 5, 7, 9, 11};
	Options options;
	// tbc runs the whole IR pipeline, so the counts below are the final shape.
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tracing.nirTracer", false);
	options.setOption("ir.passStatistics", true);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsLowerBound);
	REQUIRE(fn(sorted.data(), 6, 7) == 3);
	REQUIRE(fn(sorted.data(), 6, 12) == 6);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	// Entry (three parameters), one loop header (`lo` and `hi`), the loop body,
	// the `lo` update and the exit. The tracer leaves a jump-only block where
	// `lo` changes in front of the header; threaded during conversion, it never
	// becomes a second header whose phi the body reads directly -- which could
	// then not be cleaned up, and LLVM does not if-convert a loop with two
	// headers.
	REQUIRE(blocksAndArgumentsAfterPasses(*stats) == std::pair<int64_t, int64_t> {5, 5});
}

TEST_CASE("CompilationStatistics: a loop traced with two headers compiles to one in the NIR pipeline") {
	const auto backend = getBridgedBackend();
	if (backend.empty()) {
		SKIP("No backend that takes the bridged IR");
	}
	std::vector<int32_t> sorted {1, 3, 5, 7, 9, 11};
	Options options;
	options.setOption("engine.backend", backend);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsLowerBound);
	REQUIRE(fn(sorted.data(), 6, 7) == 3);
	REQUIRE(fn(sorted.data(), 6, 12) == 6);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	// The IR the bridge builds is the shape the conversion gives, and no IR pass merges its single-predecessor seams
	// (the 0.3 pipeline merged them: 5 blocks and 5 arguments). The counts are pinned to notice a change of the
	// conversion; what must not appear is a second header. The seventh argument is the `lo` of the block in which the
	// two sides of the `if` meet on the way back to the header: it lets a backend compute it without a branch.
	CHECK(std::get<int64_t>(*stats->find("ir.functions")) == 1);
	CHECK(std::get<int64_t>(*stats->find("ir.blocks")) == 7);
	CHECK(std::get<int64_t>(*stats->find("ir.blockArguments")) == 7);
}
#endif

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)
TEST_CASE("CompilationStatistics: mlir reuses the context and the target machines of the compiling thread") {
	// #561: building the MLIRContext and the TargetMachines is most of the fixed cost of a small compile, so a thread
	// that compiles again must not build them again
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	NautilusEngine engine(options);
	auto first = engine.registerFunction(statsAddOne);
	REQUIRE(first(41) == 42);
	auto firstStats = first.getStatistics();
	REQUIRE(firstStats != nullptr);
	REQUIRE(firstStats->contains("mlir.contextsCreated"));
	const auto contexts = std::get<int64_t>(*firstStats->find("mlir.contextsCreated"));
	const auto machines = std::get<int64_t>(*firstStats->find("mlir.targetMachinesCreated"));
	REQUIRE(contexts >= 1);
	REQUIRE(machines >= 1);

	auto second = engine.registerFunction(statsAddTwo);
	REQUIRE(second(40) == 42);
	auto secondStats = second.getStatistics();
	REQUIRE(secondStats != nullptr);
	CHECK(std::get<int64_t>(*secondStats->find("mlir.contextsCreated")) == contexts);
	CHECK(std::get<int64_t>(*secondStats->find("mlir.targetMachinesCreated")) == machines);
}

TEST_CASE("CompilationStatistics: a module compiled by mlir alone gets only block-argument pruning (0.3 pipeline)") {
	// LLVM's pipeline performs the other cleanups itself, so by default the
	// graph goes to the MLIR backend with only its block arguments pruned --
	// the exception-handling analyses still run.
	{
		Options options;
		options.setOption("engine.backend", std::string("mlir"));
		options.setOption("tracing.nirTracer", false);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE_FALSE(ranIROptimizationPasses(*stats));
		REQUIRE(ranBlockArgumentPruning(*stats));
		REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.ms"));
	}
	// The option pins them on regardless of the backend.
	{
		Options options;
		options.setOption("engine.backend", std::string("mlir"));
		options.setOption("tracing.nirTracer", false);
		options.setOption("ir.runOptimizationPasses", true);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(ranIROptimizationPasses(*stats));
	}
	// An opt-in pass is an explicit request: it runs, together with the
	// cleanup pipeline it depends on, even for mlir.
	for (const auto* option : {"ir.enableLocalCSE", "ir.enableStrengthReduction", "ir.enableLICM"}) {
		CAPTURE(option);
		Options options;
		options.setOption("engine.backend", std::string("mlir"));
		options.setOption("tracing.nirTracer", false);
		options.setOption(option, true);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(ranIROptimizationPasses(*stats));
	}
	// ... unless the option pins the passes off.
	{
		Options options;
		options.setOption("engine.backend", std::string("mlir"));
		options.setOption("tracing.nirTracer", false);
		options.setOption("ir.enableLICM", true);
		options.setOption("ir.runOptimizationPasses", false);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE_FALSE(ranIROptimizationPasses(*stats));
		REQUIRE_FALSE(stats->contains("irPasses.LoopInvariantCodeMotion.ms"));
	}
}
#endif

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND)
TEST_CASE("CompilationStatistics: a backend that executes the IR as it is gets the optimization passes") {
	{
		Options options;
		options.setOption("engine.backend", std::string("tbc"));
		options.setOption("tracing.nirTracer", false);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(ranIROptimizationPasses(*stats));
	}
	// ... unless the option turns them off.
	{
		Options options;
		options.setOption("engine.backend", std::string("tbc"));
		options.setOption("tracing.nirTracer", false);
		options.setOption("ir.runOptimizationPasses", false);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE_FALSE(ranIROptimizationPasses(*stats));
		REQUIRE_FALSE(ranBlockArgumentPruning(*stats));
		REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.ms"));
	}
}
#endif

TEST_CASE("CompilationStatistics: the IR passes run on the bridged IR only when asked for") {
	const auto backend = getBridgedBackend();
	if (backend.empty()) {
		SKIP("No backend that takes the bridged IR");
	}
	{
		Options options;
		options.setOption("engine.backend", backend);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		// the conversion has done what they do; the exception regions every backend needs are prepared regardless
		REQUIRE_FALSE(ranIROptimizationPasses(*stats));
		REQUIRE(stats->contains("irPasses.exceptionRegionPreparation.ms"));
	}
	{
		Options options;
		options.setOption("engine.backend", backend);
		options.setOption("ir.runOptimizationPasses", true);
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		auto stats = fn.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(ranIROptimizationPasses(*stats));
	}
}

#if defined(ENABLE_TRACING) && defined(ENABLE_TBC_BACKEND) && defined(ENABLE_MLIR_BACKEND)
TEST_CASE("CompilationStatistics: a two-tier compile optimizes the graph its tbc tier executes") {
	// The graph is traced once and shared by both tiers; tier 0 executes it as
	// it is, so it is optimized even though tier 1 is mlir.
	Options options;
	options.setOption("tracing.nirTracer", false);
	options.setOption("engine.tier0.backend", std::string("tbc"));
	options.setOption("engine.tier1.backend", std::string("mlir"));
	options.setOption("engine.tiered.backgroundPromotion", true);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);
	REQUIRE(fn(41) == 42);
	// The handle's statistics are the tier-0 executable's until promotion
	// swaps in tier 1; either way the frontend keys are the same report.
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	if (std::get<std::string>(*stats->find("tier")) == "tier0") {
		REQUIRE(ranIROptimizationPasses(*stats));
	}
}
#endif

TEST_CASE("CompilationStatistics: NAUTILUS_STATISTICS_FILE receives one JSON line per compilation") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}

	const auto path = std::filesystem::temp_directory_path() / "nautilus-statistics-test.jsonl";
	std::filesystem::remove(path);
	struct EnvironmentGuard {
		explicit EnvironmentGuard(const char* value) {
			setenv("NAUTILUS_STATISTICS_FILE", value, 1);
		}
		~EnvironmentGuard() {
			unsetenv("NAUTILUS_STATISTICS_FILE");
		}
	};

	Options options;
	options.setOption("engine.backend", backend);
	std::string reported;
	{
		const EnvironmentGuard guard(path.c_str());
		NautilusEngine engine(options);
		auto fn = engine.registerFunction(statsAddOne);
		REQUIRE(fn(41) == 42);
		reported = fn.getStatistics()->toJson();
	}

	std::ifstream in(path);
	std::string line;
	REQUIRE(std::getline(in, line));
	REQUIRE(line == reported);
	REQUIRE(line.find("\"compilation.totalMs\":") != std::string::npos);
	REQUIRE_FALSE(std::getline(in, line));
	std::filesystem::remove(path);
}

TEST_CASE("CompilationStatistics: a deferred group is filled when the statistics are read") {
	compiler::CompilationStatistics statistics;
	int filled = 0;
	statistics.set("first", int64_t {1});
	statistics.defer([&](compiler::CompilationStatistics& group) {
		++filled;
		group.set("deferred", int64_t {2});
		group.set("both", int64_t {3});
	});
	statistics.set("both", int64_t {4});
	statistics.set("last", int64_t {5});

	// what a stage asks for while the module compiles does not fill the groups
	REQUIRE(statistics.findDirect("deferred") == nullptr);
	REQUIRE(statistics.findDirect("both") != nullptr);
	REQUIRE(std::get<int64_t>(*statistics.findDirect("both")) == 4);
	REQUIRE(filled == 0);

	// a reader sees the entries where the groups were added, and a value that was set directly wins
	REQUIRE(std::get<int64_t>(*statistics.find("deferred")) == 2);
	REQUIRE(filled == 1);
	std::vector<std::pair<std::string, int64_t>> entries;
	for (const auto& [key, value] : statistics) {
		entries.emplace_back(key, std::get<int64_t>(value));
	}
	REQUIRE(entries ==
	        std::vector<std::pair<std::string, int64_t>> {{"first", 1}, {"deferred", 2}, {"both", 4}, {"last", 5}});
	REQUIRE(filled == 1);
}

TEST_CASE("CompilationStatistics: interpreted module has no stats") {
	Options options;
	options.setOption(std::string(GENERATE("engine.compilation", "engine.Compilation")), false);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);

	REQUIRE(fn(1) == 2);
	REQUIRE(fn.getStatistics() == nullptr);
}

// Backend-internal statistics keys (tbc.*) are covered by backends/tbc/CompilationStatisticsTest.cpp instead of here.

} // namespace nautilus::engine
