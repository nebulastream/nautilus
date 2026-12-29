#pragma once

#include "Keys.hpp"
#include "Storage.hpp"
#include "Writer.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/compiler/ModuleCache.hpp"
#include <chrono>
#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace nautilus::persist {
struct Persistence;
} // namespace nautilus::persist

namespace nautilus::cache::detail {

/// A hash of the source of Nautilus and its plugins as it was when this library was built (SourceIdentity.cmake):
/// what generates and loads native code. It stands in for the build of the application in the keys of code that
/// other builds may use (`engine.cache.acrossBuilds`).
const char* sourceIdentity();

/// Values by key within two bounds, of which the least recently used goes first. Not synchronized.
template <class Value>
class LruMap {
public:
	LruMap(uint64_t maxEntries, uint64_t maxBytes) : maxEntries_(maxEntries), maxBytes_(maxBytes) {
	}

	[[nodiscard]] Value* find(const std::string& key) {
		const auto it = index_.find(key);
		if (it == index_.end()) {
			return nullptr;
		}
		entries_.splice(entries_.begin(), entries_, it->second);
		return &it->second->value;
	}

	struct Entry {
		std::string key;
		Value value;
		uint64_t bytes = 0;
	};

	/// Replaces the value of @p key. What had to go for it is moved to @p dropped, so that the caller can free it
	/// outside its lock. Returns how many entries the bounds removed.
	uint64_t add(const std::string& key, Value value, uint64_t bytes, std::list<Entry>& dropped) {
		if (const auto it = index_.find(key); it != index_.end()) {
			drop(it->second, dropped);
		}
		if (bytes > maxBytes_) {
			// it would push out every other entry, and then go itself
			dropped.push_back({key, std::move(value), bytes});
			return 0;
		}
		entries_.push_front({key, std::move(value), bytes});
		index_.emplace(key, entries_.begin());
		bytes_ += bytes;
		uint64_t removed = 0;
		for (; !entries_.empty() && (entries_.size() > maxEntries_ || bytes_ > maxBytes_); ++removed) {
			drop(std::prev(entries_.end()), dropped);
		}
		return removed;
	}

	void remove(const std::string& key, std::list<Entry>& dropped) {
		if (const auto it = index_.find(key); it != index_.end()) {
			drop(it->second, dropped);
		}
	}

	void clear(std::list<Entry>& dropped) {
		dropped.splice(dropped.end(), entries_);
		index_.clear();
		bytes_ = 0;
	}

private:
	void drop(typename std::list<Entry>::iterator entry, std::list<Entry>& dropped) {
		bytes_ -= entry->bytes;
		index_.erase(entry->key);
		dropped.splice(dropped.end(), entries_, entry);
	}

	const uint64_t maxEntries_, maxBytes_;
	std::list<Entry> entries_; // the most recently used first
	std::unordered_map<std::string, typename std::list<Entry>::iterator> index_;
	uint64_t bytes_ = 0;
};

/// The caches of one compiler: L0 in memory, L1 and L2 in a directory and in memory
/// (docs/plans/nautilus-0.4/08-caching.md).
class Cache : public compiler::ModuleCache, public std::enable_shared_from_this<Cache> {
public:
	explicit Cache(const engine::Options& options);

	std::shared_ptr<compiler::CacheRequest> begin(const std::list<compiler::CompilableFunction>& functions,
	                                              const engine::ModuleOptions& options, const std::string& tier0,
	                                              const std::string& tier1) override;

	[[nodiscard]] Counters counters() const;
	void clearMemory();

	/// Waits until what was stored so far is in the directory. False if @p timeout passes first.
	bool waitForStores(std::chrono::milliseconds timeout) const;
	/// Writes what is queued for the directory and stores nothing any more.
	void finishStores();

private:
	class Request;
	using State = std::shared_ptr<engine::details::ModuleState>;

	/// A module that was found or stored under an L1 key in this process, so that the next request reads no file and
	/// canonicalizes nothing.
	struct KnownModule {
		/// Null if the module of the key is not portable. Then the key cannot vouch for the addresses in it, it has to
		/// be traced each time, and nobody has to wait for another thread that does it.
		std::shared_ptr<const persist::Persistence> module;
		nir::Hash128 structure;
		/// When its entry in the directory was last marked as used.
		std::chrono::steady_clock::time_point noted;
	};

	/// A module that L0 does not keep alive. L0 keeps a module so that the next one that is equal to it has nothing to
	/// compile. That is not worth the memory of a module whose code is linked again from what the engine keeps for its
	/// shape (`engine.cache.relink`): most of them differ from every later one in an address. Such a module is found
	/// while something else runs it, and it is kept from the second request on.
	struct SeenModule {
		std::weak_ptr<engine::details::ModuleState> state;
		/// What the module counts once it is kept.
		uint64_t bytes = 0;
	};

	/// The native code of a shape in memory (`engine.cache.relink`): what an L2 entry holds. It is of this build, which
	/// is checked before it is kept.
	struct KeptCode {
		/// The image of the shape. The name of an entry is only a hash of it, so a request compares the images.
		std::shared_ptr<const std::vector<uint8_t>> image;
		/// The payload, without the image. The modules that are linked from it share these bytes.
		std::shared_ptr<const nir::Artifact> code;
		/// When its entry in the directory was last marked as used.
		std::chrono::steady_clock::time_point noted;
	};

	/// The options of a module; most modules of an engine have the same.
	[[nodiscard]] std::shared_ptr<const OptionsKey> optionsKeyOf(const engine::ModuleOptions& options);

	[[nodiscard]] std::optional<KnownModule> findKnown(const std::string& semanticName);
	void addKnown(const std::string& semanticName, KnownModule known, uint64_t bytes);

	[[nodiscard]] State findEntry(const std::string& key);
	/// @p relinkable says that the code of @p state is linked again from what the engine keeps for its shape.
	void addEntry(const std::string& key, State state, uint64_t bytes, bool relinkable);

	/// Single flight: true if the caller is now the one that works on @p key and has to call `leave`. False if another
	/// thread was: it is done, or `engine.cache.waitMs` passed.
	[[nodiscard]] bool enter(const std::string& key);
	void leave(const std::string& key);

	/// True if the native code of L2 is kept in the memory of this engine (`engine.cache.relink`).
	[[nodiscard]] bool keepsCode() const {
		return codes_.has_value();
	}
	/// True if there is a place for native code that is linked again for every module of its shape (L2): the
	/// directory, or the memory of this engine.
	[[nodiscard]] bool storesCode() const {
		return storage_ != nullptr || keepsCode();
	}
	/// What the entry @p name of the directory holds or will hold.
	[[nodiscard]] StoreStatus readArtifact(const std::string& name, std::optional<nir::Artifact>& artifact) const;
	/// Queues @p artifact for the entry @p name of the directory. False if it cannot be stored, which also counts as a
	/// failure.
	bool storeArtifact(const std::string& name, nir::Artifact artifact);

	/// The code that is kept in memory for the L2 entry @p name. Marks the entry of the directory as used now and then:
	/// the code that is found here is never read from there.
	[[nodiscard]] std::optional<KeptCode> findCode(const std::string& name);
	/// Keeps @p code, the artifact of the L2 entry @p name without its image @p image, if the engine keeps code. The
	/// caller has checked that this build may run it. False if it is not kept.
	bool keepCode(const std::string& name, const std::vector<uint8_t>& image,
	              std::shared_ptr<const nir::Artifact> code);

	void count(uint64_t Counters::* counter);

	std::unique_ptr<Storage> storage_;
	uint64_t maxBytes_ = 0;
	bool inMemory_ = true;
	std::chrono::milliseconds wait_ {};

	mutable std::mutex mutex_;
	std::optional<LruMap<State>> entries_;                                             // L0
	std::optional<LruMap<SeenModule>> seen_;                                           // L0, not kept alive
	std::optional<LruMap<KnownModule>> known_;                                         // L1
	std::optional<LruMap<KeptCode>> codes_;                                            // L2, if it is kept in memory
	std::list<std::pair<std::string, std::shared_ptr<const OptionsKey>>> optionsKeys_; // the last few, latest first
	Counters counters_;

	std::mutex flightMutex_;
	std::condition_variable flightDone_;
	std::unordered_set<std::string> flights_;

	std::unique_ptr<Writer> writer_; // of `storage_`, if it is usable; the last member, as it counts its failures
};

} // namespace nautilus::cache::detail
