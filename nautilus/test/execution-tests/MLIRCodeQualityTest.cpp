#include "nautilus/config.hpp"

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)

#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/static.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// What the MLIR backend promises about the code LLVM is given and generates, beyond its results: how calls of internal
// functions are inlined, the alignment of memory accesses, the code model and the form of saturating conversions.

namespace nautilus::engine {

namespace {

Options mlirOptions() {
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("mlir.eager_compilation", true);
	options.setOption("dump.before_llvm_optimization", true);
	options.setOption("dump.after_llvm_generation", true);
	return options;
}

template <typename Function>
std::string llvmIR(Function& function, const std::string& stage = "after_llvm_generation") {
	const auto path = function.getExecutable()->getGeneratedFile(stage);
	REQUIRE_FALSE(path.empty());
	std::ifstream file {std::string(path)};
	return {std::istreambuf_iterator<char>(file), {}};
}

/// The lines of @p ir that contain all of @p parts.
size_t linesWith(const std::string& ir, std::initializer_list<std::string_view> parts) {
	std::istringstream stream(ir);
	size_t count = 0;
	for (std::string line; std::getline(stream, line);) {
		count += std::all_of(parts.begin(), parts.end(),
		                     [&line](std::string_view part) { return line.find(part) != std::string::npos; })
		             ? 1
		             : 0;
	}
	return count;
}

/// How often the module calls the internal function `name`.
size_t callsOf(const std::string& ir, const std::string& name) {
	const auto callee = "@" + name + "(";
	return linesWith(ir, {"call ", callee}) + linesWith(ir, {"invoke ", callee});
}

bool defines(const std::string& ir, const std::string& name) {
	return linesWith(ir, {"define ", "@" + name + "("}) != 0;
}

/// 4 * N operations from distinct call sites.
template <int N>
val<int64_t> mix(val<int64_t> x, val<int64_t> y) {
	if constexpr (N == 0) {
		return x;
	} else {
		return mix<N - 1>((x ^ (y + int64_t {N})) * int64_t {2 * N + 1} + y, y);
	}
}

/// The same computation in C++, for the expected values.
template <int N>
int64_t mixNative(int64_t x, int64_t y) {
	if constexpr (N == 0) {
		return x;
	} else {
		const auto ux = static_cast<uint64_t>(x), uy = static_cast<uint64_t>(y);
		return mixNative<N - 1>(static_cast<int64_t>((ux ^ (uy + N)) * (2 * N + 1) + uy), y);
	}
}

// larger than what LLVM's inliner takes by itself
constexpr int LARGE = 60;

val<int64_t> qualityHelperBody(val<int64_t> x, val<int64_t> y) {
	return mix<LARGE>(x, y);
}
auto qualityHelper = NautilusFunction {"qualityHelper", qualityHelperBody};

val<int64_t> qualityMiddleBody(val<int64_t> x, val<int64_t> y) {
	return qualityHelper(x, y) + qualityHelper(y, x);
}
auto qualityMiddle = NautilusFunction {"qualityMiddle", qualityMiddleBody};

val<int64_t> helperInLoop(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = data[i];
		sum = sum + qualityHelper(v, i) + qualityHelper(i, v);
	}
	return sum;
}

val<int64_t> helperBehindHelperInLoop(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = data[i];
		sum = sum + qualityMiddle(v, i);
	}
	return sum;
}

val<int64_t> helperOutsideLoop(val<int64_t> a, val<int64_t> b) {
	val<int64_t> r = qualityHelper(a, b);
	r = r + qualityHelper(r, a);
	r = r + qualityHelper(r, b);
	return r;
}

// recursive through its own handle
val<int64_t> qualityTriangleBody(val<int64_t> n);
auto qualityTriangle = NautilusFunction {"qualityTriangle", qualityTriangleBody};
val<int64_t> qualityTriangleBody(val<int64_t> n) {
	if (n <= int64_t {0}) {
		return val<int64_t>(int64_t {0});
	}
	return n * int64_t {3} + qualityTriangle(n / int64_t {2}) + qualityTriangle(n / int64_t {3});
}

// recursive through each other
val<int64_t> qualityEvenBody(val<int64_t> n);
val<int64_t> qualityOddBody(val<int64_t> n);
auto qualityEven = NautilusFunction {"qualityEven", qualityEvenBody};
auto qualityOdd = NautilusFunction {"qualityOdd", qualityOddBody};
val<int64_t> qualityEvenBody(val<int64_t> n) {
	if (n <= int64_t {0}) {
		return val<int64_t>(int64_t {1});
	}
	return qualityOdd(n - int64_t {1}) + qualityOdd(n - int64_t {2});
}
val<int64_t> qualityOddBody(val<int64_t> n) {
	if (n <= int64_t {0}) {
		return val<int64_t>(int64_t {2});
	}
	return qualityEven(n - int64_t {1}) + qualityEven(n - int64_t {3});
}

val<int64_t> recursionInLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + qualityTriangle(i) + qualityEven(i);
	}
	return sum;
}

int64_t triangleNative(int64_t n) {
	return n <= 0 ? 0 : n * 3 + triangleNative(n / 2) + triangleNative(n / 3);
}

int64_t oddNative(int64_t n);
int64_t evenNative(int64_t n) {
	return n <= 0 ? 1 : oddNative(n - 1) + oddNative(n - 2);
}
int64_t oddNative(int64_t n) {
	return n <= 0 ? 2 : evenNative(n - 1) + evenNative(n - 3);
}

val<int64_t> sumI64(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int64_t> v = data[i];
		sum = sum + v;
	}
	return sum;
}

template <typename To, typename From>
val<int32_t> convertColumn(val<From*> in, val<To*> out, val<int32_t> n) {
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<From> v = in[i];
		out[i] = static_cast<val<To>>(v);
	}
	return n;
}

/// D11: truncation toward zero, 0 for NaN, the minimum or maximum for a value out of range.
template <typename To, typename From>
To saturate(From value) {
	if (std::isnan(value)) {
		return 0;
	}
	const auto truncated = std::trunc(static_cast<long double>(value));
	if (truncated < static_cast<long double>(std::numeric_limits<To>::min())) {
		return std::numeric_limits<To>::min();
	}
	if (truncated > static_cast<long double>(std::numeric_limits<To>::max())) {
		return std::numeric_limits<To>::max();
	}
	return static_cast<To>(truncated);
}

template <typename To, typename From>
void checkConversion() {
	using Limits = std::numeric_limits<From>;
	std::vector<From> in {
	    From(0),       From(-0.0),          From(0.99),           From(-0.99),        From(1.5),
	    From(-1.5),    Limits::quiet_NaN(), -Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity(),
	    Limits::max(), Limits::lowest(),    Limits::denorm_min()};
	// around the bounds of the integer type, with and without a fraction
	for (const auto bound :
	     {static_cast<From>(std::numeric_limits<To>::min()), static_cast<From>(std::numeric_limits<To>::max())}) {
		for (const auto offset : {-1.0, -0.75, -0.25, 0.0, 0.25, 0.75, 1.0}) {
			in.push_back(bound + static_cast<From>(offset));
		}
		in.push_back(std::nextafter(bound, Limits::infinity()));
		in.push_back(std::nextafter(bound, -Limits::infinity()));
	}
	// long enough that the vector body, its unrolled copies and the scalar rest all run on every value
	const auto distinct = in.size();
	while (in.size() < distinct * 65 + 3) {
		in.push_back(in[in.size() - distinct]);
	}
	std::vector<To> out(in.size(), To(42));
	auto engine = NautilusEngine(mlirOptions());
	auto function = engine.registerFunction(convertColumn<To, From>);
	function(in.data(), out.data(), static_cast<int32_t>(in.size()));
	for (size_t i = 0; i < in.size(); ++i) {
		INFO("value " << in[i] << " at " << i);
		REQUIRE(static_cast<int64_t>(out[i]) == static_cast<int64_t>(saturate<To, From>(in[i])));
	}
}

} // namespace

TEST_CASE("MLIR code: a large helper called in a loop is inlined") {
	std::vector<int64_t> data(100);
	int64_t expected = 0;
	for (size_t i = 0; i < data.size(); ++i) {
		data[i] = static_cast<int64_t>(i * 7919);
		const auto index = static_cast<int64_t>(i);
		expected = static_cast<int64_t>(static_cast<uint64_t>(expected) +
		                                static_cast<uint64_t>(mixNative<LARGE>(data[i], index)) +
		                                static_cast<uint64_t>(mixNative<LARGE>(index, data[i])));
	}
	auto engine = NautilusEngine(mlirOptions());
	SECTION("directly") {
		auto function = engine.registerFunction(helperInLoop);
		REQUIRE(function(data.data(), 100) == expected);
		const auto ir = llvmIR(function);
		REQUIRE(callsOf(ir, "qualityHelper") == 0);
		// and leaves no body behind that nothing calls
		REQUIRE_FALSE(defines(ir, "qualityHelper"));
	}
	SECTION("through another helper") {
		auto function = engine.registerFunction(helperBehindHelperInLoop);
		REQUIRE(function(data.data(), 100) == expected);
		const auto ir = llvmIR(function);
		REQUIRE(callsOf(ir, "qualityHelper") == 0);
		REQUIRE(callsOf(ir, "qualityMiddle") == 0);
	}
}

TEST_CASE("MLIR code: a large helper called from several places outside a loop is compiled once") {
	auto engine = NautilusEngine(mlirOptions());
	auto function = engine.registerFunction(helperOutsideLoop);
	const auto add = [](int64_t a, int64_t b) {
		return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b));
	};
	int64_t expected = mixNative<LARGE>(3, 4);
	expected = add(expected, mixNative<LARGE>(expected, 3));
	expected = add(expected, mixNative<LARGE>(expected, 4));
	REQUIRE(function(3, 4) == expected);
	const auto ir = llvmIR(function);
	REQUIRE(callsOf(ir, "qualityHelper") == 3);
	REQUIRE(defines(ir, "qualityHelper"));
}

TEST_CASE("MLIR code: recursive helpers called in a loop") {
	auto engine = NautilusEngine(mlirOptions());
	auto function = engine.registerFunction(recursionInLoop);
	int64_t expected = 0;
	for (int64_t i = 0; i < 16; ++i) {
		expected += triangleNative(i) + evenNative(i);
	}
	REQUIRE(function(16) == expected);
}

TEST_CASE("MLIR code: a 64-bit access states its natural alignment") {
	auto engine = NautilusEngine(mlirOptions());
	auto function = engine.registerFunction(sumI64);
	std::array<int64_t, 3> data {1, 2, 3};
	REQUIRE(function(data.data(), 3) == 6);
	const auto ir = llvmIR(function, "before_llvm_optimization");
	REQUIRE(linesWith(ir, {"load i64, ptr"}) != 0);
	REQUIRE(linesWith(ir, {"load i64, ptr", "align 4"}) == 0);
}

namespace {

/// The number of terms in the body of the loops below, read at trace time.
int loopTerms = 0;

/// Every term depends on the loop counter and on the sum of the terms before it.
val<int64_t> sumOfTerms(val<int64_t> n, val<int64_t> start) {
	val<int64_t> sum = 1;
	for (val<int64_t> i = start; i < n; i = i + 1) {
		for (static_val<int32_t> term = 0; term < loopTerms; ++term) {
			sum = sum + i * int64_t {term + 3};
		}
	}
	return sum;
}
auto sumOfTermsFunction = NautilusFunction {"sumOfTerms", sumOfTerms};

int64_t sumOfTermsNative(int64_t n, int64_t start) {
	int64_t sum = 1;
	for (int64_t i = start; i < n; ++i) {
		for (int64_t term = 0; term < loopTerms; ++term) {
			sum += i * (term + 3);
		}
	}
	return sum;
}

val<int64_t> sumFromZero(val<int64_t> n) {
	return sumOfTerms(n, val<int64_t>(int64_t {0}));
}

val<int64_t> sumDown(val<int64_t> n) {
	val<int64_t> sum = 1;
	for (val<int64_t> i = 9; i > n; i = i - 1) {
		for (static_val<int32_t> term = 0; term < loopTerms; ++term) {
			sum = sum + i * int64_t {term + 3};
		}
	}
	return sum;
}

/// The callee always starts at 3, which IPSCCP finds out.
val<int64_t> sumFromConstantArgument(val<int64_t> n) {
	return sumOfTermsFunction(n, val<int64_t>(int64_t {3})) +
	       sumOfTermsFunction(n + int64_t {1}, val<int64_t>(int64_t {3}));
}

/// The loop never runs, which only the constant arguments of the call show.
val<int64_t> sumOfNothing(val<int64_t> x) {
	return sumOfTermsFunction(val<int64_t>(int64_t {3}), val<int64_t>(int64_t {5})) + x;
}

/// The inner loop starts at the counter of the outer one. Both are large, and use both counters.
val<int64_t> sumNested(val<int64_t> n) {
	val<int64_t> sum = 1;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		for (val<int64_t> j = i; j < n; j = j + 2) {
			for (static_val<int32_t> term = 0; term < loopTerms; ++term) {
				sum = sum + (j ^ (i * int64_t {term + 3}));
			}
		}
		for (static_val<int32_t> term = 0; term < loopTerms; ++term) {
			sum = sum ^ (i * int64_t {term + 5});
		}
	}
	return sum;
}

int64_t sumNestedNative(int64_t n) {
	int64_t sum = 1;
	for (int64_t i = 0; i < n; ++i) {
		for (int64_t j = i; j < n; j += 2) {
			for (int64_t term = 0; term < loopTerms; ++term) {
				sum += j ^ (i * (term + 3));
			}
		}
		for (int64_t term = 0; term < loopTerms; ++term) {
			sum ^= i * (term + 5);
		}
	}
	return sum;
}

/// Three counters of different widths and steps, two of which wrap around. The product of `same` stays 7.
val<uint64_t> sumOfWrappingCounters(val<uint64_t> n) {
	val<uint64_t> sum = uint64_t {1};
	val<uint32_t> down = uint32_t {5};
	val<uint8_t> narrow = uint8_t {250};
	val<uint64_t> same = uint64_t {7};
	for (val<uint64_t> i = uint64_t {0}; i < n; i = i + uint64_t {1}) {
		for (static_val<int32_t> term = 0; term < loopTerms; ++term) {
			sum =
			    sum + static_cast<val<uint64_t>>(down) * uint64_t(term + 3) + static_cast<val<uint64_t>>(narrow) * same;
		}
		down = down - uint32_t {3};
		narrow = static_cast<val<uint8_t>>(narrow + uint8_t {1});
		same = same + uint64_t {0};
	}
	return sum;
}

uint64_t sumOfWrappingCountersNative(uint64_t n) {
	uint64_t sum = 1;
	uint32_t down = 5;
	uint8_t narrow = 250;
	for (uint64_t i = 0; i < n; ++i) {
		for (uint64_t term = 0; term < static_cast<uint64_t>(loopTerms); ++term) {
			sum += uint64_t {down} * (term + 3) + uint64_t {narrow} * 7;
		}
		down -= 3;
		++narrow;
	}
	return sum;
}

/// The CPU time to compile a loop of `loopTerms` terms with these LLVM passes, the least of three runs.
double compileSeconds(const std::string& passes) {
	auto options = mlirOptions();
	options.setOption("dump.before_llvm_optimization", false);
	options.setOption("dump.after_llvm_generation", false);
	options.setOption("llvm.passPipeline", passes);
	auto least = std::numeric_limits<double>::max();
	for (int run = 0; run < 3; ++run) {
		auto engine = NautilusEngine(options);
		const auto start = std::clock();
		auto function = engine.registerFunction(sumFromZero);
		least = std::min(least, static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC);
		REQUIRE(function(5) == sumOfTermsNative(5, 0));
	}
	return least;
}

} // namespace

TEST_CASE("MLIR code: the counters of a large loop are only hidden while (IP)SCCP runs") {
	auto options = mlirOptions();
	const auto pipeline = GENERATE(as<std::string> {}, "", "default<O2>", "ipsccp", "function(sccp)");
	if (!pipeline.empty()) {
		options.setOption("llvm.passPipeline", pipeline);
	}
	loopTerms = GENERATE(3, 200);
	INFO(pipeline << " with " << loopTerms << " terms");
	auto engine = NautilusEngine(options);
	SECTION("counting up") {
		auto function = engine.registerFunction(sumFromZero);
		for (const int64_t n : {-1, 0, 1, 2, 3, 100}) {
			REQUIRE(function(n) == sumOfTermsNative(n, 0));
		}
		REQUIRE(linesWith(llvmIR(function), {"nautilus.hidden"}) == 0);
	}
	SECTION("counting down") {
		auto function = engine.registerFunction(sumDown);
		REQUIRE(function(9) == 1);
		REQUIRE(function(-1) == sumOfTermsNative(10, 0));
		REQUIRE(linesWith(llvmIR(function), {"nautilus.hidden"}) == 0);
	}
	SECTION("starting at an argument") {
		auto function = engine.registerFunction(sumOfTerms);
		REQUIRE(function(100, 7) == sumOfTermsNative(100, 7));
		REQUIRE(linesWith(llvmIR(function), {"nautilus.hidden"}) == 0);
	}
	SECTION("a loop that never runs") {
		auto function = engine.registerFunction(sumOfNothing);
		REQUIRE(function(41) == 42);
		const auto ir = llvmIR(function);
		REQUIRE(linesWith(ir, {"nautilus.hidden"}) == 0);
		if (pipeline == "ipsccp") {
			// found across the call: nothing is left of the body
			REQUIRE(linesWith(ir, {" = mul "}) == 0);
		}
	}
	SECTION("nested loops") {
		auto function = engine.registerFunction(sumNested);
		for (const int64_t n : {0, 1, 2, 3, 12}) {
			REQUIRE(function(n) == sumNestedNative(n));
		}
		REQUIRE(linesWith(llvmIR(function), {"nautilus.hidden"}) == 0);
	}
	SECTION("counters that wrap around") {
		auto function = engine.registerFunction(sumOfWrappingCounters);
		for (const uint64_t n : {0, 1, 2, 7, 300}) {
			REQUIRE(function(n) == sumOfWrappingCountersNative(n));
		}
		REQUIRE(linesWith(llvmIR(function), {"nautilus.hidden"}) == 0);
	}
	SECTION("starting at an argument that is constant in all calls") {
		auto function = engine.registerFunction(sumFromConstantArgument);
		REQUIRE(function(20) == sumOfTermsNative(20, 3) + sumOfTermsNative(21, 3));
		const auto ir = llvmIR(function);
		REQUIRE(linesWith(ir, {"nautilus.hidden"}) == 0);
		if (pipeline == "ipsccp") {
			// the constant has replaced the argument in the callee
			REQUIRE(linesWith(ir, {" = phi i64 ", "[ 3, "}) == 1);
		}
	}
}

TEST_CASE("MLIR code: the time of IPSCCP and SCCP is linear in the size of a loop") {
	loopTerms = 3000;
	// These passes fold the terms into one, so that little time goes into generating code. All of it is linear, and
	// before the counters were hidden either SCCP pass in front of it took more than ten times as long as the rest
	// together.
	const std::string foldTerms = "function(reassociate,instcombine)";
	const auto withoutSCCP = compileSeconds(foldTerms);
	REQUIRE(compileSeconds("ipsccp," + foldTerms) < 4 * withoutSCCP);
	REQUIRE(compileSeconds("function(sccp)," + foldTerms) < 4 * withoutSCCP);
}

#if defined(__x86_64__)
namespace {

val<double> fewConstants(val<double> x) {
	return x * 3.25 + 7.5;
}

} // namespace

TEST_CASE("MLIR code: a constant is addressed relative to the code") {
	auto engine = NautilusEngine(mlirOptions());
	auto function = engine.registerFunction(fewConstants);
	REQUIRE(function(2.0) == 14.0);
	// The large code model starts with `movabs rax, <address of the constant>` (48 B8). The function is a handful of
	// instructions, so its first 16 bytes are code.
	auto& executable = const_cast<compiler::Executable&>(*function.getExecutable());
	const auto* code = static_cast<const uint8_t*>(executable.getInvocableFunctionPtr("execute"));
	for (int i = 0; i + 1 < 16; ++i) {
		REQUIRE_FALSE((code[i] == 0x48 && code[i + 1] == 0xB8));
	}
}
#endif

#if defined(__x86_64__) && defined(__linux__)
namespace {

int64_t qualityNative(int64_t a, int64_t b) noexcept {
	return a * 2 + b;
}

val<int64_t> callNative(val<int64_t> a, val<int64_t> b) {
	return invoke(qualityNative, a, b) + int64_t {1};
}

/// The mappings of the process that contain code and no file.
size_t anonymousCodeMappings() {
	std::ifstream maps("/proc/self/maps");
	const std::string content {std::istreambuf_iterator<char>(maps), {}};
	return linesWith(content, {" r-xp 00000000 00:00 0"}) - linesWith(content, {" r-xp 00000000 00:00 0", "["});
}

} // namespace

TEST_CASE("MLIR code: a module is placed within reach of the functions of the executable it calls") {
	const auto callee = reinterpret_cast<uint64_t>(&qualityNative);
	if (callee < (uint64_t {1} << 32)) {
		SKIP("a position-dependent executable has no room below it");
	}
	auto options = mlirOptions();
	options.setOption("dump.before_llvm_optimization", false);
	options.setOption("dump.after_llvm_generation", false);
	auto engine = NautilusEngine(options);

	SECTION("a direct call reaches the callee") {
		auto function = engine.registerFunction(callNative);
		REQUIRE(function(3, 4) == 11);
		auto& executable = const_cast<compiler::Executable&>(*function.getExecutable());
		const auto code = reinterpret_cast<uint64_t>(executable.getInvocableFunctionPtr("execute"));
		REQUIRE((code < callee ? callee - code : code - callee) < (uint64_t {1} << 31));
	}
	SECTION("the memory of released modules is unmapped") {
		const auto compileAndCall = [&engine](int64_t i) {
			auto function = engine.registerFunction(callNative);
			return function(i, 4) == i * 2 + 5;
		};
		REQUIRE(compileAndCall(1));
		const auto before = anonymousCodeMappings();
		std::atomic<int> correct = 0;
		std::vector<std::thread> threads;
		for (int t = 0; t < 4; ++t) {
			threads.emplace_back([&] {
				for (int64_t i = 0; i < 16; ++i) {
					correct += compileAndCall(i) ? 1 : 0;
				}
			});
		}
		for (auto& thread : threads) {
			thread.join();
		}
		REQUIRE(correct == 64);
		REQUIRE(anonymousCodeMappings() <= before);
	}
}
#endif

TEST_CASE("MLIR code: a saturating conversion in a vectorized loop") {
	SECTION("f64 to i8") {
		checkConversion<int8_t, double>();
	}
	SECTION("f64 to i16") {
		checkConversion<int16_t, double>();
	}
	SECTION("f64 to i32") {
		checkConversion<int32_t, double>();
	}
	SECTION("f64 to i64") {
		checkConversion<int64_t, double>();
	}
	SECTION("f64 to u8") {
		checkConversion<uint8_t, double>();
	}
	SECTION("f64 to u16") {
		checkConversion<uint16_t, double>();
	}
	SECTION("f64 to u32") {
		checkConversion<uint32_t, double>();
	}
	SECTION("f32 to i8") {
		checkConversion<int8_t, float>();
	}
	SECTION("f32 to i16") {
		checkConversion<int16_t, float>();
	}
	SECTION("f32 to i32") {
		checkConversion<int32_t, float>();
	}
	SECTION("f32 to u8") {
		checkConversion<uint8_t, float>();
	}
	SECTION("f32 to u16") {
		checkConversion<uint16_t, float>();
	}
	SECTION("f32 to u32") {
		checkConversion<uint32_t, float>();
	}
}

namespace {

// labs is exported from the C library, so dladdr can name it: by any of the aliases at its address, e.g. imaxabs
val<long> callsExportedFunction(val<long> x) {
	return invoke(::labs, x);
}

} // namespace

// Looking up the names of native functions is slow, so only a module that somebody inspects has them.
namespace {

/// The sum of a column, in a loop of which its author says @p attributes.
template <LoopAttributes::Vectorize VECTORIZE, uint16_t UNROLL>
val<int64_t> sumOfColumn(val<int64_t*> data, val<int64_t> n) {
	val<int64_t> sum = 0;
	For(
	    val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum + *(data + i); },
	    LoopAttributes {.vectorize = VECTORIZE, .unroll = UNROLL});
	return sum;
}

} // namespace

TEST_CASE("MLIR code: LLVM is told what the author of a loop wished for it") {
	using Vectorize = LoopAttributes::Vectorize;
	const NautilusEngine engine(mlirOptions());
	std::vector<int64_t> data(1003);
	for (size_t i = 0; i < data.size(); ++i) {
		data[i] = static_cast<int64_t>(i * 7) - 500;
	}
	const int64_t expected = std::accumulate(data.begin(), data.end(), int64_t {0});
	const auto sums = [&](auto& function) {
		for (const size_t n : {size_t {0}, size_t {1}, size_t {7}, data.size()}) {
			if (function(data.data(), static_cast<int64_t>(n)) !=
			    std::accumulate(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(n), int64_t {0})) {
				return false;
			}
		}
		return function(data.data(), static_cast<int64_t>(data.size())) == expected;
	};
	const auto vectors = [](const std::string& ir) {
		return linesWith(ir, {" x i64>"});
	};

	SECTION("nothing said: no annotation, and LLVM decides") {
		auto plain = engine.registerFunction(sumOfColumn<Vectorize::Default, 0>);
		CHECK(sums(plain));
		CHECK(linesWith(llvmIR(plain, "before_llvm_optimization"), {"!llvm.loop"}) == 0);
		CHECK(vectors(llvmIR(plain)) != 0);
	}
	SECTION("a loop that is to stay as it is") {
		auto scalar = engine.registerFunction(sumOfColumn<Vectorize::Disable, 1>);
		CHECK(sums(scalar));
		const auto before = llvmIR(scalar, "before_llvm_optimization");
		CHECK(linesWith(before, {"br ", "!llvm.loop"}) == 1);
		CHECK(linesWith(before, {"llvm.loop.vectorize.enable", "i1 false"}) == 1);
		CHECK(linesWith(before, {"llvm.loop.unroll.disable"}) == 1);
		// one load and one add are all there is
		const auto after = llvmIR(scalar);
		CHECK(vectors(after) == 0);
		CHECK(linesWith(after, {" = load i64"}) == 1);
	}
	SECTION("a loop with four copies of its body and no vectors") {
		auto unrolled = engine.registerFunction(sumOfColumn<Vectorize::Disable, 4>);
		CHECK(sums(unrolled));
		const auto before = llvmIR(unrolled, "before_llvm_optimization");
		CHECK(linesWith(before, {"llvm.loop.unroll.count", "i32 4"}) == 1);
		CHECK(linesWith(before, {"llvm.loop.unroll.disable"}) == 0);
		const auto after = llvmIR(unrolled);
		CHECK(vectors(after) == 0);
		// four in the loop, and those of the loop for the rows that are left
		CHECK(linesWith(after, {" = load i64"}) >= 4);
	}
	SECTION("a loop that asks for vectors") {
		auto asked = engine.registerFunction(sumOfColumn<Vectorize::Enable, 0>);
		CHECK(sums(asked));
		const auto before = llvmIR(asked, "before_llvm_optimization");
		CHECK(linesWith(before, {"llvm.loop.vectorize.enable", "i1 true"}) == 1);
		CHECK(linesWith(before, {"llvm.loop.unroll"}) == 0);
		CHECK(vectors(llvmIR(asked)) != 0);
	}
}

TEST_CASE("MLIR names native callees only when the module is inspected") {
	struct Case {
		const char* description;
		std::vector<std::pair<std::string, bool>> settings;
		bool resolved;
	};
	const auto testCase = GENERATE(values<Case>({
	    {"default", {}, false},
	    {"debug", {{"debug", true}}, true},
	    {"explicitly on", {{"engine.resolveFunctionNames", true}}, true},
	    {"explicitly off under debug", {{"debug", true}, {"engine.resolveFunctionNames", false}}, false},
	    {"normalized only", {{"engine.normalizeFunctionNames", true}}, false},
	}));
	INFO(testCase.description);
	auto options = mlirOptions();
	for (const auto& [name, value] : testCase.settings) {
		options.setOption(name, value);
	}
	auto function = NautilusEngine(options).registerFunction(callsExportedFunction);
	CHECK(function(-5) == 5);
	const auto ir = llvmIR(function, "before_llvm_optimization");
	INFO(ir);
	// the names the lowering makes up: from the address, or normalized
	const auto generated = linesWith(ir, {"call ", "@nautilus_ext_"}) + linesWith(ir, {"call ", "@runtimeFunc"});
	CHECK(linesWith(ir, {"call ", "@"}) == 1);
	CHECK(generated == (testCase.resolved ? 0 : 1));
}

} // namespace nautilus::engine

#endif // ENABLE_TRACING && ENABLE_MLIR_BACKEND
