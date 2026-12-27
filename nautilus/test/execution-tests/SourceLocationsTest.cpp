#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#ifdef ENABLE_TRACING
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#endif

// `tracing.sourceLocations` (TracingReportTest has the NIR): the dumps of every backend name the line of C++ the code
// comes from, and the code is the same as without.

namespace nautilus::engine {

#if defined(ENABLE_TRACING) && defined(ENABLE_COMPILER)

namespace {

int productLine = 0;

val<int64_t> sumOfProducts(val<int64_t*> a, val<int64_t*> b, val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		productLine = __LINE__ + 1;
		sum = sum + a[i] * b[i];
	}
	return sum;
}

/// Whether this build can read the line of a return address: it needs ENABLE_STACKTRACE and a DWARF reader.
__attribute__((noinline)) bool hasLineTables() {
	tracing::SourceLocationResolver resolver;
	return resolver.resolve(reinterpret_cast<uint64_t>(__builtin_return_address(0)) - 1).line != 0;
}

std::string readFile(std::string_view path) {
	std::ifstream file {std::string(path)};
	return {std::istreambuf_iterator<char>(file), {}};
}

/// The assembly without the comments at the end of its lines.
std::string withoutNotes(const std::string& listing) {
	std::istringstream in(listing);
	std::string result;
	for (std::string line; std::getline(in, line);) {
		line.resize(std::min(line.find("; "), line.size()));
		line.resize(line.find_last_not_of(' ') + 1);
		result += line + "\n";
	}
	return result;
}

/// The dump of the generated code that names source lines.
std::string codeDump(const std::string& backend) {
	return backend == "mlir"     ? "after_mlir_lowering"
	       : backend == "cpp"    ? "after_c_generation"
	       : backend == "asmjit" ? "after_asmjit_assembly"
	                             : "after_tbc_generation";
}

} // namespace

TEST_CASE("Dumps name the source line of the code") {
	for (const auto& backend : testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			const auto compile = [&](bool locations) {
				auto engine = testing::makeEngine(backend, [&](engine::Options& options) {
					options.setOption("dump.all", true);
					options.setOption("dump.console", false);
					options.setOption("tracing.sourceLocations", locations);
				});
				auto fn = engine.registerFunction(sumOfProducts);
				int64_t a[] = {3, -1, 4}, b[] = {1, 5, -9};
				CHECK(fn(a, b, 3) == -38);
				return readFile(fn.getExecutable()->getGeneratedFile(codeDump(backend)));
			};
			const auto plainCode = compile(false);
			const auto code = compile(true);
			REQUIRE_FALSE(plainCode.empty());
			if (backend == "asmjit") {
				CHECK(withoutNotes(code) == withoutNotes(plainCode));
			}
			if (!hasLineTables()) {
				return;
			}
			const auto line = "SourceLocationsTest.cpp:" + std::to_string(productLine);
			INFO(code);
			CHECK(plainCode.find(line) == std::string::npos);
			CHECK(code.find(line + "\n") != std::string::npos);
		}
	}
}

#endif

} // namespace nautilus::engine
