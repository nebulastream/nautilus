#include "nautilus/config.hpp"

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)

#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>

namespace nautilus::engine {

namespace {

val<int32_t> passPipelineLoop(val<int32_t> n) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		sum = sum + i * 2 + 1;
	}
	return sum;
}

int32_t compileAndRun(const std::string& mlirPipeline, const std::string& llvmPipeline) {
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	// Generate machine code inside compile(), so a pipeline error surfaces there.
	options.setOption("mlir.eager_compilation", true);
	if (!mlirPipeline.empty()) {
		options.setOption("mlir.passPipeline", mlirPipeline);
	}
	if (!llvmPipeline.empty()) {
		options.setOption("llvm.passPipeline", llvmPipeline);
	}
	auto engine = NautilusEngine(options);
	auto module = engine.createModule();
	module.registerFunction("loop", passPipelineLoop);
	auto compiled = module.compile();
	return compiled.getFunction<int32_t(int32_t)>("loop")(10);
}

} // namespace

// Every selection of MLIR and LLVM passes must still compile to a function with
// the same result as the default pipeline: sum_{i<10}(2i + 1) = 100.
TEST_CASE("Selected MLIR and LLVM pass pipelines compile correctly") {
	SECTION("default pipelines") {
		REQUIRE(compileAndRun("", "") == 100);
	}
	SECTION("no MLIR optimization passes") {
		REQUIRE(compileAndRun("none", "") == 100);
	}
	SECTION("MLIR pass list") {
		REQUIRE(compileAndRun("inline,canonicalize,cse,sccp,symbol-dce", "") == 100);
	}
	SECTION("LLVM -O presets") {
		for (const std::string preset : {"default<O0>", "default<O1>", "default<O2>", "default<O3>"}) {
			DYNAMIC_SECTION(preset) {
				REQUIRE(compileAndRun("", preset) == 100);
			}
		}
	}
	SECTION("LLVM pass list") {
		REQUIRE(compileAndRun("", "function(sroa,instcombine,simplifycfg),function(loop-mssa(licm))") == 100);
	}
	SECTION("the short LLVM pipeline") {
		REQUIRE(compileAndRun("", "light") == 100);
	}
	SECTION("both together") {
		REQUIRE(compileAndRun("inline,canonicalize", "default<O2>") == 100);
	}
}

TEST_CASE("Unknown passes are reported instead of ignored") {
	REQUIRE_THROWS(compileAndRun("no-such-mlir-pass", ""));
	REQUIRE_THROWS(compileAndRun("", "no-such-llvm-pass"));
}

} // namespace nautilus::engine

#endif // ENABLE_TRACING && ENABLE_MLIR_BACKEND
