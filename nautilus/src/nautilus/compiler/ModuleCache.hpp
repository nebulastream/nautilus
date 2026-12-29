#pragma once

#include "nautilus/compiler/PromotionService.hpp"
#include "nautilus/options.hpp"
#include <functional>
#include <list>
#include <memory>
#include <string>

/// The points where the compiler asks a cache (docs/plans/nautilus-0.4/08-caching.md). The core has no cache: the
/// plugin `nautilus-cache` implements the interface, and a compiler without one never leaves its usual path.
namespace nautilus::engine::details {
struct ModuleState;
} // namespace nautilus::engine::details

namespace nautilus::persist {
struct Persistence;
} // namespace nautilus::persist

namespace nautilus::compiler {

class CompilableFunction;
class CompilationStatistics;
class Executable;

/// The compile of one module as the cache sees it, from before tracing until its optimizing tier is done. Shared by the
/// compile and its promotion; the calls come one after the other, the last two from the thread of the promotion.
class CacheRequest {
public:
	virtual ~CacheRequest() = default;

	/// L1, before tracing: the module that was stored under the caller's key, with the payloads that this build may
	/// use, or null.
	virtual std::shared_ptr<const persist::Persistence> findBeforeTracing() = 0;

	/// L0: @p module is what tracing and conversion, or L1, gave. If an equal module is in memory, or another thread is
	/// compiling one and finishes in time, @p state shares its code and the result is true. If not, the caller compiles
	/// into the state that `ownerState` gives, and calls `publish`.
	virtual bool findInProcess(const std::shared_ptr<const persist::Persistence>& module,
	                           const std::shared_ptr<engine::details::ModuleState>& state) = 0;

	/// The state to compile into: a new one that the cache keeps and @p state will share, or @p state.
	virtual std::shared_ptr<engine::details::ModuleState>
	ownerState(const std::shared_ptr<engine::details::ModuleState>& state) = 0;

	/// L2, after conversion: stores the image under the caller's key if `findBeforeTracing` had none, and returns
	/// @p module with the payload of a structurally equal one if there is one, else @p module.
	virtual std::shared_ptr<const persist::Persistence>
	findStructural(const std::shared_ptr<const persist::Persistence>& module) = 0;

	/// The first code of the module is installed in the state of `ownerState`.
	virtual void publish(const std::shared_ptr<engine::details::ModuleState>& state) = 0;

	/// Makes the optimized code as a native payload, stores it and links it. Null if the module, the backend or the
	/// options do not allow a payload (the caller compiles as without a cache), or if the compile was cancelled. At
	/// most one thread of the process compiles equal modules at a time; the others wait and take its result.
	virtual std::unique_ptr<Executable> compilePersistable(const engine::ModuleOptions& options,
	                                                       CompilationStatistics& statistics,
	                                                       const nirbackend::CancellationToken* cancellation) = 0;

	/// The payload of `findBeforeTracing` or `findStructural` is the code of the module: nothing was compiled for it.
	virtual void payloadInstalled() = 0;

	/// Why the payload of `findBeforeTracing` or `findStructural` was not installed; empty if there was none.
	virtual void payloadTried(const std::shared_ptr<const persist::Persistence>& module,
	                          const std::string& rejected) = 0;

	/// Adds `cache.*` (08-caching.md §4).
	virtual void describe(CompilationStatistics& statistics) const = 0;
};

class ModuleCache {
public:
	virtual ~ModuleCache() = default;
	/// @p functions are those to trace; for a module that was recorded without tracing they are empty, and
	/// `findBeforeTracing` is not called. @p tier0 is empty for a single-tier compiler. Never null.
	virtual std::shared_ptr<CacheRequest> begin(const std::list<CompilableFunction>& functions,
	                                            const engine::ModuleOptions& options, const std::string& tier0,
	                                            const std::string& tier1) = 0;
};

/// Lets @p state run the code of @p owner, now and after the promotion of @p owner installs another. @p statistics are
/// what the module reports until then; null for those of the executable.
void shareCode(const std::shared_ptr<engine::details::ModuleState>& owner,
               const std::shared_ptr<engine::details::ModuleState>& state,
               std::shared_ptr<const CompilationStatistics> statistics);

} // namespace nautilus::compiler
