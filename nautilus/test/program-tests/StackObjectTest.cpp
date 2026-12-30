#include "ProgramTest.hpp"
#include "nautilus/val_std.hpp"
#include <cstdint>

// Objects on the stack of traced code have the alignment of their type, also one that the ABI of the platform does not
// give a stack frame (16 bytes on x86-64 and AArch64).

namespace nautilus::engine { namespace {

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

// Not on the interpreter: there, nautilus_alloca takes memory from the heap, which its caller has to free.
PROGRAM_TEST_WITH("stack-object-tests/alignment", ({.interpreter = false}), alignedObjects) {
	CHECK(f(uint64_t {10}) == 6 * 10 + 15);
}

// Objects that are larger than a page, for which the prologue touches the frame page by page: all the arguments, also
// those on the stack, are still what the caller passed.

template <size_t Size>
struct Sized {
	uint64_t values[Size / sizeof(uint64_t)];
};

template <class T>
val<uint64_t> largeObject(val<uint64_t> a, val<uint64_t> b, val<uint64_t> c, val<uint64_t> d, val<uint64_t> e,
                          val<uint64_t> f, val<uint64_t> g, val<uint64_t> h, val<uint64_t> i, val<uint64_t> j) {
	auto object = nautilus::details::nautilus_alloca<T>();
	auto aligned = nautilus::details::nautilus_alloca<Aligned<64>>();
	val<uint64_t> wrong = invoke(fillAndCheck<Aligned<64>>, aligned, a) + invoke(fillAndCheck<T>, object, b);
	return wrong * 1000000 + invoke(valueOf<Aligned<64>>, aligned) + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g +
	       8 * h + 9 * i + 10 * j;
}

template <class F>
void checkLargeObject(F&& f) {
	const uint64_t one = 1;
	CHECK(f(one, one * 2, one * 3, one * 4, one * 5, one * 6, one * 7, one * 8, one * 9, one * 10) == 385);
}

PROGRAM_TEST_WITH("stack-object-tests/almostAPage", ({.interpreter = false}), largeObject<Sized<3968>>) {
	checkLargeObject(f);
}
PROGRAM_TEST_WITH("stack-object-tests/aPage", ({.interpreter = false}), largeObject<Sized<4096>>) {
	checkLargeObject(f);
}
PROGRAM_TEST_WITH("stack-object-tests/manyPages", ({.interpreter = false}), largeObject<Sized<100000>>) {
	checkLargeObject(f);
}

}} // namespace nautilus::engine
