// What the inliner puts into a module: the bodies of the functions at their calls, and nothing else.
#include "ExecutionTest.hpp"
#include "Golden.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/inline.hpp"
#include <catch2/catch_all.hpp>
#include <regex>
#include <string>

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND) && defined(__clang__)

namespace nautilus::engine {
namespace {

// `noinline` keeps clang from inlining the functions into each other: they reach the inliner as calls of functions that
// have bitcode of their own. The checks of UBSan would be calls in the code that these tests look at.
#define SPLICED NAUTILUS_INLINE __attribute__((noinline, no_sanitize("undefined")))

SPLICED int32_t splicedLeaf(int32_t x) {
	return x * 3 + 1;
}

SPLICED int32_t splicedMiddle(int32_t x) {
	return splicedLeaf(x) ^ splicedLeaf(x + 1);
}

SPLICED int32_t splicedTop(int32_t x) {
	return splicedMiddle(x) + splicedLeaf(x);
}

SPLICED int32_t splicedFibonacci(int32_t n) {
	return n < 2 ? n : splicedFibonacci(n - 1) + splicedFibonacci(n - 2);
}

SPLICED int32_t splicedOdd(int32_t n);

SPLICED int32_t splicedEven(int32_t n) {
	return n == 0 ? 1 : splicedOdd(n - 1);
}

int32_t splicedOdd(int32_t n) {
	return n == 0 ? 0 : splicedEven(n - 1);
}

int32_t splicedCounter = 0;

SPLICED int32_t splicedCount(int32_t by) {
	splicedCounter += by;
	return splicedCounter;
}

SPLICED int32_t splicedCountTwice(int32_t by) {
	splicedCount(by);
	return splicedCount(by);
}

// has no bitcode until the test registers some
__attribute__((noinline)) int32_t registeredLate(int32_t x) {
	return x + 1000;
}

SPLICED int32_t callsRegisteredLate(int32_t x) {
	return registeredLate(x) * 2;
}

val<int32_t> callTop(val<int32_t> x) {
	return invoke(splicedTop, x);
}

val<int32_t> callEveryLevel(val<int32_t> x) {
	return invoke(splicedTop, x) + invoke(splicedMiddle, x) + invoke(splicedLeaf, x) + invoke(splicedTop, x + 1);
}

val<int32_t> callRecursive(val<int32_t> n) {
	return invoke(splicedFibonacci, n) * 10 + invoke(splicedEven, n);
}

val<int32_t> callCounters(val<int32_t> by) {
	val<int32_t> once = invoke(splicedCount, by);
	return once * 1000 + invoke(splicedCountTwice, by);
}

val<int32_t> callLate(val<int32_t> x) {
	return invoke(callsRegisteredLate, x);
}

NautilusEngine inliningEngine() {
	return testing::makeEngine("mlir", [](Options& options) {
		options.setOption("mlir.enableMultithreading", false);
		options.setOption("mlir.inline_invoke_calls", true);
		options.setOption("dump.all", true);
	});
}

size_t matches(const std::string& text, const std::string& pattern) {
	const std::regex regex(pattern);
	return static_cast<size_t>(
	    std::distance(std::sregex_iterator(text.begin(), text.end(), regex), std::sregex_iterator()));
}

template <class Function>
std::string optimizedIr(const Function& function) {
	return testing::readFile(function.getExecutable()->getGeneratedFile("after_llvm_generation"));
}

} // namespace

TEST_CASE("Inlined functions leave no function of their own in the code", "[inlining][splice]") {
	const auto expectOnlyTheTracedFunction = [](auto traced, int32_t expected) {
		auto engine = inliningEngine();
		auto function = engine.registerFunction(traced);
		REQUIRE(function(5) == expected);
		const auto ir = optimizedIr(function);
		INFO(ir);
		CHECK(matches(ir, "\ndefine ") == 1);
		CHECK(matches(ir, "call [^\n]*@") == 0);
	};
	SECTION("a call that contains calls") {
		expectOnlyTheTracedFunction(callTop, splicedTop(5));
	}
	SECTION("functions that are called directly and by each other") {
		expectOnlyTheTracedFunction(callEveryLevel, splicedTop(5) + splicedMiddle(5) + splicedLeaf(5) + splicedTop(6));
	}
}

TEST_CASE("Functions that call themselves or each other are inlined as far as possible", "[inlining][splice]") {
	auto engine = inliningEngine();
	auto function = engine.registerFunction(callRecursive);
	CHECK(function(10) == 551);
	CHECK(function(7) == 130);
}

TEST_CASE("Inlined code uses the variables of the application", "[inlining][splice]") {
	// twice: the second module uses what was prepared for the first
	for (int i = 0; i < 2; ++i) {
		splicedCounter = 0;
		auto engine = inliningEngine();
		auto function = engine.registerFunction(callCounters);
		CHECK(function(2) == 2006);
		CHECK(splicedCounter == 6);
	}
}

TEST_CASE("Bitcode that is registered after a compile is inlined by the next one", "[inlining][splice]") {
	auto engine = inliningEngine();
	CHECK(engine.registerFunction(callLate)(1) == 2002);
	// the bitcode of another function, so that the result shows which one runs
	const auto leaf = InlineFunctionRegistry::instance().getBitcode(reinterpret_cast<void*>(&splicedLeaf));
	REQUIRE(leaf.has_value());
	registerBitcodePleaseIgnoreThisThanks(reinterpret_cast<void*>(&registeredLate), leaf->data(), leaf->size());
	CHECK(engine.registerFunction(callLate)(1) == 8);
}

} // namespace nautilus::engine

#endif
