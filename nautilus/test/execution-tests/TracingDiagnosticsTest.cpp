// The tracing diagnostics of M2.4 (docs/diagnostics.md): every code has a test that triggers it.

#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/tracing/TracingDiagnostics.hpp"
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>

namespace nautilus::engine {

#ifdef ENABLE_TRACING

TEST_CASE("Diagnostics: the text and the JSON form", "[diagnostics]") {
	tracing::TracingDiagnostic d {
	    "NAUT-T001", "constant loop", "the loop \"x\" is constant", "use static_val", "Query.cpp", 42, "f"};
	CHECK(d.toText() == "NAUT-T001 constant loop at Query.cpp:42: the loop \"x\" is constant; use static_val");
	CHECK(d.toJson() ==
	      "{\"code\":\"NAUT-T001\",\"title\":\"constant loop\",\"message\":\"the loop \\\"x\\\" is "
	      "constant\",\"hint\":\"use static_val\",\"file\":\"Query.cpp\",\"line\":42,\"function\":\"f\"}");
	tracing::TracingDiagnostic unlocated {"NAUT-T002", "path explosion", "m", "", {}, 0, {}};
	CHECK(unlocated.toText() == "NAUT-T002 path explosion at <unknown location>: m");
}

namespace {

[[maybe_unused]] std::string nirBackend() {
	const auto backends = testing::availableBackends({"tbc", "asmjit", "cpp", "mlir"});
	return backends.empty() ? std::string() : backends.front();
}

// a bound the compiler cannot see through, so that it does not unroll the loop into distinct call sites
int constantLoopCount = 64;
int constantLoopLine = 0;

[[maybe_unused]] val<int64_t> constantLoop(val<int64_t> x) {
	val<int64_t> r = x;
#pragma GCC unroll 1
	for (int i = 0; i < constantLoopCount; i++) {
		// a plain C++ loop that repeats an operation whose result dies at once: the call stack and the alive values are
		// the same on every pass, so the tracer takes the repetition for a loop
		constantLoopLine = __LINE__ + 1;
		val<int64_t> unused = r + 1;
	}
	return r;
}

std::vector<val<int64_t>> escapedStorage;

[[maybe_unused]] val<int64_t> escapingValueKept(val<int64_t> x) {
	region([&] { escapedStorage.push_back(x + 1); });
	return x;
}

[[maybe_unused]] val<int64_t> breakOutsideLoop(val<int64_t> x) {
	If(x > 0, [&] { Break(); });
	return x;
}

[[maybe_unused]] val<int64_t> breakThroughRegion(val<int64_t> n) {
	val<int64_t> i = 0;
	While([&] { return i < n; },
	      [&] {
		      region([&] { Break(); });
		      i = i + 1;
	      });
	return i;
}

template <int N>
[[maybe_unused]] val<int64_t> manyBranches(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < N; i++) {
		if (x > i) {
			r = r + 1;
		}
	}
	return r;
}

/// Every pass ends in the `return` of its branch, so the next one starts from the beginning.
template <int N>
[[maybe_unused]] val<int64_t> manyReturns(val<int64_t> x) {
	for (static_val<int> i = 0; i < N; i++) {
		if (x == i) {
			return x;
		}
	}
	return -x;
}

template <typename F>
std::string compileError(F function, const std::function<void(Options&)>& tweak = {}) {
	auto engine = testing::makeEngine(nirBackend(), tweak);
	try {
		auto compiled = engine.registerFunction(function);
		compiled(1);
	} catch (const std::exception& e) {
		return e.what();
	}
	return {};
}

} // namespace

TEST_CASE("Diagnostics: NAUT-T001 constant loop", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto message = compileError(constantLoop);
	INFO(message);
	CHECK(message.find("NAUT-T001 constant loop at ") == 0);
	CHECK(message.find(".cpp:") != std::string::npos);
	CHECK(message.find("static_val") != std::string::npos);
	tracing::SourceLocationResolver resolver;
	if (resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0) {
		// the line of the operation, not one of the frames that called the function
		CHECK(message.find("TracingDiagnosticsTest.cpp:" + std::to_string(constantLoopLine) + ":") !=
		      std::string::npos);
	}
}

TEST_CASE("Diagnostics: NAUT-T001 for a loop without an exit in the arm of an If", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	// the arm is recorded without tags, so nothing sees that the loop repeats until the recording is very long
	const auto message = compileError(+[](val<int32_t> x) {
		val<int32_t> r = 0;
		If(x > 3, [&] {
			while (true) {
				r = r + 1;
			}
		});
		return r;
	});
	INFO(message);
	CHECK(message.find("NAUT-T001 constant loop at ") == 0);
}

TEST_CASE("Diagnostics: NAUT-T002 path explosion and NAUT-T003 replay share", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	auto engine = testing::makeEngine(nirBackend(), [](Options& options) {
		options.setOption("tracing.diagnostics.maxPasses", 10);
		options.setOption("tracing.diagnostics.replayedOperations", 50);
	});
	auto compiled = engine.registerFunction(manyReturns<200>);
	REQUIRE(compiled(5) == 5);
	auto stats = compiled.getStatistics();
	REQUIRE(stats != nullptr);
	const auto* count = stats->find("diagnostics.count");
	REQUIRE(count != nullptr);
	CHECK(std::get<int64_t>(*count) >= 1);
	std::string codes;
	for (int64_t i = 0; i < std::get<int64_t>(*count); ++i) {
		codes += std::get<std::string>(*stats->find("diagnostics." + std::to_string(i) + ".code")) + " ";
	}
	INFO(codes);
	CHECK(codes.find("NAUT-T002") != std::string::npos);
	// 200 branches that return are one first run and 200 re-runs, which take over 90% of the tracing time. The share is
	// of wall-clock time: with a few branches, one preemption or page fault in the first run brings it below the half.
	CHECK(codes.find("NAUT-T003") != std::string::npos);
	const auto* message = stats->find("diagnostics.0.message");
	REQUIRE(message != nullptr);
	CHECK(std::get<std::string>(*message).find("passes") != std::string::npos);
}

TEST_CASE("Diagnostics: no warning below the thresholds", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	auto engine = testing::makeEngine(nirBackend());
	auto compiled = engine.registerFunction(manyBranches<40>);
	REQUIRE(compiled(5) == 5);
	auto stats = compiled.getStatistics();
	REQUIRE(stats != nullptr);
	CHECK(std::get<int64_t>(*stats->find("diagnostics.count")) == 0);
}

namespace {
std::string codesOf(const compiler::CompilationStatistics& stats) {
	std::string codes;
	const auto count = std::get<int64_t>(*stats.find("diagnostics.count"));
	for (int64_t i = 0; i < count; ++i) {
		codes += std::get<std::string>(*stats.find("diagnostics." + std::to_string(i) + ".code")) + " ";
	}
	return codes;
}
} // namespace

// The thresholds are compared as unsigned numbers: 0 is reached by every function, and a negative one by none.
TEST_CASE("Diagnostics: the thresholds at their limits", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	SECTION("0 passes: a function without a branch is a path explosion") {
		auto engine = testing::makeEngine(
		    nirBackend(), [](Options& options) { options.setOption("tracing.diagnostics.maxPasses", 0); });
		auto compiled = engine.registerFunction(manyBranches<0>);
		REQUIRE(compiled(5) == 0);
		CHECK(codesOf(*compiled.getStatistics()).find("NAUT-T002") != std::string::npos);
	}
	SECTION("the number of passes itself is reached, one less is not") {
		// manyReturns<N> takes N + 1 passes
		for (const int threshold : {9, 10, 11, 12}) {
			CAPTURE(threshold);
			auto engine = testing::makeEngine(nirBackend(), [&](Options& options) {
				options.setOption("tracing.diagnostics.maxPasses", threshold);
				options.setOption("tracing.diagnostics.replayedOperations", -1);
			});
			auto compiled = engine.registerFunction(manyReturns<10>);
			REQUIRE(compiled(3) == 3);
			const auto passes = std::get<int64_t>(*compiled.getStatistics()->find("tracing.maxScopeIterations"));
			const bool raised = codesOf(*compiled.getStatistics()).find("NAUT-T002") != std::string::npos;
			CHECK(raised == (passes >= threshold));
		}
	}
	SECTION("negative thresholds turn both warnings off") {
		auto engine = testing::makeEngine(nirBackend(), [](Options& options) {
			options.setOption("tracing.diagnostics.maxPasses", -1);
			options.setOption("tracing.diagnostics.replayedOperations", std::numeric_limits<int>::min());
		});
		auto compiled = engine.registerFunction(manyReturns<300>); // beyond both defaults
		REQUIRE(compiled(299) == 299);
		CHECK(codesOf(*compiled.getStatistics()).empty());
	}
	SECTION("the largest thresholds") {
		auto engine = testing::makeEngine(nirBackend(), [](Options& options) {
			options.setOption("tracing.diagnostics.maxPasses", std::numeric_limits<int>::max());
			options.setOption("tracing.diagnostics.replayedOperations", std::numeric_limits<int>::max());
		});
		auto compiled = engine.registerFunction(manyReturns<300>);
		REQUIRE(compiled(-4) == 4);
		CHECK(codesOf(*compiled.getStatistics()).empty());
	}
}

namespace {

/// A host exception that the traced code throws on the path where x > 5, which a pass of the tracer takes.
[[maybe_unused]] val<int64_t> throwsOnOnePath(val<int64_t> x) {
	val<int64_t> result = x + 1;
	if (x > 5) {
		throw std::runtime_error("thrown by the traced function");
	}
	return result;
}

[[maybe_unused]] val<int64_t> throwsInsideConstructs(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&] {
		While([&] { return sum < x; },
		      [&] {
			      If(sum > 3, [&] { throw std::logic_error("thrown inside a region, a loop and an arm"); });
			      sum = sum + 1;
		      });
	});
	return sum;
}

[[maybe_unused]] val<int64_t> addsOne(val<int64_t> x) {
	return x + 1;
}

/// A helper that is not traced as a function of its own calls itself: every level is a frame of the call stack that
/// identifies an operation.
[[gnu::noinline, maybe_unused]] val<int64_t> nested(val<int64_t> x, int depth) {
	if (depth == 0) {
		return x + 1;
	}
	val<int64_t> inner = nested(x, depth - 1);
	return inner + 1; // not a tail call
}
template <int Depth>
[[maybe_unused]] val<int64_t> nestedCalls(val<int64_t> x) {
	return nested(x, Depth);
}

} // namespace

namespace {
int regionBranchLine = 0;

val<int64_t> branchInRegion(val<int64_t> x) {
	val<int64_t> r = 0;
	region([&] {
		regionBranchLine = __LINE__ + 1;
		if (x > 3) {
			r = r + 1;
		}
	});
	return r;
}

val<int64_t> noBranchInRegion(val<int64_t> x) {
	val<int64_t> r = 0;
	region([&] { r = x + 1; });
	return r;
}
} // namespace

// Regression: the tracer of a region is used again for the next one, also in the next compilation, and kept the tag of
// its last branch. Without a branch of its own, a region was then reported at a tag in memory that was gone.
TEST_CASE("Diagnostics: a region without branches is not reported at the branch of another", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto placeOf = [](auto function) {
		auto engine = testing::makeEngine(
		    nirBackend(), [](Options& options) { options.setOption("tracing.diagnostics.maxPasses", 1); });
		auto compiled = engine.registerFunction(function);
		CHECK(compiled(5) != 0);
		const auto stats = compiled.getStatistics();
		REQUIRE(stats != nullptr);
		REQUIRE(codesOf(*stats).find("NAUT-T002") != std::string::npos);
		return std::get<std::string>(*stats->find("diagnostics.0.location"));
	};
	const auto expected = placeOf(noBranchInRegion);
	const auto branch = placeOf(branchInRegion);
	CAPTURE(expected, branch, regionBranchLine);
	CHECK(placeOf(noBranchInRegion) == expected);
}

// The exception is the application's: it leaves registerFunction as it is, and the scopes of the tracer that it passed
// are closed, so the engine and the thread trace the next function.
TEST_CASE("Diagnostics: a host exception of the traced function leaves the engine usable", "[diagnostics]") {
	for (const auto& backend : testing::availableBackends({"tbc", "asmjit", "cpp", "mlir"})) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			REQUIRE_THROWS_AS(engine.registerFunction(throwsOnOnePath), std::runtime_error);
			REQUIRE_THROWS_WITH(engine.registerFunction(throwsOnOnePath), "thrown by the traced function");
			REQUIRE_THROWS_AS(engine.registerFunction(throwsInsideConstructs), std::logic_error);
			auto compiled = engine.registerFunction(addsOne);
			CHECK(compiled(41) == 42);
			// constructs after the ones that were left by the exception
			auto loop = engine.registerFunction(manyBranches<8>);
			CHECK(loop(3) == 3);
			// a module that fails keeps the engine usable too
			auto module = engine.createModule();
			module.registerFunction("good", addsOne);
			module.registerFunction("bad", throwsOnOnePath);
			REQUIRE_THROWS_AS(module.compile(), std::runtime_error);
			CHECK(engine.registerFunction(addsOne)(1) == 2);
		}
	}
}

// An operation is identified by the return addresses of the frames between it and the traced function, of which the
// tracer reads a bounded number.
TEST_CASE("Diagnostics: the depth of native calls between the function and an operation", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	auto engine = testing::makeEngine(nirBackend());
	auto shallow = engine.registerFunction(nestedCalls<100>);
	CHECK(shallow(1) == 102);
	// far beyond the bound: an error that says so, not a wrong trace
	try {
		auto deep = engine.registerFunction(nestedCalls<2000>);
		// a compiler that turned the recursion into a loop leaves one frame
		CHECK(deep(1) == 2002);
	} catch (const std::exception& e) {
		CHECK_THAT(e.what(), Catch::Matchers::ContainsSubstring("Stack is too deep"));
	}
	CHECK(engine.registerFunction(addsOne)(1) == 2);
}

TEST_CASE("Diagnostics: NAUT-T004 a value escaping a region", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto message = compileError(escapingValueKept);
	INFO(message);
	CHECK(message.find("NAUT-T004 ") == 0);
	CHECK(message.find("TracingDiagnosticsTest.cpp:") != std::string::npos); // the region() call
	escapedStorage.clear();
}

TEST_CASE("Diagnostics: NAUT-T005 an exit that does not fit", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	SECTION("Break outside a loop") {
		const auto message = compileError(breakOutsideLoop);
		INFO(message);
		CHECK(message.find("NAUT-T005 ") == 0);
	}
	SECTION("Break through a region") {
		const auto message = compileError(breakThroughRegion);
		INFO(message);
		CHECK(message.find("NAUT-T005 ") == 0);
		CHECK(message.find("region()") != std::string::npos);
	}
}

namespace {

int implicitBranchLine = 0;

[[maybe_unused]] val<int64_t> implicitIf(val<int64_t> x) {
	val<int64_t> r = x;
	implicitBranchLine = __LINE__ + 1;
	if (x > 0) {
		r = r + 1;
	}
	return r;
}

[[maybe_unused]] val<int64_t> implicitLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + i;
	}
	return sum;
}

[[maybe_unused]] val<int64_t> implicitConditional(val<int64_t> x) {
	val<int64_t> r = x > 0 ? x : val<int64_t>(0);
	return r;
}

[[maybe_unused]] val<int64_t> implicitIfInRegion(val<int64_t> x) {
	val<int64_t> r = 0;
	region([&] {
		if (x > 5) {
			r = 1;
		}
	});
	return r;
}

[[maybe_unused]] val<int64_t> implicitIfInCallee(val<int64_t> x) {
	static auto callee = NautilusFunction {"implicitCallee", implicitIf};
	return callee(x) + 1;
}

/// A loop without a condition: no val is converted to bool, but the trace would have a loop, or never end.
[[maybe_unused]] val<int64_t> implicitEndlessLoop(val<int64_t> x) {
#pragma GCC unroll 1
	while (true) {
		If(x > 10, [&] { Return(x); });
		x = x + 1;
	}
	return x; // never reached; with the pragma, GCC takes the loop for one that ends
}

/// The same with neither a branch nor a construct in the loop: nothing but the operations repeats.
[[maybe_unused]] val<int64_t> endlessOperations(val<int64_t> x) {
#pragma GCC unroll 1
	while (true) {
		x = x + 1;
	}
	return x; // never reached; with the pragma, GCC takes the loop for one that ends
}

[[maybe_unused]] val<int64_t> endlessOperationsInArm(val<int64_t> x) {
	If(x > 10, [&] { x = endlessOperations(x); });
	return x;
}

/// The exit leaves the loop of the construct, and the native one around it only for the tracer.
[[maybe_unused]] val<int64_t> implicitLoopInBody(val<int64_t> n) {
	val<int64_t> i = 0;
	For(val<int64_t>(0), val<int64_t>(3), [&](val<int64_t>) {
		while (true) {
			i = i + 1;
			If(i > n, [&] { Break(); });
		}
	});
	return i;
}

/// The same construct several times, without a static_val that tells the iterations apart.
[[maybe_unused]] val<int64_t> implicitHostLoop(val<int64_t> x) {
	val<int64_t> r = 0;
#pragma GCC unroll 1
	for (int i = 0; i < constantLoopCount; i++) {
		If(x > i, [&] { r = r + 1; });
	}
	return r;
}

/// `&&` of two vals is an operation, not a native branch.
[[maybe_unused]] val<int64_t> logicalAnd(val<int64_t> x) {
	val<int64_t> r = 0;
	If(x > 0 && x < 10, [&] { r = 1; });
	return r;
}

/// The load must not happen for a null pointer.
[[maybe_unused]] val<int64_t> guardedLoad(val<int64_t*> p) {
	val<int64_t> r = 0;
	If(p != nullptr && *p > 3, [&] { r = 1; });
	return r;
}

/// Everything the option allows: the explicit constructs, `select`, a loop that a static_val unrolls, a region.
[[maybe_unused]] val<int64_t> explicitOnly(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		If(i == 2, [&] { Continue(); });
		If(i > 3, [&] { Break(); });
		sum = sum + i;
	});
	for (static_val<int> k = 0; k < 3; ++k) {
		If(n > k, [&] { sum = sum + 10; });
	}
	region([&] { sum = sum + select(n > 0, 100, 200); });
	If(n > 50, [&] { Return(val<int64_t>(-1)); });
	return sum;
}

// ---- native and explicit control flow in one function ----

int constructLine = 0;
int nativeLine = 0;

[[maybe_unused]] val<int64_t> nativeIfInArm(val<int64_t> x) {
	val<int64_t> r = 0;
	constructLine = __LINE__ + 1;
	If(x > 0, [&] {
		nativeLine = __LINE__ + 1;
		if (x > 5) {
			r = 1;
		}
	});
	return r;
}

[[maybe_unused]] val<int64_t> nativeIfAfterConstruct(val<int64_t> x) {
	val<int64_t> r = 0;
	constructLine = __LINE__ + 1;
	If(x > 0, [&] { r = 1; });
	nativeLine = __LINE__ + 1;
	if (x > 5) {
		r = r + 1;
	}
	return r;
}

[[maybe_unused]] val<int64_t> nativeLoopInBody(val<int64_t> n) {
	val<int64_t> sum = 0;
	constructLine = __LINE__ + 1;
	For(val<int64_t>(0), n, [&](val<int64_t> i) {
		nativeLine = __LINE__ + 1;
		for (val<int64_t> j = 0; j < i; j = j + 1) {
			sum = sum + 1;
		}
	});
	return sum;
}

[[maybe_unused]] val<int64_t> nativeIfInRegionAfterConstruct(val<int64_t> x) {
	val<int64_t> r = 0;
	constructLine = __LINE__ + 1;
	If(x > 0, [&] { r = 1; });
	region([&] {
		nativeLine = __LINE__ + 1;
		if (x > 5) {
			r = r + 1;
		}
	});
	return r;
}

[[maybe_unused]] val<int64_t> constructAfterNativeIf(val<int64_t> x) {
	val<int64_t> r = 0;
	nativeLine = __LINE__ + 1;
	if (x > 5) {
		r = 1;
	}
	constructLine = __LINE__ + 1;
	If(x > 0, [&] { r = r + 1; });
	return r;
}

[[maybe_unused]] val<int64_t> constructInNativeLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	nativeLine = __LINE__ + 1;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		constructLine = __LINE__ + 1;
		While([&] { return sum < i; }, [&] { sum = sum + 1; });
	}
	return sum;
}

[[maybe_unused]] val<int64_t> returnInNativeIf(val<int64_t> x) {
	nativeLine = __LINE__ + 1;
	if (x < 0) {
		constructLine = __LINE__ + 1;
		Return(val<int64_t>(-1));
	}
	return x;
}

[[maybe_unused]] val<int64_t> constructInRegionAfterNativeIf(val<int64_t> x) {
	val<int64_t> r = 0;
	nativeLine = __LINE__ + 1;
	if (x > 5) {
		r = 1;
	}
	region([&] {
		constructLine = __LINE__ + 1;
		If(x > 0, [&] { r = r + 1; });
	});
	return r;
}

/// An operator that skips its right operand branches in the trace, and decides nothing: the native `if` does.
[[maybe_unused]] val<int64_t> constructAfterSkippedOperand(val<int64_t> x) {
	val<int64_t> r = 0;
	val<bool> guarded = x != 0 && 100 / x > 3;
	nativeLine = __LINE__ + 1;
	if (guarded) {
		r = 1;
	}
	constructLine = __LINE__ + 1;
	If(x > 0, [&] { r = r + 1; });
	return r;
}

/// A loop that no branch and no construct is part of, in a function that has neither.
[[maybe_unused]] val<int64_t> hostLoopAroundRegion(val<int64_t> x) {
	val<int64_t> r = 0;
#pragma GCC unroll 1
	for (int i = 0; i < constantLoopCount; i++) {
		region([&] { r = r + x; });
	}
	return r;
}

[[maybe_unused]] val<int64_t> explicitCallee(val<int64_t> x) {
	val<int64_t> r = 1;
	If(x > 5, [&] { r = 2; });
	return r;
}

[[maybe_unused]] val<int64_t> nativeCallsExplicit(val<int64_t> x) {
	static auto callee = NautilusFunction {"explicitCallee", explicitCallee};
	if (x > 100) {
		return val<int64_t>(-1);
	}
	return callee(x) * 10;
}

[[maybe_unused]] val<int64_t> explicitCallsNative(val<int64_t> x) {
	static auto callee = NautilusFunction {"nativeCallee", implicitIf};
	val<int64_t> r = 0;
	If(x > 100, [&] { r = -1; }, [&] { r = callee(x) * 10; });
	return r;
}

} // namespace

namespace {

/// C++ state that an arm changes and the code behind the construct reads. The arms run once each, the last one last.
[[maybe_unused]] val<int64_t> stateOfArm(val<int64_t> x) {
	bool large = false;
	val<int64_t> r = x;
	If(
	    x > 5,
	    [&] {
		    large = true;
		    r = r + 1;
	    },
	    [&] { r = r - 1; });
	return large ? r * 7 : r * 3;
}

[[maybe_unused]] val<int64_t> stateOfRegion(val<int64_t> x) {
	static_val<int> large = 0; // the region is one operation to the code around it, so tracking does not help
	val<int64_t> r = x;
	region([&] {
		if (x > 5) {
			large = 1;
			r = r + 1;
		}
	});
	return large == 1 ? r * 7 : r * 3;
}

/// The false side of the second branch is recorded for the first time by a path that did not set the state.
[[maybe_unused]] val<int64_t> stateBehindMerge(val<int64_t> x) {
	bool large = false;
	val<int64_t> r = x;
	if (x > 5) {
		large = true;
		r = r + 1;
	}
	r = r + 5;
	if (r % 2 == 0) {
		r = r + 1;
	}
	return large ? r * 7 : r * 3;
}

/// Only one of the sixteen paths uses the state.
[[maybe_unused]] val<int64_t> stateOfFourBranches(val<int64_t> x) {
	int taken = 0;
	val<int64_t> r = x;
	for (static_val<int> i = 0; i < 4; ++i) {
		If((x >> int(i)) % 2 == 0, [&] {
			++taken;
			r = r + 1;
		});
	}
	if (taken == 4) {
		r = r * 2;
	}
	return r;
}

/// The loop turns the state round, so one path has both values.
[[maybe_unused]] val<int64_t> stateOfLoop(val<int64_t> x) {
	bool odd = false;
	val<int64_t> r = 0;
	for (val<int64_t> i = 0; i < x; i = i + 1) {
		odd = !odd;
		r = r + 1;
	}
	return odd ? r * 7 : r * 3;
}

/// The paths behind the second branch make a `val` of the state. The one that is not run has a third value.
[[maybe_unused]] val<int64_t> stateInNewVal(val<int64_t> x) {
	int64_t k = 3;
	if (x > 10) {
		k = 2;
	}
	val<int64_t> r = x * 2;
	if (x > 12) {
		k = 4;
	}
	val<int64_t> v = k;
	return v + r;
}

/// The same with constants that depend on the second branch only: every path is recorded right.
[[maybe_unused]] val<int64_t> constantOfLastBranch(val<int64_t> x) {
	val<int64_t> r = x * 2;
	if (x > 10) {
		r = r + 1;
	}
	int64_t k = 3;
	if (x > 12) {
		k = 4;
	}
	val<int64_t> v = k;
	return v + r;
}

/// Everything a path can go through, without such state: owned values, nested constructs at one place, exits.
[[maybe_unused]] val<int64_t> checkedConstructs(val<int64_t> x) {
	val<int64_t> r = 0;
	For(val<int64_t>(0), val<int64_t>(20), [&](val<int64_t> i) {
		If(i == x, [&] { Break(); });
		If(i % 3 == 0, [&] { Continue(); });
		region([&] { region([&] { r = r + i; }); });
	});
	If(r > 100, [&] { Return(r); });
	val<int64_t> factor = 2;
	If(x > 3, [&] { factor = 5; });
	return r * factor;
}

/// More pairs of decisions than the check can run.
[[maybe_unused]] val<int64_t> hundredsOfBranches(val<int64_t> x) {
	val<int64_t> r = 0;
	for (static_val<int> i = 0; i < 300; ++i) {
		for (val<int64_t> j = 0; j < x; j = j + 1) {
			if (j > i) {
				r = r + j;
			}
		}
	}
	return r;
}

} // namespace

TEST_CASE("Diagnostics: tracing.checkPaths finds the C++ state that the other checks do not see", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto checked = [](engine::Options& options) {
		options.setOption("tracing.checkPaths", true);
	};
	for (auto* function :
	     {stateOfArm, stateOfRegion, stateBehindMerge, stateOfFourBranches, stateOfLoop, stateInNewVal}) {
		const auto message = compileError(function, checked);
		INFO(message);
		CHECK(message.find("NAUT-T00") == 0);
	}
	// the tests switch it on for every function (test/common/CheckPaths.cpp)
	if (const char* value = std::getenv("NAUTILUS_CHECK_PATHS"); value != nullptr && std::string(value) == "1") {
		CHECK(compileError(stateOfArm).find("NAUT-T00") == 0);
	}
	CHECK(compileError(checkedConstructs, checked).empty());
	CHECK(compileError(constantOfLastBranch, checked).empty());
	// the check of the one before failed, and left nothing behind in the tracer of the thread
	CHECK(compileError(checkedConstructs).empty());
	// each of the 600 branches in both directions, but not all pairs of them: that took minutes
	CHECK(compileError(hundredsOfBranches, checked).empty());
}

TEST_CASE("Diagnostics: NAUT-T010 native and explicit control flow in one function", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	tracing::SourceLocationResolver resolver;
	const bool hasLines = resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0;
	const auto check = [&](auto* function, const int& where, const int& other) {
		const auto message = compileError(function);
		INFO(message);
		CHECK(message.find("NAUT-T010 mixed control flow at ") == 0);
		CHECK(message.find("NautilusFunction") != std::string::npos);
		if (hasLines) {
			// the place that is rejected, and after it the place that decided for the other kind
			const auto at = message.find("TracingDiagnosticsTest.cpp:" + std::to_string(where) + ":");
			CHECK(at != std::string::npos);
			CHECK(message.find("TracingDiagnosticsTest.cpp:" + std::to_string(other) + ";", at) != std::string::npos);
		}
	};
	SECTION("a native branch in a function with constructs") {
		for (auto* function :
		     {nativeIfInArm, nativeIfAfterConstruct, nativeLoopInBody, nativeIfInRegionAfterConstruct}) {
			check(function, nativeLine, constructLine);
		}
	}
	SECTION("a construct in a function with native branches") {
		for (auto* function : {constructAfterNativeIf, constructInNativeLoop, returnInNativeIf,
		                       constructInRegionAfterNativeIf, constructAfterSkippedOperand}) {
			check(function, constructLine, nativeLine);
		}
	}
	SECTION("a native loop around a construct is rejected without a branch") {
		for (auto* function : {implicitEndlessLoop, implicitLoopInBody, implicitHostLoop}) {
			const auto message = compileError(function);
			INFO(message);
			CHECK(message.find("NAUT-T010 implicit loop at ") == 0);
			CHECK(message.find("static_val") != std::string::npos);
		}
	}
	SECTION("a native loop around operations is a constant loop") {
		// nothing sees that it repeats until the recording is very long
		const auto message = compileError(endlessOperationsInArm);
		INFO(message);
		CHECK(message.find("NAUT-T001 constant loop at ") == 0);
	}
	SECTION("a native loop around a region is a constant loop") {
		const auto message = compileError(hostLoopAroundRegion);
		INFO(message);
		CHECK(message.find("NAUT-T001 constant loop at ") == 0);
	}
	SECTION("a function that is called chooses for itself") {
		auto engine = testing::makeEngine(nirBackend());
		for (auto* function : {nativeCallsExplicit, explicitCallsNative}) {
			auto compiled = engine.registerFunction(function);
			CHECK(compiled(101) == -1);
		}
		auto native = engine.registerFunction(nativeCallsExplicit);
		CHECK(native(5) == 10);
		CHECK(native(6) == 20);
		auto constructs = engine.registerFunction(explicitCallsNative);
		CHECK(constructs(0) == 0);
		CHECK(constructs(6) == 70);
	}
	SECTION("the engine works on after the error") {
		auto engine = testing::makeEngine(nirBackend());
		CHECK_THROWS_AS(engine.registerFunction(nativeIfInArm)(1), RuntimeException);
		CHECK(engine.registerFunction(implicitIf)(1) == 2);
		CHECK(engine.registerFunction(explicitOnly)(3) == 131);
	}
}

TEST_CASE("Diagnostics: NAUT-T010 an implicit branch where only explicit control flow is allowed", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto strict = [](Options& options) {
		options.setOption("tracing.requireExplicitControlFlow", true);
	};
	SECTION("every native branch is rejected, wherever it is") {
		for (auto* function : {implicitIf, implicitLoop, implicitConditional, implicitIfInRegion, implicitIfInCallee}) {
			CHECK(compileError(function).empty());
			const auto message = compileError(function, strict);
			INFO(message);
			CHECK(message.find("NAUT-T010 implicit branch at ") == 0);
			CHECK(message.find("nautilus/control_flow.hpp") != std::string::npos);
		}
	}
	SECTION("a native loop around a construct is rejected") {
		for (auto* function : {implicitEndlessLoop, implicitHostLoop}) {
			const auto message = compileError(function, strict);
			INFO(message);
			CHECK(message.find("NAUT-T010 implicit loop at ") == 0);
			CHECK(message.find("static_val") != std::string::npos);
		}
	}
	SECTION("a native loop around operations only is rejected") {
		for (auto* function : {endlessOperations, endlessOperationsInArm}) {
			const auto message = compileError(function, strict);
			INFO(message);
			CHECK(message.find("NAUT-T001 constant loop at ") == 0);
		}
	}
	SECTION("the message has the line of the branch") {
		const auto message = compileError(implicitIf, strict);
		INFO(message);
		tracing::SourceLocationResolver resolver;
		if (resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0) {
			CHECK(message.find("TracingDiagnosticsTest.cpp:" + std::to_string(implicitBranchLine) + ":") !=
			      std::string::npos);
		}
	}
	SECTION("explicit control flow compiles") {
		auto engine = testing::makeEngine(nirBackend(), strict);
		auto compiled = engine.registerFunction(explicitOnly);
		CHECK(compiled(0) == 200);
		CHECK(compiled(3) == 0 + 1 + 30 + 100);
		CHECK(compiled(10) == 0 + 1 + 3 + 30 + 100);
		CHECK(compiled(51) == -1);
	}
	SECTION("a logical operator is no branch, with and without tracing.shortCircuit") {
		CHECK(compileError(logicalAnd, strict).empty());
		auto engine = testing::makeEngine(nirBackend(), [&](Options& options) {
			strict(options);
			options.setOption("tracing.shortCircuit", true);
		});
		auto compiled = engine.registerFunction(guardedLoad);
		int64_t large = 9, small = 1;
		CHECK(compiled(nullptr) == 0);
		CHECK(compiled(&small) == 0);
		CHECK(compiled(&large) == 1);
	}
	SECTION("it is an option of the module, and the engine works on after the error") {
		auto engine = testing::makeEngine(nirBackend());
		auto module = engine.createModule();
		module.setOption("tracing.requireExplicitControlFlow", true);
		module.registerFunction<val<int64_t>(val<int64_t>)>("f", implicitIf);
		CHECK_THROWS_AS(module.compile(), RuntimeException);
		CHECK(engine.registerFunction(implicitIf)(1) == 2);
	}
}

namespace {

struct Destructed {
	int64_t value;
	explicit Destructed(int64_t* p) : value(*p) {
	}
	~Destructed() {
		value = 0;
	}
};
int64_t valueOf(Destructed* object) {
	return object->value;
}

int skippedOperandLine = 0;

/// The destructor of the temporary runs after the operator, also where the operand with the object was skipped.
[[maybe_unused]] val<int64_t> temporaryInOperand(val<int64_t*> p) {
	skippedOperandLine = __LINE__ + 1;
	val<bool> r = p != nullptr && invoke(valueOf, &val<Destructed>(p)) > 3;
	return static_cast<val<int64_t>>(r);
}

[[maybe_unused]] val<bool> objectInCallee(val<int64_t*> p) {
	const auto large = [&]() -> val<bool> {
		val<Destructed> object(p);
		return invoke(valueOf, &object) > 3;
	};
	val<bool> r = p != nullptr && large();
	return r;
}

[[maybe_unused]] val<bool> temporaryInIf(val<int64_t*> p) {
	val<bool> r = false;
	If(p != nullptr, [&] { r = invoke(valueOf, &val<Destructed>(p)) > 3; });
	return r;
}

} // namespace

TEST_CASE("Diagnostics: NAUT-T011 a value of a skipped operand that is used after the operator", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto skips = [](Options& options) {
		options.setOption("tracing.shortCircuit", true);
	};
	// both operands are evaluated by default
	CHECK_NOTHROW(testing::makeEngine(nirBackend()).registerFunction(temporaryInOperand));
	auto engine = testing::makeEngine(nirBackend(), skips);
	std::string message;
	try {
		auto compiled = engine.registerFunction(temporaryInOperand);
	} catch (const RuntimeException& e) {
		message = e.what();
	}
	INFO(message);
	CHECK(message.find("NAUT-T011 value of a skipped operand") == 0);
	CHECK(message.find("make the object before the && or ||") != std::string::npos);
	tracing::SourceLocationResolver resolver;
	if (resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0) {
		CHECK(message.find("TracingDiagnosticsTest.cpp:" + std::to_string(skippedOperandLine) + ":") !=
		      std::string::npos);
	}

	// an object that is destroyed in the operand is skipped with it
	int64_t large = 9, small = 1;
	for (auto* function : {objectInCallee, temporaryInIf}) {
		auto compiled = engine.registerFunction(function);
		CHECK_FALSE(compiled(nullptr));
		CHECK_FALSE(compiled(&small));
		CHECK(compiled(&large));
	}
}

namespace {

int32_t scaled(int32_t a, int32_t b) {
	return a * 100 + b;
}
int32_t callScaled(int32_t a, int32_t b) {
	return scaled(a, b);
}
val<int32_t> callScaled(const val<int32_t>& a, const val<int32_t>& b) {
	return invoke(scaled, a, b);
}

int rejectedBodies = 0;

/// Traces @p body, which picks one of its values with a native branch and does not copy it. It fails with NAUT-T006, or
/// is right: a compiler may copy the operation that uses the value into both arms, and then each path has its own.
template <typename Body>
void checkRejectedOrRight(Body body) {
	static Body traced = body;
	const auto run = [](bool check, bool c) {
		auto engine = testing::makeEngine(
		    nirBackend(), [&](engine::Options& options) { options.setOption("tracing.checkOperands", check); });
		auto f = engine.registerFunction(
		    +[](val<bool> c, val<int32_t> x, val<int32_t> y) -> val<int32_t> { return traced(c, x, y); });
		return f(c, 10, 20);
	};
	bool rejected = false;
	try {
		const auto whenTrue = run(true, true);
		const auto whenFalse = run(true, false);
		CHECK(whenTrue == body(true, 10, 20));
		CHECK(whenFalse == body(false, 10, 20));
	} catch (const std::exception& e) {
		rejected = true;
		CHECK_THAT(e.what(), Catch::Matchers::StartsWith("NAUT-T006 "));
	}
	if (rejected) {
		++rejectedBodies;
		// without the check it has the operands of the first path, which is the true one
		CHECK(run(false, true) == body(true, 10, 20));
	}
}

/// Traces @p body and compares what it returns with the same C++ on plain integers.
template <typename Body>
void checkAccepted(Body body) {
	static Body traced = body;
	auto engine = testing::makeEngine(nirBackend(), [](engine::Options&) {});
	auto f = engine.registerFunction(
	    +[](val<bool> c, val<int32_t> x, val<int32_t> y) -> val<int32_t> { return traced(c, x, y); });
	for (const bool c : {false, true}) {
		CAPTURE(c);
		CHECK(f(c, 10, 20) == body(c, 10, 20));
	}
}

} // namespace

namespace {

/// A plain C++ flag that a traced branch sets decides what follows the merge at `r + 5`. The operands of what both
/// paths do are the same, so only a comparison of the operations finds the difference.
template <typename Use>
val<int32_t> flagDecides(val<int32_t> x, Use use) {
	bool flag = false;
	val<int32_t> r = x;
	if (x > 10) {
		flag = true;
		r = r + 1;
	}
	r = r + 5;
	use(r, flag);
	return r;
}

val<int32_t> flagSkipsOperation(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		if (flag) {
			r = r * 2;
		}
	});
}
val<int32_t> flagAddsOperation(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		if (!flag) {
			r = r * 2;
		}
	});
}
val<int32_t> flagPicksConstant(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) { r = r * (flag ? 2 : 3); });
}
val<int32_t> flagPicksAssignedConstant(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) { r = flag ? 2 : 3; });
}
val<int32_t> flagAddsBranch(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		if (!flag) {
			if (r > 7) {
				r = r + 1;
			}
		}
		r = r * 3;
	});
}
val<int32_t> flagAddsRegion(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		if (!flag) {
			region([&] { r = r + 1; });
		}
		r = r * 3;
	});
}
val<int32_t> flagChangesTripCount(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		for (static_val<int> i = 0; i < (flag ? 4 : 2); ++i) {
			r = r * 2;
		}
	});
}
/// The first arm sets the flag, and the loop after the merge ends by a native branch.
val<int32_t> flagEndsLoopEarly(val<int32_t> x) {
	return flagDecides(x, [](val<int32_t>& r, bool flag) {
		while (true) {
			r = r + 1;
			if (!flag) {
				r = r + 7;
			}
			if (r > 40) {
				break;
			}
		}
	});
}
/// The same with the state in a static_val, which keeps the paths apart.
val<int32_t> trackedFlag(val<int32_t> x) {
	static_val<bool> flag = false;
	val<int32_t> r = x;
	if (x > 10) {
		flag = true;
		r = r + 1;
	}
	r = r + 5;
	r = r * (flag ? 2 : 3);
	if (flag) {
		r = r - 1;
	}
	return r;
}

} // namespace

TEST_CASE("Diagnostics: NAUT-T007 paths that differ after a merge", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const std::pair<const char*, val<int32_t> (*)(val<int32_t>)> functions[] = {
	    {"one operation less", flagSkipsOperation},   {"one operation more", flagAddsOperation},
	    {"another constant", flagPicksConstant},      {"another assigned constant", flagPicksAssignedConstant},
	    {"one branch more", flagAddsBranch},          {"one region more", flagAddsRegion},
	    {"another trip count", flagChangesTripCount}, {"in a loop", flagEndsLoopEarly},
	};
	for (const auto& [name, function] : functions) {
		CAPTURE(name);
		CHECK_THAT(compileError(function), Catch::Matchers::StartsWith("NAUT-T007 path leaves its recording"));
		// without the check the pass ends where it leaves the recording
		CHECK(compileError(function, [](Options& options) {
			      options.setOption("tracing.checkOperands", false);
		      }).empty());
	}
	auto engine = testing::makeEngine(nirBackend(), [](Options&) {});
	auto tracked = engine.registerFunction(trackedFlag);
	CHECK(tracked(20) == 51);
	CHECK(tracked(3) == 24);
}

TEST_CASE("Diagnostics: NAUT-T006 operands that differ per path", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	rejectedBodies = 0;
	// the value is an operand
	{
		checkRejectedOrRight([](auto c, auto x, auto y) { return 1 + (c ? x : y); });
		checkRejectedOrRight([](auto c, auto x, auto y) { return (c ? x : y) * y; });
		checkRejectedOrRight([](auto c, auto x, auto y) { return -(c ? x : y); });
		checkRejectedOrRight([](auto c, auto x, auto y) { return (c ? x : y) - (x > 5 ? y : x); });
		checkRejectedOrRight([](auto c, auto x, auto y) { return callScaled(x + 1, c ? x : y); });
	}
	// the value is assigned, or assigned to
	{
		checkRejectedOrRight([](auto c, auto x, auto y) {
			decltype(x) z = 0;
			z = c ? x : y;
			return z + 1;
		});
		checkRejectedOrRight([](auto c, auto x, auto y) {
			(c ? x : y) += 7;
			return x * 100 + y;
		});
	}
	// the value is a condition
	{
		checkRejectedOrRight([](auto c, auto x, auto y) {
			decltype(x) z = 2;
			if ((c ? x : y) < 15) {
				z = 1;
			}
			return z;
		});
	}
	// another operation is in between
	{
		checkRejectedOrRight([](auto c, auto x, auto y) { return (c ? x : y) * (x + 1); });
		checkRejectedOrRight([](auto c, auto x, auto y) { return callScaled(c ? x : y, x + 1); });
		checkRejectedOrRight([](auto c, auto x, auto y) {
			const auto& r = c ? x : y;
			decltype(x) z = x * y;
			z = z - x;
			return z + r;
		});
		checkRejectedOrRight([](auto c, auto x, auto y) {
			const auto& r = c ? x : y;
			decltype(x) z = x * y;
			decltype(x) copy = r;
			return z + copy;
		});
		checkRejectedOrRight([](auto c, auto x, auto y) {
			const auto& r = c ? x : y;
			decltype(x) s = 0;
			for (decltype(x) i = 0; i < 3; i = i + 1) {
				s = s + r;
			}
			return s;
		});
	}
	// a plain C++ variable that a traced branch sets
	{
		checkRejectedOrRight([](auto c, auto x, auto y) {
			decltype(x) r = x + 1;
			decltype(x)* target = &x;
			if (c) {
				target = &r;
			}
			r = r + 5;
			return *target * y;
		});
	}
	CHECK(rejectedBodies > 0);
}

namespace {

/// Each of these sets plain C++ state in a branch, and the operation behind the merge differs in something that is no
/// operand.
[[maybe_unused]] val<int64_t> otherCallee(val<int64_t> x) {
	static auto plus = NautilusFunction {"otherCalleePlus", +[](val<int64_t> a) -> val<int64_t> { return a + 1; }};
	static auto times = NautilusFunction {"otherCalleeTimes", +[](val<int64_t> a) -> val<int64_t> { return a * 2; }};
	auto* callee = &plus;
	if (x > 10) {
		callee = &times;
	}
	val<int64_t> r = x * 3;
	return (*callee)(r);
}

[[maybe_unused]] val<int64_t> otherNoexceptCallee(val<int64_t> x) {
	static auto plus =
	    NautilusFunction {"otherNoexceptPlus", +[](val<int64_t> a) noexcept -> val<int64_t> { return a + 1; }};
	static auto times =
	    NautilusFunction {"otherNoexceptTimes", +[](val<int64_t> a) noexcept -> val<int64_t> { return a * 2; }};
	auto* callee = &plus;
	if (x > 10) {
		callee = &times;
	}
	val<int64_t> r = x * 3;
	return (*callee)(r);
}

[[maybe_unused]] val<int64_t> otherFunctionPointer(val<int64_t> x) {
	static auto plus = NautilusFunction {"otherPointerPlus", +[](val<int64_t> a) -> val<int64_t> { return a + 1; }};
	static auto times = NautilusFunction {"otherPointerTimes", +[](val<int64_t> a) -> val<int64_t> { return a * 2; }};
	auto* callee = &plus;
	if (x > 10) {
		callee = &times;
	}
	val<int64_t> r = x * 3;
	auto pointer = callee->getFuncPtr();
	return pointer(r);
}

[[maybe_unused]] val<int64_t> otherData(val<int64_t> x) {
	static constexpr int64_t tables[2] = {3, 5};
	int chosen = 0;
	if (x > 10) {
		chosen = 1;
	}
	val<int64_t> r = x * 3;
	val<const int64_t*> table(tracing::traceData(std::as_bytes(std::span(tables + chosen, 1)), 8));
	return r + *table;
}

[[maybe_unused]] val<int64_t> otherStackSize(val<int64_t> x) {
	size_t size = 8;
	if (x > 10) {
		size = 64;
	}
	val<int64_t> r = x * 3;
	val<int64_t*> slot(tracing::traceAlloca(size, 8));
	*slot = r;
	return val<int64_t>(*slot);
}

} // namespace

TEST_CASE("Diagnostics: NAUT-T006 an operation that differs in more than its operands", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	const std::pair<const char*, val<int64_t> (*)(val<int64_t>)> functions[] = {
	    {"another NautilusFunction", otherCallee},
	    {"another NautilusFunction that does not throw", otherNoexceptCallee},
	    {"the address of another NautilusFunction", otherFunctionPointer},
	    {"other data", otherData},
	    {"another stack slot", otherStackSize},
	};
	for (const auto& [name, function] : functions) {
		CAPTURE(name);
		for (const bool checkPaths : {false, true}) {
			CHECK_THAT(
			    compileError(function, [&](Options& options) { options.setOption("tracing.checkPaths", checkPaths); }),
			    Catch::Matchers::StartsWith("NAUT-T006 operands differ per path"));
		}
	}
}

namespace {

struct Guarded {
	int64_t value = 0;
	~Guarded() {
		value = -1;
	}
};

void fillGuarded(Guarded* guarded, int64_t value) {
	guarded->value = value;
}

} // namespace

TEST_CASE("Diagnostics: a trace that failed is not traced further by the destructors", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	// The destructor of a val of a class is a traced call. The exception of NAUT-T006 runs it on a path that has left
	// the recording, where it failed again: an exception out of a destructor, which ended the process.
	auto engine = testing::makeEngine(nirBackend(), [](engine::Options&) {});
	try {
		auto f = engine.registerFunction(+[](val<bool> c, val<int64_t> x, val<int64_t> y) -> val<int64_t> {
			val<Guarded> guarded;
			invoke(fillGuarded, &guarded, x);
			const auto& picked = c ? x : y;
			val<int64_t> z = x * y;
			z = z - x;
			return z + picked;
		});
		// a compiler may copy the addition into both arms, and then the trace is right
		CHECK(f(true, 10, 20) == 200);
		CHECK(f(false, 10, 20) == 210);
	} catch (const std::exception& e) {
		CHECK_THAT(e.what(), Catch::Matchers::StartsWith("NAUT-T006 "));
	}
}

TEST_CASE("Diagnostics: a native ?: that initializes a val is accepted", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	// also an assignment, a prvalue and both sides of a branch
	checkAccepted([](auto c, auto x, auto y) {
		decltype(x) z = c ? x : y;
		return 1 + z;
	});
	checkAccepted([](auto c, auto x, auto y) {
		decltype(x) z = 0;
		if (c) {
			z = x;
		} else {
			z = y;
		}
		return callScaled(z, x + 1);
	});
	checkAccepted([](auto c, auto x, auto y) {
		(c ? x : y) = 7;
		return x * 100 + y;
	});
	checkAccepted([](auto c, auto x, auto y) { return (c ? x + 1 : y * 2) * y; });
	checkAccepted([](auto c, auto x, auto y) {
		decltype(x) s = 0;
		for (decltype(x) i = 0; i < 5; i = i + 1) {
			if (c) {
				s = s + i * x;
			} else {
				s = s - i * y;
			}
			if (i > 2) {
				continue;
			}
			s = s + 1;
		}
		return s;
	});
}

TEST_CASE("Diagnostics: engine.diagnostics=json writes the error as it is raised", "[diagnostics]") {
	if (nirBackend().empty()) {
		SKIP("No compilation backend available");
	}
	for (const auto* mode : {"off", "text", "json"}) {
		DYNAMIC_SECTION(mode) {
			const auto message = compileError(breakOutsideLoop, [&](Options& options) {
				options.setOption("engine.diagnostics", std::string(mode));
			});
			CHECK(message.find("NAUT-T005 ") == 0);
		}
	}
}

#endif // ENABLE_TRACING

} // namespace nautilus::engine
