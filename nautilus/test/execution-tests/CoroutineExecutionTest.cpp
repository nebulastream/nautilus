#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/TieredCompiler.hpp"
#include "nautilus/config.hpp"
#include "nautilus/coro.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/static.hpp"
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

namespace nautilus::testing {

namespace {

// ---------------------------------------------------------------------------
// Simulated asynchronous event-loop / I/O queue (thread-local so parallel
// worker threads each own an independent completion ring).
// ---------------------------------------------------------------------------
struct PendingIoRequest {
	int64_t key = 0;
	int64_t* outSlot = nullptr;
	double* outDoubleSlot = nullptr;
	void* coroHandle = nullptr;
	bool isVoid = false;
};

static thread_local std::deque<PendingIoRequest> tl_ioQueue;
static thread_local int64_t tl_voidSideEffect = 0;

// Keys < 0 complete synchronously (`return false`); keys >= 0 enqueue and suspend (`return true`).
bool asyncLookupI64(int64_t key, int64_t* outSlot, void* coroHandle) noexcept {
	if (key < 0) {
		*outSlot = (-key) * 10 + 1;
		return false;
	}
	tl_ioQueue.push_back(PendingIoRequest {.key = key, .outSlot = outSlot, .coroHandle = coroHandle});
	return true;
}

// Non-`noexcept` signature to test non-noexcept `async_invoke` overload resolution.
bool asyncLookupDouble(double x, double* outSlot, void* coroHandle) {
	if (x < 0.0) {
		*outSlot = -x * 2.5;
		return false;
	}
	tl_ioQueue.push_back(
	    PendingIoRequest {.key = static_cast<int64_t>(x * 100.0), .outDoubleSlot = outSlot, .coroHandle = coroHandle});
	return true;
}

bool asyncSideEffectVoid(int64_t delta, void* coroHandle) noexcept {
	if (delta < 0) {
		tl_voidSideEffect += (-delta);
		return false;
	}
	tl_ioQueue.push_back(PendingIoRequest {.key = delta, .coroHandle = coroHandle, .isVoid = true});
	return true;
}

// Fulfill one queued I/O request (FIFO or LIFO for out-of-order testing) and resume via `std::coroutine_handle<>`.
bool pumpOneIo(bool outOfOrder = false) {
	if (tl_ioQueue.empty()) {
		return false;
	}
	PendingIoRequest req = outOfOrder ? tl_ioQueue.back() : tl_ioQueue.front();
	if (outOfOrder) {
		tl_ioQueue.pop_back();
	} else {
		tl_ioQueue.pop_front();
	}
	if (req.isVoid) {
		tl_voidSideEffect += req.key;
	} else if (req.outDoubleSlot != nullptr) {
		*req.outDoubleSlot = static_cast<double>(req.key) * 0.025 + 1.5;
	} else if (req.outSlot != nullptr) {
		*req.outSlot = req.key * 10 + 3;
	}
	std::coroutine_handle<>::from_address(req.coroHandle).resume();
	return true;
}

void drainAllIo(bool outOfOrder = false) {
	while (pumpOneIo(outOfOrder)) {
	}
}

// ---------------------------------------------------------------------------
// Coroutine workloads
// ---------------------------------------------------------------------------

coro<val<int64_t>> coroPureCompute(val<int64_t> a, val<int64_t> b) {
	co_return a * 10 + b + 5;
}

coro<val<int64_t>> coroZeroArg() {
	val<int64_t> v = co_await async_invoke<int64_t>(&asyncLookupI64, val<int64_t>(7));
	co_return v + 2;
}

coro<val<int64_t>> coroSingleLookup(val<int64_t> key, val<int64_t> bias) {
	val<int64_t> fetched = co_await async_invoke<int64_t>(&asyncLookupI64, key);
	co_return fetched + bias;
}

coro<val<int32_t>> coroNarrowTypes(val<int8_t> a, val<uint16_t> b, val<bool> negateResult) {
	val<int64_t> key = static_cast<val<int64_t>>(a) + static_cast<val<int64_t>>(b);
	val<int64_t> v = co_await async_invoke<int64_t>(&asyncLookupI64, key);
	val<int32_t> res = static_cast<val<int32_t>>(v);
	if (negateResult) {
		co_return val<int32_t>(0) - res;
	}
	co_return res;
}

coro<val<double>> coroFloatingPoint(val<double> x, val<float> scale) {
	val<double> fetched = co_await async_invoke<double>(&asyncLookupDouble, x);
	co_return fetched* static_cast<val<double>>(scale) + 0.5;
}

coro<void> coroVoidWrite(val<int64_t*> outPtr, val<int64_t> key, val<int64_t> delta) {
	co_await async_invoke<void>(&asyncSideEffectVoid, delta);
	val<int64_t> v = co_await async_invoke<int64_t>(&asyncLookupI64, key);
	*outPtr = v + delta;
	co_return;
}

// Diamond CFG with value defined BEFORE conditional `co_await` and consumed AFTER merge.
coro<val<int64_t>> coroDiamondFlow(val<int64_t> x, val<bool> takeAsyncArm, val<bool> earlyExit) {
	val<int64_t> liveBefore = x * 4 + 9;
	if (earlyExit) {
		co_return liveBefore - 1;
	}
	val<int64_t> armValue = 100;
	if (takeAsyncArm) {
		armValue = co_await async_invoke<int64_t>(&asyncLookupI64, x);
	} else {
		armValue = x + 50;
	}
	co_return liveBefore + armValue;
}

// Loop with `continue` and `break` across `co_await`, plus nested inner loop.
coro<val<int64_t>> coroNestedLoops(val<int64_t> outerN, val<int64_t> innerN) {
	val<int64_t> total = 0;
	val<int64_t> i = 0;
	while (i < outerN) {
		i = i + 1;
		val<int64_t> outerFetch = co_await async_invoke<int64_t>(&asyncLookupI64, i);
		if (i == 2) {
			continue;
		}
		val<int64_t> j = 0;
		while (j < innerN) {
			j = j + 1;
			val<int64_t> innerFetch = co_await async_invoke<int64_t>(&asyncLookupI64, i * 10 + j);
			total = total + innerFetch;
		}
		total = total + outerFetch;
		if (i == 4) {
			break;
		}
	}
	co_return total;
}

// Sub-coroutines: leaf, multi-return branched sub-coroutine, void sub-coroutine, and 3-level chain.
coro<val<int64_t>> subFetchScaled(val<int64_t> key, val<int64_t> mult) {
	val<int64_t> raw = co_await async_invoke<int64_t>(&asyncLookupI64, key);
	co_return raw* mult;
}

coro<val<int64_t>> subBranchedChoice(val<int64_t> x, val<int64_t> stepIdx) {
	if ((x + stepIdx) % 2 == 0) {
		val<int64_t> a = co_await async_invoke<int64_t>(&asyncLookupI64, stepIdx + 1);
		co_return x + a;
	} else {
		val<int64_t> b = co_await async_invoke<int64_t>(&asyncLookupI64, stepIdx + 2);
		co_return x + b * 2;
	}
}

coro<void> subVoidAccumulate(val<int64_t*> slotPtr, val<int64_t> key) {
	val<int64_t> v = co_await subFetchScaled(key, 2);
	*slotPtr = *slotPtr + v;
	co_return;
}

coro<val<int64_t>> coroComposedSubcoroutines(val<int64_t> a, val<int64_t> b, val<int64_t*> sideSlot) {
	// Two sub-coroutine `co_await`s inside ONE C++ full-expression + repeated calls to the SAME sub-coroutine!
	val<int64_t> pairSum = (co_await subFetchScaled(a, 2)) + (co_await subFetchScaled(b, 3));
	val<int64_t> branched1 = co_await subBranchedChoice(pairSum, 1);
	val<int64_t> branched2 = co_await subBranchedChoice(branched1, 2);
	co_await subVoidAccumulate(sideSlot, a + b);
	co_return branched2;
}

// Chain of K = 16 sequential branched `co_await` sub-coroutines wrapped in `coro_region`.
// Without `coro_region`, 16 sequential 2-way branches produce 2^16 = 65,536 trace paths;
// WITH `coro_region`, trace complexity is strictly linear O(K)!
coro<val<int64_t>> coroRegionChain16(val<int64_t> seed) {
	val<int64_t> acc = seed;
	for (static_val<int32_t> step = 0; step < 16; ++step) {
		acc = co_await coro_region(subBranchedChoice, acc, val<int64_t>(static_cast<int32_t>(step)));
	}
	co_return acc;
}

int64_t expectedRegionChain16(int64_t seed) {
	int64_t acc = seed;
	for (int64_t step = 0; step < 16; ++step) {
		if ((acc + step) % 2 == 0) {
			int64_t a = (step + 1) * 10 + 3;
			acc = acc + a;
		} else {
			int64_t b = (step + 2) * 10 + 3;
			acc = acc + b * 2;
		}
	}
	return acc;
}

// Runs `body(engine)` across:
//   1. `interpreter` (`engine.Compilation = false`)
//   2. Solution 1 (`coro.lowering = "ir"`) across every available backend (`mlir`, `cpp`, `bc`, `tbc`, `tbc-jit`,
//   `asmjit`)
//   3. Solution 2 (`coro.lowering = "llvm"`) on `mlir` at `-O3`, `-O0`, and `debug = true`
template <typename Body>
void forEachCoroutineMode(Body&& body) {
	forEachBackend(
	    [&](engine::NautilusEngine& engine) {
		    tl_ioQueue.clear();
		    tl_voidSideEffect = 0;
		    body(engine);
	    },
	    /*include_interpreter=*/true,
	    [](engine::Options& opts) {
		    opts.setOption("coro.lowering", std::string("ir"));
		    opts.setOption("ir.verifyAfterEachPass", true);
		    opts.setOption("ir.failOnVerifyError", true);
	    });

#if defined(ENABLE_TRACING) && defined(ENABLE_COMPILER) && defined(ENABLE_MLIR_BACKEND)
	DYNAMIC_SECTION("mlir-llvm-coro-O3") {
		tl_ioQueue.clear();
		tl_voidSideEffect = 0;
		auto engine = makeEngine("mlir", [](engine::Options& opts) {
			opts.setOption("coro.lowering", std::string("llvm"));
			opts.setOption("ir.verifyAfterEachPass", true);
			opts.setOption("ir.failOnVerifyError", true);
		});
		body(engine);
	}
	DYNAMIC_SECTION("mlir-llvm-coro-O0") {
		tl_ioQueue.clear();
		tl_voidSideEffect = 0;
		auto engine = makeEngine("mlir", [](engine::Options& opts) {
			opts.setOption("coro.lowering", std::string("llvm"));
			opts.setOption("optimizationLevel", 0);
			opts.setOption("ir.verifyAfterEachPass", true);
			opts.setOption("ir.failOnVerifyError", true);
		});
		body(engine);
	}
	DYNAMIC_SECTION("mlir-llvm-coro-debug") {
		tl_ioQueue.clear();
		tl_voidSideEffect = 0;
		auto engine = makeEngine("mlir", [](engine::Options& opts) {
			opts.setOption("coro.lowering", std::string("llvm"));
			opts.setOption("debug", true);
			opts.setOption("ir.verifyAfterEachPass", true);
			opts.setOption("ir.failOnVerifyError", true);
		});
		body(engine);
	}
#endif
}

} // namespace

TEST_CASE("Coroutines: zero-suspend, zero-arg, sync fast-path, and single async suspend", "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		{
			auto pure = engine.registerCoroutine(coroPureCompute);
			REQUIRE(pure(4, 7) == 52);

			std::vector<uint8_t> slab(pure.frameSize(), 0);
			bool cbCalled = false;
			auto onDone = +[](void* ctx, CoroFrameHeader* hdr) noexcept {
				*static_cast<bool*>(ctx) = (hdr->resumeFn == nullptr);
			};
			const bool suspended = pure.start(slab.data(), onDone, &cbCalled, 6, 3);
			REQUIRE_FALSE(suspended);
			REQUIRE(cbCalled);
			REQUIRE(pure.done(slab.data()));
			REQUIRE(pure.result(slab.data()) == 68);
		}

		{
			auto zeroArg = engine.registerCoroutine(coroZeroArg);
			std::vector<uint8_t> slab(zeroArg.frameSize(), 0);
			const bool suspended = zeroArg.start(slab.data(), nullptr, nullptr);
			REQUIRE(suspended);
			REQUIRE_FALSE(zeroArg.done(slab.data()));
			drainAllIo();
			REQUIRE(zeroArg.done(slab.data()));
			REQUIRE(zeroArg.result(slab.data()) == 75);
		}

		{
			auto single = engine.registerCoroutine(coroSingleLookup);
			std::vector<uint8_t> slab(single.frameSize(), 0);

			// Negative key -> synchronous completion fast-path (`suspended == false`, zero queue pushes).
			REQUIRE_FALSE(single.start(slab.data(), nullptr, nullptr, -5, 10));
			REQUIRE(tl_ioQueue.empty());
			REQUIRE(single.done(slab.data()));
			REQUIRE(single.result(slab.data()) == 61);

			// Non-negative key -> suspends, completes when I/O drains.
			REQUIRE(single.start(slab.data(), nullptr, nullptr, 8, 10));
			REQUIRE(tl_ioQueue.size() == 1);
			REQUIRE_FALSE(single.done(slab.data()));
			drainAllIo();
			REQUIRE(single.done(slab.data()));
			REQUIRE(single.result(slab.data()) == 93);
		}
	});
}

TEST_CASE("Coroutines: narrow integers, booleans, floating-point, pointers, and void coroutines", "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		{
			auto narrow = engine.registerCoroutine(coroNarrowTypes);
			std::vector<uint8_t> slab(narrow.frameSize(), 0);

			REQUIRE(narrow.start(slab.data(), nullptr, nullptr, int8_t {-3}, uint16_t {10}, true));
			drainAllIo();
			REQUIRE(narrow.done(slab.data()));
			// key = -3 + 10 = 7 -> fetched = 73 -> negated = -73
			REQUIRE(narrow.result(slab.data()) == -73);

			REQUIRE(narrow.start(slab.data(), nullptr, nullptr, int8_t {5}, uint16_t {4}, false));
			drainAllIo();
			REQUIRE(narrow.result(slab.data()) == 93);
		}

		{
			auto fp = engine.registerCoroutine(coroFloatingPoint);
			std::vector<uint8_t> slab(fp.frameSize(), 0);

			// Sync fast-path (x < 0.0 -> -(-4.0) * 2.5 = 10.0; 10.0 * 1.5 + 0.5 = 15.5)
			REQUIRE_FALSE(fp.start(slab.data(), nullptr, nullptr, -4.0, 1.5f));
			REQUIRE(fp.result(slab.data()) == Catch::Approx(15.5));

			// Async path (x = 2.0 -> key = 200 -> fetched = 200 * 0.025 + 1.5 = 6.5; 6.5 * 2.0 + 0.5 = 13.5)
			REQUIRE(fp.start(slab.data(), nullptr, nullptr, 2.0, 2.0f));
			drainAllIo();
			REQUIRE(fp.done(slab.data()));
			REQUIRE(fp.result(slab.data()) == Catch::Approx(13.5));
		}

		{
			auto voidCoro = engine.registerCoroutine(coroVoidWrite);
			std::vector<uint8_t> slab(voidCoro.frameSize(), 0);
			int64_t output = 0;
			tl_voidSideEffect = 0;

			REQUIRE(voidCoro.start(slab.data(), nullptr, nullptr, &output, 6, 15));
			drainAllIo();
			REQUIRE(voidCoro.done(slab.data()));
			REQUIRE(tl_voidSideEffect == 15);
			// fetched(6) = 63; output = 63 + 15 = 78
			REQUIRE(output == 78);

			// Also test synchronous fast-path for both `async_invoke<void>` and `async_invoke<int64_t>`!
			tl_voidSideEffect = 0;
			output = 0;
			REQUIRE_FALSE(voidCoro.start(slab.data(), nullptr, nullptr, &output, -4, -9));
			REQUIRE(voidCoro.done(slab.data()));
			REQUIRE(tl_voidSideEffect == 9);
			// fetched(-4) = 41; output = 41 + (-9) = 32
			REQUIRE(output == 32);
		}
	});
}

TEST_CASE("Coroutines: diamonds, early co_return, and nested loops with break/continue", "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		{
			auto diamond = engine.registerCoroutine(coroDiamondFlow);
			std::vector<uint8_t> slab(diamond.frameSize(), 0);

			// Early return arm: liveBefore = 5 * 4 + 9 = 29 -> 28
			REQUIRE_FALSE(diamond.start(slab.data(), nullptr, nullptr, 5, true, true));
			REQUIRE(diamond.result(slab.data()) == 28);

			// Non-async arm: liveBefore = 29, armValue = 5 + 50 = 55 -> 84
			REQUIRE_FALSE(diamond.start(slab.data(), nullptr, nullptr, 5, false, false));
			REQUIRE(diamond.result(slab.data()) == 84);

			// Async arm: liveBefore = 29, armValue = 5 * 10 + 3 = 53 -> 82
			REQUIRE(diamond.start(slab.data(), nullptr, nullptr, 5, true, false));
			drainAllIo();
			REQUIRE(diamond.done(slab.data()));
			REQUIRE(diamond.result(slab.data()) == 82);
		}

		{
			auto loops = engine.registerCoroutine(coroNestedLoops);
			std::vector<uint8_t> slab(loops.frameSize(), 0);

			REQUIRE(loops.start(slab.data(), nullptr, nullptr, 6, 2));
			drainAllIo();
			REQUIRE(loops.done(slab.data()));

			// Reference calculation matching `coroNestedLoops(6, 2)`
			int64_t expected = 0;
			for (int64_t i = 1; i <= 6; ++i) {
				int64_t outerFetch = i * 10 + 3;
				if (i == 2) {
					continue;
				}
				for (int64_t j = 1; j <= 2; ++j) {
					expected += (i * 10 + j) * 10 + 3;
				}
				expected += outerFetch;
				if (i == 4) {
					break;
				}
			}
			REQUIRE(loops.result(slab.data()) == expected);
		}
	});
}

TEST_CASE("Coroutines: nested sub-coroutines, repeated call-site disambiguation, and coro_region O(K) scaling",
          "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		{
			auto composed = engine.registerCoroutine(coroComposedSubcoroutines);
			std::vector<uint8_t> slab(composed.frameSize(), 0);
			int64_t sideSlot = 100;

			REQUIRE(composed.start(slab.data(), nullptr, nullptr, 3, 4, &sideSlot));
			drainAllIo();
			REQUIRE(composed.done(slab.data()));

			// a=3 -> 33*2 = 66; b=4 -> 43*3 = 129; pairSum = 195
			// branched1(195, 1): (195+1)%2==0 -> 195 + (2*10+3) = 218
			// branched2(218, 2): (218+2)%2==0 -> 218 + (3*10+3) = 251
			// sideSlot: 100 + ((7*10+3)*2) = 246
			REQUIRE(composed.result(slab.data()) == 251);
			REQUIRE(sideSlot == 246);
		}

		{
			auto regionChain = engine.registerCoroutine(coroRegionChain16);
#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)
			if (const auto stats = regionChain.getStatistics()) {
				if (const auto* blocks = stats->find("ir.blocks")) {
					// 16 sequential 2-way branches without coro_region would explode to > 65,536 blocks!
					REQUIRE(std::get<int64_t>(*blocks) < 250);
				}
			}
#endif
			std::vector<uint8_t> slab(regionChain.frameSize(), 0);
			REQUIRE(regionChain.start(slab.data(), nullptr, nullptr, 7));
			drainAllIo();
			REQUIRE(regionChain.done(slab.data()));
			REQUIRE(regionChain.result(slab.data()) == expectedRegionChain16(7));
		}
	});
}

TEST_CASE("Coroutines: heap frames, mid-flight destroy, self-destroying onComplete, and std::coroutine_handle ABI",
          "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		auto fn = engine.registerCoroutine(coroComposedSubcoroutines);
		int64_t sideSlot = 0;

		// 1. Standard C++20 `std::coroutine_handle<>` step-by-step driving on a heap-allocated `init(...)` frame.
		uint8_t* rawFrame = fn.init(2, 5, &sideSlot);
		std::coroutine_handle<> stdHdl = fn.handle(rawFrame);
		REQUIRE(static_cast<bool>(stdHdl));
		REQUIRE_FALSE(stdHdl.done());
		stdHdl.resume(); // Runs from initial suspend up to first `co_await`
		REQUIRE_FALSE(stdHdl.done());
		drainAllIo();
		REQUIRE(stdHdl.done());
		// a=2 -> 23*2=46; b=5 -> 53*3=159; pairSum=205
		// branched1(205, 1): even -> 205 + 23 = 228
		// branched2(228, 2): even -> 228 + 33 = 261
		REQUIRE(fn.result(rawFrame) == 261);
		stdHdl.destroy();

		// 2. Destroying a heap-allocated frame WHILE suspended mid-flight (verifies zero leaks under ASan/LSan).
		uint8_t* midFlight = fn.start(nullptr, nullptr, 9, 11, &sideSlot);
		REQUIRE_FALSE(fn.done(midFlight));
		tl_ioQueue.clear();
		fn.destroy(midFlight);

		// 3. Self-destroying `onComplete` callback (both async completion and synchronous completion!).
		struct SelfDestroyCtx {
			int64_t capturedResult = 0;
			int count = 0;
		};
		auto selfDestroyCb = +[](void* rawCtx, CoroFrameHeader* hdr) noexcept {
			auto* ctx = static_cast<SelfDestroyCtx*>(rawCtx);
			ctx->capturedResult = decltype(fn)::result(hdr);
			ctx->count += 1;
			decltype(fn)::destroy(hdr);
		};

		auto single = engine.registerCoroutine(coroSingleLookup);
		SelfDestroyCtx syncCtx {};
		(void) single.start(selfDestroyCb, &syncCtx, -6, 9); // Completes synchronously and frees `hdr` inside `start`!
		REQUIRE(syncCtx.count == 1);
		REQUIRE(syncCtx.capturedResult == 70);

		SelfDestroyCtx asyncCtx {};
		(void) single.start(selfDestroyCb, &asyncCtx, 6, 9); // Suspends; frees `hdr` inside `onComplete` on resume!
		REQUIRE(asyncCtx.count == 0);
		drainAllIo();
		REQUIRE(asyncCtx.count == 1);
		REQUIRE(asyncCtx.capturedResult == 72);
	});
}

TEST_CASE("Coroutines: 16-slot preallocated slab batching 512 out-of-order requests and multi-threaded workers",
          "[coro][execution]") {
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		auto coroFn = engine.registerCoroutine(coroComposedSubcoroutines);
		constexpr size_t kNumSlots = 16;
		constexpr size_t kTotalItems = 512;
		const size_t stride = coroFn.frameSize();

		// Single contiguous slab for all 16 concurrent coroutine frames — zero heap allocations in the loop!
		alignas(8) std::vector<uint8_t> slab(kNumSlots * stride, 0);
		std::array<int64_t, kTotalItems> results {};
		std::array<int64_t, kTotalItems> sideEffects {};
		std::array<size_t, kNumSlots> slotItem {};

		struct SlotCtx {
			size_t slotIdx = 0;
			std::vector<size_t>* freeSlots = nullptr;
			std::array<size_t, kNumSlots>* slotItem = nullptr;
			std::array<int64_t, kTotalItems>* results = nullptr;
		};
		std::vector<size_t> freeSlots;
		freeSlots.reserve(kNumSlots);
		for (size_t s = 0; s < kNumSlots; ++s) {
			freeSlots.push_back(kNumSlots - 1 - s);
		}
		std::array<SlotCtx, kNumSlots> ctxs;
		for (size_t s = 0; s < kNumSlots; ++s) {
			ctxs[s] = SlotCtx {s, &freeSlots, &slotItem, &results};
		}

		auto onSlotComplete = +[](void* rawCtx, CoroFrameHeader* hdr) noexcept {
			auto* ctx = static_cast<SlotCtx*>(rawCtx);
			const size_t itemIdx = (*ctx->slotItem)[ctx->slotIdx];
			(*ctx->results)[itemIdx] = decltype(coroFn)::result(hdr);
			ctx->freeSlots->push_back(ctx->slotIdx);
		};

		size_t nextItem = 0;
		size_t completed = 0;
		while (completed < kTotalItems) {
			while (!freeSlots.empty() && nextItem < kTotalItems) {
				const size_t s = freeSlots.back();
				freeSlots.pop_back();
				const size_t item = nextItem++;
				slotItem[s] = item;
				sideEffects[item] = 0;
				uint8_t* framePtr = slab.data() + s * stride;
				const int64_t a =
				    (item % 5 == 0) ? -static_cast<int64_t>((item % 20) + 1) : static_cast<int64_t>((item % 20) + 1);
				const int64_t b = static_cast<int64_t>((item % 13) + 2);
				(void) coroFn.start(framePtr, onSlotComplete, &ctxs[s], a, b, &sideEffects[item]);
			}
			// Out-of-order (LIFO) completion pumping!
			if (!pumpOneIo(/*outOfOrder=*/true)) {
				// All remaining items completed synchronously
			}
			completed = nextItem - (kNumSlots - freeSlots.size());
		}

		for (size_t item = 0; item < kTotalItems; ++item) {
			const int64_t a =
			    (item % 5 == 0) ? -static_cast<int64_t>((item % 20) + 1) : static_cast<int64_t>((item % 20) + 1);
			const int64_t b = static_cast<int64_t>((item % 13) + 2);
			const int64_t rawA = (a < 0) ? ((-a) * 10 + 1) : (a * 10 + 3);
			const int64_t rawB = b * 10 + 3;
			const int64_t pairSum = rawA * 2 + rawB * 3;
			const int64_t b1 = ((pairSum + 1) % 2 == 0) ? (pairSum + 23) : (pairSum + 33 * 2);
			const int64_t b2 = ((b1 + 2) % 2 == 0) ? (b1 + 33) : (b1 + 43 * 2);
			REQUIRE(results[item] == b2);
			const int64_t ab = a + b;
			const int64_t rawAB = (ab < 0) ? ((-ab) * 10 + 1) : (ab * 10 + 3);
			REQUIRE(sideEffects[item] == rawAB * 2);
		}

		// Multi-threaded execution: 4 worker threads concurrently running independent coroutine frames on `coroFn`.
		constexpr size_t kThreads = 4;
		std::array<int64_t, kThreads> threadSums {};
		std::vector<std::thread> workers;
		workers.reserve(kThreads);
		for (size_t t = 0; t < kThreads; ++t) {
			workers.emplace_back([&, t]() {
				tl_ioQueue.clear();
				std::vector<uint8_t> localFrame(coroFn.frameSize(), 0);
				int64_t acc = 0;
				for (int64_t k = 1; k <= 16; ++k) {
					int64_t side = 0;
					(void) coroFn.start(localFrame.data(), nullptr, nullptr, k + static_cast<int64_t>(t), k, &side);
					drainAllIo(/*outOfOrder=*/(k % 2 == 0));
					acc += coroFn.result(localFrame.data()) + side;
				}
				threadSums[t] = acc;
			});
		}
		for (auto& w : workers) {
			w.join();
		}
		for (size_t t = 0; t < kThreads; ++t) {
			REQUIRE(threadSums[t] > 0);
		}
	});
}

TEST_CASE("Coroutines: standalone C++20 direct call, lambda registration, and Module setExecutable/releaseExecutable",
          "[coro][execution]") {
	// 1. Standalone C++20 coroutine call outside any NautilusEngine!
	{
		tl_ioQueue.clear();
		int64_t side = 10;
		coro<val<int64_t>> standaloneTask = coroComposedSubcoroutines(3, 4, &side);
		auto h = standaloneTask.release();
		// Note: standalone root coroutine without `InterpretedCoroControl` suspends directly on its leaf frame;
		// for synchronous-ready inputs (`key < 0`) it runs straight through in one `.resume()`!
		h.destroy();

		coro<val<int64_t>> syncStandalone = coroSingleLookup(-7, 5);
		syncStandalone.resume();
		REQUIRE(syncStandalone.done());
		REQUIRE(syncStandalone.await_resume() == 76);
	}

	// 2. `NautilusModule` registering lambdas, `std::function`, function pointers, and regular functions together.
	forEachCoroutineMode([](engine::NautilusEngine& engine) {
		auto mod = engine.createModule();
		mod.registerFunction("helperAdd", +[](val<int64_t> x, val<int64_t> y) { return x + y; });
		mod.registerCoroutine("lookup", coroSingleLookup);
		mod.registerCoroutine<coro<val<int64_t>>(val<int64_t>)>("lambdaCoro", [](val<int64_t> x) -> coro<val<int64_t>> {
			val<int64_t> v = co_await async_invoke<int64_t>(&asyncLookupI64, x);
			co_return v * 2;
		});

		auto compiled = mod.compile();
		auto helperAdd = compiled.getFunction<int64_t(int64_t, int64_t)>("helperAdd");
		auto lookup = compiled.getCoroutine<int64_t(int64_t, int64_t)>("lookup");
		auto lambdaCoro = compiled.getCoroutine<int64_t(int64_t)>("lambdaCoro");

		REQUIRE(helperAdd(10, 20) == 30);

		std::vector<uint8_t> buf(lambdaCoro.frameSize(), 0);
		REQUIRE(lambdaCoro.start(buf.data(), nullptr, nullptr, 5));
		drainAllIo();
		REQUIRE(lambdaCoro.result(buf.data()) == 106);

		// Verify `releaseExecutable()` <-> `setExecutable()` transition even while an interpreted frame is mid-flight!
		if (compiled.getExecutable() != nullptr) {
			auto savedExec = compiled.releaseExecutable();
			REQUIRE(compiled.getExecutable() == nullptr);

			uint8_t* interpFrame = lookup.start(nullptr, nullptr, 4, 10);
			REQUIRE_FALSE(lookup.done(interpFrame));

			// Restore compiled executable WHILE `interpFrame` is still suspended at `co_await`!
			compiled.setExecutable(std::move(savedExec));
			REQUIRE(compiled.getExecutable() != nullptr);

			// Start a compiled frame alongside the in-flight interpreted frame!
			uint8_t* compiledFrame = lookup.start(nullptr, nullptr, 9, 10);
			REQUIRE_FALSE(lookup.done(compiledFrame));

			// Drain both — `kFlagInterpreted` routes `interpFrame` cleanly while `compiledFrame` runs compiled!
			drainAllIo();
			REQUIRE(lookup.done(interpFrame));
			REQUIRE(lookup.done(compiledFrame));
			REQUIRE(lookup.result(interpFrame) == 53);
			REQUIRE(lookup.result(compiledFrame) == 103);
			lookup.destroy(interpFrame);
			lookup.destroy(compiledFrame);
		}
	});
}

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

TEST_CASE("Coroutines: multi-tier JIT promotion including mid-flight promotion across co_await", "[coro][tiered]") {
	std::vector<std::pair<std::string, std::string>> tierPairs;
#if defined(ENABLE_BC_BACKEND) && defined(ENABLE_MLIR_BACKEND)
	tierPairs.emplace_back("bc", "mlir");
#endif
#if defined(ENABLE_ASMJIT_BACKEND) && defined(ENABLE_MLIR_BACKEND)
	tierPairs.emplace_back("asmjit", "mlir");
#endif
#if defined(ENABLE_TBC_BACKEND) && defined(ENABLE_MLIR_BACKEND)
	tierPairs.emplace_back("tbc", "mlir");
#endif
	if (tierPairs.empty()) {
		SKIP("Need a fast tier-0 backend and mlir tier-1 backend for tiered coroutine test");
	}

	for (const auto& [tier0, tier1] : tierPairs) {
		DYNAMIC_SECTION(tier0 + " -> " + tier1) {
			tl_ioQueue.clear();
			engine::TieredCompilationConfig config;
			config.tier0.backend = tier0;
			config.tier1.backend = tier1;
			config.backgroundPromotion = true;

			common::ArenaPool traceArenaPool;
			common::ArenaPool irArenaPool;
			engine::Options opts;
			opts.setOption("ir.verifyAfterEachPass", true);
			opts.setOption("ir.failOnVerifyError", true);
			auto tieredJit = std::make_unique<compiler::TieredJITCompiler>(opts, config, traceArenaPool, irArenaPool);
			auto* jitPtr = tieredJit.get();
			engine::NautilusEngine engine(std::move(tieredJit));

			auto mod = engine.createModule();
			mod.registerCoroutine("composed", coroComposedSubcoroutines);
			auto compiled = mod.compile();
			auto coroFn = compiled.getCoroutine<int64_t(int64_t, int64_t, int64_t*)>("composed");

			// Start frame immediately on Tier 0 so it suspends at `co_await` #1!
			std::vector<uint8_t> frame(coroFn.frameSize(), 0);
			int64_t side = 0;
			REQUIRE(coroFn.start(frame.data(), nullptr, nullptr, 3, 4, &side));
			REQUIRE_FALSE(coroFn.done(frame.data()));
			REQUIRE(tl_ioQueue.size() == 1);

			// Wait for background Tier-1 (`mlir`) promotion to complete WHILE `frame` is suspended!
			jitPtr->waitForPendingPromotions();

			// Complete I/O #1 via `ModuleCoroutine::resume` -> refreshes `header->resumeFn` to Tier-1 `mlir`,
			// so subsequent `std::coroutine_handle<>::resume()` steps execute native Tier-1 machine code!
			{
				PendingIoRequest req = tl_ioQueue.front();
				tl_ioQueue.pop_front();
				*req.outSlot = req.key * 10 + 3;
				coroFn.resume(req.coroHandle);
			}
			drainAllIo();
			REQUIRE(coroFn.done(frame.data()));
			REQUIRE(coroFn.result(frame.data()) == 251);
			REQUIRE(side == 146);

			// Also verify newly started frames on Tier-1!
			side = 100;
			REQUIRE(coroFn.start(frame.data(), nullptr, nullptr, 3, 4, &side));
			drainAllIo();
			REQUIRE(coroFn.result(frame.data()) == 251);
			REQUIRE(side == 246);
		}
	}
}

TEST_CASE("Coroutines: option validation rejects unknown coro.lowering or non-mlir llvm lowering", "[coro][options]") {
	{
		engine::Options opts;
		opts.setOption("coro.lowering", std::string("unknown_mode"));
		engine::NautilusEngine engine(opts);
		REQUIRE_THROWS_AS(engine.registerCoroutine(coroPureCompute), RuntimeException);
	}
#ifdef ENABLE_BC_BACKEND
	{
		engine::Options opts;
		opts.setOption("engine.backend", std::string("bc"));
		opts.setOption("coro.lowering", std::string("llvm"));
		engine::NautilusEngine engine(opts);
		REQUIRE_THROWS_AS(engine.registerCoroutine(coroPureCompute), RuntimeException);
	}
#endif
}

#ifdef ENABLE_MLIR_BACKEND
TEST_CASE("Coroutines: generated IR and LLVM IR verification for Solution 1 and Solution 2", "[coro][llvm-ir]") {
	auto compileAndReadLLVM = [](auto fn, const std::string& lowering, bool optimize,
	                             size_t* outFrameSize = nullptr) -> std::string {
		engine::Options opts;
		opts.setOption("engine.backend", std::string("mlir"));
		opts.setOption("coro.lowering", lowering);
		opts.setOption("mlir.optimize", optimize);
		opts.setOption("dump.after_llvm_generation", true);

		engine::NautilusEngine engine(opts);
		auto compiled = engine.registerCoroutine(fn);
		if (outFrameSize != nullptr) {
			*outFrameSize = compiled.frameSize();
		}

		const auto llvmPath = compiled.getExecutable()->getGeneratedFile("after_llvm_generation");
		REQUIRE_FALSE(llvmPath.empty());
		std::ifstream llvmIn {std::filesystem::path(std::string(llvmPath))};
		REQUIRE(llvmIn.good());
		std::ostringstream llvmBuf;
		llvmBuf << llvmIn.rdbuf();

		const auto dumpDir = std::filesystem::path(std::string(llvmPath)).parent_path();
		if (dumpDir.parent_path() == std::filesystem::temp_directory_path() / "dump") {
			std::error_code ec;
			std::filesystem::remove_all(dumpDir, ec);
		}
		return llvmBuf.str();
	};

	// 1. Solution 1 (`coro.lowering = "ir"`): state-machine IR has zero unlowered intrinsics and tight frame layout.
	{
		size_t frameSize = 0;
		const std::string ll = compileAndReadLLVM(coroSingleLookup, "ir", /*optimize=*/true, &frameSize);
		REQUIRE(frameSize <= 96);
		REQUIRE(ll.find("llvm.coro.") == std::string::npos);
		REQUIRE(ll.find("__nautilus_coro_suspend_if") == std::string::npos);
		REQUIRE(ll.find("__nautilus_coro_frame_ptr") == std::string::npos);
		REQUIRE(ll.find("define void @execute(ptr") != std::string::npos);
		REQUIRE(ll.find("switch i32") != std::string::npos);
	}

	// 2. Solution 2 (`coro.lowering = "llvm"`, `-O3` and `-O0`): LLVM CoroSplit splits ramp/resume/destroy cleanly
	//    with zero leftover `call ... @llvm.coro.*` intrinsics and exact `dereferenceable(frameSize)` match.
	for (bool opt : {true, false}) {
		DYNAMIC_SECTION((opt ? "llvm-O3" : "llvm-O0")) {
			size_t frameSize = 0;
			const std::string ll = compileAndReadLLVM(coroSingleLookup, "llvm", opt, &frameSize);
			REQUIRE(frameSize >= 56);
			REQUIRE(frameSize <= 128);
			// No unlowered `@llvm.coro.*` call sites remain in function bodies after CoroSplit + CoroCleanup.
			REQUIRE(ll.find("call token @llvm.coro.") == std::string::npos);
			REQUIRE(ll.find("call ptr @llvm.coro.") == std::string::npos);
			REQUIRE(ll.find("call i8 @llvm.coro.suspend") == std::string::npos);
			REQUIRE(ll.find("call i1 @llvm.coro.end") == std::string::npos);
			REQUIRE(ll.find("call i64 @llvm.coro.size") == std::string::npos);
			REQUIRE(ll.find("presplitcoroutine") == std::string::npos);
			// Ramp function + split `.resume` and `.destroy` subfunctions exist, and `dereferenceable(N)` matches!
			REQUIRE(ll.find("@execute(") != std::string::npos);
			REQUIRE(ll.find("@execute.resume(") != std::string::npos);
			REQUIRE(ll.find("@execute.destroy(") != std::string::npos);
			REQUIRE(ll.find("dereferenceable(" + std::to_string(frameSize) + ")") != std::string::npos);
		}
	}
}
#endif

#endif

} // namespace nautilus::testing
