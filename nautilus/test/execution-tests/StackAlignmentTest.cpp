#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>

// Objects on the stack of traced code have the alignment of their type, also one that the ABI of the platform does not
// give a stack frame (16 bytes on x86-64 and AArch64).

namespace nautilus::engine {
namespace {

template <uint32_t Align>
struct alignas(Align) Aligned {
	uint64_t value;
};

template <class T>
uint64_t fillAndCheck(T* object, uint64_t value) noexcept {
	// all of it, so that an object that is too small overwrites its neighbor
	for (size_t i = 0; i < sizeof(T) / sizeof(uint64_t); ++i) {
		reinterpret_cast<volatile uint64_t*>(object)[i] = value;
	}
	return reinterpret_cast<uintptr_t>(object) % alignof(T);
}

template <class T>
uint64_t valueOf(T* object) noexcept {
	return object->value;
}

/// The sum of the misalignments, times 1000, plus the values.
val<uint64_t> alignedObjects(val<uint64_t> x) {
	auto a = nautilus::details::nautilus_alloca<uint64_t>();
	auto b = nautilus::details::nautilus_alloca<Aligned<32>>();
	auto c = nautilus::details::nautilus_alloca<Aligned<8>>();
	auto d = nautilus::details::nautilus_alloca<Aligned<64>>();
	auto e = nautilus::details::nautilus_alloca<Aligned<16>>();
	auto f = nautilus::details::nautilus_alloca<Aligned<256>>();
	*a = x;
	val<uint64_t> wrong = 0;
	for (val<uint64_t> i = 0; i < 3; i = i + 1) {
		wrong = wrong + invoke(fillAndCheck<Aligned<32>>, b, x + 1);
		wrong = wrong + invoke(fillAndCheck<Aligned<8>>, c, x + 2);
		wrong = wrong + invoke(fillAndCheck<Aligned<64>>, d, x + 3);
		wrong = wrong + invoke(fillAndCheck<Aligned<16>>, e, x + 4);
		wrong = wrong + invoke(fillAndCheck<Aligned<256>>, f, x + 5);
	}
	return wrong * 1000 + *a + invoke(valueOf<Aligned<32>>, b) + invoke(valueOf<Aligned<8>>, c) +
	       invoke(valueOf<Aligned<64>>, d) + invoke(valueOf<Aligned<16>>, e) + invoke(valueOf<Aligned<256>>, f);
}

TEST_CASE("objects on the stack have the alignment of their type", "[alloca]") {
	for (const auto& backend : testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend, [](Options&) {});
			auto f = engine.registerFunction(alignedObjects);
			CHECK(f(uint64_t {10}) == 6 * 10 + 15);
		}
	}
}

} // namespace
} // namespace nautilus::engine
