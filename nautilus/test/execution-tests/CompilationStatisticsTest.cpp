#include "ExecutionTest.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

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

val<int32_t> statsAddOne(val<int32_t> x) {
	return x + 1;
}

[[maybe_unused]] val<int32_t> statsAddTwo(val<int32_t> x) {
	return x + 2;
}

} // namespace

TEST_CASE("CompilationStatistics: compiled module exposes pipeline stats") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}

	Options options;
	// An explicit backend forces single-tier compilation, so the stats on
	// the active executable carry both frontend and backend keys in the
	// same report.
	options.setOption("engine.backend", backend);
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsAddOne);
	REQUIRE(fn(41) == 42);

	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);

	// The stages before the backend: the tracer and the conversion.
	for (const auto* key : {"tracing.ms", "conversion.ms", "frontend.totalMs"}) {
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
	      "tracing.copies.explicit", "tracing.scopes", "tracing.maxScopeIterations", "conversion.instructions",
	      "conversion.phis"}) {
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

	// The explicit backend runs as the single (tier-1) tier.
	REQUIRE(std::get<std::string>(*stats->find("tier")) == "tier1");
	REQUIRE(std::get<std::string>(*stats->find("backend.name")) == backend);
	REQUIRE(stats->contains("backend.totalMs"));
	REQUIRE(stats->contains("compilation.totalMs"));
	REQUIRE(stats->contains("compilation.unitId"));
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

} // namespace

TEST_CASE("CompilationStatistics: a loop traced with two headers compiles to one") {
	std::vector<int32_t> sorted {1, 3, 5, 7, 9, 11};
	Options options;
	options.setOption("engine.backend", std::string("tbc"));
	NautilusEngine engine(options);
	auto fn = engine.registerFunction(statsLowerBound);
	REQUIRE(fn(sorted.data(), 6, 7) == 3);
	REQUIRE(fn(sorted.data(), 6, 12) == 6);
	auto stats = fn.getStatistics();
	REQUIRE(stats != nullptr);
	// LLVM does not if-convert a loop with two headers. The phis are pinned to notice a change of the conversion: `lo`
	// and `hi` in the header and in the block where the two sides of the `if` meet on the way back to it.
	CHECK(std::get<int64_t>(*stats->find("conversion.loops")) == 1);
	CHECK(std::get<int64_t>(*stats->find("conversion.phis")) == 4);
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

#endif

TEST_CASE("CompilationStatistics: NAUTILUS_STATISTICS_FILE receives one JSON line per compilation") {
	auto backend = getAnyBackend();
	if (backend.empty()) {
		SKIP("No compilation backend available");
	}

	const testing::TemporaryDirectory directory;
	const auto path = directory.path() + "/statistics.jsonl";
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

	// a file that cannot be written does not fail the compile
	const EnvironmentGuard guard((directory.path() + "/missing/statistics.jsonl").c_str());
	NautilusEngine engine(options);
	REQUIRE(engine.registerFunction(statsAddOne)(1) == 2);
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
