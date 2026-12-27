#include "Cache.hpp"
#include "Keys.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/EnvironmentOptions.hpp"
#include "nautilus/compiler/TieredCompiler.hpp"
#include <stdexcept>

namespace nautilus::cache {

namespace {

/// The tiered compiler of the core with the caches in its path. The core asks them; this class owns the parts and
/// replaces the deprecated option names.
class CachingCompiler final : public compiler::JITCompiler {
public:
	explicit CachingCompiler(const engine::Options& options)
	    : cache_(std::make_shared<detail::Cache>(options)), storeAtEnd_(*cache_), compiler_(options, tracePool_) {
		compiler_.setCache(cache_);
	}
	~CachingCompiler() override {
		// a module that waits for `promote()` refers to the cache through its job, and an entry to the module
		cache_->clearMemory();
	}

	std::unique_ptr<compiler::Executable> compile(wrapper_function function,
	                                              const engine::ModuleOptions& options) const override {
		return compiler_.compile(std::move(function), options);
	}
	std::unique_ptr<compiler::Executable> compile(std::list<compiler::CompilableFunction>& functions,
	                                              const engine::ModuleOptions& options) const override {
		return compiler_.compile(functions, options);
	}
	void compileModule(std::list<compiler::CompilableFunction>& functions, const engine::ModuleOptions& options,
	                   std::shared_ptr<engine::details::ModuleState> state) const override {
		compiler_.compileModule(functions, detail::normalized(options), std::move(state));
	}
	void compileLoaded(std::shared_ptr<const void> module, std::shared_ptr<const void> persistence,
	                   const engine::ModuleOptions& options,
	                   std::shared_ptr<engine::details::ModuleState> state) const override {
		compiler_.compileLoaded(std::move(module), std::move(persistence), options, std::move(state));
	}
	void compileRecorded(std::shared_ptr<const void> module, const engine::ModuleOptions& options,
	                     std::shared_ptr<engine::details::ModuleState> state) const override {
		compiler_.compileRecorded(std::move(module), options, std::move(state));
	}
	bool waitForPromotions(std::chrono::milliseconds timeout) const override {
		return compiler_.waitForPromotions(timeout);
	}
	std::string getName() const override {
		return compiler_.getName();
	}
	const engine::Options& getOptions() const override {
		return compiler_.getOptions();
	}

	[[nodiscard]] detail::Cache& cache() const {
		return *cache_;
	}

private:
	/// A module can keep the cache alive for longer, but what the engine stored is in the directory when it is gone.
	struct StoreAtEnd {
		explicit StoreAtEnd(detail::Cache& cache) : cache(cache) {
		}
		~StoreAtEnd() {
			cache.finishStores();
		}
		StoreAtEnd(const StoreAtEnd&) = delete;
		StoreAtEnd& operator=(const StoreAtEnd&) = delete;
		detail::Cache& cache;
	};
	std::shared_ptr<detail::Cache> cache_;
	StoreAtEnd storeAtEnd_;
	common::ArenaPool tracePool_;
	compiler::TieredJITCompiler compiler_; // destroyed first: ends the promotions, which use the caches
};

const CachingCompiler& cachingCompiler(const compiler::JITCompiler& compiler) {
	const auto* caching = dynamic_cast<const CachingCompiler*>(&compiler);
	if (caching == nullptr) {
		throw std::invalid_argument("this compiler was not made by nautilus::cache::createCompiler");
	}
	return *caching;
}

} // namespace

std::unique_ptr<compiler::JITCompiler> createCompiler(const engine::Options& options) {
	// an engine does this for the compiler that it makes itself
	return std::make_unique<CachingCompiler>(detail::normalized(engine::applyEnvironmentOptions(options)));
}

Counters counters(const compiler::JITCompiler& compiler) {
	return cachingCompiler(compiler).cache().counters();
}

void clearMemory(const compiler::JITCompiler& compiler) {
	cachingCompiler(compiler).cache().clearMemory();
}

bool waitForStores(const compiler::JITCompiler& compiler, std::chrono::milliseconds timeout) {
	return cachingCompiler(compiler).cache().waitForStores(timeout);
}

} // namespace nautilus::cache
