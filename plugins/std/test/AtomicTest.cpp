#include "ProgramTest.hpp"
#include "nautilus/std/atomic.h"
#include "nautilus/std/plugin.hpp" // so that all tests of this executable use the lowerings of the MLIR backend
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace nautilus::engine {

// Member-function based traced functions ----------------------------------------------

val<int64_t> loadStoreFunction(val<int64_t> initial) {
	val<std::atomic<int64_t>> a(initial);
	a.store(initial + val<int64_t>(7));
	return a.load();
}

val<int64_t> exchangeFunction(val<int64_t> initial, val<int64_t> next) {
	val<std::atomic<int64_t>> a(initial);
	val<int64_t> old = a.exchange(next);
	return old + a.load();
}

val<int64_t> fetchAddSubFunction(val<int64_t> initial) {
	val<std::atomic<int64_t>> a(initial);
	val<int64_t> oldAdd = a.fetch_add(val<int64_t>(10));
	val<int64_t> oldSub = a.fetch_sub(val<int64_t>(3));
	return oldAdd + oldSub + a.load();
}

val<uint64_t> fetchBitwiseFunction(val<uint64_t> initial) {
	val<std::atomic<uint64_t>> a(initial);
	a.fetch_or(val<uint64_t>(0xF0));
	a.fetch_and(val<uint64_t>(0xFF));
	a.fetch_xor(val<uint64_t>(0x0F));
	return a.load();
}

// Free-function based: caller passes a pointer to a real std::atomic ----------------

val<int64_t> freeFunctionLoad(val<std::atomic<int64_t>*> p) {
	return atomic_load(p);
}

void freeFunctionStore(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	atomic_store(p, v);
}

val<int64_t> freeFunctionFetchAdd(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	return atomic_fetch_add(p, v);
}

val<int64_t> freeFunctionRelaxed(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	atomic_store<std::memory_order_relaxed>(p, v);
	return atomic_load<std::memory_order_relaxed>(p);
}

void freeFunctionFence() {
	atomic_thread_fence();
}

// Atomic ops directly on val<T*> (no std::atomic wrapper) -------------------------
val<int64_t> rawPtrAtomicFunction(val<int64_t*> p, val<int64_t> v) {
	atomic_store(p, v);
	val<int64_t> old = atomic_fetch_add(p, val<int64_t>(8));
	return old + atomic_load(p);
}

val<int64_t> rawPtrRelaxedFunction(val<int64_t*> p, val<int64_t> v) {
	atomic_store<std::memory_order_relaxed>(p, v);
	return atomic_load<std::memory_order_relaxed>(p);
}

val<bool> rawPtrCmpxchgFunction(val<int64_t*> p, val<int64_t*> expected, val<int64_t> desired) {
	return atomic_compare_exchange_strong(p, expected, desired);
}

// Wrap an existing std::atomic<T>* in a val<std::atomic<T>> view (non-owning) ------
val<int64_t> wrapPtrFunction(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	val<std::atomic<int64_t>> view(p);
	val<int64_t> old = view.fetch_add(v);
	return old + view.load();
}

// Compare exchange via free function ------------------------------------------------
val<bool> freeFunctionCmpxchg(val<std::atomic<int64_t>*> p, val<int64_t*> expected, val<int64_t> desired) {
	return atomic_compare_exchange_strong(p, expected, desired);
}

// 32-bit type coverage --------------------------------------------------------------
val<int32_t> i32MemberFunction(val<int32_t> initial) {
	val<std::atomic<int32_t>> a(initial);
	a.store(initial + val<int32_t>(1));
	val<int32_t> oldAdd = a.fetch_add(val<int32_t>(4));
	val<int32_t> oldSub = a.fetch_sub(val<int32_t>(2));
	val<int32_t> oldXchg = a.exchange(val<int32_t>(100));
	return oldAdd + oldSub + oldXchg + a.load();
}

val<uint32_t> u32RawPtrFunction(val<uint32_t*> p) {
	atomic_store(p, val<uint32_t>(0xF0));
	val<uint32_t> a = atomic_fetch_or(p, val<uint32_t>(0x0F));
	val<uint32_t> b = atomic_fetch_and(p, val<uint32_t>(0xFE));
	val<uint32_t> c = atomic_fetch_xor(p, val<uint32_t>(0x10));
	return a + b + c + atomic_load(p);
}

val<bool> u32CmpxchgFunction(val<uint32_t*> p, val<uint32_t*> expected, val<uint32_t> desired) {
	return atomic_compare_exchange_strong(p, expected, desired);
}

val<bool> i32StdAtomicCmpxchg(val<std::atomic<int32_t>*> p, val<int32_t*> expected, val<int32_t> desired) {
	return atomic_compare_exchange_strong(p, expected, desired);
}

// Acquire/release ordering coverage -------------------------------------------------
val<int64_t> acquireReleaseFunction(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	atomic_store<std::memory_order_release>(p, v);
	return atomic_load<std::memory_order_acquire>(p);
}

val<int64_t> rawPtrAcquireReleaseFunction(val<int64_t*> p, val<int64_t> v) {
	atomic_store<std::memory_order_release>(p, v);
	return atomic_load<std::memory_order_acquire>(p);
}

// Member ops with explicit ordering -------------------------------------------------
val<int64_t> memberOrderingFunction(val<int64_t> initial) {
	val<std::atomic<int64_t>> a(initial);
	a.store<std::memory_order_release>(initial + val<int64_t>(1));
	val<int64_t> old = a.fetch_add<std::memory_order_relaxed>(val<int64_t>(2));
	return old + a.load<std::memory_order_acquire>();
}

// Default ctor + a.get() interop ----------------------------------------------------
val<int64_t> defaultCtorAndGetFunction(val<int64_t> v) {
	val<std::atomic<int64_t>> a;
	atomic_store(a.get(), v);
	return a.load() + atomic_load(a.get());
}

// Member compare_exchange_strong ----------------------------------------------------
val<bool> memberCmpxchgFunction(val<int64_t> initial, val<int64_t*> expected, val<int64_t> desired) {
	val<std::atomic<int64_t>> a(initial);
	val<bool> ok = a.compare_exchange_strong(expected, desired);
	atomic_store(expected, a.load()); // write current value back through expected for inspection
	return ok;
}

// Free-function exchange + bitwise on val<std::atomic<T>*> --------------------------
val<int64_t> freeExchangeFunction(val<std::atomic<int64_t>*> p, val<int64_t> v) {
	return atomic_exchange(p, v);
}

val<uint64_t> freeBitwiseFunction(val<std::atomic<uint64_t>*> p) {
	atomic_fetch_or(p, val<uint64_t>(0x0F));
	atomic_fetch_and(p, val<uint64_t>(0xFE));
	atomic_fetch_xor(p, val<uint64_t>(0x10));
	atomic_fetch_sub(p, val<uint64_t>(1));
	return atomic_load(p);
}

// Loop of fetch_add to flush out non-RMW lowerings ----------------------------------
val<int64_t> loopFetchAddFunction(val<std::atomic<int64_t>*> p, val<int64_t> n) {
	val<int64_t> i = 0;
	while (i < n) {
		atomic_fetch_add(p, val<int64_t>(1));
		i = i + val<int64_t>(1);
	}
	return atomic_load(p);
}

// Boundary values -------------------------------------------------------------------
val<int64_t> boundaryFunction(val<int64_t> initial) {
	val<std::atomic<int64_t>> a(initial);
	val<int64_t> old = a.fetch_add(val<int64_t>(1));
	val<int64_t> after = a.load();
	return old + after;
}

// Fence with non-default ordering ---------------------------------------------------
void fenceAcquireFunction() {
	atomic_thread_fence<std::memory_order_acquire>();
}
void fenceReleaseFunction() {
	atomic_thread_fence<std::memory_order_release>();
}
void fenceAcqRelFunction() {
	atomic_thread_fence<std::memory_order_acq_rel>();
}
void fenceRelaxedFunction() {
	atomic_thread_fence<std::memory_order_relaxed>();
}

// Member load/store.
PROGRAM_TEST("atomic/loadStoreFunction", loadStoreFunction) {
	REQUIRE(f((int64_t) 5) == (int64_t) 12);
	REQUIRE(f((int64_t) 0) == (int64_t) 7);
}

// Member exchange.
PROGRAM_TEST("atomic/exchangeFunction", exchangeFunction) {
	REQUIRE(f((int64_t) 3, (int64_t) 9) == (int64_t) (3 + 9));
}

// Member fetch_add / fetch_sub.
PROGRAM_TEST("atomic/fetchAddSubFunction", fetchAddSubFunction) {
	// initial=4: oldAdd=4 (state→14), oldSub=14 (state→11), final=11 ⇒ 4+14+11 = 29
	REQUIRE(f((int64_t) 4) == (int64_t) 29);
}

// Member fetch_or / fetch_and / fetch_xor.
PROGRAM_TEST("atomic/fetchBitwiseFunction", fetchBitwiseFunction) {
	// initial=0x05: |=0xF0 → 0xF5; &=0xFF → 0xF5; ^=0x0F → 0xFA
	REQUIRE(f((uint64_t) 0x05) == (uint64_t) 0xFA);
}

// Wrap raw atomic pointer in non-owning val<std::atomic>.
PROGRAM_TEST("atomic/wrapPtrFunction", wrapPtrFunction) {
	std::atomic<int64_t> shared {10};
	// fetch_add(5): old=10, state=15; load=15 ⇒ 25
	REQUIRE(f(&shared, (int64_t) 5) == (int64_t) 25);
	REQUIRE(shared.load() == 15); // not deleted by the wrapper
}

// Free function relaxed ordering overload.
PROGRAM_TEST("atomic/freeFunctionRelaxed", freeFunctionRelaxed) {
	std::atomic<int64_t> shared {0};
	REQUIRE(f(&shared, (int64_t) 42) == 42);
	REQUIRE(shared.load() == 42);
}

// Compare_exchange_strong success and failure.
PROGRAM_TEST("atomic/freeFunctionCmpxchg", freeFunctionCmpxchg) {
	std::atomic<int64_t> shared {7};
	int64_t expected = 7;
	REQUIRE(f(&shared, &expected, (int64_t) 99) == true);
	REQUIRE(shared.load() == 99);

	expected = 0; // wrong
	REQUIRE(f(&shared, &expected, (int64_t) 1234) == false);
	REQUIRE(shared.load() == 99);
	REQUIRE(expected == 99); // updated to current
}

// Atomic ops directly on val<int64_t*>.
PROGRAM_TEST("atomic/rawPtrAtomicFunction", rawPtrAtomicFunction) {
	alignas(8) int64_t storage = 0;
	// store(7); fetch_add(8): old=7, state=15; load=15 ⇒ 22
	REQUIRE(f(&storage, (int64_t) 7) == (int64_t) 22);
	REQUIRE(storage == 15);
}

// Relaxed ops on val<int64_t*>.
PROGRAM_TEST("atomic/rawPtrRelaxedFunction", rawPtrRelaxedFunction) {
	alignas(8) int64_t storage = 0;
	REQUIRE(f(&storage, (int64_t) 99) == (int64_t) 99);
	REQUIRE(storage == 99);
}

// Compare_exchange_strong on val<int64_t*>.
PROGRAM_TEST("atomic/rawPtrCmpxchgFunction", rawPtrCmpxchgFunction) {
	alignas(8) int64_t storage = 5;
	int64_t expected = 5;
	REQUIRE(f(&storage, &expected, (int64_t) 50) == true);
	REQUIRE(storage == 50);
	expected = 0;
	REQUIRE(f(&storage, &expected, (int64_t) 1) == false);
	REQUIRE(storage == 50);
	REQUIRE(expected == 50);
}

// Atomic_thread_fence smoke test.
PROGRAM_TEST("atomic/freeFunctionFence", freeFunctionFence) {
	f();
}

// Int32_t member ops.
PROGRAM_TEST("atomic/i32MemberFunction", i32MemberFunction) {
	// initial=2: store→3; fetch_add(4) old=3 state=7; fetch_sub(2) old=7 state=5;
	// exchange(100) old=5 state=100; load=100  ⇒ 3+7+5+100 = 115
	REQUIRE(f((int32_t) 2) == (int32_t) 115);
}

// Uint32_t fetch_or/and/xor on val<uint32_t*>.
PROGRAM_TEST("atomic/u32RawPtrFunction", u32RawPtrFunction) {
	alignas(4) uint32_t storage = 0;
	// store(0xF0); or(0x0F) old=0xF0 state=0xFF; and(0xFE) old=0xFF state=0xFE;
	// xor(0x10) old=0xFE state=0xEE; load=0xEE ⇒ 0xF0+0xFF+0xFE+0xEE = 0x3DB
	REQUIRE(f(&storage) == (uint32_t) 0x3DB);
	REQUIRE(storage == 0xEE);
}

// Compare_exchange_strong on val<uint32_t*>.
PROGRAM_TEST("atomic/u32CmpxchgFunction", u32CmpxchgFunction) {
	alignas(4) uint32_t storage = 11;
	uint32_t expected = 11;
	REQUIRE(f(&storage, &expected, (uint32_t) 22) == true);
	REQUIRE(storage == 22);
	expected = 0;
	REQUIRE(f(&storage, &expected, (uint32_t) 99) == false);
	REQUIRE(storage == 22);
	REQUIRE(expected == 22);
}

// Compare_exchange_strong on val<std::atomic<int32_t>*>.
PROGRAM_TEST("atomic/i32StdAtomicCmpxchg", i32StdAtomicCmpxchg) {
	std::atomic<int32_t> shared {3};
	int32_t expected = 3;
	REQUIRE(f(&shared, &expected, (int32_t) 8) == true);
	REQUIRE(shared.load() == 8);
	expected = -1;
	REQUIRE(f(&shared, &expected, (int32_t) 0) == false);
	REQUIRE(shared.load() == 8);
	REQUIRE(expected == 8);
}

// Acquire/release on val<std::atomic<int64_t>*>.
PROGRAM_TEST("atomic/acquireReleaseFunction", acquireReleaseFunction) {
	std::atomic<int64_t> shared {0};
	REQUIRE(f(&shared, (int64_t) 77) == 77);
	REQUIRE(shared.load() == 77);
}

// Acquire/release on val<int64_t*>.
PROGRAM_TEST("atomic/rawPtrAcquireReleaseFunction", rawPtrAcquireReleaseFunction) {
	alignas(8) int64_t storage = 0;
	REQUIRE(f(&storage, (int64_t) 88) == 88);
	REQUIRE(storage == 88);
}

// Member functions with explicit ordering template arg.
PROGRAM_TEST("atomic/memberOrderingFunction", memberOrderingFunction) {
	// initial=10: store(11); fetch_add(2) old=11 state=13; load=13 ⇒ 24
	REQUIRE(f((int64_t) 10) == (int64_t) 24);
}

// Default constructor and a.get() interop.
PROGRAM_TEST("atomic/defaultCtorAndGetFunction", defaultCtorAndGetFunction) {
	// default ctor → 0; store(v); load() + atomic_load(get()) = 2v
	REQUIRE(f((int64_t) 21) == (int64_t) 42);
}

// Member compare_exchange_strong success and failure.
PROGRAM_TEST("atomic/memberCmpxchgFunction", memberCmpxchgFunction) {
	int64_t expected = 5;
	// initial=5, expected=5 → success; cmpxchg sets state to 99; expected gets 99
	REQUIRE(f((int64_t) 5, &expected, (int64_t) 99) == true);
	REQUIRE(expected == 99);

	expected = 0;
	// initial=7, expected=0 → failure; expected updated to 7
	REQUIRE(f((int64_t) 7, &expected, (int64_t) 1) == false);
	REQUIRE(expected == 7);
}

// Free atomic_exchange on std::atomic<int64_t>*.
PROGRAM_TEST("atomic/freeExchangeFunction", freeExchangeFunction) {
	std::atomic<int64_t> shared {12};
	REQUIRE(f(&shared, (int64_t) 34) == 12);
	REQUIRE(shared.load() == 34);
}

// Free atomic_fetch_or/and/xor/sub on std::atomic<uint64_t>*.
PROGRAM_TEST("atomic/freeBitwiseFunction", freeBitwiseFunction) {
	std::atomic<uint64_t> shared {0xF0};
	// or(0x0F) → 0xFF; and(0xFE) → 0xFE; xor(0x10) → 0xEE; sub(1) → 0xED
	REQUIRE(f(&shared) == (uint64_t) 0xED);
	REQUIRE(shared.load() == 0xED);
}

// Loop of atomic_fetch_add.
PROGRAM_TEST("atomic/loopFetchAddFunction", loopFetchAddFunction) {
	std::atomic<int64_t> shared {0};
	REQUIRE(f(&shared, (int64_t) 1000) == 1000);
	REQUIRE(shared.load() == 1000);
}

// Boundary fetch_add wrap-around.
PROGRAM_TEST("atomic/boundaryFunction", boundaryFunction) {
	// initial=INT64_MAX: fetch_add(1) old=MAX state=MIN; load=MIN ⇒ MAX+MIN = -1
	REQUIRE(f((int64_t) INT64_MAX) == (int64_t) -1);
}

PROGRAM_TEST("atomic/freeFunctionStore", freeFunctionStore) {
	std::atomic<int64_t> shared {0};
	f(&shared, (int64_t) 100);
	REQUIRE(shared.load() == 100);
}

PROGRAM_TEST("atomic/freeFunctionLoad", freeFunctionLoad) {
	std::atomic<int64_t> shared {100};
	REQUIRE(f(&shared) == 100);
}

PROGRAM_TEST("atomic/freeFunctionFetchAdd", freeFunctionFetchAdd) {
	std::atomic<int64_t> shared {100};
	REQUIRE(f(&shared, (int64_t) 25) == 100);
	REQUIRE(shared.load() == 125);
}

PROGRAM_TEST("atomic/fenceAcquireFunction", fenceAcquireFunction) {
	f();
}

PROGRAM_TEST("atomic/fenceReleaseFunction", fenceReleaseFunction) {
	f();
}

PROGRAM_TEST("atomic/fenceAcqRelFunction", fenceAcqRelFunction) {
	f();
}

PROGRAM_TEST("atomic/fenceRelaxedFunction", fenceRelaxedFunction) {
	f();
}

namespace {

val<int64_t> atomicWhenCallThrows(val<std::atomic<int64_t>*> shared, val<bool> fails) {
	val<std::atomic<int64_t>> owned(val<int64_t>(40));
	val<std::atomic<int64_t>> view(shared);
	view.fetch_add(owned.fetch_add(val<int64_t>(2)));
	invoke(
	    +[](bool fails) {
		    if (fails) {
			    throw std::runtime_error("expected");
		    }
	    },
	    fails);
	return owned.load();
}

} // namespace

// The atomic that the val created is deleted (a leak shows in the sanitizer builds), the one of the caller is not.
PROGRAM_TEST("atomic/atomicWhenCallThrows", atomicWhenCallThrows) {
	std::atomic<int64_t> shared {1};
	REQUIRE(f(&shared, false) == 42);
	REQUIRE(shared.load() == 41);
	REQUIRE_THROWS_AS(f(&shared, true), std::runtime_error);
	REQUIRE(shared.load() == 81);
}

// Every read-modify-write operation, on a pointer to a value and to a std::atomic -----------------------------------

template <std::memory_order Order, typename T, typename Pointer>
void readModifyWrite(const val<Pointer>& p, const val<T>& v, val<T*> previous) {
	previous[0] = atomic_exchange<Order>(p, v);
	previous[1] = atomic_fetch_add<Order>(p, v);
	previous[2] = atomic_fetch_sub<Order>(p, val<T>(3));
	previous[3] = atomic_fetch_or<Order>(p, val<T>(0x55));
	previous[4] = atomic_fetch_and<Order>(p, val<T>(0x7C));
	previous[5] = atomic_fetch_xor<Order>(p, v);
	previous[6] = atomic_load<Order>(p);
}

/// The same operations as they are defined, without threads.
template <typename T>
std::array<T, 7> readModifyWriteResults(T initial, T v) {
	const T sum = static_cast<T>(static_cast<uint64_t>(v) + static_cast<uint64_t>(v)); // wraps around
	const T difference = static_cast<T>(static_cast<uint64_t>(sum) - 3);
	const T united = difference | T(0x55), common = united & T(0x7C);
	return {initial, v, sum, difference, united, common, static_cast<T>(common ^ v)};
}

template <typename T>
void readModifyWriteFunction(val<T*> raw, val<std::atomic<T>*> atomic, val<T> v, val<T*> previous) {
	readModifyWrite<std::memory_order_seq_cst>(raw, v, previous);
	readModifyWrite<std::memory_order_relaxed>(raw, v, previous + 7);
	readModifyWrite<std::memory_order_seq_cst>(atomic, v, previous + 14);
	readModifyWrite<std::memory_order_relaxed>(atomic, v, previous + 21);
}

template <typename T>
void checkReadModifyWrite(testing::Stage& stage) {
	const auto f = stage.registerFunction(readModifyWriteFunction<T>);
	const T min = std::numeric_limits<T>::min(), max = std::numeric_limits<T>::max();
	for (const T initial : {T(0), T(0x1234), min, max}) {
		for (const T v : {T(0), T(1), T(-1), min, max}) {
			T raw = initial;
			std::atomic<T> atomic {initial};
			std::array<T, 28> previous {};
			f(&raw, &atomic, v, previous.data());

			const auto first = readModifyWriteResults(initial, v);
			const auto second = readModifyWriteResults(first.back(), v);
			std::vector<T> expected;
			for (const auto& results : {first, second, first, second}) {
				expected.insert(expected.end(), results.begin(), results.end());
			}
			CAPTURE(initial, v);
			CHECK(std::vector<T>(previous.begin(), previous.end()) == expected);
			CHECK(raw == second.back());
			CHECK(atomic.load() == second.back());
		}
	}
}

TEST_CASE("atomic: every read-modify-write operation in every type and ordering", "[std][atomic]") {
	testing::forEachStage([](testing::Stage& stage) {
		checkReadModifyWrite<int32_t>(stage);
		checkReadModifyWrite<uint32_t>(stage);
		checkReadModifyWrite<int64_t>(stage);
		checkReadModifyWrite<uint64_t>(stage);
	});
}

} // namespace nautilus::engine
