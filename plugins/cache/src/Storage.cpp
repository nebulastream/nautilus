#include "Storage.hpp"
#include "nautilus/nir/Image.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <span>
#include <sys/file.h>
#include <sys/stat.h>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <utility>

namespace nautilus::cache::detail {

namespace {

constexpr const char* USAGE = "usage";
constexpr const char* LOCK = "lock";
constexpr const char* ENTRY_SUFFIX = ".nart";
constexpr int64_t TOUCH_INTERVAL_SECONDS = 60;
/// How long the count of the bytes in use is trusted: it is wrong after a process died between two steps, or after
/// somebody removed files.
constexpr int64_t SCAN_INTERVAL_SECONDS = 3600;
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
	/// Gives up the descriptor without closing it.
	void release() {
		fd_ = -1;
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

int64_t modifiedNs(const struct stat& status) {
#ifdef __APPLE__
	const auto& time = status.st_mtimespec;
#else
	const auto& time = status.st_mtim;
#endif
	return int64_t {time.tv_sec} * 1'000'000'000 + time.tv_nsec;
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

/// The content of the file `usage`, written in place under the lock.
struct Usage {
	char magic[4] {'N', 'C', 'U', '1'};
	/// Over the fields below: a file that was written halfway does not count.
	uint32_t crc = 0;
	uint64_t totalBytes = 0;
	int64_t scanned = 0; ///< when the total was last taken from the files, seconds since the epoch

	[[nodiscard]] uint32_t checksum() const {
		return nir::crc32c({reinterpret_cast<const uint8_t*>(&totalBytes), sizeof(totalBytes) + sizeof(scanned)});
	}
};
static_assert(sizeof(Usage) == 24);

struct Entry {
	std::string name;
	uint64_t size = 0;
	int64_t used = 0; ///< the modification time of its file, in ns
};

} // namespace

struct Storage::Impl {
	Descriptor directory;
	uint64_t maxBytes = 0;
	std::chrono::milliseconds lockTimeout {};
	std::string problem;
	mutable std::atomic<uint64_t> temporary {0};

	/// Opens a file that is written in place, and creates it if there is none.
	[[nodiscard]] Descriptor openOrCreate(const char* name) const {
		// macOS may answer ENOENT, which has no other meaning here, to all but one of the threads or processes that
		// create a file at the same time: it is there when they ask again
		constexpr int ATTEMPTS = 100;
		for (int attempt = 1;; ++attempt) {
			Descriptor file(::openat(directory.get(), name, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK,
			                         S_IRUSR | S_IWUSR));
			if (file.valid() || errno != ENOENT || attempt == ATTEMPTS) {
				return file;
			}
			std::this_thread::yield();
		}
	}

	/// Takes the lock of the directory; an invalid descriptor if it was not free in time. It ends with the descriptor.
	[[nodiscard]] Descriptor lock() const {
		auto file = openOrCreate(LOCK);
		if (!file.valid()) {
			failErrno("open the lock");
		}
		if (!acceptableFile(statusOf(file))) {
			fail("the lock file is not one of the cache");
		}
		const auto deadline = std::chrono::steady_clock::now() + lockTimeout;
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

	/// The entries by what is in the directory, the least recently used first. Also removes temporary files that nobody
	/// will finish.
	[[nodiscard]] std::vector<Entry> scan() const {
		// a descriptor of its own: a directory stream moves the position of the one it is given
		Descriptor own(::openat(directory.get(), ".", O_RDONLY | O_CLOEXEC | O_DIRECTORY));
		DIR* stream = own.valid() ? ::fdopendir(own.get()) : nullptr;
		if (stream == nullptr) {
			failErrno("opendir");
		}
		own.release(); // the stream has it now
		std::vector<std::string> names;
		while (const auto* item = ::readdir(stream)) {
			names.emplace_back(item->d_name);
		}
		::closedir(stream);
		std::vector<Entry> entries;
		for (const auto& file : names) {
			const bool temporaryFile = file.starts_with("tmp-");
			if (!temporaryFile && !file.ends_with(ENTRY_SUFFIX)) {
				continue;
			}
			struct stat status {};
			if (::fstatat(directory.get(), file.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0 ||
			    !acceptableFile(status)) {
				continue;
			}
			if (temporaryFile) {
				if (static_cast<int64_t>(status.st_mtime) + STALE_TEMPORARY_SECONDS < now()) {
					::unlinkat(directory.get(), file.c_str(), 0);
				}
			} else if (auto name = file.substr(0, file.size() - std::strlen(ENTRY_SUFFIX)); validName(name)) {
				entries.push_back({std::move(name), static_cast<uint64_t>(status.st_size), modifiedNs(status)});
			}
		}
		std::sort(entries.begin(), entries.end(),
		          [](const Entry& a, const Entry& b) { return std::tie(a.used, a.name) < std::tie(b.used, b.name); });
		return entries;
	}

	/// The size of the file of the entry @p name, 0 if there is none that `scan` counts.
	[[nodiscard]] uint64_t sizeOf(const std::string& name) const {
		struct stat status {};
		const bool counts =
		    ::fstatat(directory.get(), (name + ENTRY_SUFFIX).c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0 &&
		    acceptableFile(status);
		return counts ? static_cast<uint64_t>(status.st_size) : 0;
	}

	/// The open file with the usage, which may be empty. One that is not of this class is replaced.
	[[nodiscard]] Descriptor openUsage() const {
		for (int attempt = 0; attempt < 2; ++attempt) {
			auto file = openOrCreate(USAGE);
			if (file.valid() && acceptableFile(statusOf(file))) {
				return file;
			}
			if (::unlinkat(directory.get(), USAGE, 0) != 0) {
				failErrno("remove the usage file");
			}
		}
		fail("the usage file is not one of the cache");
	}

	/// The usage as it was noted, or nothing if that is missing, damaged or old.
	static std::optional<Usage> readUsage(const Descriptor& file) {
		Usage usage;
		if (::pread(file.get(), &usage, sizeof(usage), 0) != static_cast<ssize_t>(sizeof(usage)) ||
		    std::memcmp(usage.magic, Usage {}.magic, sizeof(usage.magic)) != 0 || usage.crc != usage.checksum() ||
		    usage.scanned > now() || usage.scanned + SCAN_INTERVAL_SECONDS < now()) {
			return std::nullopt;
		}
		return usage;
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
			failErrno("rename");
		}
	}

	/// Publishes the temporary file with @p size bytes as the entry @p name and keeps the bound. The caller has the
	/// lock. The common case costs the same however many entries there are.
	void publish(const std::string& temporaryFile, const std::string& name, uint64_t size) const {
		const auto file = openUsage();
		auto usage = readUsage(file);
		const auto replaced = sizeOf(name);
		if (!usage || usage->totalBytes < replaced || usage->totalBytes - replaced + size > maxBytes) {
			usage = prune(name, size);
		} else {
			usage->totalBytes -= replaced;
		}
		usage->totalBytes += size;
		usage->crc = usage->checksum();
		// First the note: if the process ends in between, it counts too much, and the next scan comes earlier.
		if (::pwrite(file.get(), &*usage, sizeof(*usage), 0) != static_cast<ssize_t>(sizeof(*usage))) {
			failErrno("write the usage");
		}
		rename(temporaryFile, name + ENTRY_SUFFIX);
	}

	/// The usage without the entry @p name, from the files. If @p size more bytes do not fit, removes the entries that
	/// were not used for the longest time, a tenth of the bound more than necessary: that a store has to look at all
	/// entries stays rare.
	[[nodiscard]] Usage prune(const std::string& name, uint64_t size) const {
		Usage usage;
		usage.scanned = now();
		auto entries = scan();
		std::erase_if(entries, [&](const Entry& e) { return e.name == name; });
		for (const auto& entry : entries) {
			usage.totalBytes += entry.size;
		}
		if (usage.totalBytes + size > maxBytes) {
			const auto target = maxBytes - maxBytes / 10;
			for (const auto& entry : entries) {
				if (usage.totalBytes + size <= target) {
					break;
				}
				if (::unlinkat(directory.get(), (entry.name + ENTRY_SUFFIX).c_str(), 0) == 0 || errno == ENOENT) {
					usage.totalBytes -= entry.size;
				}
			}
			if (usage.totalBytes + size > maxBytes) {
				fail("no room");
			}
		}
		return usage;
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
			return {StoreStatus::Absent, {}};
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
		if (static_cast<int64_t>(status.st_mtime) + TOUCH_INTERVAL_SECONDS < now()) {
			(void) ::futimens(file.get(), nullptr); // its last use; if that fails the entry is removed too early
		}
		return result;
	} catch (const Failure&) {
		return {StoreStatus::Failed, {}};
	}
}

void Storage::touch(const std::string& name) const {
	if (usable() && validName(name)) {
		(void) ::utimensat(impl_->directory.get(), (name + ENTRY_SUFFIX).c_str(), nullptr, AT_SYMLINK_NOFOLLOW);
	}
}

StoreStatus Storage::write(const std::string& name, const std::vector<uint8_t>& bytes, std::string* problem) const {
	try {
		if (!usable()) {
			fail(impl_->problem);
		}
		if (!validName(name)) {
			fail("not a name of an entry");
		}
		if (bytes.size() > impl_->maxBytes) {
			fail("the entry is larger than the bound of the directory");
		}
		const auto temporary = impl_->writeTemporary(bytes);
		try {
			const auto lock = impl_->lock();
			if (!lock.valid()) {
				fail("the lock was not free in time");
			}
			impl_->publish(temporary, name, bytes.size());
		} catch (...) {
			::unlinkat(impl_->directory.get(), temporary.c_str(), 0);
			throw;
		}
		return StoreStatus::Ok;
	} catch (const Failure& e) {
		if (problem != nullptr) {
			*problem = e.message;
		}
		return StoreStatus::Failed;
	}
}

std::vector<std::string> Storage::entries() const {
	std::vector<std::string> names;
	if (usable()) {
		for (auto& entry : impl_->scan()) {
			names.push_back(std::move(entry.name));
		}
	}
	return names;
}

uint64_t Storage::totalBytes() const {
	uint64_t total = 0;
	if (usable()) {
		for (const auto& entry : impl_->scan()) {
			total += entry.size;
		}
	}
	return total;
}

} // namespace nautilus::cache::detail
