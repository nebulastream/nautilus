
#include "PerfFixtureFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include <catch2/catch_all.hpp>
#include <random>
#include <vector>
#ifdef ENABLE_TBC_JIT
namespace nautilus::compiler::tbc::jit {
// Defined in libnautilus; gates the copy-and-patch benchmarks on builds
// that can execute stitched code.
bool jitRuntimeAvailable();
} // namespace nautilus::compiler::tbc::jit
#endif

namespace nautilus::engine {

val<int8_t> addExpression(val<int8_t> x) {
	val<int8_t> y = (int8_t) 2;
	return y + x;
}

val<int32_t> fib(val<int32_t> n) {
	val<int32_t> a = 0, b = 1, c;
	for (val<int> i = 2; i <= n; i = i + 1) {
		c = a + b;
		a = b;
		b = c;
	}
	return b;
}

// Call-heavy kernels: the loop kernels above never leave one function, so
// they cannot show the cost of an internal CALL (through a NautilusFunction)
// or an external CALL_EXT (through invoke() into native code).
val<int64_t> callCalleeBody(val<int64_t> x, val<int64_t> y) {
	return x * 2 + y;
}
static auto callBenchCallee = NautilusFunction {"callBenchCallee", callCalleeBody};

val<int64_t> internalCallLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = callBenchCallee(acc, val<int64_t>(1));
	}
	return acc;
}

int64_t nativeAdd(int64_t a, int64_t b) noexcept {
	return a + b;
}

val<int64_t> externalCallLoop(val<int32_t> n) {
	val<int64_t> acc = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		acc = invoke(nativeAdd, acc, val<int64_t>(1));
	}
	return acc;
}

val<int32_t> sum(val<int32_t*> array, val<int32_t> length) {
	val<int32_t> sum = val<int32_t>(0);
	for (val<int32_t> i = 0; i < length; i = i + 1) {
		val<int32_t> value = array[i];
		sum = sum + value;
	}
	return sum;
}

// Loops over columns, which `simd.vectorize` is about: a selection that appends the row numbers it keeps, and a
// filtered sum of products in row order.
val<int64_t> selectRows(val<int32_t*> column, val<int64_t*> out, val<int64_t> rows, val<int32_t> bound) {
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		if (column[i] < bound) {
			out[kept] = i;
			kept = kept + 1;
		}
	}
	return kept;
}

val<double> filteredSum(val<int32_t*> column, val<double*> price, val<double*> discount, val<int64_t> rows,
                        val<int32_t> bound) {
	val<double> sum = 0.0;
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		if (column[i] < bound) {
			sum = sum + price[i] * discount[i];
		}
	}
	return sum;
}

void runAddBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(addExpression);
	meter.measure([&] { return func(42); });
}

void runFibBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(fib);
	meter.measure([&] { return func(15000); });
}

void runArraySumBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(sum);
	auto size = 1024 * 1024 * 10;
	auto buffer = (int32_t*) malloc(size);
	meter.measure([&] { return func(buffer, size / sizeof(int32_t)); });
}

void runInternalCallBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(internalCallLoop);
	meter.measure([&] { return func(10000); });
}

void runExternalCallBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(externalCallLoop);
	meter.measure([&] { return func(10000); });
}

// The Finding-7 fixture from the perf jitdump work (see
// test/common/PerfFixtureFunctions.hpp): nested regions, an internal
// Nautilus-to-Nautilus call, an external invoke() call, and a data-dependent
// multi-block loop body -- the first fixture in this file with a
// realistically composite shape rather than one isolating a single feature,
// so it is worth tracking for compile time and runtime regardless of the
// perf work it was built for.
void runPerfCompositeBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(perfCompositeKernel);
	std::vector<int64_t> data(256);
	for (size_t i = 0; i < data.size(); ++i) {
		data[i] = static_cast<int64_t>(i) - 128;
	}
	meter.measure([&] { return func(data.data(), static_cast<int32_t>(data.size()), 50); });
}

constexpr int64_t COLUMN_ROWS = 32 * 1024;

/// Numbers below 100 without an order that a branch predictor could learn.
std::vector<int32_t> randomColumn() {
	std::mt19937 random(1);
	std::vector<int32_t> column(COLUMN_ROWS);
	for (auto& value : column) {
		value = static_cast<int32_t>(random() % 100);
	}
	return column;
}

void runSelectRowsBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(selectRows);
	auto column = randomColumn();
	std::vector<int64_t> out(COLUMN_ROWS);
	meter.measure([&] { return func(column.data(), out.data(), COLUMN_ROWS, 50); });
}

void runFilteredSumBenchmark(Catch::Benchmark::Chronometer& meter, Options& options) {
	auto engine = engine::NautilusEngine(options);
	auto func = engine.registerFunction(filteredSum);
	auto column = randomColumn();
	std::vector<double> price(COLUMN_ROWS, 12.5), discount(COLUMN_ROWS, 0.05);
	meter.measure([&] { return func(column.data(), price.data(), discount.data(), COLUMN_ROWS, 50); });
}

static auto benchmarks =
    std::vector<std::tuple<std::string, std::function<void(Catch::Benchmark::Chronometer& meter, Options& options)>>> {
        {"add", runAddBenchmark},
        {"fibonacci", runFibBenchmark},
        {"sum", runArraySumBenchmark},
        {"internalCall", runInternalCallBenchmark},
        {"externalCall", runExternalCallBenchmark},
        {"perfComposite", runPerfCompositeBenchmark},
        {"selectRows", runSelectRowsBenchmark},
        {"filteredSum", runFilteredSumBenchmark},
    };

TEST_CASE("Execution Benchmark") {
	// One configuration per backend, with every optimization this suite
	// knows about switched on: this tracks steady-state production
	// performance rather than the marginal effect of any single flag (that
	// per-flag A/B coverage lives in CompilationStatisticsTest and the
	// *ModeTest execution tests). TBC is the exception -- it gets two
	// configs, interpreted and copy-and-patch JIT, since that split is the
	// point of having the backend. Every workload above (including the two
	// call-heavy kernels) runs against every config below.
	std::vector<std::tuple<std::string, Options>> configs;

#ifdef ENABLE_MLIR_BACKEND
	{
		Options op;
		op.setOption("engine.backend", std::string("mlir"));
		// force synchronous compilation for the MLIR backend.
		op.setOption("mlir.eager_compilation", true);
		configs.emplace_back("mlir", op);
	}
#endif
#ifdef ENABLE_C_BACKEND
	{
		Options op;
		op.setOption("engine.backend", std::string("cpp"));
		configs.emplace_back("cpp", op);
	}
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	{
		Options op;
		op.setOption("engine.backend", std::string("asmjit"));
		op.setOption("ir.enableLICM", true);
		op.setOption("ir.enableLocalCSE", true);
		op.setOption("asmjit.enableBranchFusion", true);
		op.setOption("asmjit.enableConstFolding", true);
		op.setOption("asmjit.enableSelectCmov", true);
		configs.emplace_back("asmjit", op);
	}
#endif
#ifdef ENABLE_TBC_BACKEND
	{
		Options op;
		op.setOption("engine.backend", std::string("tbc"));
		op.setOption("ir.enableLICM", true);
		op.setOption("ir.enableLocalCSE", true);
		op.setOption("tbc.mode", std::string("interp"));
		configs.emplace_back("tbc_interp", op);
	}
#ifdef ENABLE_TBC_JIT
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		Options op;
		op.setOption("engine.backend", std::string("tbc"));
		op.setOption("ir.enableLICM", true);
		op.setOption("ir.enableLocalCSE", true);
		op.setOption("tbc.mode", std::string("jit"));
		configs.emplace_back("tbc_jit", op);
	}
#endif
#endif

#ifdef NAUTILUS_SIMD_PLUGIN
	// the loop vectorizer, off by default, on the backends that have vectors
	for (const auto& [name, op] : std::vector(configs)) {
		if (name == "mlir" || name == "asmjit") {
			configs.emplace_back(name + "_vectorize", op);
			std::get<1>(configs.back()).setOption("simd.vectorize", true);
		}
	}
#endif

	for (auto& [name, op] : configs) {
		for (auto& test : benchmarks) {
			auto func = std::get<1>(test);
			auto testName = std::get<0>(test);
			Catch::Benchmark::Benchmark("exec_" + name + "_" + testName)
			    .operator=([&func, &op](Catch::Benchmark::Chronometer meter) { func(meter, op); });
		}
	}
}

} // namespace nautilus::engine
