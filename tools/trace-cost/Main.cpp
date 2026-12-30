// Tracing time of the functions of Nautilus's tracing benchmark, with the checks of a merge off (a pass pauses after a
// merge when no branch is open) and on (it follows the recording to compare). Prints one JSON line per function and
// configuration: the median of `tracing.ms` over the repetitions and the counters of the tracer.
//
// usage: trace-cost <repetitions>
#include "ControlFlowFunctions.hpp"
#include "DistinctSitesFunctions.hpp"
#include "ExpressionFunctions.hpp"
#include "LoopFunctions.hpp"
#include "NestedIfBenchmarks.hpp"
#include "PointerFunctions.hpp"
#include "RunctimeCallFunctions.hpp"
#include "StaticLoopFunctions.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <nautilus/Engine.hpp>
#include <string>
#include <variant>
#include <vector>

using namespace nautilus;

namespace {

template <typename Fn>
void measure(const char* name, Fn fn, int repetitions) {
	for (const bool checks : {false, true}) {
		std::vector<double> ms;
		int64_t iterations = 0, replayed = 0, paused = 0;
		for (int i = 0; i < repetitions; ++i) {
			engine::Options options;
			options.setOption("engine.backend", std::string("tbc"));
			options.setOption("tracing.checkOperands", checks);
			options.setOption("tracing.checkDivergence", checks);
			options.setOption("tracing.exploreSeed", 0);
			auto engine = engine::NautilusEngine(options);
			auto function = engine.registerFunction(fn);
			const auto stats = function.getStatistics();
			const auto number = [&](const char* key) -> double {
				const auto* value = stats->find(key);
				if (value == nullptr) {
					return -1;
				}
				return std::visit([](auto v) -> double {
					if constexpr (std::is_arithmetic_v<decltype(v)>) {
						return static_cast<double>(v);
					} else {
						return -1;
					}
				}, *value);
			};
			ms.push_back(number("tracing.ms"));
			iterations = static_cast<int64_t>(number("tracing.iterations"));
			replayed = static_cast<int64_t>(number("tracing.replayedOperations"));
			paused = static_cast<int64_t>(number("tracing.pausedOperations"));
		}
		std::sort(ms.begin(), ms.end());
		std::printf("{\"function\":\"%s\",\"checks\":%s,\"medianMs\":%.4f,\"minMs\":%.4f,\"iterations\":%lld,"
		            "\"replayed\":%lld,\"paused\":%lld}\n",
		            name, checks ? "true" : "false", ms[ms.size() / 2], ms.front(), (long long) iterations,
		            (long long) replayed, (long long) paused);
		std::fflush(stdout);
	}
}

} // namespace

int main(int argc, char** argv) {
	const int repetitions = argc > 1 ? std::atoi(argv[1]) : 21;
	using namespace nautilus::engine;
	measure("add", int8AddExpression, repetitions);
	measure("ifThenElse", ifThenCondition, repetitions);
	measure("deeplyNestedIfElse", deeplyNestedIfElseIfCondition, repetitions);
	measure("loop", sumLoop, repetitions);
	measure("ifInsideLoop", ifInsideLoop, repetitions);
	measure("loopDirectCall", loopDirectCall, repetitions);
	measure("pointerLoop", sumArray, repetitions);
	measure("staticLoop", staticLoop, repetitions);
	measure("fibonacci", fibonacci, repetitions);
	measure("gcd", gcd, repetitions);
	measure("nestedIf10", nestedIf10, repetitions);
	measure("nestedIf100", nestedIf100, repetitions);
	measure("chainedIf10", chainedIf10, repetitions);
	measure("chainedIf100", chainedIf100, repetitions);
	measure("distinctSites1024", distinctSites1024, repetitions);
}
