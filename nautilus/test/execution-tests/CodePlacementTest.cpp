#include "ExecutionTest.hpp"
#include <array>
#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

// libgcc ignores the unwind table entry of a function whose address is a multiple of 4 GiB, so an exception could not
// pass a compiled function that starts at one. By chance that happens to about one module in a million. This executable
// has an mmap of its own, which takes the place of the one of libc and offers the memory manager such addresses.

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

namespace {

struct Mapping {
	uint64_t begin = 0;
	uint64_t size = 0;
};

/// What mmap does while a module is compiled. A thread has its own, the others get what the system gives.
struct Placement {
	bool active = false;
	uint64_t page = 0;      ///< the page of a mapping that is at a multiple of 4 GiB
	uint64_t multiple = 0;  ///< the last one that was tried
	uint64_t refusable = 0; ///< the size of the last mapping placed there: the next one of this size is left alone
	std::array<Mapping, 64> second {}; ///< the mappings that were asked for after one placed there
	size_t seconds = 0;
};
thread_local Placement placement;

void* systemMmap(void* address, size_t size, int protection, int flags, int fd, off_t offset) {
	const auto result = syscall(SYS_mmap, address, size, protection, flags, fd, offset);
	return reinterpret_cast<void*>(result); // syscall() has set errno, and -1 is MAP_FAILED
}

} // namespace

extern "C" void* mmap(void* address, size_t size, int protection, int flags, int fd, off_t offset) noexcept {
	if (placement.active && (flags & MAP_FIXED_NOREPLACE) == MAP_FIXED_NOREPLACE) {
		errno = EEXIST; // no room near the executable
		return MAP_FAILED;
	}
	const auto pageSize = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
	if (!placement.active || address != nullptr || (flags & MAP_ANONYMOUS) == 0 || size <= placement.page * pageSize) {
		return systemMmap(address, size, protection, flags, fd, offset);
	}
	if (placement.refusable == size) {
		placement.refusable = 0;
		void* result = systemMmap(address, size, protection, flags, fd, offset);
		if (placement.seconds < placement.second.size()) {
			placement.second[placement.seconds++] = {reinterpret_cast<uint64_t>(result), size};
		}
		return result;
	}
	for (int attempt = 0; attempt < 256; ++attempt) {
		const uint64_t begin = (++placement.multiple << 32) - placement.page * pageSize;
		auto* hint = reinterpret_cast<void*>(begin);
		void* result = systemMmap(hint, size, protection, flags | MAP_FIXED_NOREPLACE, fd, offset);
		if (result == hint) {
			placement.refusable = size;
			return result;
		}
		if (result != MAP_FAILED) {
			munmap(result, size);
		}
	}
	return systemMmap(address, size, protection, flags, fd, offset);
}

namespace nautilus::engine {

uint64_t calledFrom = 0;

int32_t throwIfNegative(int32_t value) {
	calledFrom = reinterpret_cast<uint64_t>(__builtin_return_address(0));
	if (value < 0) {
		throw std::runtime_error("negative");
	}
	return value;
}

// It uses the result: a call at the end would be a jump, and the exception would not pass this function.
val<int32_t> callThrowing(val<int32_t> value) {
	return invoke(throwIfNegative, value) + 1;
}

TEST_CASE("An exception passes a module that was offered memory at a multiple of 4 GiB") {
	constexpr uint64_t PAGES = 2; // the read-only data of the module and its code
	for (uint64_t page = 0; page < PAGES; ++page) {
		CAPTURE(page);
		auto engine = testing::makeEngine("mlir");
		auto function = engine.registerFunction(callThrowing);
		placement = {.active = true, .page = page, .multiple = 0x5500}; // where every sanitizer allows memory
		const auto result = function(1);
		placement.active = false;
		CHECK(result == 2);
		CHECK_THROWS_AS(function(-1), std::runtime_error);

		// the module is in the memory it asked for next, so it was offered the other
		bool isSecond = false;
		for (size_t i = 0; i < placement.seconds; ++i) {
			const auto& mapping = placement.second[i];
			isSecond |= calledFrom >= mapping.begin && calledFrom < mapping.begin + mapping.size;
		}
		CHECK(isSecond);
	}
}

} // namespace nautilus::engine
