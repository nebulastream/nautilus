// Traces one function of the tracing corpus a number of times and does nothing else, so that a profiler (callgrind)
// sees the tracer alone: `nautilus-tracing-corpus [function[:N] [reps [mode]]]`; mode `nirconv` adds
// the conversion to SSA to the tracer; `conv` traces once and converts `reps` times, so that a profiler sees the
// conversion alone.
#include "CompileKernels.hpp"
#include "DistinctSitesFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "TracingUtil.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>

using namespace nautilus;
using namespace nautilus::engine;

int main(int argc, char** argv) {
	std::map<std::string, std::function<void()>> corpus {
	    {"distinctSites1024", engine::details::createFunctionWrapper(distinctSites1024)},
	    {"chainedIf100", engine::details::createFunctionWrapper(chainedIf100)},
	};
	// the kernels of the compile-time harness: `name` or `name:N` (the size of the kernel, default 500)
	using namespace compile_kernels;
	auto kernel = [&](const char* name, auto fn) {
		corpus[name] = engine::details::createFunctionWrapper(fn);
	};
	kernel("add", addExpression);
	kernel("fib", fib);
	kernel("sum", sumArr);
	kernel("internalCallLoop", internalCallLoop);
	kernel("straight", straight);
	kernel("calls", calls);
	kernel("chainedIf", chainedIf);
	kernel("chainedIfElse", chainedIfElse);
	kernel("chainedIfRegion", chainedIfRegion);
	kernel("loopBody", loopBody);
	std::string name = argc > 1 ? argv[1] : "distinctSites1024";
	kernelSize = 500;
	if (const auto colon = name.find(':'); colon != std::string::npos) {
		kernelSize = std::atoi(name.c_str() + colon + 1);
		name.resize(colon);
	}
	int reps = argc > 2 ? std::atoi(argv[2]) : 1;
	auto it = corpus.find(name);
	if (it == corpus.end()) {
		std::fprintf(stderr, "unknown function '%s'\n", name.c_str());
		return 1;
	}
	// mode: "" or "nir" the tracer (including the write-out to a module); "nirconv" the tracer and the conversion to
	// SSA; "conv" the conversion
	const std::string mode = argc > 3 ? argv[3] : "";
	if (mode != "" && mode != "nir" && mode != "nirconv" && mode != "conv") {
		std::fprintf(stderr, "unknown mode '%s'\n", mode.c_str());
		return 1;
	}
	if (mode == "conv") {
		common::Arena arena;
		std::list<compiler::CompilableFunction> functions;
		functions.emplace_back("execute", it->second);
		auto traced = tracing::nirtrace::NirTracer::Trace(functions, engine::Options {}, arena);
		size_t emitted = 0;
		uint64_t hash = 0xcbf29ce484222325ull; // FNV-1a of the printed result: the output must not change
		std::vector<double> microseconds;
		for (int i = 0; i < reps; ++i) {
			const auto start = std::chrono::steady_clock::now();
			auto ssa = conversion::convert(traced.module);
			microseconds.push_back(
			    std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
			emitted += ssa.insts.size();
			if (i + 1 == reps) {
				for (const unsigned char c : nir::print(ssa)) {
					hash = (hash ^ c) * 0x100000001b3ull;
				}
			}
		}
		std::sort(microseconds.begin(), microseconds.end());
		std::printf(
		    "%s: %llu operations, %zu instructions converted, min %.1f us, median %.1f us, output hash %016llx\n",
		    name.c_str(), static_cast<unsigned long long>(traced.statistics.operations),
		    emitted / (reps > 0 ? reps : 1), microseconds.empty() ? 0.0 : microseconds.front(),
		    microseconds.empty() ? 0.0 : microseconds[microseconds.size() / 2], static_cast<unsigned long long>(hash));
		return 0;
	}
	uint64_t operations = 0, snapshots = 0;
	for (int i = 0; i < reps; ++i) {
		common::Arena arena;
		std::list<compiler::CompilableFunction> functions;
		functions.emplace_back("execute", it->second);
		auto result = tracing::nirtrace::NirTracer::Trace(functions, engine::Options {}, arena);
		operations = result.statistics.operations;
		snapshots = result.statistics.snapshots;
		if (mode == "nirconv" && conversion::convert(result.module).insts.empty()) {
			return 2;
		}
	}
	std::printf("%s: %llu operations, %llu snapshots\n", name.c_str(), static_cast<unsigned long long>(operations),
	            static_cast<unsigned long long>(snapshots));
	return 0;
}
