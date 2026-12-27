// What a request costs with the cache plugin (docs/cache-plugin.md), by the level that answers it. Every sample is the
// compile of a module and the first call of its function: `mlir` generates its code on the first lookup only.
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/config.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace nautilus::engine {

namespace {

constexpr int OPERATIONS = 64;

/// A function of OPERATIONS operations that is another one for every @p seed.
std::function<val<int64_t>(val<int64_t>)> kernel(int64_t seed) {
	return [seed](val<int64_t> x) -> val<int64_t> {
		val<int64_t> result = x + val<int64_t>(seed);
		for (static_val<int64_t> i = 1; i < OPERATIONS; i += 2) {
			result = result * val<int64_t>(i + 2) + x;
		}
		return result;
	};
}

int64_t compileAndCall(const NautilusEngine& engine, const std::string& key, int64_t seed, const char* level) {
	auto module = engine.createModule();
	if (!key.empty()) {
		module.setOption("engine.cache.key", key);
	}
	module.registerFunction("f", kernel(seed));
	auto compiled = module.compile();
	if (level != nullptr && std::get<std::string>(*compiled.getStatistics()->find("cache.level")) != level) {
		throw std::runtime_error(std::string("the module was not found in ") + level);
	}
	return compiled.getFunction<int64_t(int64_t)>("f")(1);
}

Options optionsFor(const std::string& backend, const std::string& directory = "") {
	Options options;
	options.setOption("engine.backend", backend);
	if (!directory.empty()) {
		options.setOption("engine.cache.directory", directory);
	}
	return options;
}

} // namespace

TEST_CASE("Cache Benchmark") {
	std::vector<std::string> backends;
#ifdef ENABLE_ASMJIT_BACKEND
	backends.emplace_back("asmjit");
#endif
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
	for (const auto& backend : backends) {
		int64_t seed = 0;
		const testing::TemporaryDirectory directory;
		const auto options = optionsFor(backend), persistent = optionsFor(backend, directory.path());

		// nothing is found: what the caches add to a compile (compare with `off`)
		const NautilusEngine plain(options);
		BENCHMARK("cache_" + backend + "_off") {
			return compileAndCall(plain, "", ++seed, nullptr);
		};
		const NautilusEngine cached(cache::createCompiler(options), options);
		BENCHMARK("cache_" + backend + "_miss") {
			return compileAndCall(cached, "", ++seed, "miss");
		};
		const NautilusEngine storing(cache::createCompiler(persistent), persistent);
		BENCHMARK("cache_" + backend + "_store") {
			++seed;
			return compileAndCall(storing, "stored" + std::to_string(seed), seed, "miss");
		};

		(void) compileAndCall(cached, "key", 0, nullptr);
		BENCHMARK("cache_" + backend + "_hitStructure") {
			return compileAndCall(cached, "", 0, "L0");
		};
		BENCHMARK("cache_" + backend + "_hitKey") {
			return compileAndCall(cached, "key", 0, "L1");
		};

		(void) compileAndCall(storing, "key", 0, nullptr);
		(void) cache::waitForStores(storing.getCompiler());
		auto noMemory = persistent;
		noMemory.setOption("engine.cache.memoryEntries", 0); // as in a new process
		const NautilusEngine reading(cache::createCompiler(noMemory), noMemory);
		BENCHMARK("cache_" + backend + "_hitDirectory") {
			return compileAndCall(reading, "key", 0, "L1");
		};
	}
}

} // namespace nautilus::engine
