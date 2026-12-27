#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// The directory of the persistent caches (docs/plans/nautilus-0.4/08-caching.md §3).
///
/// Every entry is one file, written under a temporary name and renamed, so a reader sees the old entry, the new one or
/// none. Nothing is synced: after a crash of the system an entry may be empty or torn, and its checksum says so. The
/// modification time of a file is the time of its last use. The bytes in use are noted in the file `usage`, which only
/// saves looking at all entries on every store. One `flock`, which works between threads and processes, is held to
/// publish an entry; reading needs none.
namespace nautilus::cache::detail {

/// Why an entry could not be read or written.
enum class StoreStatus {
	Ok,
	/// There is no such entry.
	Absent,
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

	/// Notes that the entry @p name is in use without reading it.
	void touch(const std::string& name) const;

	/// Replaces the entry @p name. If there is no room, removes the entries that were not used for the longest time.
	/// @p problem gets the reason if it fails.
	StoreStatus write(const std::string& name, const std::vector<uint8_t>& bytes, std::string* problem = nullptr) const;

	/// The names of the entries, the least recently used first, and their total size.
	[[nodiscard]] std::vector<std::string> entries() const;
	[[nodiscard]] uint64_t totalBytes() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace nautilus::cache::detail
