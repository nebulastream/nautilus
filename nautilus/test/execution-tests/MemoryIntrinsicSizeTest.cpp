#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_memcpy.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

// memcpy, memmove, memset and memcmp for sizes around the ones backends expand inline, constant and traced, at
// unaligned addresses, with their results. MemoryIntrinsicExecutionTest.cpp has the basic cases.

namespace nautilus::engine {

namespace {

constexpr std::array<size_t, 14> SIZES {0, 1, 3, 4, 7, 8, 15, 16, 17, 63, 64, 65, 255, 4096};
constexpr size_t GUARD = 16; // bytes before and after a buffer that have to stay

using Bytes = std::vector<uint8_t>;

Bytes pattern(size_t size, uint8_t seed) {
	Bytes bytes(size + 2 * GUARD);
	for (size_t i = 0; i < bytes.size(); ++i) {
		bytes[i] = static_cast<uint8_t>(i * 7 + seed);
	}
	return bytes;
}

int sign(int x) {
	return (x > 0) - (x < 0);
}

/// The functions under test for one size. `size` is ignored by the ones with a constant size.
template <typename CopyF, typename MoveF, typename SetF, typename CompareF>
void checkSize(size_t size, CopyF& copy, MoveF& move, SetF& set, CompareF& compare) {
	for (size_t shift : {size_t {0}, size_t {1}, size_t {5}}) { // unaligned as well
		CAPTURE(size, shift);
		const Bytes source = pattern(size, 1);

		Bytes target = pattern(size, 100);
		Bytes expected = target;
		std::memcpy(expected.data() + shift, source.data() + 2, size);
		CHECK(copy(target.data() + shift, source.data() + 2, size) == target.data() + shift);
		CHECK(target == expected);

		// overlapping by all but a few bytes, in both directions, and onto itself
		for (auto [to, from] : {std::pair {shift, shift + 3}, std::pair {shift + 3, shift}, std::pair {shift, shift}}) {
			CAPTURE(to, from);
			target = source;
			expected = source;
			std::memmove(expected.data() + to, expected.data() + from, size);
			CHECK(move(target.data() + to, target.data() + from, size) == target.data() + to);
			CHECK(target == expected);
		}

		// only the low byte of the value counts
		for (int byte : {0, 1, 0x80, 0xFF, 0x1234, -1}) {
			CAPTURE(byte);
			target = source;
			expected = source;
			std::memset(expected.data() + shift, byte, size);
			CHECK(set(target.data() + shift, byte, size) == target.data() + shift);
			CHECK(target == expected);
		}

		target = source;
		CHECK(compare(target.data() + shift, source.data() + shift, size) == 0);
		target[shift + size] ^= 0xFF; // behind the end
		CHECK(compare(target.data() + shift, source.data() + shift, size) == 0);
		if (size == 0) {
			continue;
		}
		for (size_t position : {size_t {0}, size / 2, size - 1}) {
			CAPTURE(position);
			target = source;
			Bytes other = source;
			target[shift + position] = 0x80; // bytes are unsigned: 0x80 is larger than 0x7F
			other[shift + position] = 0x7F;
			CHECK(sign(compare(target.data() + shift, other.data() + shift, size)) == 1);
			CHECK(sign(compare(other.data() + shift, target.data() + shift, size)) == -1);
			// the first difference decides
			if (position + 1 < size) {
				target[shift + size - 1] = 0;
				other[shift + size - 1] = 0xFF;
				CHECK(sign(compare(target.data() + shift, other.data() + shift, size)) == 1);
			}
		}
	}
}

template <size_t N>
void checkConstantSize(NautilusEngine& engine) {
	auto copy = engine.registerFunction(
	    +[](val<void*> to, val<const void*> from, val<size_t>) { return nautilus::memcpy(to, from, N); });
	auto move = engine.registerFunction(
	    +[](val<void*> to, val<const void*> from, val<size_t>) { return nautilus::memmove(to, from, N); });
	auto set = engine.registerFunction(
	    +[](val<void*> to, val<int> byte, val<size_t>) { return nautilus::memset(to, byte, N); });
	auto compare = engine.registerFunction(
	    +[](val<const void*> a, val<const void*> b, val<size_t>) { return nautilus::memcmp(a, b, N); });
	checkSize(N, copy, move, set, compare);
}

} // namespace

TEST_CASE("Memory intrinsics: traced sizes", "[memory]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto copy = engine.registerFunction(
		    +[](val<void*> to, val<const void*> from, val<size_t> n) { return nautilus::memcpy(to, from, n); });
		auto move = engine.registerFunction(
		    +[](val<void*> to, val<const void*> from, val<size_t> n) { return nautilus::memmove(to, from, n); });
		auto set = engine.registerFunction(
		    +[](val<void*> to, val<int> byte, val<size_t> n) { return nautilus::memset(to, byte, n); });
		auto compare = engine.registerFunction(
		    +[](val<const void*> a, val<const void*> b, val<size_t> n) { return nautilus::memcmp(a, b, n); });
		for (size_t size : SIZES) {
			checkSize(size, copy, move, set, compare);
		}
	});
}

TEST_CASE("Memory intrinsics: constant sizes", "[memory]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		[&]<size_t... I>(std::index_sequence<I...>) {
			(checkConstantSize<SIZES[I]>(engine), ...);
		}(std::make_index_sequence<SIZES.size()> {});
	});
}

TEST_CASE("Memory intrinsics: typed pointers, results and loops", "[memory]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// a typed pointer converts, and the result goes on as the destination
		auto typed = engine.registerFunction(+[](val<int32_t*> to, val<int32_t*> from, val<int32_t> count) {
			auto written = static_cast<val<int32_t*>>(nautilus::memcpy(to, from, static_cast<val<size_t>>(count) * 4));
			written[0] = -1;
			nautilus::memset(written + 1, 0, 4);
			return written + count;
		});
		std::array<int32_t, 4> from {1, 2, 3, 4};
		std::array<int32_t, 4> to {9, 9, 9, 9};
		CHECK(typed(to.data(), from.data(), 3) == to.data() + 3);
		CHECK(to == std::array {-1, 0, 3, 9});
		CHECK(from == std::array {1, 2, 3, 4});

		// a store before the call is seen by it, and a load after it sees what it wrote
		auto ordered = engine.registerFunction(+[](val<int64_t*> a, val<int64_t*> b, val<int64_t> x) {
			*a = x;
			nautilus::memcpy(b, a, sizeof(int64_t));
			val<int64_t> first = *b;
			nautilus::memset(b, 0xFF, sizeof(int64_t));
			val<int64_t> second = *b;
			*a = x + 1;
			nautilus::memmove(b, a, sizeof(int64_t));
			return first * 100 + second * 10 + *b;
		});
		int64_t a = 0;
		int64_t b = 0;
		CHECK(ordered(&a, &b, 5) == 500 - 10 + 6);

		// memcmp in the condition of a loop
		auto find = engine.registerFunction(+[](val<const char*> text, val<size_t> n, val<const char*> word,
		                                        val<size_t> length) {
			val<int64_t> found = -1;
			for (val<size_t> i = 0; i + length <= n && found < 0; i = i + 1) {
				if (nautilus::memcmp(text + i, word, length) == 0) {
					found = static_cast<val<int64_t>>(i);
				}
			}
			return found;
		});
		CHECK(find("a tracing compiler", 18, "comp", 4) == 10);
		CHECK(find("a tracing compiler", 18, "comb", 4) == -1);
		CHECK(find("a tracing compiler", 18, "", 0) == 0);
	});
}

} // namespace nautilus::engine
