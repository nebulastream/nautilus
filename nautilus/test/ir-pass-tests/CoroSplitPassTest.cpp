#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/compiler/CoroRuntime.hpp"
#include "nautilus/compiler/ir/IRGraph.hpp"
#include "nautilus/compiler/ir/operations/AllocaOperation.hpp"
#include "nautilus/compiler/ir/operations/CallOperation.hpp"
#include "nautilus/compiler/ir/operations/FunctionOperation.hpp"
#include "nautilus/compiler/ir/operations/LoadOperation.hpp"
#include "nautilus/compiler/ir/operations/StoreOperation.hpp"
#include "nautilus/compiler/ir/passes/CoroSplitPass.hpp"
#include "nautilus/compiler/ir/passes/Dominators.hpp"
#include "nautilus/compiler/ir/passes/IRVerifier.hpp"
#include "nautilus/coro.hpp"
#include <catch2/catch_all.hpp>

namespace nautilus::testing {

namespace {

struct AsyncTestOp {
	int64_t* slot = nullptr;
	void* handle = nullptr;
};

static thread_local AsyncTestOp g_pendingOp {};

bool startAsyncRead(int64_t key, int64_t* outSlot, void* coroHandle) noexcept {
	if (key < 0) {
		*outSlot = -key * 10;
		return false;
	}
	g_pendingOp = {outSlot, coroHandle};
	return true;
}

coro<val<int64_t>> pureZeroSuspendCoro(val<int64_t> x) {
	co_return x + 42;
}

coro<val<int64_t>> singleAwaitMinimalSpillCoro(val<int64_t> x, val<int64_t> y) {
	// `preOnly` is defined and consumed strictly before `co_await` -> should NOT be spilled.
	val<int64_t> preOnly = x * 3;
	val<int64_t> key = preOnly + 1;
	// `constAcross` is a compile-time constant used after `co_await` -> rematerialized (0 frame bytes)!
	val<int64_t> constAcross = 999;
	// `liveAcross` is defined before `co_await` and used after `co_await` -> MUST be spilled (8 frame bytes).
	val<int64_t> liveAcross = y + 7;
	val<int64_t> fetched = co_await async_invoke<int64_t>(&startAsyncRead, key);
	// `postOnly` is defined and consumed strictly after `co_await` -> should NOT be spilled.
	val<int64_t> postOnly = fetched * 2;
	co_return postOnly + liveAcross + constAcross;
}

coro<val<int64_t>> diamondConditionalAwaitCoro(val<int64_t> x, val<bool> doAsync) {
	// `beforeDiamond` is defined in the block before `if (doAsync)` and used in the merge block
	// AFTER the conditional `co_await`. Once `dispatchEntry -> resume_1` is added, the pre-if
	// block no longer dominates the merge block, so `CoroSplitPass` must spill & reload it.
	val<int64_t> beforeDiamond = x * 5 + 3;
	val<int64_t> branchVal = 10;
	if (doAsync) {
		branchVal = co_await async_invoke<int64_t>(&startAsyncRead, x);
	}
	co_return beforeDiamond + branchVal;
}

coro<val<int64_t>> multiAwaitSameBlockCoro(val<int64_t> x) {
	val<int64_t> a = co_await async_invoke<int64_t>(&startAsyncRead, x);
	val<int64_t> b = co_await async_invoke<int64_t>(&startAsyncRead, a);
	co_return a + b + x;
}

coro<val<int64_t>> loopBreakContinueAwaitCoro(val<int64_t> n) {
	val<int64_t> acc = 0;
	val<int64_t> i = 0;
	while (i < n) {
		i = i + 1;
		val<int64_t> v = co_await async_invoke<int64_t>(&startAsyncRead, i);
		if (v == 0) {
			continue;
		}
		if (v > 1000) {
			acc = acc + v;
			break;
		}
		acc = acc + v;
	}
	co_return acc;
}

coro<void> voidAwaitCoro(val<int64_t*> outPtr, val<int64_t> x) {
	val<int64_t> v = co_await async_invoke<int64_t>(&startAsyncRead, x);
	*outPtr = v + 1;
	co_return;
}

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)
template <typename CoroFn>
std::shared_ptr<compiler::ir::IRGraph> traceCoroToIR(CoroFn fn, bool runSplit = true, bool runOptPasses = true) {
	static common::ArenaPool tracePool;
	static common::ArenaPool irPool;
	engine::Options opts;
	opts.setOption("ir.runPasses", runOptPasses);
	opts.setOption("coro.disableSplit", !runSplit);
	opts.setOption("ir.verifyAfterEachPass", true);
	opts.setOption("ir.failOnVerifyError", true);
	compiler::CompilationPipeline pipeline(opts, tracePool, irPool);

	auto wrapper = engine::details::createCoroutineWrapper(fn);
	std::list<compiler::CompilableFunction> funcs;
	funcs.emplace_back("execute", std::move(wrapper),
	                   std::unordered_map<std::string, std::string> {{"coroutine", "true"}});
	engine::ModuleOptions modOpts(opts);
	return pipeline.compileToIR(funcs, modOpts, nullptr, compiler::IROptimizationLevel::Full);
}

size_t countSuspendIntrinsics(const compiler::ir::FunctionOperation& fn, const compiler::ir::IRGraph& ir) {
	size_t count = 0;
	for (const auto* block : fn.getBasicBlocks()) {
		for (const auto* op : block->getOperations()) {
			if (const auto* call = op->dynCast<compiler::ir::CallOperation>()) {
				const auto& target = ir.getFunctionTarget(call->getCalleeId());
				const auto rawId = static_cast<uint32_t>(target.getIntrinsic());
				if (rawId == compiler::getCoroSuspendIfIntrinsicRawId() ||
				    rawId == compiler::getCoroFramePtrIntrinsicRawId()) {
					++count;
				}
			}
		}
	}
	return count;
}
#endif

} // namespace

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

TEST_CASE("CoroSplitPass: non-coroutine function is untouched", "[coro][ir]") {
	common::ArenaPool tracePool;
	common::ArenaPool irPool;
	engine::Options opts;
	compiler::CompilationPipeline pipeline(opts, tracePool, irPool);

	std::function<val<int64_t>(val<int64_t>)> normalFn = [](val<int64_t> x) {
		return x + 1;
	};
	auto wrapper = engine::details::createFunctionWrapper(normalFn);
	std::list<compiler::CompilableFunction> funcs;
	funcs.emplace_back("execute", std::move(wrapper));
	engine::ModuleOptions modOpts(opts);
	auto ir = pipeline.compileToIR(funcs, modOpts, nullptr, compiler::IROptimizationLevel::Full);

	compiler::ir::CoroSplitPass pass;
	REQUIRE_FALSE(pass.apply(*ir));
	REQUIRE(ir->getCoroutineMetadata().empty());
	REQUIRE(compiler::ir::IRVerifier::verify(*ir).ok());
}

TEST_CASE("CoroSplitPass: zero-suspend coroutine and idempotency", "[coro][ir]") {
	auto ir = traceCoroToIR(&pureZeroSuspendCoro, /*runSplit=*/false, /*runOptPasses=*/true);
	const auto* fnBefore = ir->getFunctionOperation("execute");
	REQUIRE(fnBefore != nullptr);
	REQUIRE(fnBefore->getAttribute("coroutine") == "true");

	compiler::ir::CoroSplitPass pass;
	REQUIRE(pass.apply(*ir));
	REQUIRE(compiler::ir::IRVerifier::verify(*ir).ok());

	// Second application must be a strict no-op (`coroutine == "split"`).
	REQUIRE_FALSE(pass.apply(*ir));
	REQUIRE(compiler::ir::IRVerifier::verify(*ir).ok());

	const auto* fnAfter = ir->getFunctionOperation("execute");
	REQUIRE(fnAfter != nullptr);
	REQUIRE(fnAfter->getAttribute("coroutine") == "split");
	REQUIRE(fnAfter->getOutputArg() == Type::v);
	REQUIRE(fnAfter->getFunctionBasicBlock().getArguments().size() == 1);
	REQUIRE(fnAfter->getFunctionBasicBlock().getArguments()[0]->getStamp() == Type::ptr);
	REQUIRE(countSuspendIntrinsics(*fnAfter, *ir) == 0);

	REQUIRE(ir->getCoroutineMetadata().contains("execute"));
	const auto& meta = ir->getCoroutineMetadata().at("execute");
	REQUIRE(meta.lowering == compiler::CoroutineMetadata::Lowering::IRStateMachine);
	REQUIRE(meta.resultOffset == CoroFrameHeader::kResultOffset);
	REQUIRE(meta.argOffsets.size() == 1);
	REQUIRE((meta.frameSize % 8) == 0);
	REQUIRE(meta.frameSize >= 56);
}

TEST_CASE("CoroSplitPass: single suspend promotes allocas and spills minimal cross-suspend values", "[coro][ir]") {
	auto unsplitIR = traceCoroToIR(&singleAwaitMinimalSpillCoro, /*runSplit=*/false, /*runOptPasses=*/true);
	const auto* unsplitFn = unsplitIR->getFunctionOperation("execute");
	REQUIRE(unsplitFn != nullptr);
	// `async_invoke` allocates an `AllocaOperation` result slot in the unsplit IR.
	REQUIRE_FALSE(unsplitFn->getAllocaSpecs().empty());
	REQUIRE(countSuspendIntrinsics(*unsplitFn, *unsplitIR) >= 2);

	compiler::ir::CoroSplitPass pass;
	REQUIRE(pass.apply(*unsplitIR));
	auto verifyRes = compiler::ir::IRVerifier::verify(*unsplitIR);
	INFO(verifyRes.toString());
	REQUIRE(verifyRes.ok());

	// All stack allocas were promoted into the coroutine frame; zero AllocaOperations remain.
	REQUIRE(unsplitFn->getAllocaSpecs().empty());
	for (const auto* block : unsplitFn->getBasicBlocks()) {
		for (const auto* op : block->getOperations()) {
			REQUIRE(op->getOperationType() != compiler::ir::Operation::OperationType::AllocaOp);
		}
	}
	REQUIRE(countSuspendIntrinsics(*unsplitFn, *unsplitIR) == 0);

	REQUIRE(unsplitIR->getCoroutineMetadata().contains("execute"));
	const auto& meta = unsplitIR->getCoroutineMetadata().at("execute");
	REQUIRE(meta.argOffsets.size() == 2);
	// Header (40B) + i64 result (8B) + 2 i64 args (16B) + 1 i64 async slot (8B) + 1 spilled i64 `liveAcross` (8B) =
	// 80B. Neither `preOnly`, `key`, `constAcross`, `fetched`, nor `postOnly` is spilled into the frame!
	REQUIRE(meta.frameSize == 80);
}

TEST_CASE("CoroSplitPass: diamond conditional co_await preserves post-split SSA dominance", "[coro][ir]") {
	auto ir = traceCoroToIR(&diamondConditionalAwaitCoro);
	auto verifyRes = compiler::ir::IRVerifier::verify(*ir);
	INFO(verifyRes.toString());
	REQUIRE(verifyRes.ok());
}

TEST_CASE("CoroSplitPass: multiple co_awaits in a single merged block", "[coro][ir]") {
	auto ir = traceCoroToIR(&multiAwaitSameBlockCoro);
	auto verifyRes = compiler::ir::IRVerifier::verify(*ir);
	INFO(verifyRes.toString());
	REQUIRE(verifyRes.ok());
	REQUIRE(countSuspendIntrinsics(*ir->getFunctionOperation("execute"), *ir) == 0);
}

TEST_CASE("CoroSplitPass: loop with co_await, break, and continue", "[coro][ir]") {
	auto ir = traceCoroToIR(&loopBreakContinueAwaitCoro);
	auto verifyRes = compiler::ir::IRVerifier::verify(*ir);
	INFO(verifyRes.toString());
	REQUIRE(verifyRes.ok());
}

TEST_CASE("CoroSplitPass: void coroutine lowers cleanly without result slot", "[coro][ir]") {
	auto ir = traceCoroToIR(&voidAwaitCoro);
	auto verifyRes = compiler::ir::IRVerifier::verify(*ir);
	INFO(verifyRes.toString());
	REQUIRE(verifyRes.ok());
	REQUIRE(ir->getCoroutineMetadata().contains("execute"));
	const auto& meta = ir->getCoroutineMetadata().at("execute");
	REQUIRE(meta.argOffsets.size() == 2);
	// For void return, argOffsets[0] starts right at kResultOffset (40)!
	REQUIRE(meta.argOffsets[0] == CoroFrameHeader::kResultOffset);
}

#endif

} // namespace nautilus::testing
