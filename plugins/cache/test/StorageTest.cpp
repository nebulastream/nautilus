// The directory of the persistent caches (08-caching.md §3).
#include "Storage.hpp"
#include "TemporaryDirectory.hpp"
#include <atomic>
#include <catch2/catch_all.hpp>
#include <fcntl.h>
#include <fstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using namespace nautilus::cache::detail;
using nautilus::testing::TemporaryDirectory;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

std::vector<uint8_t> bytesOf(size_t size, uint8_t fill = 7) {
	return std::vector<uint8_t>(size, fill);
}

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
	SECTION("changed") {
		std::fstream file(directory.path() + "/manifest", std::ios::in | std::ios::out | std::ios::binary);
		file.seekp(40);
		file.put('Z');
	}
	CHECK(storage.read("a").status == StoreStatus::Ok);
	REQUIRE(storage.write("c", bytesOf(60)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() == 150);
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
