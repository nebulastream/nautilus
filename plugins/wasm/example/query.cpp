// Traces a query and writes it as a WebAssembly module, for query.mjs and index.html (README.md).
//
//   nautilus-wasm-query query.wasm
#include <cstdint>
#include <fstream>
#include <iostream>
#include <nautilus/Engine.hpp>
#include <nautilus/Symbols.hpp>
#include <nautilus/wasm/wasm.hpp>

using namespace nautilus;

/// What the query calls while it runs. Here it is only a name: in WebAssembly, the function that JavaScript supplies.
static void progress(int64_t /*rows*/) {
}

/// SELECT region, SUM(price * (1 - discount)) FROM sales WHERE discount <= :maxDiscount GROUP BY region
///
/// The columns are arrays of `rows` values, and `revenue` has an element for each region. Returns the rows that pass
/// the filter.
val<int64_t> revenueByRegion(val<const uint8_t*> region, val<const double*> price, val<const double*> discount,
                             val<int64_t> rows, val<double> maxDiscount, val<double*> revenue) {
	val<int64_t> matches = 0;
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		if (discount[i] <= maxDiscount) {
			const val<uint8_t> group = region[i];
			revenue[group] = revenue[group] + price[i] * (1.0 - discount[i]);
			matches = matches + 1;
		}
		if ((i & 0xFFFFF) == 0xFFFFF) {
			invoke(progress, i + 1);
		}
	}
	return matches;
}

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: nautilus-wasm-query <output.wasm>\n";
		return 2;
	}
	SymbolTable symbols;
	symbols.add("progress", &progress); // the name under which the module imports it

	const engine::NautilusEngine engine;
	auto module = engine.createModule();
	module.registerFunction("revenueByRegion", revenueByRegion);
	const auto binary = wasm::compileModule(module.compile(), symbols.namer());
	std::cout << binary.toString();

	std::ofstream file(argv[1], std::ios::binary);
	file.write(reinterpret_cast<const char*>(binary.bytes.data()), static_cast<std::streamsize>(binary.bytes.size()));
	if (!file.flush()) {
		std::cerr << "cannot write " << argv[1] << "\n";
		return 1;
	}
	return 0;
}
