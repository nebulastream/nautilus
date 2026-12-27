// The thread that writes to the directory of the persistent caches (08-caching.md §3.2).
#include "Storage.hpp"
#include "TemporaryDirectory.hpp"
#include "Writer.hpp"
#include <atomic>
#include <catch2/catch_all.hpp>
#include <fcntl.h>
#include <optional>
#include <sys/file.h>
#include <unistd.h>

using namespace nautilus;
using namespace nautilus::cache::detail;
using nautilus::testing::TemporaryDirectory;
using namespace std::chrono_literals;

namespace {

/// An artifact that a test tells from others by the size of its image. It is read back only as bytes.
std::shared_ptr<const nir::Artifact> artifactOf(size_t size) {
	auto artifact = std::make_shared<nir::Artifact>();
	artifact->set(nir::DescriptorKey::CoreVersion, std::string("test"));
	artifact->image.resize(size, 1);
	return artifact;
}

/// The lock that every store takes, held until the end of its life.
class HeldLock {
public:
	explicit HeldLock(const TemporaryDirectory& directory)
	    : file_(::open((directory.path() + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
		REQUIRE(::flock(file_, LOCK_EX) == 0);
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

TEST_CASE("Writer: the last artifact of a name is written", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1 << 20, 10s);
	std::atomic<int> failures {0};
	Writer writer(storage, [&](const std::string&) { ++failures; });
	const auto last = artifactOf(300);
	{
		const HeldLock lock(directory);
		CHECK(writer.write("a", artifactOf(100)));
		CHECK(writer.write("b", artifactOf(10)));
		CHECK(writer.write("a", artifactOf(200))); // "a" may be the one the thread works on
		CHECK(writer.write("a", last));
		CHECK(writer.pending("a") == last);
		CHECK(writer.pending("c") == nullptr);
		CHECK_FALSE(writer.wait(20ms));
	}
	CHECK(writer.wait(10s));
	CHECK(writer.pending("a") == nullptr);
	CHECK(storage.read("a").bytes == nir::writeArtifact(*last));
	CHECK(storage.read("b").status == StoreStatus::Ok);
	CHECK(failures == 0);
	writer.finish();
	CHECK_FALSE(writer.write("c", artifactOf(1)));
}

TEST_CASE("Writer: the end waits for the queue, but not for a lock again and again", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1 << 20, 100ms);
	std::atomic<int> failures {0};
	SECTION("everything is written") {
		{
			Writer writer(storage, [&](const std::string&) { ++failures; });
			for (int i = 0; i < 20; ++i) {
				CHECK(writer.write("e" + std::to_string(i), artifactOf(10)));
			}
		}
		CHECK(storage.entries().size() == 20);
		CHECK(failures == 0);
	}
	SECTION("another process has the lock") {
		const HeldLock lock(directory);
		const auto start = std::chrono::steady_clock::now();
		{
			Writer writer(storage, [&](const std::string&) { ++failures; });
			for (int i = 0; i < 100; ++i) {
				CHECK(writer.write("e" + std::to_string(i), artifactOf(10)));
			}
		}
		CHECK(std::chrono::steady_clock::now() - start < 5s); // not 100 * 100 ms
		CHECK(failures == 100);
	}
}

TEST_CASE("Writer: the queue is bounded", "[cache][storage]") {
	const TemporaryDirectory directory;
	const Storage storage(directory.path(), 1 << 30, 10s);
	Writer writer(storage, [](const std::string&) {});
	const HeldLock lock(directory);
	CHECK(writer.write("large", artifactOf(Writer::MAX_QUEUED_BYTES + 1))); // one always fits
	CHECK_FALSE(writer.write("small", artifactOf(1)));
	CHECK(writer.write("large", artifactOf(Writer::MAX_QUEUED_BYTES - 1))); // replaces the other one
	CHECK(writer.write("small", artifactOf(1)));
	CHECK_FALSE(writer.write("next", artifactOf(1)));
	CHECK(writer.write("small", artifactOf(1)));
}
