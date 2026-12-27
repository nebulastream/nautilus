// The directory of the persistent caches (08-caching.md §3).
#include "Storage.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/nir/Image.hpp"
#include <algorithm>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using namespace nautilus;
using namespace nautilus::cache::detail;
using nautilus::testing::TemporaryDirectory;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

std::vector<uint8_t> bytesOf(size_t size, uint8_t fill = 7) {
	return std::vector<uint8_t>(size, fill);
}

/// The manifest starts with 32 bytes, its checksum at 12, and has 80 bytes for each entry in the order of the names: 64
/// for the name, the size, and at 72 the time of the last use, which the checksum does not cover.
constexpr size_t HEADER = 32, RECORD = 80, ACCESSED = 72;

std::vector<uint8_t> readFile(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// Overwrites a part of an existing file, which stays the same file.
void patch(const std::string& path, size_t offset, const void* bytes, size_t size) {
	std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
	file.seekp(static_cast<std::streamoff>(offset));
	file.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size));
	REQUIRE(file.good());
}

std::vector<std::string> temporaryFilesIn(const std::string& directory) {
	std::vector<std::string> names;
	for (const auto& file : fs::directory_iterator(directory)) {
		if (auto name = file.path().filename().string(); name.starts_with("tmp-")) {
			names.push_back(std::move(name));
		}
	}
	return names;
}

/// Holds the lock of a file as another process would.
class HeldLock {
public:
	explicit HeldLock(const std::string& path) : file_(::open(path.c_str(), O_RDWR)) {
		REQUIRE(file_ >= 0);
		REQUIRE(::flock(file_, LOCK_EX | LOCK_NB) == 0);
	}
	~HeldLock() {
		::close(file_);
	}
	HeldLock(const HeldLock&) = delete;
	HeldLock& operator=(const HeldLock&) = delete;

private:
	int file_;
};

} // namespace

TEST_CASE("Storage: entries are written, replaced and read, also by another object", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage a(directory.path() + "/new/deep", 1 << 20, 1s);
	INFO(a.problem());
	REQUIRE(a.usable());
	CHECK(a.read("x").status == StoreStatus::Absent);
	REQUIRE(a.write("x", bytesOf(10)) == StoreStatus::Ok);
	REQUIRE(a.write("x", bytesOf(20, 9)) == StoreStatus::Ok);
	REQUIRE(a.write("y", bytesOf(5)) == StoreStatus::Ok);

	const Storage b(directory.path() + "/new/deep", 1 << 20, 1s);
	const auto read = b.read("x");
	REQUIRE(read.status == StoreStatus::Ok);
	CHECK(read.bytes == bytesOf(20, 9));
	CHECK(b.totalBytes() == 25);
	CHECK(b.entries().size() == 2);

	struct stat status {};
	REQUIRE(::stat((directory.path() + "/new/deep").c_str(), &status) == 0);
	CHECK((status.st_mode & 0777) == 0700);
	REQUIRE(::stat((directory.path() + "/new/deep/x.nart").c_str(), &status) == 0);
	CHECK((status.st_mode & 0777) == 0600);
}

TEST_CASE("Storage: the least recently used entry goes first", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	std::this_thread::sleep_for(1100ms); // the times have a resolution of a second
	REQUIRE(storage.write("b", bytesOf(40)) == StoreStatus::Ok);
	REQUIRE(storage.write("c", bytesOf(40)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() <= 100);
	CHECK(storage.read("a").status == StoreStatus::Absent);
	CHECK(storage.read("b").status == StoreStatus::Ok);
	CHECK(storage.read("c").status == StoreStatus::Ok);
	// replacing an entry needs room for the difference only
	CHECK(storage.write("c", bytesOf(60)) == StoreStatus::Ok);
	CHECK(storage.read("b").status == StoreStatus::Ok);
	CHECK(storage.write("d", bytesOf(101)) == StoreStatus::Failed);
	CHECK(storage.read("c").status == StoreStatus::Ok);
}

TEST_CASE("Storage: a lost or damaged manifest is rebuilt from the files", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	REQUIRE(storage.write("b", bytesOf(50)) == StoreStatus::Ok);
	SECTION("lost") {
		fs::remove(directory.path() + "/manifest");
	}
	SECTION("empty") {
		std::ofstream(directory.path() + "/manifest", std::ios::trunc);
	}
	const auto path = directory.path() + "/manifest";
	SECTION("changed") {
		patch(path, HEADER + 8, "Z", 1);
	}
	SECTION("of another version") {
		patch(path, 4, "\x7", 1);
	}
	SECTION("longer than it says") {
		std::ofstream(path, std::ios::app) << "x";
	}
	SECTION("with a name that leads out of the directory") {
		patch(path, HEADER, "../a", 5);
		auto records = readFile(path);
		records.erase(records.begin(), records.begin() + HEADER);
		for (size_t record = 0; record < records.size(); record += RECORD) {
			std::fill_n(records.begin() + static_cast<ptrdiff_t>(record + ACCESSED), 8, 0);
		}
		const auto crc = nir::crc32c(records);
		patch(path, 12, &crc, sizeof(crc));
	}
	SECTION("readable by others") {
		fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write | fs::perms::others_read);
	}
	CHECK(storage.read("a").status == StoreStatus::Ok);
	REQUIRE(storage.write("c", bytesOf(60)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() == 150);
}

TEST_CASE("Storage: a rebuilt manifest has the entries only", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	fs::remove(directory.path() + "/manifest");
	const auto add = [&](const std::string& name, fs::perms others = fs::perms::none) {
		const auto path = directory.path() + "/" + name;
		std::ofstream(path) << std::string(300, 'x');
		fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write | others);
		return path;
	};
	add("b.nart", fs::perms::others_read);
	add(".hidden.nart");
	add("with space.nart");
	add("other.txt");
	fs::create_symlink(directory.path() + "/other.txt", directory.path() + "/link.nart");
	// what a process that died has left is removed after an hour, and that of one that writes now is not
	fs::last_write_time(add("tmp-old"), fs::file_time_type::clock::now() - 2h);
	add("tmp-new");

	CHECK(storage.entries() == std::vector<std::string> {"a"});
	CHECK(storage.totalBytes() == 40);
	REQUIRE(storage.write("c", bytesOf(60)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() == 100);
	CHECK(temporaryFilesIn(directory.path()) == std::vector<std::string> {"tmp-new"});
	CHECK(fs::exists(directory.path() + "/other.txt"));
}

TEST_CASE("Storage: reading an entry makes it the most recent one, once a minute", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	for (const auto* name : {"a", "b", "c"}) {
		REQUIRE(storage.write(name, bytesOf(10)) == StoreStatus::Ok);
	}
	// long ago, b first
	const auto now = static_cast<int64_t>(::time(nullptr));
	const int64_t used[] = {now - 500, now - 1000, now - 30};
	for (size_t i = 0; i < 3; ++i) {
		patch(directory.path() + "/manifest", HEADER + i * RECORD + ACCESSED, &used[i], sizeof(used[i]));
	}
	CHECK(storage.entries() == std::vector<std::string> {"b", "a", "c"});
	REQUIRE(storage.read("b").status == StoreStatus::Ok);
	CHECK(storage.entries() == std::vector<std::string> {"a", "c", "b"});
	// c was used less than a minute ago: the note is not worth a write
	const auto manifest = readFile(directory.path() + "/manifest");
	REQUIRE(storage.read("c").status == StoreStatus::Ok);
	CHECK(readFile(directory.path() + "/manifest") == manifest);
}

TEST_CASE("Storage: a file that is gone but in the manifest was evicted", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	fs::remove(directory.path() + "/a.nart");
	CHECK(storage.read("a").status == StoreStatus::Evicted);
	CHECK(storage.write("a", bytesOf(41)) == StoreStatus::Ok);
	CHECK(storage.read("a").status == StoreStatus::Ok);
}

TEST_CASE("Storage: nothing is read or written through a link or in a foreign place", "[cache][storage]") {
	const TemporaryDirectory directory;
	const auto real = directory.path() + "/real";
	{
		const Storage storage(real, 1000, 1s);
		REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	}
	SECTION("the directory is a symbolic link") {
		fs::create_directory_symlink(real, directory.path() + "/link");
		CHECK_FALSE(Storage(directory.path() + "/link", 1000, 1s).usable());
	}
	SECTION("the directory is open to others") {
		fs::permissions(real, fs::perms::owner_all | fs::perms::group_read);
		CHECK_FALSE(Storage(real, 1000, 1s).usable());
	}
	SECTION("a parent is writable by others") {
		fs::create_directory(directory.path() + "/shared");
		fs::permissions(directory.path() + "/shared", fs::perms::all);
		CHECK_FALSE(Storage(directory.path() + "/shared/cache", 1000, 1s).usable());
	}
	SECTION("the path goes up") {
		CHECK_FALSE(Storage(real + "/../real", 1000, 1s).usable());
	}
	SECTION("no path") {
		CHECK_FALSE(Storage("", 1000, 1s).usable());
		CHECK_FALSE(Storage(std::string("/a\0b", 4), 1000, 1s).usable());
	}
	SECTION("a directory that cannot be made") {
		std::ofstream(directory.path() + "/file") << "x";
		const Storage storage(directory.path() + "/file/cache", 1000, 1s);
		REQUIRE_FALSE(storage.usable());
		CHECK_FALSE(storage.problem().empty());
		// it stays unusable, and says so without an exception
		CHECK(storage.read("a").status == StoreStatus::Failed);
		CHECK(storage.write("a", bytesOf(3)) == StoreStatus::Failed);
		CHECK(storage.entries().empty());
		CHECK(storage.totalBytes() == 0);
	}
	SECTION("a lock file that others can open") {
		fs::permissions(real + "/lock-directory",
		                fs::perms::owner_read | fs::perms::owner_write | fs::perms::others_read);
		const Storage storage(real, 1000, 1s);
		CHECK(storage.write("a", bytesOf(3)) == StoreStatus::Failed);
		CHECK(storage.read("a").bytes == bytesOf(40));
		CHECK(temporaryFilesIn(real).empty());
	}
	SECTION("a lock file that is a directory") {
		fs::remove(real + "/lock-directory");
		fs::create_directory(real + "/lock-directory");
		const Storage storage(real, 1000, 1s);
		CHECK(storage.write("a", bytesOf(3)) == StoreStatus::Failed);
		CHECK(temporaryFilesIn(real).empty());
	}
	SECTION("an entry is a directory") {
		fs::remove(real + "/a.nart");
		fs::create_directories(real + "/a.nart/something");
		const Storage storage(real, 1000, 1s);
		CHECK(storage.read("a").status == StoreStatus::Corrupt);
		CHECK(storage.write("a", bytesOf(3)) == StoreStatus::Failed);
		CHECK(temporaryFilesIn(real).empty());
		CHECK(storage.write("b", bytesOf(3)) == StoreStatus::Ok);
	}
	SECTION("an entry is a symbolic link") {
		std::ofstream(directory.path() + "/outside") << "secret";
		fs::remove(real + "/a.nart");
		fs::create_symlink(directory.path() + "/outside", real + "/a.nart");
		const Storage storage(real, 1000, 1s);
		CHECK(storage.read("a").status == StoreStatus::Corrupt);
		CHECK(storage.write("a", bytesOf(3)) == StoreStatus::Ok); // replaces the link, not what it names
		std::string text;
		std::ifstream(directory.path() + "/outside") >> text;
		CHECK(text == "secret");
	}
	SECTION("an entry has a second name") {
		fs::create_hard_link(real + "/a.nart", directory.path() + "/second");
		CHECK(Storage(real, 1000, 1s).read("a").status == StoreStatus::Corrupt);
	}
	SECTION("an entry is readable by others") {
		fs::permissions(real + "/a.nart", fs::perms::owner_read | fs::perms::group_read);
		CHECK(Storage(real, 1000, 1s).read("a").status == StoreStatus::Corrupt);
	}
	SECTION("a name that is a path") {
		const Storage storage(real, 1000, 1s);
		CHECK(storage.write("../a", bytesOf(3)) == StoreStatus::Failed);
		CHECK(storage.read("../a").status == StoreStatus::Failed);
	}
}

TEST_CASE("Storage: a lock that is not free in time fails the store only", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 50ms);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	int ready[2], stop[2];
	REQUIRE(::pipe(ready) == 0);
	REQUIRE(::pipe(stop) == 0);
	const auto child = ::fork();
	if (child == 0) {
		// holds the lock of the directory until it is told to stop
		const int file = ::open((directory.path() + "/lock-directory").c_str(), O_RDWR);
		char c = ::flock(file, LOCK_EX) == 0 ? 1 : 0;
		(void) !::write(ready[1], &c, 1);
		(void) !::read(stop[0], &c, 1);
		::_exit(0);
	}
	char locked = 0;
	REQUIRE(::read(ready[0], &locked, 1) == 1);
	REQUIRE(locked == 1);
	CHECK(storage.write("b", bytesOf(40)) == StoreStatus::Failed);
	CHECK(storage.read("a").status == StoreStatus::Ok);
	REQUIRE(::write(stop[1], &locked, 1) == 1);
	int status = 0;
	::waitpid(child, &status, 0);
	CHECK(storage.write("b", bytesOf(40)) == StoreStatus::Ok);
	for (const int fd : {ready[0], ready[1], stop[0], stop[1]}) {
		::close(fd);
	}
}

TEST_CASE("Storage: an entry that another writer replaces is not evicted", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 50ms);
	REQUIRE(storage.write("a", bytesOf(60)) == StoreStatus::Ok);
	std::string lock;
	for (const auto& file : fs::directory_iterator(directory.path())) {
		const auto name = file.path().filename().string();
		if (name.starts_with("lock-") && name != "lock-directory") {
			lock = file.path().string();
		}
	}
	REQUIRE_FALSE(lock.empty()); // that of a
	{
		const HeldLock writer(lock);
		CHECK(storage.write("b", bytesOf(60)) == StoreStatus::Failed); // nothing else would make room
		CHECK(storage.write("c", bytesOf(40)) == StoreStatus::Ok);
		CHECK(storage.read("a").status == StoreStatus::Ok);
		CHECK(temporaryFilesIn(directory.path()).empty());
	}
	CHECK(storage.write("b", bytesOf(60)) == StoreStatus::Ok);
	CHECK(storage.read("a").status == StoreStatus::Absent);
	CHECK(storage.read("c").status == StoreStatus::Ok);
}

TEST_CASE("Storage: threads that write and read see whole entries", "[cache][storage][concurrency]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 4000, 10s);
	std::atomic<int> bad {0}, failed {0};
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (int i = 0; i < 40; ++i) {
				const auto name = "e" + std::to_string((t + i) % 6);
				const auto size = static_cast<size_t>(500 + 100 * t);
				if (storage.write(name, bytesOf(size, static_cast<uint8_t>(size / 100))) != StoreStatus::Ok) {
					++failed;
				}
				const auto read = storage.read(name);
				if (read.status == StoreStatus::Ok &&
				    read.bytes != bytesOf(read.bytes.size(), static_cast<uint8_t>(read.bytes.size() / 100))) {
					++bad;
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	CHECK(bad == 0);
	CHECK(failed == 0);
	CHECK(storage.totalBytes() <= 4000);
	uint64_t onDisk = 0;
	for (const auto& file : fs::directory_iterator(directory.path())) {
		onDisk += file.path().extension() == ".nart" ? file.file_size() : 0;
		CHECK_FALSE(file.path().filename().string().starts_with("tmp-"));
	}
	CHECK(onDisk == storage.totalBytes());
}
