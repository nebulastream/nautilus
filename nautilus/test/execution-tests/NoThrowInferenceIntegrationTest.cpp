#include "nautilus/config.hpp"

#ifdef ENABLE_TRACING

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/ir/operations/CallOperation.hpp"
#include "nautilus/compiler/ir/operations/FunctionOperation.hpp"
#include "nautilus/compiler/ir/passes/IRPassManager.hpp"
#include "nautilus/compiler/ir/passes/NoThrowInferencePass.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/tracing/TraceContext.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/tracing/phases/TraceToIRConversionPhase.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <list>
#include <stdexcept>

// End-to-end coverage for NoThrowInferencePass over IR produced by the real
// tracing pipeline, rather than the hand-built graphs in
// ir-pass-tests/NoThrowInferenceTest.cpp. This is what pins the parts the
// synthetic tests cannot reach: that `FunctionCall::isNautilusCall` actually
// survives tracing into `CallOperation`, and that a call's recorded
// function name really does resolve to the callee's FunctionOperation in the
// same module.
namespace nautilus::engine {

namespace {

val<int32_t> pureAddHelper(val<int32_t> a, val<int32_t> b) {
	return a + b;
}
static auto pureAdd = NautilusFunction {"noThrowPureAdd", pureAddHelper};

val<int32_t> callsPureNautilusFunction(val<int32_t> a, val<int32_t> b) {
	return pureAdd(a, b);
}

void throwingRuntimeFn() {
	throw std::runtime_error("no-throw-inference integration");
}

val<int32_t> throwingHelper(val<int32_t> a) {
	invoke(throwingRuntimeFn);
	return a;
}
static auto throwingNautilusFn = NautilusFunction {"noThrowThrowingHelper", throwingHelper};

val<int32_t> callsThrowingNautilusFunction(val<int32_t> a) {
	return throwingNautilusFn(a);
}

/// Traces @p func through the real pipeline and returns the resulting IR,
/// stopping short of the pass manager so the test controls when (and
/// whether) NoThrowInferencePass runs.
std::shared_ptr<compiler::ir::IRGraph> traceToIR(const std::function<void()>& func, common::Arena& arena) {
	std::list<compiler::CompilableFunction> functionsToTrace;
	functionsToTrace.emplace_back("execute", func);
	auto trace = tracing::TraceContext::Trace(functionsToTrace, engine::Options(), arena);
	return tracing::TraceToIRConversionPhase().apply(std::shared_ptr<tracing::TraceModule>(std::move(trace)));
}

void runPass(compiler::ir::IRGraph& ir) {
	engine::Options opts;
	compiler::ir::IRPassManager mgr(opts);
	mgr.addPass(std::make_unique<compiler::ir::NoThrowInferencePass>());
	mgr.run(ir);
}

struct CallCounts {
	size_t nautilusCalls = 0;
	size_t throwingNautilusCalls = 0;
};

CallCounts countCalls(const compiler::ir::IRGraph& ir) {
	CallCounts counts;
	for (const auto* fn : ir.getFunctionOperations()) {
		if (fn == nullptr) {
			continue;
		}
		for (const auto* block : fn->getBasicBlocks()) {
			for (const auto* op : block->getOperations()) {
				const auto* proxy = compiler::ir::dyn_cast<compiler::ir::CallOperation>(op);
				if (proxy == nullptr || !proxy->isNautilusFunctionCall()) {
					continue;
				}
				++counts.nautilusCalls;
				if (proxy->requiresExceptionHandling() || !proxy->getFunctionAttributes().noUnwind) {
					++counts.throwingNautilusCalls;
				}
			}
		}
	}
	return counts;
}

struct NirCallCounts {
	size_t internalCalls = 0;
	size_t mayUnwind = 0;
};

/// The calls of internal functions in @p module, and how many of them have an unwind entry.
NirCallCounts countInternalCalls(const nir::Module& module) {
	NirCallCounts counts;
	for (const auto& inst : module.insts) {
		if (inst.op != static_cast<uint16_t>(nir::Op::Call) ||
		    module.callees[inst.a].kind != static_cast<uint8_t>(nir::CalleeKind::Internal)) {
			continue;
		}
		++counts.internalCalls;
		const auto argumentCount = module.extra[inst.c];
		if (module.extra[inst.c + 1 + argumentCount] != nir::NO_UNWIND) {
			++counts.mayUnwind;
		}
	}
	return counts;
}

/// The guarantees of the function @p name of @p module.
uint32_t guaranteesOf(const nir::Module& module, std::string_view name) {
	for (const auto& function : module.functions) {
		if (module.name(function.nameId) == name) {
			return function.attrs;
		}
	}
	FAIL("no function " << name);
	return 0;
}

} // namespace

// The default pipeline has no pass for this: the conversion infers the guarantees of the internal functions of the
// trace and drops the unwind entries of the calls that cannot throw (conversion/AttributeInference).
TEST_CASE("NoThrowInference end-to-end: the conversion of the default pipeline proves the same") {
	const auto convertTrace = [](const std::function<void()>& func, NirCallCounts& traced) {
		common::Arena arena;
		std::list<compiler::CompilableFunction> functions;
		functions.emplace_back("execute", func);
		const auto trace = tracing::nirtrace::NirTracer::Trace(functions, engine::Options(), arena);
		REQUIRE(nir::verify(trace.module).empty());
		traced = countInternalCalls(trace.module);
		auto ssa = conversion::convert(trace.module);
		REQUIRE(nir::verify(ssa).empty());
		return ssa;
	};
	NirCallCounts traced;
	SECTION("a pure callee cannot throw") {
		const auto ssa = convertTrace(details::createFunctionWrapper(callsPureNautilusFunction), traced);
		INFO(nir::print(ssa));
		// the trace is pessimistic, without which this would prove nothing
		REQUIRE(traced.internalCalls == 1);
		REQUIRE(traced.mayUnwind == 1);
		CHECK((guaranteesOf(ssa, "noThrowPureAdd") & nir::AttrNoUnwind) != 0);
		const auto converted = countInternalCalls(ssa);
		CHECK(converted.internalCalls == 1);
		CHECK(converted.mayUnwind == 0);
	}
	SECTION("a callee that reaches a throwing call may") {
		const auto ssa = convertTrace(details::createFunctionWrapper(callsThrowingNautilusFunction), traced);
		INFO(nir::print(ssa));
		REQUIRE(traced.mayUnwind == 1);
		CHECK((guaranteesOf(ssa, "noThrowThrowingHelper") & nir::AttrNoUnwind) == 0);
		const auto converted = countInternalCalls(ssa);
		CHECK(converted.internalCalls == 1);
		CHECK(converted.mayUnwind == 1);
	}
}

TEST_CASE("NoThrowInference end-to-end: isNautilusCall survives tracing into the IR") {
	common::Arena arena;
	auto ir = traceToIR(details::createFunctionWrapper(callsPureNautilusFunction), arena);

	// The marker must reach the IR at all -- if this regresses, the pass
	// silently becomes a no-op rather than failing loudly.
	const auto before = countCalls(*ir);
	REQUIRE(before.nautilusCalls > 0);
}

TEST_CASE("NoThrowInference end-to-end: a pure Nautilus callee is proven noThrow") {
	common::Arena arena;
	auto ir = traceToIR(details::createFunctionWrapper(callsPureNautilusFunction), arena);

	// Precondition: the trace-time heuristic is pessimistic here, so the
	// call starts out needing exception handling. Without this the test
	// could pass vacuously.
	const auto before = countCalls(*ir);
	REQUIRE(before.nautilusCalls > 0);
	REQUIRE(before.throwingNautilusCalls > 0);

	runPass(*ir);

	const auto after = countCalls(*ir);
	REQUIRE(after.nautilusCalls == before.nautilusCalls);
	REQUIRE(after.throwingNautilusCalls == 0);
}

TEST_CASE("NoThrowInference end-to-end: a Nautilus callee that throws keeps exception handling") {
	common::Arena arena;
	auto ir = traceToIR(details::createFunctionWrapper(callsThrowingNautilusFunction), arena);

	const auto before = countCalls(*ir);
	REQUIRE(before.nautilusCalls > 0);
	REQUIRE(before.throwingNautilusCalls > 0);

	runPass(*ir);

	// The callee reaches a genuinely throwing invoke(), so the call into it
	// must survive the pass untouched.
	const auto after = countCalls(*ir);
	REQUIRE(after.throwingNautilusCalls == before.throwingNautilusCalls);
}

TEST_CASE("NoThrowInference end-to-end: the pass is idempotent") {
	common::Arena arena;
	auto ir = traceToIR(details::createFunctionWrapper(callsPureNautilusFunction), arena);

	runPass(*ir);
	const auto afterFirst = countCalls(*ir);
	runPass(*ir);
	const auto afterSecond = countCalls(*ir);

	REQUIRE(afterSecond.nautilusCalls == afterFirst.nautilusCalls);
	REQUIRE(afterSecond.throwingNautilusCalls == afterFirst.throwingNautilusCalls);
}

} // namespace nautilus::engine

#endif
