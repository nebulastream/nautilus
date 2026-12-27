#include "ProgramTest.hpp"
#include "TemporaryDirectory.hpp"
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

// Tests on all PROGRAM_TESTs at once.

namespace nautilus::testing {

TEST_CASE("Every reference dump belongs to a program") {
	std::set<std::string> names;
	for (const auto& program : registeredPrograms()) {
		INFO(program.name);
		CHECK(names.insert(program.name).second);
	}
	// A dump whose program was renamed or deleted would be compared with nothing.
	for (const auto& category : std::filesystem::directory_iterator(TEST_DATA_FOLDER)) {
		// the programs of cast-tests are made by a template, which requires their dumps
		if (category.path().filename() == "cast-tests") {
			continue;
		}
		for (const std::string kind : {"nir", "llvm-ir"}) {
			if (!std::filesystem::is_directory(category.path() / kind)) {
				continue;
			}
			for (const auto& dump : std::filesystem::directory_iterator(category.path() / kind)) {
				INFO(dump.path());
				// up to the first dot: `.shortcircuit` and `.no-intrinsics` are variants
				const auto file = dump.path().filename().string();
				CHECK(names.contains(category.path().filename().string() + "/" + file.substr(0, file.find('.'))));
			}
		}
	}
}

#ifdef ENABLE_TRACING

// How the tracer explores the paths of a function is not visible in what the function computes. Every operation is
// also met by a pass that is over, by one that replays, and by one that goes on after a merge.
TEST_CASE("Programs do not depend on how their paths are explored", "[program]") {
	const auto category = GENERATE(as<std::string>(), "bool-tests", "control-flow-tests", "enum-tests",
	                               "expression-tests", "function-ptr-tests", "loop-tests", "memory-intrinsic-tests",
	                               "nautilus-function-call-tests", "nir-trace", "path-explosion-tests", "pointer-tests",
	                               "region-tests", "runtime-call-tests", "static-loop-tests", "value-tracing-tests");
	// (what "checkRefAttribute" counts is the only thing that differs on mlir)
	const auto backends = availableBackends({"tbc", "asmjit", "cpp"});
	if (backends.empty()) {
		SKIP("no compilation backend available");
	}
	CAPTURE(category);
	SECTION("a pass ends at its first merge") {
		auto engine = makeEngine(
		    backends.front(), [](engine::Options& options) { options.setOption("tracing.continueAfterMerge", false); });
		checkProgramsOn(category, engine);
	}
	SECTION("a pass that is over leaves the function") {
		auto engine = makeEngine(backends.front(), [](engine::Options& options) {
			options.setOption("tracing.unwindPausedPasses", true);
			options.setOption("tracing.continueAfterMerge", false);
		});
		checkProgramsOn(category, engine);
	}
}

namespace {

/// The tab-separated lines of a file, without comments.
std::vector<std::vector<std::string>> readTable(const std::filesystem::path& path) {
	std::vector<std::vector<std::string>> rows;
	std::ifstream in(path);
	for (std::string line; std::getline(in, line);) {
		if (line.empty() || line[0] == '#') {
			continue;
		}
		auto& columns = rows.emplace_back();
		std::stringstream stream(line);
		for (std::string column; std::getline(stream, column, '\t');) {
			columns.push_back(column);
		}
	}
	return rows;
}

/// The attribute bits of every name in the first column: the union over its lines, as a name can occur at several
/// sites.
std::map<std::string, uint32_t> readAttributes(const std::filesystem::path& path, size_t column) {
	std::map<std::string, uint32_t> bits;
	for (const auto& row : readTable(path)) {
		if (row.size() > column) {
			bits[row[0]] |= static_cast<uint32_t>(std::stoul(row[column]));
		}
	}
	return bits;
}

} // namespace

// M3.6: the attribute pre-pass of the conversion derives the guarantee bits of the internal functions that the tests
// compile. They must not be more optimistic than what 0.3 inferred (recorded in the baselines); where they are less,
// the expected-delta file names the reason, and the only accepted ones are a checked division (D10: 0.3 inferred
// noUnwind for a division by a variable) and a pessimization of a body the conversion does not fold.
TEST_CASE("The inferred attributes are no more optimistic than 0.3's") {
	const auto backends = availableBackends();
	if (backends.empty()) {
		SKIP("no compiling backend");
	}
	const TemporaryDirectory directory;
	const auto file = directory.path() + "/attributes.tsv";
	{
		auto engine = makeEngine(
		    backends.front(), [&](engine::Options& options) { options.setOption("tracing.nirAttributesFile", file); });
		for (const auto& program : registeredPrograms()) {
			if (program.name.starts_with("nautilus-function-call-tests/")) {
				program.run(engine);
			}
		}
	}
	const auto ours = readAttributes(file, 1);
	const std::filesystem::path baselines = NAUTILUS_BASELINES_DIR;
	const auto theirs = readAttributes(baselines / "ir-functions.tsv", 2);
	std::map<std::string, std::string> reasons;
	for (const auto& row : readTable(baselines / "expected-attribute-delta.tsv")) {
		reasons[row.at(0)] = row.at(1);
	}
	size_t compared = 0;
	for (const auto& [name, bits] : ours) {
		const auto base = theirs.find(name);
		if (base == theirs.end()) {
			continue;
		}
		++compared;
		CAPTURE(name, bits, base->second);
		CHECK((bits & ~base->second) == 0);
		if ((base->second & ~bits) != 0) {
			// less optimistic than 0.3: only with a recorded reason
			CHECK((reasons[name] == "checkedDivision" || reasons[name] == "pessimization"));
		}
	}
	CHECK(compared >= 20);
}

#endif

} // namespace nautilus::testing
