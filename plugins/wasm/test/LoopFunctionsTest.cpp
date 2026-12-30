// The step before the lowering that makes functions of loops, so that an engine can replace their code while they run.
#include "Backends.hpp"
#include "LoopFunctions.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace nautilus;
using wasm::detail::outlineLoops;

namespace {

nir::Module parse(const std::string& text) {
	auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	return std::move(*parsed.module);
}

void requireValid(const nir::Module& module) {
	std::string problems;
	for (const auto& diagnostic : nir::verify(module)) {
		problems += diagnostic.str() + "\n";
	}
	INFO(problems + nir::print(module));
	REQUIRE(problems.empty());
}

/// The number of functions that outlining adds.
size_t added(const std::string& text) {
	const auto module = parse(text);
	const auto outlined = outlineLoops(module);
	if (!outlined) {
		return 0;
	}
	requireValid(*outlined);
	return outlined->functions.size() - module.functions.size();
}

std::string loopTo(const std::string& end) {
	return R"(^b0(%0: i64):
  br ^b1(0:i64, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = cmp.lt.s %2, )" +
	       end + R"(
  condbr %4, ^b2, ^b3
^b2:
  %6 = add %3, %2
  %7 = add %2, 1:i64
  br ^b1(%7, %6)
^b3:
  ret %3
}
)";
}

} // namespace

TEST_CASE("Wasm: which loops become functions", "[wasm]") {
	const std::string f = "nir 1.0\nfunc export @f : (i64) -> i64 {\n";
	REQUIRE(added(f + loopTo("%0")) == 1);
	REQUIRE(added(f + loopTo("1000000:i64")) == 1);
	// over before the engine has better code
	REQUIRE(added(f + loopTo("10:i64")) == 0);
	// entered again and again: the loop around it is the one that counts
	REQUIRE(added(R"(nir 1.0
callee #c0 = internal @f : (i64) -> i64
func @f : (i64) -> i64 {
)" + loopTo("%0") +
	              R"(func export @g : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(0:i64, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = call #c0(%2)
  %7 = add %2, 1:i64
  br ^b1(%7, %6)
^b3:
  ret %3
}
)") == 1);
}

TEST_CASE("Wasm: the .nir programs with functions for their loops", "[wasm]") {
	// every call of a loop but the first ones ends early: `nautilus-nir-run` checks the results
	const testing::TemporaryDirectory directory;
	const std::string command =
	    std::string("'") + NAUTILUS_NIR_RUN + "' --backend=" + testing::availableBackends().front() + " ";
	size_t outlined = 0;
	for (const auto& file : std::filesystem::directory_iterator(NAUTILUS_NIR_RUN_DIRECTORY)) {
		std::ifstream in(file.path());
		std::stringstream text;
		text << in.rdbuf();
		INFO(file.path());
		for (const uint64_t first : {1, 3}) {
			const auto module = outlineLoops(parse(text.str()), first);
			if (!module) {
				break;
			}
			++outlined;
			requireValid(*module);
			const auto path = std::filesystem::path(directory.path()) /
			                  (file.path().stem().string() + std::to_string(first) + ".nir");
			std::ofstream out(path);
			std::istringstream lines(text.str());
			out << nir::print(*module);
			for (std::string line; std::getline(lines, line);) {
				out << (line.starts_with("; run") || line.starts_with("; log") ? line + "\n" : "");
			}
			out.close();
			REQUIRE(std::system((command + "'" + path.string() + "'").c_str()) == 0);
		}
	}
	REQUIRE(outlined > 10);
}
