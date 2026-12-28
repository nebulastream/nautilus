/*
 * Nautilus C API: the cache plugin (docs/cache-plugin.md), which reuses the code of equal modules.
 *
 * Two modules are equal if the same functions were built in the same way, with the same native addresses and bindings.
 * With the option "engine.cache.relink" the addresses may differ: the native code of the "mlir" backend is kept in memory
 * and linked again.
 * The caches find a module when it is compiled, so it has to be built each time; to avoid that too, keep the executable
 * or save an image (nautilus/c/image.h). The option "engine.cache.key" has no effect.
 */
#ifndef NAUTILUS_C_CACHE_H
#define NAUTILUS_C_CACHE_H

#include "nautilus/c/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* nautilus_engine_create() for an engine with a cache in memory and, with the option "engine.cache.directory", one on disk
 * for the native code of the "mlir" backend. The process runs the code in the directory: only the user may be able to
 * write there. */
NAUTILUS_C_API NautilusEngineRef nautilus_engine_create_cached(NautilusOptionsRef options);

/* What the caches of an engine did. */
typedef struct {
	uint64_t requests;          /* compiles */
	uint64_t memory_hits;       /* modules that share the code of another one */
	uint64_t directory_hits;    /* modules whose native code was in the directory or, with "engine.cache.relink", in memory */
	uint64_t payloads_used;     /* native code that was linked instead of compiled */
	uint64_t payloads_rejected; /* native code of another build or for another CPU */
	uint64_t payloads_stored;
	uint64_t store_failures;
	uint64_t memory_evictions; /* modules and kept native code dropped to keep the bounds of the memory cache */
} NautilusCacheCounters;

/* Both fail with NAUTILUS_ERROR_INVALID_ARGUMENT for an engine that nautilus_engine_create_cached() did not make. */
NAUTILUS_C_API NautilusStatus nautilus_engine_cache_counters(NautilusEngineRef engine, NautilusCacheCounters* counters);
/* Empties the cache in memory. Executables that share code keep it. */
NAUTILUS_C_API NautilusStatus nautilus_engine_clear_cache(NautilusEngineRef engine);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_CACHE_H */
