// LLVM IR comparison tests for the inlining plugin. These mirror the
// non-inlined reference IR tests in `nautilus/test/data/runtime-call-tests/llvm-ir/` but compile
// the same set of helpers with `mlir.inline_invoke_calls=true`. The
// reference `.ll` files under `data/llvm-ir/` therefore show the annotated
// helper bodies inlined into `execute` rather than external
// `declare i32 @runtimeFuncN(i32, i32)` / `tail call @runtimeFuncN` sequences.
// That divergence is the whole point of the plugin — if any of these tests
// start matching the non-inlined core reference IR, the JIT-time inliner has
// silently regressed.

#include "Golden.hpp"
#include "InliningTestAnchors.hpp"
#include "LlvmIr.hpp"
#include "TemporaryDirectory.hpp"
#include "common/RuntimeCallFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/inline.hpp"
#include <catch2/catch_all.hpp>
#include <regex>
#include <string>

namespace nautilus::engine {

using nautilus::engine::add;
using nautilus::engine::callTwoFunctions;
using nautilus::engine::directCallWithNestedCalls;
using nautilus::engine::loopDirectCall;
using nautilus::engine::loopDirectCall2;
using nautilus::engine::simpleDirectCall;
using nautilus::engine::sub;

// Returns true if the Clang inlining pass plugin actually ran over the test
// binary at compile time and populated the registry with bitcode for the
// annotated helpers. On hosts where the pass is unsupported (e.g. non-Clang,
// Clang version outside the supported range, ARM), this returns false and
// the tests skip.
static bool inliningPassActive() {
	return InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&add));
}

namespace {

// Checks that the generated LLVM IR contains neither a `declare` of any
// `runtimeFuncN` (the opaque-proxy-call names the MLIR backend emits for
// unresolved helper calls) nor a call instruction targeting one. These
// regex patterns are stricter than substring matches: they tolerate
// differing return types and avoid false matches on tokens like
// `@runtimeFuncPrinterShim` that may appear in future backend changes.
void assertNoRuntimeFuncCall(const std::string& ir) {
	static const std::regex declarePattern(R"(\bdeclare\s+\S+\s+@runtimeFunc\w*)");
	static const std::regex callPattern(R"(\b(?:tail\s+)?call\s+\S+\s+@runtimeFunc\w*)");
	INFO("Unexpected @runtimeFunc reference left in IR after inlining");
	REQUIRE_FALSE(std::regex_search(ir, declarePattern));
	REQUIRE_FALSE(std::regex_search(ir, callPattern));
}

const auto inlineCalls = [](engine::Options& options) {
	options.setOption("mlir.inline_invoke_calls", true);
	options.setOption("mlir.enableMultithreading", false);
};

/// The LLVM IR of @p function with the calls inlined.
template <typename Func>
std::string inlinedIr(Func function) {
	const testing::TemporaryDirectory directory;
	auto engine = testing::makeLlvmIrEngine(directory.path(), true, inlineCalls);
	auto compiled = engine.registerFunction(function);
	return testing::readFile(compiled.getExecutable()->getGeneratedFile("after_llvm_generation"));
}

} // namespace

TEST_CASE("Inlining LLVM IR: the reference files", "[inlining][llvm-ir]") {
	if (!inliningPassActive()) {
		SKIP("Clang inlining pass plugin is not active on this host");
	}
	const auto check = [](const std::string& name, auto function) {
		DYNAMIC_SECTION(name) {
			testing::checkLlvmIr(std::string(NAUTILUS_PROGRAM_DATA) + "/llvm-ir/" + name + ".ll", function, true,
			                     inlineCalls);
		}
	};
	check("simpleDirectCall", simpleDirectCall);
	check("directCallWithNestedCalls", directCallWithNestedCalls);
	check("callTwoFunctions", callTwoFunctions);
	check("loopDirectCall", loopDirectCall);
	check("loopDirectCall2", loopDirectCall2);
}

TEST_CASE("Inlining LLVM IR: no runtimeFunc left after inlining", "[inlining][llvm-ir][smoke]") {
	if (!inliningPassActive()) {
		SKIP("Clang inlining pass plugin is not active on this host — cannot verify inlining.");
	}

	SECTION("simpleDirectCall") {
		auto ir = inlinedIr(simpleDirectCall);
		REQUIRE(ir.find("define") != std::string::npos);
		REQUIRE(ir.find("@execute") != std::string::npos);
		assertNoRuntimeFuncCall(ir);
		REQUIRE(ir.find("= add ") != std::string::npos); // inlined `add` body
	}
	SECTION("directCallWithNestedCalls") {
		assertNoRuntimeFuncCall(inlinedIr(directCallWithNestedCalls));
	}
	SECTION("callTwoFunctions") {
		assertNoRuntimeFuncCall(inlinedIr(callTwoFunctions));
	}
	SECTION("loopDirectCall") {
		assertNoRuntimeFuncCall(inlinedIr(loopDirectCall));
	}
	SECTION("loopDirectCall2") {
		assertNoRuntimeFuncCall(inlinedIr(loopDirectCall2));
	}
}

} // namespace nautilus::engine
