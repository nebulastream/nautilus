#pragma once

#include "nautilus/JITCompiler.hpp"
#include "nautilus/options.hpp"
#include <chrono>
#include <cstdint>
#include <memory>

/// The cache plugin (docs/cache-plugin.md): reuses compiled modules within a process and between processes.
namespace nautilus::cache {

/**
 * @brief A compiler with caches, to pass to an engine: `NautilusEngine engine(cache::createCompiler(options),
 * options)`.
 *
 * It tiers like the engine's own compiler, by the same options. In addition it
 *
 *  - shares the code of modules with equal NIR and equal bindings (L0, in memory; no option needed);
 *  - with `engine.cache.directory`, stores the native code of a module and uses it for equal modules, in this and in
 *    other processes (L2);
 *  - with `engine.cache.relink`, keeps the native code of L2 in memory, with or without a directory, and links it again
 *    for modules that differ only in addresses. With tiering such a module starts at tier 1. L0 keeps a module that
 *    can be linked again from its second request on;
 *  - with `engine.cache.directory` and `engine.cache.key`, finds a module before tracing it (L1). The key must change
 *    whenever the traced code would: the cache cannot check that.
 *
 * A cache directory is executable input: keep it where only the user can write.
 *
 * @throws std::invalid_argument for a cache option with a value of the wrong type, or for a deprecated alias that
 *         contradicts its option
 */
std::unique_ptr<compiler::JITCompiler> createCompiler(const engine::Options& options);

/// What the caches of a compiler did so far.
struct Counters {
	uint64_t requests = 0;
	/// The requests by where the module was found; the rest are misses. A structural hit is one of L2, in the directory
	/// or, with `engine.cache.relink`, in memory.
	uint64_t memoryHits = 0;
	uint64_t semanticHits = 0;
	uint64_t structuralHits = 0;
	/// Native payloads that were linked instead of compiled, and those that did not fit.
	uint64_t payloadsUsed = 0;
	uint64_t payloadsRejected = 0;
	/// Native payloads that were made for the directory or, with `engine.cache.relink`, for the memory.
	uint64_t payloadsStored = 0;
	/// Entries that could not be written. They are written in the background: `waitForStores` first.
	uint64_t storeFailures = 0;
	/// Entries that were removed from the memory cache to keep its bounds: shared modules (L0) and kept code
	/// (`engine.cache.relink`).
	uint64_t memoryEvictions = 0;
};

/// The counters of @p compiler, which `createCompiler` made. Throws `std::invalid_argument` for another one.
Counters counters(const compiler::JITCompiler& compiler);

/// Drops every entry of the memory cache of @p compiler. Modules that share an entry keep running.
void clearMemory(const compiler::JITCompiler& compiler);

/// Waits until everything that @p compiler has stored so far is in `engine.cache.directory`, where other engines and
/// processes find it. Without this a thread writes it in the background, at the latest before the engine is destroyed.
/// Returns false if @p timeout passes first.
bool waitForStores(const compiler::JITCompiler& compiler,
                   std::chrono::milliseconds timeout = std::chrono::milliseconds::max());

} // namespace nautilus::cache
