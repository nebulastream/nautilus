// What the optimizer makes of inlined functions: it knows as much about them as about generated code, and they do what
// they do in the application.
#include "ExecutionTest.hpp"
#include "Golden.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/function.hpp"
#include "nautilus/inline.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>
#include <cstring>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND) && defined(__clang__)

namespace nautilus::engine {
namespace {

// UBSan puts checks into the functions, which are branches and calls in the code that the tests look at.
#if __has_feature(undefined_behavior_sanitizer)
constexpr bool PLAIN_CODE = false;
#else
constexpr bool PLAIN_CODE = true;
#endif

NAUTILUS_INLINE int32_t sumOfSquares(int32_t* values, int64_t count) noexcept {
	int32_t sum = 0;
	for (int64_t i = 0; i < count; ++i) {
		sum += values[i] * values[i];
	}
	return sum;
}

constexpr int32_t PRIMES[8] = {2, 3, 5, 7, 11, 13, 17, 19};

NAUTILUS_INLINE int32_t primeAt(int32_t index) noexcept {
	return PRIMES[index & 7];
}

NAUTILUS_INLINE bool isPrimeTable(int32_t* candidate) noexcept {
	return candidate == PRIMES;
}

NAUTILUS_INLINE int32_t sumOfVector(int32_t size) {
	std::vector<int32_t> values(static_cast<size_t>(size), 3);
	int32_t sum = 0;
	for (const auto value : values) {
		sum += value;
	}
	return sum;
}

NAUTILUS_INLINE bool sameBytes(char* left, char* right, uint64_t size) noexcept {
	return std::memcmp(left, right, size) == 0;
}

int32_t liveResources = 0;

struct Resource {
	Resource() {
		++liveResources;
	}
	Resource(const Resource&) = delete;
	Resource& operator=(const Resource&) = delete;
	~Resource() noexcept {
		--liveResources;
	}
	int32_t content = 0;
};

__attribute__((noinline)) void throwIfNegative(int32_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
}

NAUTILUS_INLINE int32_t usesResource(int32_t x) {
	Resource resource;
	throwIfNegative(x);
	return x + liveResources;
}

void useResource(Resource*) noexcept {
}

thread_local int32_t perThread = 0;

NAUTILUS_INLINE int32_t addPerThread(int32_t x) noexcept {
	perThread += x;
	return perThread;
}

NAUTILUS_INLINE int32_t withAssembly(int32_t x) noexcept {
	__asm__ volatile("nop");
	return x + 1;
}

NAUTILUS_INLINE int32_t withBarrier(int32_t x) noexcept {
	__asm__ volatile("" : "+r"(x) : : "memory");
	return x + 1;
}

NAUTILUS_INLINE int32_t collatz(int32_t n) noexcept {
	return n <= 1 ? 0 : 1 + (n % 2 == 0 ? collatz(n / 2) : 2 * collatz(3 * n + 1) / 2);
}

val<int32_t> callSumOfSquares(val<int32_t*> values, val<int64_t> count) {
	return invoke(sumOfSquares, values, count);
}

val<int32_t> callPrimeAt(val<int32_t> x) {
	return x * invoke(primeAt, val<int32_t>(4));
}

val<bool> callIsPrimeTable(val<int32_t*> candidate) {
	return invoke(isPrimeTable, candidate);
}

val<int32_t> callSumOfVector(val<int32_t> x) {
	return x + invoke(sumOfVector, val<int32_t>(4));
}

val<bool> callSameBytes(val<char*> left, val<char*> right) {
	return invoke(sameBytes, left, right, val<uint64_t>(8));
}

// has a landing pad of its own, for `resource`
val<int32_t> callUsesResource(val<int32_t> x) {
	val<Resource> resource;
	invoke(useResource, &resource);
	return invoke(usesResource, x);
}

val<int32_t> callAddPerThread(val<int32_t> x) {
	return invoke(addPerThread, x);
}

val<int32_t> callAssembly(val<int32_t> x) {
	return invoke(withAssembly, x) + invoke(withBarrier, x);
}

val<int32_t> callCollatz(val<int32_t> n) {
	return invoke(collatz, n);
}

template <class Configure>
NautilusEngine inliningEngine(Configure configure) {
	return testing::makeEngine("mlir", [&](Options& options) {
		options.setOption("mlir.enableMultithreading", false);
		options.setOption("mlir.inline_invoke_calls", true);
		options.setOption("dump.after_llvm_generation", true);
		configure(options);
	});
}

NautilusEngine inliningEngine() {
	return inliningEngine([](Options&) {});
}

template <class Function>
std::string optimizedIr(const Function& function) {
	return testing::readFile(function.getExecutable()->getGeneratedFile("after_llvm_generation"));
}

std::set<std::string> matches(const std::string& text, const std::string& pattern) {
	const std::regex regex(pattern);
	std::set<std::string> result;
	for (std::sregex_iterator match(text.begin(), text.end(), regex), end; match != end; ++match) {
		result.insert(match->str());
	}
	return result;
}

bool contains(const std::string& text, const std::string& part) {
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("A loop of an inlined function is vectorized for the CPU of the JIT", "[inlining][code]") {
	auto engine = inliningEngine([]([[maybe_unused]] Options& options) {
#if defined(__x86_64__)
		// the tests are compiled for x86-64 without extensions, which has vectors of four
		options.setOption("mlir.targetCpu", "x86-64-v3");
#endif
	});
	auto function = engine.registerFunction(callSumOfSquares);
	std::vector<int32_t> values(1003, 2);
	CHECK(function(values.data(), static_cast<int64_t>(values.size())) == 4012);
#if defined(__x86_64__)
	const auto ir = optimizedIr(function);
	INFO(ir);
	CHECK((!PLAIN_CODE || contains(ir, "mul nsw <8 x i32>")));
#endif
}

TEST_CASE("The optimizer knows the constants of an inlined function", "[inlining][code]") {
	SECTION("a value is folded") {
		auto engine = inliningEngine();
		auto function = engine.registerFunction(callPrimeAt);
		CHECK(function(3) == 33);
		const auto ir = optimizedIr(function);
		INFO(ir);
		CHECK((!PLAIN_CODE || !contains(ir, "load")));
		CHECK((!PLAIN_CODE || !contains(ir, "@\"0x")));
	}
	SECTION("the address is that of the variable of the application") {
		auto engine = inliningEngine();
		auto function = engine.registerFunction(callIsPrimeTable);
		int32_t other = 0;
		CHECK(function(const_cast<int32_t*>(&PRIMES[0])));
		CHECK_FALSE(function(&other));
	}
	SECTION("without the pass that drops the known values") {
		auto engine = inliningEngine([](Options& options) { options.setOption("optimizationLevel", 0); });
		CHECK(engine.registerFunction(callPrimeAt)(3) == 33);
		CHECK(engine.registerFunction(callIsPrimeTable)(const_cast<int32_t*>(&PRIMES[0])));
	}
}

TEST_CASE("The optimizer knows the library functions that an inlined function calls", "[inlining][code]") {
	SECTION("an allocation that is not needed") {
		auto engine = inliningEngine();
		auto function = engine.registerFunction(callSumOfVector);
		CHECK(function(5) == 17);
		const auto ir = optimizedIr(function);
		INFO(ir);
#if defined(__linux__)
		CHECK((!PLAIN_CODE || matches(ir, "(call|invoke) [^\n]*").empty()));
#endif
	}
	SECTION("a comparison") {
		auto engine = inliningEngine();
		auto function = engine.registerFunction(callSameBytes);
		char left[] = "12345678a";
		char right[] = "12345678b";
		CHECK(function(left, right));
		right[7] = 'x';
		CHECK_FALSE(function(left, right));
	}
	SECTION("a traced function of the same name is another function") {
		auto engine = inliningEngine();
		auto module = engine.createModule();
		module.registerFunction("memcmp", callPrimeAt);
		module.registerFunction("bcmp", callPrimeAt);
		module.registerFunction("same", callSameBytes);
		auto compiled = module.compile();
		char left[] = "12345678";
		char right[] = "12345678";
		CHECK(compiled.getFunction<bool(char*, char*)>("same")(left, right));
		right[0] = 'x';
		CHECK_FALSE(compiled.getFunction<bool(char*, char*)>("same")(left, right));
		CHECK(compiled.getFunction<int32_t(int32_t)>("memcmp")(3) == 33);
	}
}

TEST_CASE("A function with destructors is inlined into one with destructors", "[inlining][code]") {
	liveResources = 0;
	auto engine = inliningEngine();
	auto function = engine.registerFunction(callUsesResource);
	CHECK(function(5) == 7);
	CHECK(liveResources == 0);
	CHECK_THROWS_AS(function(-1), std::runtime_error);
	CHECK(liveResources == 0);
	const auto ir = optimizedIr(function);
	INFO(ir);
	CHECK(matches(ir, "\ndefine [^\n]*").size() == 1);
}

TEST_CASE("A function that uses a thread_local variable is called", "[inlining][code]") {
	CHECK_FALSE(InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&addPerThread)));
	auto engine = inliningEngine();
	auto function = engine.registerFunction(callAddPerThread);
	perThread = 10;
	CHECK(function(1) == 11);
	int32_t other = 0;
	std::thread([&] { other = function(1); }).join();
	CHECK(other == 1);
	CHECK(perThread == 11);
}

TEST_CASE("A function with inline assembly is called", "[inlining][code]") {
	const auto& registry = InlineFunctionRegistry::instance();
	CHECK_FALSE(registry.containsFunctionBitcode(reinterpret_cast<void*>(&withAssembly)));
	CHECK(registry.containsFunctionBitcode(reinterpret_cast<void*>(&withBarrier)));
	auto engine = inliningEngine();
	CHECK(engine.registerFunction(callAssembly)(1) == 4);
}

TEST_CASE("What is left of an inlined function is compiled for the CPU of the JIT", "[inlining][code]") {
	auto engine = inliningEngine();
	auto function = engine.registerFunction(callCollatz);
	CHECK(function(6) == collatz(6));
	const auto ir = optimizedIr(function);
	INFO(ir);
	CHECK(matches(ir, "\"target-cpu\"=\"[^\"]*\"").size() == 1);
	CHECK(matches(ir, "\"target-features\"=\"[^\"]*\"").size() == 1);
}

TEST_CASE("Generated code keeps its source locations when functions are inlined", "[inlining][code]") {
	auto engine = inliningEngine([](Options& options) { options.setOption("perf.sample", true); });
	auto function = engine.registerFunction(callPrimeAt);
	CHECK(function(3) == 33);
	const auto ir = optimizedIr(function);
	INFO(ir);
	CHECK(contains(ir, "!dbg"));
}

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
TEST_CASE("Code with inlined library calls, constants and landing pads is saved", "[inlining][payload]") {
	const auto level = GENERATE(0, 3);
	CAPTURE(level);
	const auto configure = [&](Options& options) {
		options.setOption("engine.pointers.buildId", true);
		options.setOption("optimizationLevel", level);
	};
	auto engine = inliningEngine(configure);
	auto module = engine.createModule();
	module.registerFunction("prime", callPrimeAt);
	module.registerFunction("table", callIsPrimeTable);
	module.registerFunction("vector", callSumOfVector);
	module.registerFunction("same", callSameBytes);
	module.registerFunction("resource", callUsesResource);
	const auto saved = saveArtifact(module.compile());
	INFO(saved.ineligibleReason);
	REQUIRE(saved.hasPayload());
	const auto artifact = nir::readArtifact(saved.bytes);
	REQUIRE(artifact.artifact->payloads.size() == 1);
	for (const auto& import : artifact.artifact->payloads[0].imports) {
		CHECK_FALSE(contains(import.symbol, "0x"));
	}

	auto other = inliningEngine(configure);
	auto loaded = loadModule(other, saved.bytes);
	const auto* used = loaded.getStatistics()->find("artifact.payload");
	const auto* rejected = loaded.getStatistics()->find("cache.payloadRejected");
	INFO((rejected != nullptr ? std::get<std::string>(*rejected) : std::string()));
	REQUIRE(used != nullptr);
	CHECK(std::get<int64_t>(*used) == 1);
	CHECK(loaded.getFunction<int32_t(int32_t)>("prime")(3) == 33);
	CHECK(loaded.getFunction<bool(int32_t*)>("table")(const_cast<int32_t*>(&PRIMES[0])));
	CHECK(loaded.getFunction<int32_t(int32_t)>("vector")(5) == 17);
	char left[] = "12345678";
	char right[] = "1234567x";
	CHECK_FALSE(loaded.getFunction<bool(char*, char*)>("same")(left, right));
	liveResources = 0;
	auto resource = loaded.getFunction<int32_t(int32_t)>("resource");
	CHECK(resource(5) == 7);
	CHECK_THROWS_AS(resource(-1), std::runtime_error);
	CHECK(liveResources == 0);
}
#endif

} // namespace nautilus::engine

#endif
