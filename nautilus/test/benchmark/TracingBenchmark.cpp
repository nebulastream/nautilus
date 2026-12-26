
#include "BoolOperations.hpp"
#include "CastFunctions.hpp"
#include "ControlFlowFunctions.hpp"
#include "DistinctSitesFunctions.hpp"
#include "EnumFunction.hpp"
#include "ExpressionFunctions.hpp"
#include "LoopFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "PointerFunctions.hpp"
#include "RunctimeCallFunctions.hpp"
#include "StaticLoopFunctions.hpp"
#include "TracingUtil.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <catch2/catch_all.hpp>
#include <list>
#ifdef ENABLE_TBC_JIT
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#endif

namespace nautilus::engine {

static auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
    {"add", details::createFunctionWrapper(int8AddExpression)},
    {"ifThenElse", details::createFunctionWrapper(ifThenCondition)},
    {"deeplyNestedIfElse", details::createFunctionWrapper(deeplyNestedIfElseIfCondition)},
    {"loop", details::createFunctionWrapper(sumLoop)},
    {"ifInsideLoop", details::createFunctionWrapper(ifInsideLoop)},
    {"loopDirectCall", details::createFunctionWrapper(loopDirectCall)},
    {"pointerLoop", details::createFunctionWrapper(sumArray)},
    {"staticLoop", details::createFunctionWrapper(staticLoop)},
    {"fibonacci", details::createFunctionWrapper(fibonacci)},
    {"gcd", details::createFunctionWrapper(gcd)},
    {"nestedIf10", details::createFunctionWrapper(nestedIf10)},
    {"nestedIf100", details::createFunctionWrapper(nestedIf100)},
    {"chainedIf10", details::createFunctionWrapper(chainedIf10)},
    {"chainedIf100", details::createFunctionWrapper(chainedIf100)},
    {"chainedIf10Region", details::createFunctionWrapper(chainedIf10Region)},
    {"chainedIf100Region", details::createFunctionWrapper(chainedIf100Region)},
    {"distinctSites1024", details::createFunctionWrapper(distinctSites1024)},
};

static nir::Module traceExecute(const std::function<void()>& func, common::Arena& arena) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", func);
	return std::move(tracing::nirtrace::NirTracer::Trace(functions, engine::Options(), arena).module);
}

TEST_CASE("Tracing Benchmark") {
	// Route every sample's arena through a single ArenaPool so chunk memory
	// is recycled across samples (and across the many iterations within each
	// sample).  This matches the intended Engine/JIT integration where a
	// long-lived ArenaPool serves many compilations.
	for (auto& [name, func] : tests) {
		// The "completing_trace_" prefix is kept so results stay comparable with the
		// published benchmark history.
		auto benchName = "completing_trace_" + name;
		common::ArenaPool pool;
		Catch::Benchmark::Benchmark(std::string(benchName))
		    .operator=([&func, &pool](Catch::Benchmark::Chronometer meter) {
			    meter.measure([&func, &pool] {
				    auto arena = pool.acquire();
				    return traceExecute(func, *arena).insts.size();
			    });
		    });
	}
}

// The conversion of the trace to SSA with everything it folds and merges on the way. The `ir_` prefix is that of the
// published benchmark history.
TEST_CASE("IR Creation Benchmark") {
	for (auto& [name, func] : tests) {
		common::Arena arena;
		const auto trace = traceExecute(func, arena);
		Catch::Benchmark::Benchmark("ir_" + name).operator=([&trace](Catch::Benchmark::Chronometer meter) {
			// The conversion only reads the trace, so every iteration converts the same one.
			meter.measure([&] { return conversion::convert(trace); });
		});
	}
}

TEST_CASE("Backend Compilation Benchmark") {

	auto registry = compiler::CompilationBackendRegistry::getInstance();

	std::vector<std::string> backends = {};
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
#ifdef ENABLE_C_BACKEND
	backends.emplace_back("cpp");
#endif
#ifdef ENABLE_TBC_BACKEND
	backends.emplace_back("tbc");
#ifdef ENABLE_TBC_JIT
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		backends.emplace_back("tbc_jit");
	}
#endif
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	backends.emplace_back("asmjit");
#endif
	for (auto& backend : backends) {
		for (auto& test : tests) {
			auto func = std::get<1>(test);
			auto name = std::get<0>(test);

			common::Arena arena;
			compiler::CompilationUnit unit;
			unit.module = std::make_shared<const nir::Module>(conversion::convert(traceExecute(func, arena)));
			Catch::Benchmark::Benchmark("comp_" + backend + "_" + name)
			    .operator=([&unit, &registry, backend](Catch::Benchmark::Chronometer meter) {
				    const std::string backendName = backend == "tbc_jit" ? "tbc" : backend;
				    auto backendBackend = registry->getBackend(backendName);
				    auto op = engine::Options();
				    if (backend == "mlir") {
					    // force compilation for the MLIR backend.
					    op.setOption("mlir.eager_compilation", true);
					    // The runners of the CI have different CPUs, and what LLVM does depends on the CPU it compiles
					    // for: with AVX512BW, its SLP vectorizer takes several times as long for chainedIf100.
					    op.setOption("engine.mlir.targetCpu", std::string("generic"));
				    }
				    op.setOption("engine.backend", backendName);
				    op.setOption("tbc.mode", std::string(backend == "tbc_jit" ? "jit" : "interp"));
				    auto dh = compiler::DumpHandler(op, "");
				    meter.measure([&] { return backendBackend->compile(unit, dh, op); });
			    });
		}
	}
}

} // namespace nautilus::engine
