#include "nautilus/config.hpp"

#ifdef ENABLE_TRACING

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <list>
#include <stdexcept>

// The conversion infers the guarantees of the internal functions of a trace and drops the unwind entries of the calls
// that cannot throw (conversion/AttributeInference), here for traced functions rather than for NIR written by hand.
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

TEST_CASE("NoThrowInference end-to-end: the conversion proves which callees cannot throw") {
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

} // namespace nautilus::engine

#endif
