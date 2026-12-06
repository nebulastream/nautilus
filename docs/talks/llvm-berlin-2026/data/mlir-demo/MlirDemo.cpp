#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <nautilus/CompilationStatistics.hpp>
#include <nautilus/Engine.hpp>
#include <nautilus/core.hpp>
#include <nautilus/region.hpp>
#include <string>

using namespace nautilus;

int32_t logValue(int32_t v) {
	return v;
}

val<int32_t> conditionalSum(val<int32_t> size, val<bool*> mask, val<int32_t*> array) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < size; i++) {
		nautilus::region("accumulate", [&]() {
			if (mask[i]) {
				sum += array[i];
			}
		});
	}
	return invoke(logValue, sum);
}

int main(int argc, char* argv[]) {
	engine::Options options;
	options.setOption("engine.backend", "mlir");
	options.setOption("dump.all", argc > 2);
	options.setOption("dump.console", true);
	options.setOption("dump.file", false);
	options.setOption("mlir.eager_compilation", true);
	if (argc > 1 && std::string(argv[1]) == "debug")
		options.setOption("debug", true);
	int reps = argc > 3 ? std::atoi(argv[3]) : 1;
	for (int r = 0; r + 1 < reps; r++) {
		auto e = engine::NautilusEngine(options);
		auto f = e.registerFunction(conditionalSum);
		if (auto st = f.getStatistics())
			std::cout << st->formatReport("demo", "mlir") << std::endl;
	}
	auto engine = engine::NautilusEngine(options);
	auto function = engine.registerFunction(conditionalSum);
	auto mask = new bool[4] {true, true, false, true};
	auto array = new int32_t[4] {1, 2, 3, 4};
	std::cout << "Result: " << function(4, mask, array) << std::endl;
	if (auto st = function.getStatistics())
		std::cout << st->formatReport("demo", "mlir") << std::endl;
	return 0;
}
