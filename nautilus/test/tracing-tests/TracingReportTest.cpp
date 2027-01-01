#include "ControlFlowFunctions.hpp"
#include "ExpressionFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "NirTestUtil.hpp"
#include "PointerFunctions.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/region.hpp"
#include "nautilus/tracing/CopyAttribution.hpp"
#include "nautilus/tracing/SourceLocations.hpp"
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>

// What the tracer reports besides the trace: where values were copied, the statistics
// (docs/plans/nautilus-0.4/10-observability.md §3, M2.0), and the effect of its options.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {
val<int32_t> copyTwice(val<int32_t> x) {
	val<int32_t> a = x;
	val<int32_t> b = a;
	b = b + 1;
	return a + b;
}
} // namespace

// dump.copySites records the tag of every copy, and formatCopySites groups them by call site.
TEST_CASE("Copy sites are attributed") {
	auto traceCopySites = [](const engine::Options& options) {
		common::Arena arena;
		const auto traced = traceFunction(details::createFunctionWrapper(copyTwice), arena, options);
		tracing::SourceLocationResolver resolver;
		return std::make_pair(traced.copySites.size(), tracing::formatCopySites(traced.copySites, resolver));
	};

	auto [unrecorded, emptyReport] = traceCopySites(engine::Options());
	CHECK(unrecorded == 0);
	CHECK(emptyReport.starts_with("0 copies traced"));

	engine::Options options;
	options.setOption("dump.copySites", true);
	auto [recorded, report] = traceCopySites(options);
	// `a = x` and `b = a`; `b = b + 1` is an assignment, not a copy.
	CHECK(recorded == 2);
	CHECK(report.starts_with("2 copies traced"));
	CHECK(report.find("by call chain") != std::string::npos);
	CHECK(report.find("by the first frame outside nautilus") != std::string::npos);
}

// The tags of the copies belong to the recorder of their function or region, which may be gone when the session ends.
TEST_CASE("Copy sites are attributed in regions and in every function") {
	const auto copyInRegion = [](val<int32_t> x) {
		val<int32_t> result = x;
		region("copies", [&]() {
			val<int32_t> a = result;
			result = a + 1;
		});
		return result;
	};
	std::list<compiler::CompilableFunction> functionsToTrace;
	functionsToTrace.emplace_back("first", details::createFunctionWrapper(+copyInRegion));
	functionsToTrace.emplace_back("second", details::createFunctionWrapper(copyTwice));
	engine::Options options;
	options.setOption("dump.copySites", true);
	common::Arena arena;
	const auto traced = tracing::nirtrace::NirTracer::Trace(functionsToTrace, options, arena);
	CHECK(traced.copySites.size() == 4);
	for (const auto& stack : traced.copySites) {
		CHECK_FALSE(stack.empty());
	}
}

namespace {

uint32_t loopLine = 0, regionLine = 0, armLine = 0;

/// One operation per line that the test looks for: in a loop, in a region and under a condition.
val<int32_t> knownLinesNative(val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		loopLine = __LINE__ + 1;
		sum = sum * 3;
	}
	region([&]() {
		regionLine = __LINE__ + 1;
		sum = sum - n;
	});
	if (sum > 7) {
		armLine = __LINE__ + 1;
		sum = sum ^ 5;
	}
	return sum;
}

/// The same with the explicit constructs, whose operations are recorded without snapshots.
val<int32_t> knownLinesExplicit(val<int32_t> n) {
	val<int32_t> sum = 0;
	For(val<int32_t>(0), n, [&](val<int32_t>) {
		loopLine = __LINE__ + 1;
		sum = sum * 3;
	});
	region([&]() {
		regionLine = __LINE__ + 1;
		sum = sum - n;
	});
	If(sum > 7, [&]() {
		armLine = __LINE__ + 1;
		sum = sum ^ 5;
	});
	return sum;
}

/// Whether this build can read the line of a return address: it needs ENABLE_STACKTRACE and a DWARF reader.
__attribute__((noinline)) bool hasLineTables() {
	tracing::SourceLocationResolver resolver;
	return resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0;
}

} // namespace

// tracing.sourceLocations gives every operation the line of C++ it comes from, and the conversion to SSA keeps it.
TEST_CASE("Operations have source locations") {
	const auto wrapper = details::createFunctionWrapper(GENERATE(knownLinesNative, knownLinesExplicit));
	common::Arena arena;
	const auto plain = traceFunction(wrapper, arena);
	CHECK(plain.sourceStacks.empty());
	CHECK(plain.module.debugInstLocations.empty());

	engine::Options options;
	options.setOption("tracing.sourceLocations", true);
	auto traced = traceFunction(wrapper, arena, options);
	CHECK_FALSE(traced.sourceStacks.empty());
	tracing::resolveSourceLocations(traced.module, traced.sourceStacks);
	CHECK(nir::verify(traced.module).empty());

	// comments only: the module is the same
	const auto ssa = conversion::convert(traced.module);
	CHECK(nir::verify(ssa).empty());
	CHECK(nir::print(traced.module) == nir::print(plain.module));
	CHECK(nir::print(ssa) == nir::print(conversion::convert(plain.module)));

	const auto text = nir::printAnnotated(ssa);
	INFO(text);
	const auto lineOf = [&](const std::string& operation) {
		const auto at = text.find(operation);
		REQUIRE(at != std::string::npos);
		return text.substr(at, text.find('\n', at) - at);
	};
	if (!hasLineTables()) {
		CHECK(text == nir::print(ssa));
		return;
	}
	CHECK(lineOf(" = mul ").ends_with("  ; TracingReportTest.cpp:" + std::to_string(loopLine)));
	CHECK(lineOf(" = sub ").ends_with("  ; TracingReportTest.cpp:" + std::to_string(regionLine)));
	CHECK(lineOf(" = bxor ").ends_with("  ; TracingReportTest.cpp:" + std::to_string(armLine)));
}

// engine.foldStaticConstants=false traces offsets and literals the way they were traced before they were folded: the
// recorded NIR has the arithmetic or not, the converted NIR never does.
TEST_CASE("Static constant folding can be disabled") {
	const auto countOf = [](const nir::Module& module, nir::Op op) {
		return std::count_if(module.insts.begin(), module.insts.end(),
		                     [&](const nir::Inst& inst) { return inst.op == static_cast<uint16_t>(op); });
	};
	const auto check = [&](const std::function<void()>& func, nir::Op op, long whenFolded = 0) {
		engine::Options unfoldedOptions;
		unfoldedOptions.setOption("engine.foldStaticConstants", false);
		common::Arena foldedArena, unfoldedArena;
		const auto folded = traceToNir(func, foldedArena);
		const auto unfolded = traceToNir(func, unfoldedArena, unfoldedOptions);
		INFO("folded:\n" << nir::print(folded) << "\nunfolded:\n" << nir::print(unfolded));
		CHECK(countOf(folded, op) == whenFolded);
		CHECK(countOf(unfolded, op) > whenFolded);
		CHECK(nir::print(conversion::convert(folded)) == nir::print(conversion::convert(unfolded)));
	};
	check(details::createFunctionWrapper(pointerAddConst), nir::Op::Mul);
	check(details::createFunctionWrapper(bytePointerIndexSizeT), nir::Op::Mul);
	check(details::createFunctionWrapper(addInt64AndLiteral), nir::Op::Cast);
	check(details::createFunctionWrapper(addInt64AndStaticVal), nir::Op::Cast);
	// the integers of NIR have no sign, so the cast of the constant to uint32_t is a copy
	check(details::createFunctionWrapper(compareUInt32AndStaticVal), nir::Op::Var);
}

namespace {

val<int32_t*> pointerPlusZero(val<int32_t*> p) {
	return p + 0;
}

/// The statistics of tracing @p function.
tracing::TracingStatistics statisticsOf(std::function<void()> function) {
	common::Arena arena;
	return traceFunction(std::move(function), arena).statistics;
}

} // namespace

TEST_CASE("Tracing statistics: straight-line code is one pass", "[tracing][statistics]") {
	auto stats = statisticsOf(details::createFunctionWrapper(int8AddExpression));
	CHECK(stats.iterations == 1);
	CHECK(stats.scopes == 1);
	CHECK(stats.maxScopeIterations == 1);
	CHECK(stats.replayedOperations == 0);
	CHECK(stats.pausedOperations == 0);
	CHECK(stats.snapshots > 0);
	CHECK(stats.operations > 0);
	CHECK(stats.rerunMs == 0);
	CHECK(stats.firstRunMs > 0);
}

TEST_CASE("Tracing statistics: independent branches are replayed", "[tracing][statistics]") {
	auto stats = statisticsOf(details::createFunctionWrapper(chainedIf10));
	// The tracer goes on after a merge, so its second pass takes the other side of all ten ifs.
	CHECK(stats.iterations == 2);
	CHECK(stats.maxScopeIterations == 2);
	CHECK(stats.replayedOperations > 0);
	CHECK(stats.rerunMs > 0);
	// the split covers the re-run time and no more
	CHECK(stats.rerunFollowMs + stats.rerunRecordMs + stats.rerunPausedMs <= stats.rerunMs * 1.001 + 1e-6);
	CHECK(stats.rerunFollowMs > 0);
}

TEST_CASE("Tracing statistics: copies by kind", "[tracing][statistics]") {
	auto assignments = statisticsOf(details::createFunctionWrapper(assignAdd));
	CHECK(assignments.copiesAssign > 0);
	auto pointers = statisticsOf(details::createFunctionWrapper(pointerPlusZero));
	CHECK(pointers.copiesExplicit == 1);
	CHECK(pointers.copiesConstruct == 0);
	CHECK(pointers.copies() == pointers.copiesExplicit + pointers.copiesConstruct);
}

namespace {
struct Pair {
	int32_t a;
	int64_t b;
};
val<int64_t> constructStruct(val<int64_t> x) {
	val<Pair> pair;
	pair.set(&Pair::b, x);
	return pair.get(&Pair::b);
}
} // namespace

// With every compiler: the reference traces, which would show a copy, are compared in builds with Clang only.
TEST_CASE("Tracing statistics: constructing a struct records no copy", "[tracing][statistics]") {
	auto stats = statisticsOf(details::createFunctionWrapper(constructStruct));
	CHECK(stats.copiesConstruct == 0);
}

} // namespace nautilus::engine
