// The `inline_` benchmarks of nautilus-benchmarks: code that calls marked functions, inlined and called, and what the
// inlining adds to a compile.
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/inline.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace nautilus::engine {
namespace {

NAUTILUS_INLINE int32_t inlineSquare(int32_t x) noexcept {
	return x * x + 1;
}

NAUTILUS_INLINE int32_t inlineSumOfSquares(int32_t* values, int64_t count) noexcept {
	int32_t sum = 0;
	for (int64_t i = 0; i < count; ++i) {
		sum += values[i] * values[i];
	}
	return sum;
}

NAUTILUS_INLINE int32_t inlineSumOfVector(int32_t size, int32_t value) {
	const std::vector<int32_t> values(static_cast<size_t>(size), value);
	int32_t sum = 0;
	for (const auto element : values) {
		sum += element;
	}
	return sum;
}

/// A call per element: the loop is vectorized only if the function is inlined.
val<int32_t> scalarHelper(val<int32_t*> values, val<int64_t> count) {
	val<int32_t> sum = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		sum = sum + invoke(inlineSquare, val<int32_t>(values[i]));
	}
	return sum;
}

/// The loop is in the called function: it is vectorized for the CPU of the JIT only if the function is inlined.
val<int32_t> loopHelper(val<int32_t*> values, val<int64_t> count) {
	return invoke(inlineSumOfSquares, values, count);
}

/// An allocation per element that is not needed once the size is known.
val<int32_t> allocatingHelper(val<int32_t*> values, val<int64_t> count) {
	val<int32_t> sum = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		sum = sum + invoke(inlineSumOfVector, val<int32_t>(4), val<int32_t>(values[i]));
	}
	return sum;
}

Options optionsFor(bool inlined) {
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("mlir.eager_compilation", true);
	options.setOption("mlir.inline_invoke_calls", inlined);
	return options;
}

} // namespace

TEST_CASE("Inlining Benchmark") {
	const std::vector<std::pair<std::string, val<int32_t> (*)(val<int32_t*>, val<int64_t>)>> kernels {
	    {"scalar", scalarHelper}, {"loop", loopHelper}, {"alloc", allocatingHelper}};
	std::vector<int32_t> values(8192, 7);
	for (const bool inlined : {false, true}) {
		const NautilusEngine engine(optionsFor(inlined));
		const std::string suffix = inlined ? "_inlined" : "_called";
		for (const auto& [name, kernel] : kernels) {
			auto function = engine.registerFunction(kernel);
			BENCHMARK("inline_exec_" + name + suffix) {
				return function(values.data(), static_cast<int64_t>(values.size()));
			};
		}
		BENCHMARK("inline_comp_scalar" + suffix) {
			return engine.registerFunction(scalarHelper);
		};
	}
}

} // namespace nautilus::engine
