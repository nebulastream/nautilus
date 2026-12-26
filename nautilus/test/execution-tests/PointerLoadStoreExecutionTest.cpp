#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/mman.h>
#endif

/// Loads and stores through val<T*>: every element type, offsets on both sides of the pointer and of every size, and
/// writes that overlap.
namespace nautilus::engine {

namespace {

/// Loads and stores at offsets on both sides of the base, small ones and ones that no 12 bit immediate holds.
constexpr int32_t Near = 40000;

template <typename T>
void checkLoadStore(std::initializer_list<T> values) {
	std::vector<T> storage(2 * Near + 1);
	T* base = storage.data() + Near;
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto load = engine.registerFunction(+[](val<const T*> p, val<int32_t> i) { return val<T>(p[i]); });
		auto store = engine.registerFunction(+[](val<T*> p, val<int32_t> i, val<T> value) { p[i] = value; });
		auto storeAtConstants = engine.registerFunction(+[](val<T*> p, val<T> value) {
			*p = value;
			p[1] = value;
			p[-1] = value;
			p[4099] = value;
			p[-4099] = value;
			p[Near] = value;
			*(p - Near) = value;
		});
		auto loadAtConstants = engine.registerFunction(+[](val<const T*> p, val<T*> out) {
			out[0] = *p;
			out[1] = p[1];
			out[2] = p[-1];
			out[3] = p[4099];
			out[4] = p[-4099];
			out[5] = p[Near];
			out[6] = *(p - Near);
		});
		for (T value : values) {
			CAPTURE(value);
			for (int32_t i : {0, 1, -1, 4099, -4099, Near, -Near}) {
				CAPTURE(i);
				base[i] = T {};
				store(base, i, value);
				CHECK(base[i] == value);
				CHECK(load(base, i) == value);
				base[i] = T {};
			}
			storeAtConstants(base, value);
			for (int32_t i : {0, 1, -1, 4099, -4099, Near, -Near}) {
				CHECK(base[i] == value);
			}
			// the neighbors keep their value
			CHECK(base[2] == T {});
			CHECK(base[-2] == T {});
			CHECK(base[4098] == T {});
			CHECK(base[4100] == T {});
			T out[8] {};
			loadAtConstants(base, out);
			for (int32_t i = 0; i < 7; ++i) {
				CHECK(out[i] == value);
			}
			CHECK(out[7] == T {});
			std::fill(storage.begin(), storage.end(), T {});
		}
	});
}

template <typename T>
void checkIntegerLoadStore() {
	using Limits = std::numeric_limits<T>;
	checkLoadStore<T>({Limits::min(), Limits::max(), static_cast<T>(-1), T {1}, static_cast<T>(Limits::max() / 3)});
}

} // namespace

TEMPLATE_TEST_CASE("Loads and stores of integers", "[pointer]", int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t,
                   int64_t, uint64_t) {
	checkIntegerLoadStore<TestType>();
}

TEMPLATE_TEST_CASE("Loads and stores of floating point values", "[pointer]", float, double) {
	using Limits = std::numeric_limits<TestType>;
	checkLoadStore<TestType>({TestType(1.5), Limits::lowest(), Limits::infinity(), Limits::denorm_min()});

	// == does not tell -0.0 from 0.0, and no NaN is equal to anything: compare the bits
	testing::forEachBackend([](NautilusEngine& engine) {
		auto copy = engine.registerFunction(+[](val<TestType*> to, val<const TestType*> from) { *to = *from; });
		for (TestType value : {-TestType(0), Limits::quiet_NaN(), -Limits::quiet_NaN()}) {
			TestType result = 1;
			copy(&result, &value);
			CHECK(std::memcmp(&result, &value, sizeof(value)) == 0);
		}
	});
}

TEST_CASE("Loads and stores of bools and pointers", "[pointer]") {
	std::array<bool, 4> bools {};
	int32_t object = 0;
	testing::forEachBackend([&](NautilusEngine& engine) {
		bools = {true, false, true, false};
		auto negate = engine.registerFunction(+[](val<bool*> p, val<int8_t> i) {
			p[i] = !val<bool>(p[i]);
			*(p + i + 1) = p[i];
			p[i - 1] = false;
		});
		negate(&bools[2], -1);
		CHECK(bools == std::array {false, true, true, false});
		negate(&bools[2], 0);
		CHECK(bools == std::array {false, false, false, false});

		std::array<int32_t*, 3> pointers {nullptr, nullptr, nullptr};
		auto store = engine.registerFunction(+[](val<int32_t**> pp, val<int32_t*> p) {
			*pp = p;
			pp[1] = pp[0];
			val<int32_t*> null = nullptr;
			pp[-1] = null;
		});
		pointers[0] = &object;
		store(&pointers[1], &object);
		CHECK(pointers == std::array<int32_t*, 3> {nullptr, &object, &object});
	});
}

TEST_CASE("Writes that overlap", "[pointer]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// a store of one width is seen by a load of another at the same address
		auto bytesOf = engine.registerFunction(+[](val<uint32_t*> word, val<uint32_t> value, val<uint8_t> byte) {
			auto bytes = static_cast<val<uint8_t*>>(word);
			*word = value;
			val<uint32_t> before = static_cast<val<uint32_t>>(val<uint8_t>(bytes[1]));
			bytes[1] = byte;
			val<uint32_t> after = *word;
			bytes[0] = val<uint8_t>(bytes[3]);
			return after ^ (before << 24) ^ *word;
		});
		uint32_t word = 0;
		uint32_t expected = 0x04030201;
		auto* expectedBytes = reinterpret_cast<uint8_t*>(&expected);
		const uint32_t before = expectedBytes[1];
		expectedBytes[1] = 0xEE;
		const uint32_t after = expected;
		expectedBytes[0] = expectedBytes[3];
		CHECK(bytesOf(&word, 0x04030201, 0xEE) == (after ^ (before << 24) ^ expected));
		CHECK(word == expected);

		// two pointers to one address: a store through one is seen through the other
		auto aliased = engine.registerFunction(+[](val<int32_t*> p, val<int32_t*> q) {
			*p = 1;
			*q = 2;
			val<int32_t> seen = *p;
			*p = 3;
			return seen * 10 + *q;
		});
		int32_t a = 0;
		int32_t b = 0;
		CHECK(aliased(&a, &a) == 23);
		CHECK(aliased(&a, &b) == 12);

		// each iteration reads what the previous one wrote
		auto smear = engine.registerFunction(+[](val<int32_t*> p, val<int32_t> n) {
			for (val<int32_t> i = 1; i < n; i = i + 1) {
				p[i] = p[i - 1] + p[i];
			}
		});
		std::array<int32_t, 5> values {1, 2, 3, 4, 5};
		smear(values.data(), 5);
		CHECK(values == std::array {1, 3, 6, 10, 15});
	});
}

#if defined(__linux__) || defined(__APPLE__)
TEST_CASE("Offsets that no 32 bit immediate holds", "[pointer]") {
	// address space only: two pages of it are touched
	constexpr size_t Far = (size_t {1} << 32) + 8;
	void* memory = mmap(nullptr, Far + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
	if (memory == MAP_FAILED) {
		SKIP("no address space for a 4 GiB mapping");
	}
	auto* base = static_cast<int32_t*>(memory);
	int32_t* last = base + Far / 4;
	testing::forEachBackend([&](NautilusEngine& engine) {
		base[0] = 3;
		last[0] = 4;
		auto constants = engine.registerFunction(+[](val<int32_t*> first, val<int32_t*> end) {
			val<int32_t> result = val<int32_t>(first[Far / 4]) * 10 + end[-static_cast<int64_t>(Far / 4)];
			first[Far / 4] = 7;
			end[-static_cast<int64_t>(Far / 4)] = 8;
			return result;
		});
		CHECK(constants(base, last) == 43);
		CHECK(base[0] == 8);
		CHECK(last[0] == 7);
		auto traced = engine.registerFunction(+[](val<int32_t*> p, val<uint32_t> i) {
			auto bytes = static_cast<val<uint8_t*>>(p);
			return val<uint8_t>(*(bytes + i + 9u));
		});
		static_cast<uint8_t*>(memory)[Far] = 77;
		CHECK(traced(base, 0xFFFFFFFFu) == 77);
	});
	munmap(memory, Far + 4096);
}
#endif

} // namespace nautilus::engine
