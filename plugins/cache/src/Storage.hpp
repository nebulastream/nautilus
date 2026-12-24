#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// The directory of the persistent caches (docs/plans/nautilus-0.4/08-caching.md §3).
///
/// Every entry is one file, written under a temporary name, synced and renamed, so a reader sees the old entry, the new
/// one or none. The manifest has the size and the time of the last use of each entry and is written last; it is
/// rebuilt from the files if it is lost or damaged. Locks are `flock`s, which work between threads and processes: one
/// of 256 for the entry (by its name) and, inside it, one for the directory.
namespace nautilus::cache::detail {

/// Why an entry could not be read or written.
enum class StoreStatus {
	Ok,
	/// There is no such entry.
	Absent,
	/// The manifest had the entry, its file is gone: it was removed meanwhile.
	Evicted,
	/// The file is not one this class would have written (owner, permissions, a link, too large).
	Corrupt,
	/// The file system refused, or a lock was not free in time.
	Failed,
};

struct StoredBytes {
	StoreStatus status = StoreStatus::Absent;
	std::vector<uint8_t> bytes;
};

class Storage {
public:
	/// Opens @p directory and creates it if needed. Every directory on the way must belong to the user or to root and
	/// must not be writable by others (except a sticky one of root, as /tmp); the last must be private to the user;
	/// none may be a symbolic link. If it cannot be used, `usable()` is false and `problem()` says why; no call throws
	/// or changes anything then.
	Storage(const std::string& directory, uint64_t maxBytes, std::chrono::milliseconds lockTimeout);
	~Storage();
	Storage(const Storage&) = delete;
	Storage& operator=(const Storage&) = delete;

	[[nodiscard]] bool usable() const;
	[[nodiscard]] const std::string& problem() const;

	/// The entry @p name (letters, digits, `-` and `.`, at most 63), and a note of its use at most once a minute.
	[[nodiscard]] StoredBytes read(const std::string& name) const;

	/// Replaces the entry @p name. Removes the entries that were not used for the longest time first if there is no
	/// room.
	StoreStatus write(const std::string& name, const std::vector<uint8_t>& bytes) const;

	/// The names of the entries in the manifest, the least recently used first, and their total size.
	[[nodiscard]] std::vector<std::string> entries() const;
	[[nodiscard]] uint64_t totalBytes() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace nautilus::cache::detail
