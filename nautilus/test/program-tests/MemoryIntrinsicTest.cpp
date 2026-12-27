#include "MemoryIntrinsicFunctions.hpp"
#include "ProgramTest.hpp"
#include <cstring>

namespace nautilus::engine {

using namespace nautilus::testing;

PROGRAM_TEST("memory-intrinsic-tests/memcpyFunction", memcpyFunction) {
	SECTION("memcpy basic copy") {
		char src[16] = "Hello, World!";
		char dest[16] = {};
		f((void*) dest, (const void*) src, (size_t) 14);
		REQUIRE(std::strcmp(dest, "Hello, World!") == 0);
	}
	SECTION("memcpy single byte") {
		char src[4] = {0x42, 0, 0, 0};
		char dest[4] = {};
		f((void*) dest, (const void*) src, (size_t) 1);
		REQUIRE(dest[0] == 0x42);
	}
	SECTION("memcpy integer array") {
		int32_t src[4] = {1, 2, 3, 4};
		int32_t dest[4] = {};
		f((void*) dest, (const void*) src, (size_t) (4 * sizeof(int32_t)));
		REQUIRE(dest[0] == 1);
		REQUIRE(dest[1] == 2);
		REQUIRE(dest[2] == 3);
		REQUIRE(dest[3] == 4);
	}
}

PROGRAM_TEST("memory-intrinsic-tests/memsetFunction", memsetFunction) {
	SECTION("memset zero") {
		char buf[17] = "AAAAAAAAAAAAAAAA";
		f((void*) buf, (int) 0, (size_t) 17);
		for (int i = 0; i < 17; i++) {
			REQUIRE(buf[i] == 0);
		}
	}
	SECTION("memset fill byte") {
		char buf[8] = {};
		f((void*) buf, (int) 0xAB, (size_t) 8);
		for (int i = 0; i < 8; i++) {
			REQUIRE((unsigned char) buf[i] == 0xAB);
		}
	}
	SECTION("memset partial") {
		char buf[8] = {0, 0, 0, 0, 0, 0, 0, 0};
		f((void*) buf, (int) 0xFF, (size_t) 4);
		for (int i = 0; i < 4; i++) {
			REQUIRE((unsigned char) buf[i] == 0xFF);
		}
		for (int i = 4; i < 8; i++) {
			REQUIRE(buf[i] == 0);
		}
	}
}

PROGRAM_TEST("memory-intrinsic-tests/memmoveFunction", memmoveFunction) {
	SECTION("memmove non-overlapping") {
		char src[16] = "Hello, World!";
		char dest[16] = {};
		f((void*) dest, (const void*) src, (size_t) 14);
		REQUIRE(std::strcmp(dest, "Hello, World!") == 0);
	}
	SECTION("memmove overlapping forward") {
		// Overlapping: move [0..4] -> [2..6]
		char buf[16] = {1, 2, 3, 4, 5, 0, 0, 0};
		f((void*) (buf + 2), (const void*) buf, (size_t) 4);
		REQUIRE(buf[2] == 1);
		REQUIRE(buf[3] == 2);
		REQUIRE(buf[4] == 3);
		REQUIRE(buf[5] == 4);
	}
	SECTION("memmove overlapping backward") {
		// Overlapping: move [2..6] -> [0..4]
		char buf[16] = {0, 0, 1, 2, 3, 4, 0, 0};
		f((void*) buf, (const void*) (buf + 2), (size_t) 4);
		REQUIRE(buf[0] == 1);
		REQUIRE(buf[1] == 2);
		REQUIRE(buf[2] == 3);
		REQUIRE(buf[3] == 4);
	}
}

PROGRAM_TEST("memory-intrinsic-tests/memsetZeroFunction", memsetZeroFunction) {
	int32_t buf[4] = {1, 2, 3, 4};
	f((void*) buf, (size_t) (4 * sizeof(int32_t)));
	REQUIRE(buf[0] == 0);
	REQUIRE(buf[1] == 0);
	REQUIRE(buf[2] == 0);
	REQUIRE(buf[3] == 0);
}

PROGRAM_TEST("memory-intrinsic-tests/memcmp order and equality", memcmpFunction) {
	const char a[] = "abcdef";
	const char b[] = "abcxef";
	REQUIRE(f((const void*) a, (const void*) a, (size_t) 6) == 0);
	REQUIRE(f((const void*) a, (const void*) b, (size_t) 6) < 0);
	REQUIRE(f((const void*) b, (const void*) a, (size_t) 6) > 0);
	REQUIRE(f((const void*) a, (const void*) b, (size_t) 3) == 0);
	REQUIRE(f((const void*) a, (const void*) b, (size_t) 0) == 0);
}

PROGRAM_TEST("memory-intrinsic-tests/memcmp constant length equality", memcmpEq5Function) {
	const char a[] = "PROMO BURNISHED";
	const char b[] = "PROMOTION";
	const char c[] = "PROMPT";
	REQUIRE(f((const void*) a, (const void*) b));
	REQUIRE_FALSE(f((const void*) a, (const void*) c));
}

PROGRAM_TEST("memory-intrinsic-tests/memcpyBytesFunction", memcpyBytesFunction) {
	const char source[] = "bytes";
	char target[sizeof(source)] = {};
	REQUIRE(f(target, source, sizeof(source)) == target);
	REQUIRE(std::strcmp(target, source) == 0);
}

PROGRAM_TEST("memory-intrinsic-tests/memmoveOverlapFunction", memmoveOverlapFunction) {
	char text[] = "abcdef";
	REQUIRE(f(text + 1, text, size_t(4)) == text + 1);
	REQUIRE(std::strcmp(text, "aabcdf") == 0);
}

} // namespace nautilus::engine
