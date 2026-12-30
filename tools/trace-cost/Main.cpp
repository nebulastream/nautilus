// Tracing time of the functions of Nautilus's tracing benchmark and of two functions with expensive C++ on one side of a
// branch, per configuration of what a pass does after a merge: pause (checks off), follow without a purpose
// (`tracing.followAfterMerge=always`) with each `tracing.followSteering`, and the checks on. Prints one JSON line per
// function and configuration: the median of `tracing.ms` over the repetitions and the counters of the tracer.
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

volatile uint64_t sink;
/// C++ work without a traced operation: about a millisecond
void hostWork() {
	uint64_t s = 0;
	for (uint64_t i = 0; i < 2000000; ++i) {
		s += i * i;
		sink = s;
	}
}

/// The last pass flips the inner branch of the first `if` and merges before the second one, with no branch left open:
/// it crosses the second `if` without a purpose. One side of it runs hostWork, the other side has more traced
/// operations.
val<int64_t> heavyOnTrue(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 0) {
		r = r + 1;
	} else {
		if (x < -3) {
			r = r + 7;
		}
	}
	if (x > 5) {
		hostWork();
		r = r + 2;
	} else {
		r = r + 3;
		r = r + 4;
		r = r + 5;
		r = r + 6;
	}
	return r;
}
/// The same with the expensive side as the false side
val<int64_t> heavyOnFalse(val<int64_t> x) {
	val<int64_t> r = 0;
	if (x > 0) {
		r = r + 1;
	} else {
		if (x < -3) {
			r = r + 7;
		}
	}
	if (x <= 5) {
		r = r + 3;
		r = r + 4;
		r = r + 5;
		r = r + 6;
	} else {
		hostWork();
		r = r + 2;
	}
	return r;
}

struct Config {
	const char* name;
	bool checks;
	const char* follow;
	const char* steering;
};
constexpr Config CONFIGS[] = {
    {"pause", false, "purpose", "none"},          {"always-none", false, "always", "none"},
    {"always-cycles", false, "always", "cycles"}, {"always-operations", false, "always", "operations"},
    {"checks", true, "purpose", "none"},
};

template <typename Fn>
void measure(const char* name, Fn fn, int repetitions) {
	for (const auto& config : CONFIGS) {
		const bool checks = config.checks;

		std::vector<double> ms;
		int64_t iterations = 0, replayed = 0, paused = 0;
		for (int i = 0; i < repetitions; ++i) {
			engine::Options options;
			options.setOption("engine.backend", std::string("tbc"));
			options.setOption("tracing.checkOperands", checks);
			options.setOption("tracing.checkDivergence", checks);
			options.setOption("tracing.exploreSeed", 0);
			options.setOption("tracing.followAfterMerge", std::string(config.follow));
			options.setOption("tracing.followSteering", std::string(config.steering));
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
		std::printf("{\"function\":\"%s\",\"config\":\"%s\",\"checks\":%s,\"medianMs\":%.4f,\"minMs\":%.4f,\"iterations\":%lld,"
		            "\"replayed\":%lld,\"paused\":%lld}\n",
		            name, config.name, checks ? "true" : "false", ms[ms.size() / 2], ms.front(), (long long) iterations,
		            (long long) replayed, (long long) paused);
		std::fflush(stdout);
	}
}

} // namespace

int main(int argc, char** argv) {
	const int repetitions = argc > 1 ? std::atoi(argv[1]) : 21;
	using namespace nautilus::engine;
	// An optional second argument selects one function by name
	const std::string only = argc > 2 ? argv[2] : "";
	const auto measure = [&](const char* name, auto fn, int reps) {
		if (only.empty() || only == name) {
			::measure(name, fn, reps);
		}
	};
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
	measure("heavyOnTrue", heavyOnTrue, repetitions);
	measure("heavyOnFalse", heavyOnFalse, repetitions);
}
