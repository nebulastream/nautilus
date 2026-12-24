#include "Storage.hpp"
#include "nautilus/nir/Image.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <map>
#include <span>
#include <sys/file.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace nautilus::cache::detail {

namespace {

constexpr const char* MANIFEST = "manifest";
constexpr const char* ENTRY_SUFFIX = ".nart";
constexpr int64_t TOUCH_INTERVAL_SECONDS = 60;
/// Temporary files older than this were left behind by a process that died.
constexpr int64_t STALE_TEMPORARY_SECONDS = 3600;

struct Failure {
	std::string message;
};

[[noreturn]] void fail(std::string message) {
	throw Failure {std::move(message)};
}

[[noreturn]] void failErrno(const std::string& what) {
	const int error = errno;
	fail(what + ": " + std::strerror(error));
}

class Descriptor {
public:
	Descriptor() = default;
	explicit Descriptor(int fd) : fd_(fd) {
	}
	~Descriptor() {
		reset();
	}
	Descriptor(Descriptor&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {
	}
	Descriptor& operator=(Descriptor&& other) noexcept {
		if (this != &other) {
			reset();
			fd_ = std::exchange(other.fd_, -1);
		}
		return *this;
	}
	[[nodiscard]] int get() const {
		return fd_;
	}
	[[nodiscard]] bool valid() const {
		return fd_ >= 0;
	}

private:
	void reset() {
		if (fd_ >= 0) {
			::close(fd_); // releases a lock on it too
		}
		fd_ = -1;
	}
	int fd_ = -1;
};

struct stat statusOf(const Descriptor& d) {
	struct stat status {};
	if (::fstat(d.get(), &status) != 0) {
		failErrno("fstat");
	}
	return status;
}

void checkDirectory(const Descriptor& directory, bool last) {
	const auto status = statusOf(directory);
	if (!S_ISDIR(status.st_mode) || (status.st_uid != 0 && status.st_uid != ::geteuid())) {
		fail("a directory on the way belongs to another user");
	}
	const bool sticky = status.st_uid == 0 && (status.st_mode & S_ISVTX) != 0;
	if ((status.st_mode & (S_IWGRP | S_IWOTH)) != 0 && !sticky) {
		fail("a directory on the way is writable by other users");
	}
	if (last && (status.st_uid != ::geteuid() || (status.st_mode & (S_IRWXG | S_IRWXO)) != 0)) {
		fail("the directory must belong to the user and have the mode 0700");
	}
}

/// A file of the cache: regular, of this user, private, with one name (or none, if it was replaced since it was
/// opened).
bool acceptableFile(const struct stat& status) {
	return S_ISREG(status.st_mode) && status.st_uid == ::geteuid() && status.st_nlink <= 1 &&
	       (status.st_mode & (S_IRWXG | S_IRWXO | S_ISUID | S_ISGID | S_ISVTX)) == 0;
}

Descriptor openDirectory(const std::string& name) {
	if (name.empty() || name.find('\0') != std::string::npos) {
		fail("not a path");
	}
	constexpr int FLAGS = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
	const std::filesystem::path path(name);
	Descriptor directory(::open(path.is_absolute() ? "/" : ".", FLAGS));
	if (!directory.valid()) {
		failErrno("open");
	}
	checkDirectory(directory, false);
	for (const auto& part : path.relative_path()) {
		if (part.empty() || part == ".") {
			continue;
		}
		if (part == "..") {
			fail("the path contains '..'");
		}
		Descriptor next(::openat(directory.get(), part.c_str(), FLAGS));
		if (!next.valid() && errno == ENOENT) {
			if (::mkdirat(directory.get(), part.c_str(), S_IRWXU) != 0 && errno != EEXIST) {
				failErrno("mkdir " + part.string());
			}
			next = Descriptor(::openat(directory.get(), part.c_str(), FLAGS));
		}
		if (!next.valid()) {
			failErrno("open " + part.string());
		}
		checkDirectory(next, false);
		directory = std::move(next);
	}
	checkDirectory(directory, true);
	return directory;
}

void writeAll(const Descriptor& file, std::span<const uint8_t> bytes) {
	while (!bytes.empty()) {
		const auto count = ::write(file.get(), bytes.data(), bytes.size());
		if (count < 0 && errno == EINTR) {
			continue;
		}
		if (count <= 0) {
			failErrno("write");
		}
		bytes = bytes.subspan(static_cast<size_t>(count));
	}
}

/// The content of @p file if it has at most @p limit bytes; false if it is shorter than its status said.
bool readAll(const Descriptor& file, uint64_t size, std::vector<uint8_t>& bytes) {
	bytes.resize(size);
	size_t done = 0;
	while (done < bytes.size()) {
		const auto count = ::read(file.get(), bytes.data() + done, bytes.size() - done);
		if (count < 0 && errno == EINTR) {
			continue;
		}
		if (count <= 0) {
			return false;
		}
		done += static_cast<size_t>(count);
	}
	return true;
}

int64_t now() {
	return static_cast<int64_t>(::time(nullptr));
}

bool validName(const std::string& name) {
	return !name.empty() && name.size() < 64 - std::strlen(ENTRY_SUFFIX) && name[0] != '.' &&
	       std::all_of(
	           name.begin(), name.end(),
	           [](char c) {
		           return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
		                  c == '.';
	           });
}

// ---- the manifest ------------------------------------------------------------------------------------------------

struct ManifestHeader {
	char magic[4]; // "NCMF"
	uint32_t version;
	uint32_t count;
	/// Over the records with their access times taken as 0: those are changed in place.
	uint32_t crc;
	uint64_t totalBytes;
	uint64_t reserved;
};
static_assert(sizeof(ManifestHeader) == 32);

struct ManifestRecord {
	char name[64]; // zero-padded; the records are sorted by it
	uint64_t size;
	int64_t accessed; // seconds since the epoch
};
static_assert(sizeof(ManifestRecord) == 80);

constexpr uint32_t MANIFEST_VERSION = 1;
constexpr uint64_t MANIFEST_LIMIT = 64ull << 20;

uint32_t manifestCrc(std::vector<ManifestRecord> records) {
	for (auto& r : records) {
		r.accessed = 0;
	}
	return nir::crc32c({reinterpret_cast<const uint8_t*>(records.data()), records.size() * sizeof(ManifestRecord)});
}

struct Entry {
	uint64_t size = 0;
	int64_t accessed = 0;
};
using Manifest = std::map<std::string, Entry>;

} // namespace

struct Storage::Impl {
	Descriptor directory;
	uint64_t maxBytes = 0;
	std::chrono::milliseconds lockTimeout {};
	std::string problem;
	mutable std::atomic<uint64_t> temporary {0};

	/// Takes the lock @p name; an invalid descriptor if it was not free in time. The lock ends with the descriptor.
	[[nodiscard]] Descriptor lock(const std::string& name, std::chrono::milliseconds timeout) const {
		Descriptor file(::openat(directory.get(), name.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK,
		                         S_IRUSR | S_IWUSR));
		if (!file.valid()) {
			failErrno("open " + name);
		}
		if (!acceptableFile(statusOf(file))) {
			fail("the lock file " + name + " is not one of the cache");
		}
		const auto deadline = std::chrono::steady_clock::now() + timeout;
		auto pause = std::chrono::milliseconds(1);
		while (::flock(file.get(), LOCK_EX | LOCK_NB) != 0) {
			if (errno == EINTR) {
				continue;
			}
			if (errno != EWOULDBLOCK) {
				failErrno("flock");
			}
			if (std::chrono::steady_clock::now() >= deadline) {
				return {};
			}
			std::this_thread::sleep_for(pause);
			pause = std::min(pause * 2, std::chrono::milliseconds(20));
		}
		return file;
	}

	/// The lock file of an entry: one of a fixed number, so that they need no cleaning up.
	static std::string lockNameOf(const std::string& entry) {
		const auto shard = nir::crc32c({reinterpret_cast<const uint8_t*>(entry.data()), entry.size()}) & 0xFF;
		return "lock-" + std::to_string(shard);
	}

	/// The manifest file, or nothing if it is missing or damaged. @p file gets the open file.
	std::optional<Manifest> readManifest(Descriptor* file = nullptr) const {
		Descriptor input(::openat(directory.get(), MANIFEST, O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
		if (!input.valid()) {
			return std::nullopt;
		}
		const auto status = statusOf(input);
		std::vector<uint8_t> bytes;
		ManifestHeader header {};
		if (!acceptableFile(status) || static_cast<uint64_t>(status.st_size) > MANIFEST_LIMIT ||
		    static_cast<uint64_t>(status.st_size) < sizeof(header) ||
		    !readAll(input, static_cast<uint64_t>(status.st_size), bytes)) {
			return std::nullopt;
		}
		std::memcpy(&header, bytes.data(), sizeof(header));
		if (std::memcmp(header.magic, "NCMF", 4) != 0 || header.version != MANIFEST_VERSION ||
		    bytes.size() != sizeof(header) + uint64_t {header.count} * sizeof(ManifestRecord)) {
			return std::nullopt;
		}
		std::vector<ManifestRecord> records(header.count);
		if (header.count != 0) {
			std::memcpy(records.data(), bytes.data() + sizeof(header), records.size() * sizeof(ManifestRecord));
		}
		if (manifestCrc(records) != header.crc) {
			return std::nullopt;
		}
		Manifest manifest;
		for (const auto& r : records) {
			const std::string name(r.name, ::strnlen(r.name, sizeof(r.name)));
			if (!validName(name)) {
				return std::nullopt;
			}
			manifest[name] = {r.size, r.accessed};
		}
		if (file != nullptr) {
			*file = std::move(input);
		}
		return manifest;
	}

	/// The entries by what is in the directory. Also removes temporary files that nobody will finish.
	Manifest scan() const {
		Manifest manifest;
		// a descriptor of its own: a directory stream moves the position of the one it is given
		const int fd = ::openat(directory.get(), ".", O_RDONLY | O_CLOEXEC | O_DIRECTORY);
		DIR* stream = fd < 0 ? nullptr : ::fdopendir(fd);
		if (stream == nullptr) {
			failErrno("opendir");
		}
		std::vector<std::string> names;
		while (const auto* item = ::readdir(stream)) {
			names.emplace_back(item->d_name);
		}
		::closedir(stream);
		for (const auto& file : names) {
			struct stat status {};
			if (::fstatat(directory.get(), file.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0 ||
			    !acceptableFile(status)) {
				continue;
			}
			const auto modified = static_cast<int64_t>(status.st_mtime);
			if (file.starts_with("tmp-")) {
				if (modified + STALE_TEMPORARY_SECONDS < now()) {
					::unlinkat(directory.get(), file.c_str(), 0);
				}
			} else if (file.ends_with(ENTRY_SUFFIX)) {
				const auto name = file.substr(0, file.size() - std::strlen(ENTRY_SUFFIX));
				if (validName(name)) {
					manifest[name] = {static_cast<uint64_t>(status.st_size), modified};
				}
			}
		}
		return manifest;
	}

	/// Writes @p bytes to a new temporary file and gives its name.
	std::string writeTemporary(std::span<const uint8_t> bytes) const {
		for (int attempt = 0; attempt < 16; ++attempt) {
			const auto name = "tmp-" + std::to_string(::getpid()) + "-" + std::to_string(temporary.fetch_add(1)) + "-" +
			                  std::to_string(reinterpret_cast<uintptr_t>(this) >> 4);
			Descriptor file(::openat(directory.get(), name.c_str(),
			                         O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR));
			if (!file.valid()) {
				if (errno == EEXIST) {
					continue;
				}
				failErrno("create");
			}
			try {
				writeAll(file, bytes);
				if (::fsync(file.get()) != 0) {
					failErrno("fsync");
				}
			} catch (...) {
				::unlinkat(directory.get(), name.c_str(), 0);
				throw;
			}
			return name;
		}
		fail("no free name for a temporary file");
	}

	void rename(const std::string& from, const std::string& to) const {
		if (::renameat(directory.get(), from.c_str(), directory.get(), to.c_str()) != 0) {
			const int error = errno;
			::unlinkat(directory.get(), from.c_str(), 0);
			errno = error;
			failErrno("rename");
		}
		if (::fsync(directory.get()) != 0) {
			failErrno("fsync of the directory");
		}
	}

	void writeManifest(const Manifest& manifest) const {
		std::vector<ManifestRecord> records;
		uint64_t total = 0;
		for (const auto& [name, entry] : manifest) {
			ManifestRecord r {};
			std::memcpy(r.name, name.data(), name.size());
			r.size = entry.size;
			r.accessed = entry.accessed;
			records.push_back(r);
			total += entry.size;
		}
		ManifestHeader header {{'N', 'C', 'M', 'F'},
		                       MANIFEST_VERSION,
		                       static_cast<uint32_t>(records.size()),
		                       manifestCrc(records),
		                       total,
		                       0};
		std::vector<uint8_t> bytes(sizeof(header) + records.size() * sizeof(ManifestRecord));
		std::memcpy(bytes.data(), &header, sizeof(header));
		if (!records.empty()) {
			std::memcpy(bytes.data() + sizeof(header), records.data(), records.size() * sizeof(ManifestRecord));
		}
		rename(writeTemporary(bytes), MANIFEST);
	}

	/// Notes the use of @p name in place, at most once a minute. A store that replaces the manifest meanwhile drops the
	/// note, which costs nothing but precision of the order of eviction.
	void touch(const std::string& name) const {
		Descriptor file;
		const auto manifest = readManifest(&file);
		const auto it = manifest ? manifest->find(name) : Manifest::const_iterator {};
		if (!manifest || it == manifest->end() || it->second.accessed + TOUCH_INTERVAL_SECONDS > now()) {
			return;
		}
		const auto index = static_cast<uint64_t>(std::distance(manifest->begin(), it));
		const int64_t time = now();
		const auto offset =
		    sizeof(ManifestHeader) + index * sizeof(ManifestRecord) + offsetof(ManifestRecord, accessed);
		(void) !::pwrite(file.get(), &time, sizeof(time), static_cast<off_t>(offset));
	}

	/// Removes the least recently used entries of @p manifest until @p needed more bytes fit. The entry that is being
	/// written, @p writing, stays, as do entries whose lock another writer holds. False if there is no room.
	bool makeRoom(Manifest& manifest, uint64_t needed, const std::string& writing) const {
		uint64_t total = 0;
		std::vector<std::pair<int64_t, std::string>> byAge;
		for (const auto& [name, entry] : manifest) {
			total += entry.size;
			if (name != writing) {
				byAge.emplace_back(entry.accessed, name);
			}
		}
		std::sort(byAge.begin(), byAge.end());
		const auto ownLock = lockNameOf(writing);
		for (const auto& [accessed, name] : byAge) {
			if (total + needed <= maxBytes) {
				break;
			}
			Descriptor held;
			if (lockNameOf(name) != ownLock) {
				held = lock(lockNameOf(name), std::chrono::milliseconds(0));
				if (!held.valid()) {
					continue;
				}
			}
			total -= manifest.at(name).size;
			manifest.erase(name);
			writeManifest(manifest); // the record goes first (08 §3.1)
			::unlinkat(directory.get(), (name + ENTRY_SUFFIX).c_str(), 0);
		}
		return total + needed <= maxBytes;
	}
};

Storage::Storage(const std::string& directory, uint64_t maxBytes, std::chrono::milliseconds lockTimeout)
    : impl_(std::make_unique<Impl>()) {
	impl_->maxBytes = maxBytes;
	impl_->lockTimeout = lockTimeout;
	try {
		impl_->directory = openDirectory(directory);
	} catch (const Failure& e) {
		impl_->problem = e.message;
	}
}

Storage::~Storage() = default;

bool Storage::usable() const {
	return impl_->problem.empty();
}

const std::string& Storage::problem() const {
	return impl_->problem;
}

StoredBytes Storage::read(const std::string& name) const {
	if (!usable() || !validName(name)) {
		return {StoreStatus::Failed, {}};
	}
	try {
		Descriptor file(::openat(impl_->directory.get(), (name + ENTRY_SUFFIX).c_str(),
		                         O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
		if (!file.valid()) {
			if (errno != ENOENT) {
				return {errno == ELOOP ? StoreStatus::Corrupt : StoreStatus::Failed, {}};
			}
			const auto manifest = impl_->readManifest();
			return {manifest && manifest->contains(name) ? StoreStatus::Evicted : StoreStatus::Absent, {}};
		}
		const auto status = statusOf(file);
		if (!acceptableFile(status) || static_cast<uint64_t>(status.st_size) > impl_->maxBytes) {
			return {StoreStatus::Corrupt, {}};
		}
		StoredBytes result {StoreStatus::Ok, {}};
		// entries are replaced, never changed: what the descriptor refers to is one version
		if (!readAll(file, static_cast<uint64_t>(status.st_size), result.bytes)) {
			return {StoreStatus::Corrupt, {}};
		}
		impl_->touch(name);
		return result;
	} catch (const Failure&) {
		return {StoreStatus::Failed, {}};
	}
}

StoreStatus Storage::write(const std::string& name, const std::vector<uint8_t>& bytes) const {
	if (!usable() || !validName(name) || bytes.size() > impl_->maxBytes) {
		return StoreStatus::Failed;
	}
	try {
		const auto entryLock = impl_->lock(Impl::lockNameOf(name), impl_->lockTimeout);
		if (!entryLock.valid()) {
			return StoreStatus::Failed;
		}
		const auto temporary = impl_->writeTemporary(bytes);
		try {
			const auto directoryLock = impl_->lock("lock-directory", impl_->lockTimeout);
			if (!directoryLock.valid()) {
				fail("the lock of the directory was not free in time");
			}
			auto known = impl_->readManifest();
			auto manifest = known ? std::move(*known) : impl_->scan();
			manifest.erase(name); // replaced: its bytes do not count
			if (!impl_->makeRoom(manifest, bytes.size(), name)) {
				fail("no room");
			}
			impl_->rename(temporary, name + ENTRY_SUFFIX);
			manifest[name] = {bytes.size(), now()};
			impl_->writeManifest(manifest);
		} catch (...) {
			::unlinkat(impl_->directory.get(), temporary.c_str(), 0);
			throw;
		}
		return StoreStatus::Ok;
	} catch (const Failure&) {
		return StoreStatus::Failed;
	}
}

std::vector<std::string> Storage::entries() const {
	if (!usable()) {
		return {};
	}
	auto known = impl_->readManifest();
	const auto manifest = known ? std::move(*known) : impl_->scan();
	std::vector<std::pair<int64_t, std::string>> byAge;
	for (const auto& [name, entry] : manifest) {
		byAge.emplace_back(entry.accessed, name);
	}
	std::sort(byAge.begin(), byAge.end());
	std::vector<std::string> names;
	for (auto& [accessed, name] : byAge) {
		names.push_back(std::move(name));
	}
	return names;
}

uint64_t Storage::totalBytes() const {
	uint64_t total = 0;
	if (usable()) {
		auto known = impl_->readManifest();
		for (const auto& [name, entry] : known ? std::move(*known) : impl_->scan()) {
			total += entry.size;
		}
	}
	return total;
}

} // namespace nautilus::cache::detail
