#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/specialization/assume.hpp"
#include "nautilus/specialization/plugin.hpp"
#include <catch2/catch_all.hpp>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

TEST_CASE("Specialization plugin: linkable", "[specialization][smoke]") {
	SUCCEED("nautilus-specialization plugin is built and linkable");
}

namespace nautilus::engine {

val<int64_t> everyAssumption(val<int64_t*> a, val<int64_t*> b, val<int64_t> n) {
	nautilus_assume(n > 2);
	nautilus_assume_aligned(a, 8);
	nautilus_assume_noalias(a, b);
	nautilus_assume_range(n, 1, 100);
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		nautilus_assume_nonzero(n - i);
		*a = i;
		sum = sum + *b;
	}
	nautilus_assume_constant(*a, 3);
	return sum + *a;
}

TEST_CASE("assumptions change no result on any backend", "[specialization][assume]") {
	for (const auto& backend : nautilus::testing::availableBackends()) {
		for (const bool fold : {true, false}) {
			DYNAMIC_SECTION(backend << (fold ? "" : ", without folding")) {
				auto engine = nautilus::testing::makeEngine(backend, [&](engine::Options& options) {
					options.setOption("specialization.foldAssumptions", fold);
				});
				auto f = engine.registerFunction(everyAssumption);
				int64_t a = 0, b = 10;
				CHECK(f(&a, &b, 4) == 43);
				CHECK(a == 3);
			}
		}
	}
}

} // namespace nautilus::engine

#ifdef ENABLE_TRACING

namespace nautilus::engine {

static void throwExceptions() {
	throw std::runtime_error("error");
}

val<int32_t> cfWithAssume(val<int32_t> a) {
	nautilus_assume(a > 10);
	if (a > 10) {
		return a + 10;
	} else {
		invoke<void>(throwExceptions);
		return 42;
	}
}

val<int64_t> cfWithAssumeConstant(val<int64_t> a) {
	nautilus_assume_constant(a, 7);
	if (a == 7) {
		return a * 3;
	} else {
		invoke<void>(throwExceptions);
		return 42;
	}
}

val<int64_t> cfWithAssumeRange(val<int64_t> a) {
	nautilus_assume_range(a, 0, 100);
	if (a >= 0 && a <= 100) {
		return a + 1;
	} else {
		invoke<void>(throwExceptions);
		return 42;
	}
}

val<int64_t> cfWithAssumeNonzero(val<int64_t> a) {
	nautilus_assume_nonzero(a);
	if (a != 0) {
		return a + 5;
	} else {
		invoke<void>(throwExceptions);
		return 42;
	}
}

val<int> cfWithAssumeAlignment(val<int32_t*> a) {
	nautilus_assume_aligned(a, 256);
	return *a + 10;
}

val<int32_t> cfWithNoalias(val<int32_t*> a, val<int32_t*> b) {
	nautilus_assume_noalias((val<void*>) a, (val<void*>) b);
	*a = 1;              // store through a
	val<int32_t> r = *b; // load from b - provably independent of *a
	return r + *a;
}

val<int64_t> divideAssumed(val<int64_t> a, val<int64_t> b) {
	nautilus_assume_range(a, 0, 1000000);
	nautilus_assume_range(b, 1, 64);
	return a / b + a % b + a / 16 + a % 16;
}

val<int64_t> sumAligned(val<int64_t*> data, val<int64_t> n) {
	nautilus_assume_aligned(data, 128);
	nautilus_assume_range(n, 1, 100);
	auto address = static_cast<val<uint64_t>>(val<void*>(data));
	val<int64_t> sum = 0;
	if ((address & 63ull) != 0ull) {
		invoke<void>(throwExceptions);
	}
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		nautilus_assume(i < 100);
		if (i >= 100) {
			invoke<void>(throwExceptions);
		}
		sum = sum + data[i];
	}
	return sum;
}

// an assumption on one path must not change what the other one computes
val<int64_t> assumeOnOnePath(val<int64_t> a, val<bool> assumed) {
	val<int64_t> r = 0;
	if (assumed) {
		nautilus_assume_constant(a, 7);
		r = a * 2;
	} else {
		r = a * 3;
	}
	if (a == 7) {
		r = r + 1000;
	}
	return r + a;
}

namespace {

/// The backends whose compiles run the passes of the plugins on NIR.
std::vector<std::string> foldingBackends() {
	std::vector<std::string> backends;
	for (const auto& backend : nautilus::testing::availableBackends()) {
		if (backend == "tbc" || backend == "tbc-jit" || backend == "cpp" || backend == "asmjit") {
			backends.push_back(backend);
		}
	}
	return backends;
}

} // namespace

TEST_CASE("assumptions remove the code they rule out on every backend", "[specialization][assume]") {
	for (const auto& backend : foldingBackends()) {
		for (const bool fold : {true, false}) {
			DYNAMIC_SECTION(backend << (fold ? " folds" : " only drops the hints")) {
				auto engine = nautilus::testing::makeEngine(backend, [&](engine::Options& options) {
					options.setOption("specialization.foldAssumptions", fold);
				});
				auto condition = engine.registerFunction(cfWithAssume);
				auto constant = engine.registerFunction(cfWithAssumeConstant);
				auto range = engine.registerFunction(cfWithAssumeRange);
				auto nonZero = engine.registerFunction(cfWithAssumeNonzero);
				REQUIRE(condition(42) == 52);
				REQUIRE(constant(7) == 21);
				REQUIRE(range(50) == 51);
				REQUIRE(nonZero(3) == 8);
				// Violated assumptions are undefined behavior; here they show that the check is gone.
				if (fold) {
					REQUIRE(condition(0) == 10);
					REQUIRE(constant(0) == 21);
					REQUIRE(range(-1) == 0);
					REQUIRE(nonZero(0) == 5);
				} else {
					REQUIRE_THROWS(condition(0));
					REQUIRE_THROWS(constant(0));
					REQUIRE_THROWS(range(-1));
					REQUIRE_THROWS(nonZero(0));
				}
			}
		}
	}
}

TEST_CASE("assumptions do not change the result where they hold", "[specialization][assume]") {
	nautilus::testing::forEachBackend([](engine::NautilusEngine& engine) {
		auto condition = engine.registerFunction(cfWithAssume);
		REQUIRE(condition(11) == 21);
		REQUIRE(condition(std::numeric_limits<int32_t>::max() - 10) == std::numeric_limits<int32_t>::max());

		auto divide = engine.registerFunction(divideAssumed);
		for (int64_t a : {0, 1, 15, 16, 17, 999, 1000000}) {
			for (int64_t b : {1, 2, 3, 7, 64}) {
				REQUIRE(divide(a, b) == a / b + a % b + a / 16 + a % 16);
			}
		}

		alignas(128) int64_t data[100];
		int64_t sum = 0;
		for (int64_t i = 0; i < 100; ++i) {
			data[i] = i * i;
			sum += data[i];
		}
		auto aligned = engine.registerFunction(sumAligned);
		REQUIRE(aligned(data, 100) == sum);
		REQUIRE(aligned(data, 1) == 0);

		auto onePath = engine.registerFunction(assumeOnOnePath);
		REQUIRE(onePath(7, true) == 1021);
		REQUIRE(onePath(7, false) == 1028);
		REQUIRE(onePath(5, false) == 20);

		auto noalias = engine.registerFunction(cfWithNoalias);
		int32_t x = 0, y = 7;
		REQUIRE(noalias(&x, &y) == 8);
	});
}

TEST_CASE("the statistics report what the assumptions were good for", "[specialization][assume]") {
	for (const auto& backend : foldingBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			auto module = engine.createModule();
			module.registerFunction<val<int64_t>(val<int64_t>, val<int64_t>)>("divide", divideAssumed);
			auto compiled = module.compile();
			REQUIRE(compiled.getFunction<int64_t(int64_t, int64_t)>("divide")(100, 7) == 14 + 2 + 6 + 4);
			const auto statistics = compiled.getStatistics();
			REQUIRE(statistics != nullptr);
			auto counter = [&](const char* key) {
				const auto* value = statistics->find(key);
				return value == nullptr ? int64_t {0} : std::get<int64_t>(*value);
			};
			REQUIRE(counter("specialization.assumptions") == 2);
			REQUIRE(counter("specialization.uncheckedDivisions") >= 2);
			REQUIRE(counter("specialization.reducedDivisions") == 4);
		}
	}
}

#if defined(ENABLE_MLIR_BACKEND) && !defined(__APPLE__)
TEST_CASE("MLIR Intrinsic Function Test") {
	for (auto useIntrinsics : {false, true}) {
		DYNAMIC_SECTION("useIntrinsics:" << useIntrinsics) {
			auto engine = nautilus::testing::makeEngine("mlir", [&](engine::Options& options) {
				options.setOption("dump.after_mlir_generation", true);
				options.setOption("dump.console", true);
				options.setOption("mlir.enableIntrinsics", useIntrinsics);
				options.setOption("mlir.enableMultithreading", false);
			});

			SECTION("cfWithAssume") {
				auto f = engine.registerFunction(cfWithAssume);
				if (useIntrinsics) {
					REQUIRE(f(42) == 52);
					// the compiled version with intrinsics should optimize away the else branch
					REQUIRE(f(0) == 10);
				} else {
					REQUIRE(f(42) == 52);
					REQUIRE_THROWS(f(0));
				}
			}
			SECTION("cfWithAssumeConstant") {
				auto f = engine.registerFunction(cfWithAssumeConstant);
				if (useIntrinsics) {
					REQUIRE(f(7) == 21);
					// with intrinsics, the optimizer folds `a` to the asserted constant 7,
					// so even passing 0 returns 7 * 3 = 21 (undefined behavior is exploited)
					REQUIRE(f(0) == 21);
				} else {
					REQUIRE(f(7) == 21);
					REQUIRE_THROWS(f(0));
				}
			}
			SECTION("cfWithAssumeRange") {
				auto f = engine.registerFunction(cfWithAssumeRange);
				if (useIntrinsics) {
					REQUIRE(f(50) == 51);
					REQUIRE(f(-1) == 0);
				} else {
					REQUIRE(f(50) == 51);
					REQUIRE_THROWS(f(-1));
				}
			}
			SECTION("cfWithAssumeNonzero") {
				auto f = engine.registerFunction(cfWithAssumeNonzero);
				if (useIntrinsics) {
					REQUIRE(f(3) == 8);
					REQUIRE(f(0) == 5);
				} else {
					REQUIRE(f(3) == 8);
					REQUIRE_THROWS(f(0));
				}
			}

			SECTION("cfWithNoalias") {
				// The separate_storage hint is a compile-time no-op for the
				// observable result; verify the intrinsic lowers and runs.
				auto f = engine.registerFunction(cfWithNoalias);
				int32_t x = 0;
				int32_t y = 7;
				REQUIRE(f(&x, &y) == 8); // r (==7) + *a (==1)
				REQUIRE(x == 1);
			}
		}
	}
}

#endif

#ifdef NAUTILUS_SIMD_PLUGIN
/// The assumption decides the branch in the loop and stands ahead of it, so the pass that consumes it sees the vector
/// loop that `simd.vectorize` made.
val<int64_t> selectWithAssumption(val<int32_t*> column, val<int64_t*> out, val<int64_t> rows, val<int64_t> mode) {
	nautilus_assume_range(mode, 0, 3);
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		if (column[i] < 50) {
			val<int64_t> value = i * 2;
			if (mode > 7) {
				value = value + 1;
			}
			out[kept] = value;
			kept = kept + 1;
		}
	}
	return kept;
}

/// The same with the assumption in the loop: a call for every row, so the loop stays as it is.
val<int64_t> assumeForEveryRow(val<int32_t*> column, val<int64_t*> out, val<int64_t> rows, val<int64_t>) {
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		nautilus_assume(i >= 0);
		if (column[i] < 50) {
			out[kept] = i * 2;
			kept = kept + 1;
		}
	}
	return kept;
}

TEST_CASE("assumptions and the loop vectorizer", "[specialization][vectorize]") {
	std::vector<int32_t> column(203);
	std::vector<int64_t> expected;
	for (size_t i = 0; i < column.size(); ++i) {
		column[i] = static_cast<int32_t>(i * 37 % 101);
		if (column[i] < 50) {
			expected.push_back(static_cast<int64_t>(i) * 2);
		}
	}
	const bool everyRow = GENERATE(false, true);
	const std::string isa = GENERATE("auto", "scalar");
	bool onNir = true; // (the 0.3 pipeline has no vectorizer)
	const auto vectorize = [&](Options& options) {
		onNir = options.getOptionOrDefault("tracing.nirTracer", true);
		options.setOption("simd.vectorize", true);
		options.setOption("simd.isa", isa);
		options.setOption("ir.runOptimizationPasses", true);
	};
	const auto body = [&](NautilusEngine& engine) {
		auto select = engine.registerFunction(everyRow ? assumeForEveryRow : selectWithAssumption);
		std::vector<int64_t> out(column.size());
		const auto kept = select(column.data(), out.data(), static_cast<int64_t>(column.size()), int64_t {2});
		out.resize(static_cast<size_t>(kept));
		INFO(isa);
		REQUIRE(out == expected);
		const auto statistics = select.getStatistics();
		const auto* decisions = statistics->find("irPasses.simd.vectorize.decisions");
		if (isa == "scalar" && onNir) {
			REQUIRE(decisions != nullptr);
			const auto text = std::get<std::string>(*decisions);
			INFO(text);
			REQUIRE((text.find("not vectorized") != std::string::npos) == everyRow);
		}
	};
	nautilus::testing::forEachBackend(body, false, vectorize);
}
#endif

} // namespace nautilus::engine
#endif
