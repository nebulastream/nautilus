#pragma once

#include "Storage.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/compiler/ModuleCache.hpp"
#include <chrono>
#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace nautilus::cache::detail {

/// The caches of one compiler: L0 in memory, L1 and L2 in a directory (docs/plans/nautilus-0.4/08-caching.md).
class Cache : public compiler::ModuleCache, public std::enable_shared_from_this<Cache> {
public:
	explicit Cache(const engine::Options& options);

	std::shared_ptr<compiler::CacheRequest> begin(const std::list<compiler::CompilableFunction>& functions,
	                                              const engine::ModuleOptions& options, const std::string& tier0,
	                                              const std::string& tier1) override;

	[[nodiscard]] Counters counters() const;
	void clearMemory();

private:
	class Request;
	using State = std::shared_ptr<engine::details::ModuleState>;

	struct Entry {
		std::string key;
		State state;
		uint64_t bytes = 0;
	};

	[[nodiscard]] State findEntry(const std::string& key);
	void addEntry(std::string key, State state, uint64_t bytes);

	/// Single flight: true if the caller is now the one that works on @p key and has to call `leave`. False if another
	/// thread was: it is done, or `engine.cache.waitMs` passed.
	[[nodiscard]] bool enter(const std::string& key);
	void leave(const std::string& key);

	void count(uint64_t Counters::* counter);

	std::unique_ptr<Storage> storage_;
	uint64_t memoryEntries_;
	uint64_t memoryBytes_;
	std::chrono::milliseconds wait_;

	mutable std::mutex mutex_;
	std::list<Entry> entries_; // the most recently used first
	std::unordered_map<std::string, std::list<Entry>::iterator> index_;
	uint64_t entryBytes_ = 0;
	Counters counters_;

	std::mutex flightMutex_;
	std::condition_variable flightDone_;
	std::unordered_set<std::string> flights_;
};

} // namespace nautilus::cache::detail
