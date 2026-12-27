// The directory of the persistent caches (08-caching.md §3).
#include "Storage.hpp"
#include "TemporaryDirectory.hpp"
#include <atomic>
#include <barrier>
#include <catch2/catch_all.hpp>
#include <fcntl.h>
#include <fstream>
#include <mutex>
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

void setAge(const TemporaryDirectory& directory, const std::string& file, std::chrono::seconds age) {
	fs::last_write_time(directory.path() + "/" + file, fs::file_time_type::clock::now() - age);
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

TEST_CASE("Storage: the least recently used entries go first", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	REQUIRE(storage.write("b", bytesOf(40)) == StoreStatus::Ok);
	setAge(directory, "a.nart", 3h);
	setAge(directory, "b.nart", 2h);
	SECTION("by the time of the store") {
		REQUIRE(storage.write("c", bytesOf(40)) == StoreStatus::Ok);
		CHECK(storage.entries() == std::vector<std::string> {"b", "c"});
	}
	SECTION("a hit counts as a use") {
		REQUIRE(storage.read("a").status == StoreStatus::Ok);
		REQUIRE(storage.write("c", bytesOf(40)) == StoreStatus::Ok);
		CHECK(storage.entries() == std::vector<std::string> {"a", "c"});
	}
	SECTION("replacing an entry needs room for the difference only") {
		REQUIRE(storage.write("b", bytesOf(60)) == StoreStatus::Ok);
		CHECK(storage.entries() == std::vector<std::string> {"a", "b"});
		CHECK(storage.totalBytes() == 100);
		REQUIRE(storage.write("b", bytesOf(61)) == StoreStatus::Ok);
		CHECK(storage.entries() == std::vector<std::string> {"b"});
	}
	SECTION("an entry beyond the bound removes nothing") {
		CHECK(storage.write("d", bytesOf(101)) == StoreStatus::Failed);
		CHECK(storage.totalBytes() == 80);
		CHECK(storage.write("d", bytesOf(100)) == StoreStatus::Ok);
		CHECK(storage.entries() == std::vector<std::string> {"d"});
	}
}

TEST_CASE("Storage: a hit is noted at most once a minute", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	setAge(directory, "a.nart", 30s);
	const auto before = fs::last_write_time(directory.path() + "/a.nart");
	REQUIRE(storage.read("a").status == StoreStatus::Ok);
	// in parentheses: Catch2 cannot print the file times of libc++, whose ticks are 128 bits wide
	CHECK((fs::last_write_time(directory.path() + "/a.nart") == before));
	setAge(directory, "a.nart", 90s);
	SECTION("by reading") {
		REQUIRE(storage.read("a").status == StoreStatus::Ok);
	}
	SECTION("without reading") {
		storage.touch("a");
		storage.touch("b"); // there is none
	}
	CHECK((fs::last_write_time(directory.path() + "/a.nart") > before));
	CHECK(storage.entries().size() == 1);
}

TEST_CASE("Storage: a full directory makes room for more than one store", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	for (int i = 0; i < 100; ++i) {
		REQUIRE(storage.write("e" + std::to_string(i), bytesOf(10)) == StoreStatus::Ok);
	}
	CHECK(storage.totalBytes() == 1000);
	REQUIRE(storage.write("one", bytesOf(10)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() == 900);
	REQUIRE(storage.write("two", bytesOf(10)) == StoreStatus::Ok);
	CHECK(storage.totalBytes() == 910);
}

TEST_CASE("Storage: the bound holds without a trustworthy usage file", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	const auto usage = directory.path() + "/usage";
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	REQUIRE(storage.write("b", bytesOf(50)) == StoreStatus::Ok);
	setAge(directory, "a.nart", 2h);
	SECTION("lost") {
		fs::remove(usage);
	}
	SECTION("empty") {
		std::ofstream(usage, std::ios::trunc);
	}
	SECTION("changed") {
		std::fstream file(usage, std::ios::in | std::ios::out | std::ios::binary);
		file.seekp(8); // the lowest byte of the total
		file.put(1);
	}
	SECTION("a link to another file") {
		std::ofstream(directory.path() + "/other") << "text";
		fs::remove(usage);
		fs::create_symlink(directory.path() + "/other", usage);
	}
	CHECK(storage.read("a").status == StoreStatus::Ok);
	setAge(directory, "a.nart", 2h);
	REQUIRE(storage.write("c", bytesOf(20)) == StoreStatus::Ok);
	CHECK(storage.entries() == std::vector<std::string> {"b", "c"});
	if (std::ifstream other(directory.path() + "/other"); other) {
		std::string text;
		other >> text;
		CHECK(text == "text");
	}
}

TEST_CASE("Storage: an entry that is replaced counts once", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	const auto noted = [&] {
		std::ifstream file(directory.path() + "/usage", std::ios::binary);
		uint64_t total = 0;
		file.seekg(8);
		file.read(reinterpret_cast<char*>(&total), sizeof(total));
		return total;
	};
	REQUIRE(storage.write("old", bytesOf(30)) == StoreStatus::Ok);
	setAge(directory, "old.nart", 2h);
	REQUIRE(storage.write("a", bytesOf(50)) == StoreStatus::Ok);
	CHECK(noted() == 80);
	REQUIRE(storage.write("a", bytesOf(60)) == StoreStatus::Ok);
	CHECK(noted() == 90);
	fs::remove(directory.path() + "/usage"); // the next store looks at the files
	REQUIRE(storage.write("a", bytesOf(65)) == StoreStatus::Ok);
	CHECK(noted() == 95);
	CHECK(storage.totalBytes() == 95); // "old" did not have to go
}

TEST_CASE("Storage: an entry that somebody removed is absent and can be stored again", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1000, 1s);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok);
	fs::remove(directory.path() + "/a.nart");
	CHECK(storage.read("a").status == StoreStatus::Absent);
	CHECK(storage.write("a", bytesOf(41)) == StoreStatus::Ok);
	CHECK(storage.read("a").status == StoreStatus::Ok);
}

TEST_CASE("Storage: temporary files that nobody will finish are removed", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 100, 1s);
	for (const auto* name : {"tmp-old", "tmp-new"}) {
		std::ofstream(directory.path() + "/" + name) << "x";
		fs::permissions(directory.path() + "/" + name, fs::perms::owner_read | fs::perms::owner_write);
	}
	setAge(directory, "tmp-old", 2h);
	REQUIRE(storage.write("a", bytesOf(40)) == StoreStatus::Ok); // the first store looks at the files
	CHECK_FALSE(fs::exists(directory.path() + "/tmp-old"));
	CHECK(fs::exists(directory.path() + "/tmp-new"));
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
		const int file = ::open((directory.path() + "/lock").c_str(), O_RDWR);
		char c = ::flock(file, LOCK_EX) == 0 ? 1 : 0;
		(void) !::write(ready[1], &c, 1);
		(void) !::read(stop[0], &c, 1);
		::_exit(0);
	}
	char locked = 0;
	REQUIRE(::read(ready[0], &locked, 1) == 1);
	REQUIRE(locked == 1);
	std::string problem;
	CHECK(storage.write("b", bytesOf(40), &problem) == StoreStatus::Failed);
	CHECK(problem == "the lock was not free in time");
	CHECK(storage.read("a").status == StoreStatus::Ok);
	CHECK(storage.entries() == std::vector<std::string> {"a"});
	for (const auto& file : fs::directory_iterator(directory.path())) {
		CHECK_FALSE(file.path().filename().string().starts_with("tmp-")); // what was not published is gone
	}
	REQUIRE(::write(stop[1], &locked, 1) == 1);
	int status = 0;
	::waitpid(child, &status, 0);
	CHECK(storage.write("b", bytesOf(40)) == StoreStatus::Ok);
	for (const int fd : {ready[0], ready[1], stop[0], stop[1]}) {
		::close(fd);
	}
}

TEST_CASE("Storage: threads that write to a new directory do not disturb each other", "[cache][storage][concurrency]") {
	// the first stores create the lock and the usage file (see openOrCreate)
	constexpr int THREADS = 8;
	const TemporaryDirectory directory;
	std::mutex mutex;
	std::vector<std::string> problems;
	for (int round = 0; round < 100; ++round) {
		const Storage storage(directory.path() + "/" + std::to_string(round), 10000, 10s);
		REQUIRE(storage.usable());
		std::barrier start(THREADS);
		std::vector<std::thread> threads;
		for (int t = 0; t < THREADS; ++t) {
			threads.emplace_back([&, t] {
				std::string problem;
				start.arrive_and_wait();
				if (storage.write("e" + std::to_string(t), bytesOf(10), &problem) != StoreStatus::Ok) {
					const std::lock_guard<std::mutex> lock(mutex);
					problems.push_back(problem);
				}
			});
		}
		for (auto& thread : threads) {
			thread.join();
		}
		CHECK(storage.totalBytes() == THREADS * 10);
	}
	CHECK(problems == std::vector<std::string> {});
}

TEST_CASE("Storage: threads that write and read see whole entries", "[cache][storage][concurrency]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 4000, 10s);
	std::atomic<int> bad {0};
	std::mutex mutex;
	std::vector<std::string> problems;
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (int i = 0; i < 40; ++i) {
				const auto name = "e" + std::to_string((t + i) % 6);
				const auto size = static_cast<size_t>(500 + 100 * t);
				std::string problem;
				if (storage.write(name, bytesOf(size, static_cast<uint8_t>(size / 100)), &problem) != StoreStatus::Ok) {
					const std::lock_guard<std::mutex> lock(mutex);
					problems.push_back(problem);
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
	CHECK(problems == std::vector<std::string> {});
	CHECK(storage.totalBytes() <= 4000);
	uint64_t onDisk = 0;
	for (const auto& file : fs::directory_iterator(directory.path())) {
		onDisk += file.path().extension() == ".nart" ? file.file_size() : 0;
		CHECK_FALSE(file.path().filename().string().starts_with("tmp-"));
	}
	CHECK(onDisk == storage.totalBytes());
}
