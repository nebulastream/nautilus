#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/c/cache.h"
#include "nautilus/cache/plugin.hpp"

using namespace nautilus::capi;
namespace cache = nautilus::cache;

NautilusEngineRef nautilus_engine_create_cached(NautilusOptionsRef options) {
	return createEngine(options, [](const nautilus::engine::Options& engineOptions) {
		return std::make_unique<NautilusOpaqueEngine>(cache::createCompiler(engineOptions), engineOptions);
	});
}

NautilusStatus nautilus_engine_cache_counters(NautilusEngineRef engine, NautilusCacheCounters* counters) {
	return status([&] {
		require(engine != nullptr, "engine is NULL");
		require(counters != nullptr, "counters is NULL");
		const auto found = reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT,
		                            [&] { return cache::counters(engine->engine.getCompiler()); });
		*counters = {.requests = found.requests,
		             .memory_hits = found.memoryHits,
		             .directory_hits = found.structuralHits,
		             .payloads_used = found.payloadsUsed,
		             .payloads_rejected = found.payloadsRejected,
		             .payloads_stored = found.payloadsStored,
		             .store_failures = found.storeFailures,
		             .memory_evictions = found.memoryEvictions};
	});
}

NautilusStatus nautilus_engine_clear_cache(NautilusEngineRef engine) {
	return status([&] {
		require(engine != nullptr, "engine is NULL");
		reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT, [&] { cache::clearMemory(engine->engine.getCompiler()); });
	});
}
