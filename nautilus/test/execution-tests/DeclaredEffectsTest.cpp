// Declared effects (docs/plans/nautilus-0.4/06-semantics.md §3.3, M6.2): `invoke<no_throw>`, `invoke<pure, no_throw>`,
// `NautilusFunction::declare<...>()`, and the debug-mode checks of `engine.checkDeclarations`.
#include "ExecutionTest.hpp"
#include "nautilus/config.hpp"

#ifdef ENABLE_TRACING

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <nautilus/CompilationStatistics.hpp>
#include <nautilus/Engine.hpp>
#include <nautilus/common/DeclarationChecks.hpp>
#include <nautilus/effects.hpp>
#include <nautilus/function.hpp>
#include <nautilus/nautilus_function.hpp>
#include <nautilus/val.hpp>
#include <stdexcept>
#include <string>
#include <variant>

namespace nautilus {
namespace {

std::atomic<int32_t> lookupCalls {0};

// not `noexcept`, and a call that is counted: the number of executions of the compiled code shows what was merged
int32_t lookup(int32_t x) {
	++lookupCalls;
	return x * 3 + 1;
}

val<int32_t> twicePureNoThrow(val<int32_t> x) {
	auto a = invoke<pure, no_throw>(lookup, x);
	auto b = invoke<pure, no_throw>(lookup, x);
	return a + b;
}

val<int32_t> twicePure(val<int32_t> x) {
	auto a = invoke<pure>(lookup, x);
	auto b = invoke<pure>(lookup, x);
	return a + b;
}

val<int32_t> twiceUndeclared(val<int32_t> x) {
	auto a = invoke(lookup, x);
	auto b = invoke(lookup, x);
	return a + b;
}

val<int32_t> twiceNoThrow(val<int32_t> x) {
	auto a = invoke<no_throw>(lookup, x);
	auto b = invoke<no_throw>(lookup, x);
	return a + b;
}

val<int32_t> twiceReadonlyNoThrow(val<int32_t> x) {
	auto a = invoke<readonly, no_throw>(lookup, x);
	auto b = invoke<readonly, no_throw>(lookup, x);
	return a + b;
}

val<int32_t> viaFunction(val<int32_t> x) {
	static auto call = function<pure, no_throw>(lookup);
	return call(x) + call(x);
}

// A Nautilus function that bumps the counter, which inference would call a function with effects; declared pure
val<int32_t> bumpingBody(val<int32_t> x) {
	invoke(lookup, x);
	return x + 1;
}

NautilusFunction<val<int32_t> (*)(val<int32_t>)>& declaredPureFunction() {
	static NautilusFunction<val<int32_t> (*)(val<int32_t>)> function {"declaredPureBump", bumpingBody};
	[[maybe_unused]] static const bool declared = (function.declare<pure, no_throw>(), true);
	return function;
}

NautilusFunction<val<int32_t> (*)(val<int32_t>)>& undeclaredFunction() {
	static NautilusFunction<val<int32_t> (*)(val<int32_t>)> function {"undeclaredBump", bumpingBody};
	return function;
}

val<int32_t> callDeclaredTwice(val<int32_t> x) {
	return declaredPureFunction()(x) + declaredPureFunction()(x);
}

val<int32_t> callUndeclaredTwice(val<int32_t> x) {
	return undeclaredFunction()(x) + undeclaredFunction()(x);
}

/// The calls of `lookup` that one execution of `kernel` makes on a compiled backend.
template <typename Kernel>
int32_t lookupsPerExecution(engine::NautilusEngine& engine, Kernel kernel, int32_t expectedResult) {
	auto f = engine.registerFunction(kernel);
	lookupCalls = 0;
	REQUIRE(f(5) == expectedResult);
	return lookupCalls;
}

/// The backends whose pipeline is the 0.4 one: the 0.3 pipeline (`legacy-*`) does not know declarations.
bool runsNirPipeline(const std::string& backend) {
	return backend.rfind("legacy-", 0) != 0;
}

} // namespace

TEST_CASE("declared effects: a call declared pure and no_throw is merged, others are not", "[effects][declared]") {
	for (const auto& backend : testing::availableBackends()) {
		if (!runsNirPipeline(backend)) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			// lookup(5) = 16, twice
			CHECK(lookupsPerExecution(engine, twicePureNoThrow, 32) == 1);
			CHECK(lookupsPerExecution(engine, viaFunction, 32) == 1);
			// a call that was declared pure but may throw is not merged: dropping the second would drop a throw
			CHECK(lookupsPerExecution(engine, twicePure, 32) == 2);
			CHECK(lookupsPerExecution(engine, twiceUndeclared, 32) == 2);
			// no_throw alone says nothing about memory
			CHECK(lookupsPerExecution(engine, twiceNoThrow, 32) == 2);
			// readonly and no_throw: merged while nothing writes in between
			CHECK(lookupsPerExecution(engine, twiceReadonlyNoThrow, 32) == 1);
		}
	}
}

TEST_CASE("declared effects: the declaration of a Nautilus function takes precedence over inference",
          "[effects][declared]") {
	for (const auto& backend : testing::availableBackends()) {
		if (!runsNirPipeline(backend)) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			// the body calls `lookup` through an exception-handling call, so inference gives the function nothing
			CHECK(lookupsPerExecution(engine, callUndeclaredTwice, 12) == 2);
			// declared pure and no_throw: its two calls are one
			CHECK(lookupsPerExecution(engine, callDeclaredTwice, 12) == 1);
		}
	}
}

TEST_CASE("declared effects: no_throw removes the exception handling of a call site", "[effects][declared]") {
	for (const auto& backend : testing::availableBackends()) {
		if (backend.rfind("legacy-", 0) == 0 || backend == "nir-tbc" || backend == "nir-tbc-jit") {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(
			    backend, [](engine::Options& options) { options.setOption("ir.exceptionStatistics", true); });
			auto declared = engine.registerFunction(twiceNoThrow);
			auto undeclared = engine.registerFunction(twiceUndeclared);
			REQUIRE(declared(5) == 32);
			REQUIRE(undeclared(5) == 32);
			auto declaredStats = declared.getStatistics();
			auto undeclaredStats = undeclared.getStatistics();
			REQUIRE(declaredStats != nullptr);
			REQUIRE(undeclaredStats != nullptr);
			const auto count = [](const compiler::CompilationStatistics& stats, const char* key) {
				const auto* value = stats.find(key);
				REQUIRE(value != nullptr);
				return std::get<int64_t>(*value);
			};
			CHECK(count(*declaredStats, "exceptions.callSites") == 2);
			CHECK(count(*declaredStats, "exceptions.mayUnwindCallSites") == 0);
			CHECK(count(*declaredStats, "exceptions.captureThunks") == 0);
			CHECK(count(*undeclaredStats, "exceptions.mayUnwindCallSites") == 2);
			CHECK(count(*undeclaredStats, "exceptions.captureThunks") == 2);
			// what the trace recorded is what 0.3 emitted: the same for both kernels' undeclared calls
			CHECK(count(*declaredStats, "exceptions.recorded.mayUnwindCallSites") == 0);
			CHECK(count(*undeclaredStats, "exceptions.recorded.mayUnwindCallSites") == 2);
		}
	}
}

// ---- engine.checkDeclarations -------------------------------------------------------------------------------------

namespace {

std::atomic<int> threwFromNoThrow {0};
std::atomic<int> resultChanged {0};

void recordViolation(const compiler::DeclarationViolation& violation) {
	switch (violation.kind) {
	case compiler::DeclarationViolationKind::ThrewFromNoThrow:
		++threwFromNoThrow;
		break;
	case compiler::DeclarationViolationKind::ResultChanged:
		++resultChanged;
		break;
	}
}

/// Installs a handler that counts violations instead of terminating, for the duration of a test.
struct ViolationRecorder {
	ViolationRecorder() : previous(compiler::setDeclarationViolationHandler(&recordViolation)) {
		threwFromNoThrow = 0;
		resultChanged = 0;
	}
	~ViolationRecorder() {
		compiler::setDeclarationViolationHandler(previous);
	}
	compiler::DeclarationViolationHandler previous;
};

int32_t throwingLookup(int32_t x) {
	if (x < 0) {
		throw std::runtime_error("lookup of a negative key");
	}
	return x + 1;
}

std::atomic<int32_t> drift {0};

// declared pure, but returns something else on every call
int32_t drifting(int32_t x) {
	return x + drift++;
}

int32_t triple(int32_t x) {
	return 3 * x;
}

val<int32_t> wronglyNoThrow(val<int32_t> x) {
	return invoke<no_throw>(throwingLookup, x);
}

val<int32_t> wronglyPure(val<int32_t> x) {
	return invoke<pure, no_throw>(drifting, x);
}

val<int32_t> rightlyDeclared(val<int32_t> x) {
	return invoke<pure, no_throw>(triple, x) + invoke<readonly, no_throw>(triple, x);
}

/// The backends that make a may-throw call through the capture thunk the trace records, which is where the checks run:
/// MLIR calls the callee directly and lets the exception propagate through the generated frame, and `cpp` calls it
/// through the thunk its generated source instantiates for the signature.
bool callsThroughThunks(const std::string& backend) {
	return backend == "tbc" || backend == "tbc-jit" || backend == "asmjit";
}

} // namespace

TEST_CASE("engine.checkDeclarations: a callee declared no_throw that throws is reported", "[effects][declared]") {
	ViolationRecorder recorder;
	for (const auto& backend : testing::availableBackends()) {
		if (!callsThroughThunks(backend)) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(
			    backend, [](engine::Options& options) { options.setOption("engine.checkDeclarations", true); });
			auto f = engine.registerFunction(wronglyNoThrow);
			REQUIRE(f(4) == 5);
			REQUIRE(threwFromNoThrow == 0);
			// the violation is reported, and the exception still reaches the caller
			REQUIRE_THROWS_AS(f(-1), std::runtime_error);
			REQUIRE(threwFromNoThrow == 1);
			REQUIRE(resultChanged == 0);
		}
	}
}

TEST_CASE("engine.checkDeclarations: a callee declared pure that returns different results is reported",
          "[effects][declared]") {
	ViolationRecorder recorder;
	for (const auto& backend : testing::availableBackends()) {
		if (!callsThroughThunks(backend)) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(
			    backend, [](engine::Options& options) { options.setOption("engine.checkDeclarations", true); });
			auto drifts = engine.registerFunction(wronglyPure);
			(void) drifts(1);
			REQUIRE(resultChanged == 1);
			REQUIRE(threwFromNoThrow == 0);
			// a right declaration costs nothing but the check: the results are those of the callee
			auto right = engine.registerFunction(rightlyDeclared);
			REQUIRE(right(7) == 42);
			REQUIRE(resultChanged == 1);
			REQUIRE(threwFromNoThrow == 0);
		}
	}
}

TEST_CASE("engine.checkDeclarations: off, declarations are relied on and nothing is checked", "[effects][declared]") {
	ViolationRecorder recorder;
	for (const auto& backend : testing::availableBackends()) {
		if (!callsThroughThunks(backend)) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			auto drifts = engine.registerFunction(wronglyPure);
			(void) drifts(1);
			REQUIRE(resultChanged == 0);
		}
	}
}

} // namespace nautilus

#endif // ENABLE_TRACING
