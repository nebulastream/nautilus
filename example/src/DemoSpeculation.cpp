// DemoSpeculation.cpp — functions that specialize themselves for what they see at run time.
//
// The kernel is a filter with everything decided at run time: which comparison, against which constant, and whether
// the column has nulls. Compiled as it is, each row tests all of that. A `SpecializedFunction` records what happens
// during its first calls, is compiled again for exactly that, and checks it with guards. When the workload changes, the
// guards fail, the generic part of the same version takes over, and soon the function is compiled for both.
//
// docs/specialization.md has the guide.

#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <nautilus/Engine.hpp>
#include <nautilus/specialization/plugin.hpp>
#include <nautilus/specialization/specialized_function.hpp>
#include <string>
#include <vector>

using namespace nautilus;

namespace {

enum class Compare : int32_t { Less, Greater, Equal, Divisible };

// The profiles belong to the operator whose code they profile, and must not move while that code is in use.
struct FilterOperator {
	ValueProfile<Compare> compare;
	ValueProfile<int64_t> constant;
	ConditionProfile isNull;

	val<int64_t> count(val<Compare> op, val<int64_t> c, val<int64_t*> values, val<bool*> nulls, val<int64_t> rows) {
		op = compare.speculate(op);
		c = constant.speculate(c);
		val<int64_t> matches = 0;
		for (val<int64_t> i = 0; i < rows; i = i + 1) {
			if (isNull.branch(nulls[i])) {
				continue;
			}
			val<int64_t> x = values[i];
			val<bool> match = false;
			if (op == Compare::Less) {
				match = x < c;
			} else if (op == Compare::Greater) {
				match = x > c;
			} else if (op == Compare::Equal) {
				match = x == c;
			} else {
				match = x % c == 0;
			}
			if (match) {
				matches = matches + 1;
			}
		}
		return matches;
	}
};

template <typename F>
double nanosecondsPerRow(size_t rows, F&& call) {
	constexpr int repetitions = 200;
	const auto start = std::chrono::steady_clock::now();
	for (int i = 0; i < repetitions; ++i) {
		call();
	}
	const std::chrono::duration<double, std::nano> time = std::chrono::steady_clock::now() - start;
	return time.count() / (static_cast<double>(rows) * repetitions);
}

} // namespace

int main(int argc, char* argv[]) {
	engine::Options options;
	if (argc > 1) {
		options.setOption("engine.backend", std::string(argv[1])); // for example asmjit, tbc, cpp or mlir
	}
	const engine::NautilusEngine engine(options);

	constexpr int64_t rows = 10000;
	std::vector<int64_t> values(rows);
	auto nulls = std::make_unique<bool[]>(rows);
	for (int64_t i = 0; i < rows; ++i) {
		values[static_cast<size_t>(i)] = i * 7919 % 1000;
	}

	FilterOperator genericOperator, filter;
	using Count = std::function<val<int64_t>(val<Compare>, val<int64_t>, val<int64_t*>, val<bool*>, val<int64_t>)>;
	auto kernelOf = [](FilterOperator& o) -> Count {
		return [&o](val<Compare> op, val<int64_t> c, val<int64_t*> v, val<bool*> n, val<int64_t> r) {
			return o.count(op, c, v, n, r);
		};
	};
	auto module = engine.createModule();
	module.registerFunction("count", kernelOf(genericOperator));
	auto compiled = [&] {
		const SpecializationContext context(SpecializationMode::Generic); // compiled without looking at the profiles
		return module.compile();
	}();
	auto generic = compiled.getFunction<int64_t(Compare, int64_t, int64_t*, bool*, int64_t)>("count");

	auto specialized =
	    makeSpecialized(engine, kernelOf(filter), {.warmupCalls = 20, .deoptimizationThreshold = 5, .name = "filter"});

	auto phase = [&](const char* name, Compare op, int64_t constant) {
		for (int round = 0; round < 3; ++round) { // profile and adapt; the compilation runs in the background
			for (int i = 0; i < 25; ++i) {
				specialized(op, constant, values.data(), nulls.get(), rows);
			}
			specialized.waitForSpecialization();
		}
		int64_t a = 0, b = 0;
		const auto slow = nanosecondsPerRow(rows, [&] { a = generic(op, constant, values.data(), nulls.get(), rows); });
		const auto fast =
		    nanosecondsPerRow(rows, [&] { b = specialized(op, constant, values.data(), nulls.get(), rows); });
		std::cout << name << ": " << (a == b ? "same result" : "DIFFERENT RESULT") << ", generic " << slow
		          << " ns/row, specialized " << fast << " ns/row\n"
		          << specialized.status().toString(); // what the version that runs relies on, and which guard failed
	};
	phase("x % 8 == 0", Compare::Divisible, 8);
	nulls[17] = true;
	phase("with a null", Compare::Divisible, 8);
	phase("x < 500", Compare::Less, 500);
	return 0;
}
