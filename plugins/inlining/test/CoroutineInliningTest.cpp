#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/coro.hpp"
#include <catch2/catch_all.hpp>

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)
#include "nautilus/inline.hpp"
#endif

namespace nautilus::engine {

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)

#if defined(__clang__) && __clang_major__ >= 19 && __clang_major__ < 22 && !defined(__aarch64__) && !defined(__arm__)
#define NAUTILUS_CORO_INLINING_ACTIVE 1
#else
#define NAUTILUS_CORO_INLINING_ACTIVE 0
#endif

struct InlineAsyncSlot {
	int64_t* out = nullptr;
	void* hdl = nullptr;
};

static InlineAsyncSlot g_inlineAsyncSlot {};

NAUTILUS_INLINE bool inlinedAsyncStart(int64_t key, int64_t* outSlot, void* coroHdl) noexcept {
	if (key < 0) {
		*outSlot = (-key) * 100 + 7;
		return false;
	}
	g_inlineAsyncSlot.out = outSlot;
	g_inlineAsyncSlot.hdl = coroHdl;
	return true;
}

NAUTILUS_INLINE int64_t inlinedPostProcess(int64_t val, int64_t scale) noexcept {
	return val * scale + 11;
}

static coro<val<int64_t>> coroWithInlinedHelpers(val<int64_t> key, val<int64_t> scale) {
	val<int64_t> fetched = co_await async_invoke<int64_t>(&inlinedAsyncStart, key);
	co_return nautilus::invoke(inlinedPostProcess, fetched, scale);
}

TEST_CASE("Inlining plugin: inlines NAUTILUS_INLINE async startFn into both IR and LLVM coroutines",
          "[inlining][coro]") {
#if NAUTILUS_CORO_INLINING_ACTIVE
	REQUIRE(InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&inlinedAsyncStart)));
	REQUIRE(InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&inlinedPostProcess)));
#endif

	for (const std::string lowering : {"ir", "llvm"}) {
		DYNAMIC_SECTION("coro.lowering=" + lowering) {
			auto engine = nautilus::testing::makeEngine("mlir", [&](engine::Options& opts) {
				opts.setOption("coro.lowering", lowering);
				opts.setOption("mlir.enableMultithreading", false);
				opts.setOption("mlir.inline_invoke_calls", true);
				opts.setOption("ir.verifyAfterEachPass", true);
				opts.setOption("ir.failOnVerifyError", true);
			});

			auto coroFn = engine.registerCoroutine(coroWithInlinedHelpers);
			std::vector<uint8_t> slab(coroFn.frameSize(), 0);

			// Synchronous fast-path (key = -3 -> 307; 307 * 2 + 11 = 625)
			g_inlineAsyncSlot = {};
			REQUIRE_FALSE(coroFn.start(slab.data(), nullptr, nullptr, -3, 2));
			REQUIRE(coroFn.done(slab.data()));
			REQUIRE(coroFn.result(slab.data()) == 625);

			// Asynchronous suspend/resume path (key = 5 -> fulfill 50 -> 50 * 3 + 11 = 161)
			g_inlineAsyncSlot = {};
			REQUIRE(coroFn.start(slab.data(), nullptr, nullptr, 5, 3));
			REQUIRE_FALSE(coroFn.done(slab.data()));
			REQUIRE(g_inlineAsyncSlot.out != nullptr);
			REQUIRE(g_inlineAsyncSlot.hdl != nullptr);
			*g_inlineAsyncSlot.out = 50;
			std::coroutine_handle<>::from_address(g_inlineAsyncSlot.hdl).resume();
			REQUIRE(coroFn.done(slab.data()));
			REQUIRE(coroFn.result(slab.data()) == 161);
		}
	}
}

#endif

} // namespace nautilus::engine
