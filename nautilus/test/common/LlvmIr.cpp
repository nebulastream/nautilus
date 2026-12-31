#include "LlvmIr.hpp"
#include "Golden.hpp"
#include "TemporaryDirectory.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <regex>
#include <set>

namespace nautilus::testing {

namespace {

/// Removes what depends on the machine or the version of LLVM.
std::string normalizeLlvmIr(std::string text) {
	static const std::regex noise {
	    " \"(target-cpu|target-features|tune-cpu)\"=\"[^\"]+\""
	    "| captures\\([^)]*\\)"                         // LLVM 19 and later
	    "|, (errnomem|target_mem0|target_mem1): [^,)]+" // fields of memory(...), 19/22 and later
	    "| nocreateundeforpoison"                       // 22 and later
	    "| range\\([^)]+\\)"                            // 19 and later
	    "| initializes\\(\\([^()]*\\)\\)"};
	text = std::regex_replace(text, noise, "");
	// what the first replacement left empty, which llvm-diff does not read
	static const std::regex emptyAttributes {"(^|\n)attributes #[0-9]+ = \\{ \\}(?=\n|$)"};
	return std::regex_replace(text, emptyAttributes, "$1");
}

/// The newest llvm-diff that is installed.
const std::string& llvmDiff() {
	static const std::string command = [] {
		for (const char* candidate : {"llvm-diff-22", "llvm-diff-21", "llvm-diff-20", "llvm-diff-19"}) {
			if (std::system((std::string("which ") + candidate + " > /dev/null 2>&1").c_str()) == 0) {
				return std::string(candidate);
			}
		}
		return std::string("llvm-diff");
	}();
	return command;
}

/// The names of the functions that @p text defines.
std::set<std::string> definedFunctions(const std::string& text) {
	static const std::regex definition {"(?:^|\n)define [^\n]*?@([^(\n]+)\\("};
	std::set<std::string> names;
	for (std::sregex_iterator match(text.begin(), text.end(), definition), end; match != end; ++match) {
		names.insert((*match)[1]);
	}
	return names;
}

/// Whether the modules in two files are the same but for the names of their values.
bool sameModule(const std::string& left, const std::string& right) {
	// llvm-diff compares the functions that both have, and is content if there is none
	return definedFunctions(readFile(left)) == definedFunctions(readFile(right)) &&
	       std::system((llvmDiff() + " " + left + " " + right).c_str()) == 0;
}

/// For CI, which uploads them: the reference files as they would have to be. (This is initialized before the process
/// gets a temporary directory of its own.)
const auto mismatches = std::filesystem::temp_directory_path() / "nautilus-llvm-ir-mismatches";

} // namespace

engine::NautilusEngine makeLlvmIrEngine(bool enableIntrinsics, const OptionsTweak& tweak) {
	return makeEngine("mlir", [&](engine::Options& options) {
		options.setOption("dump.after_llvm_generation", true);
		options.setOption("dump.all", true);
		options.setOption("engine.normalizeFunctionNames", true);
		options.setOption("mlir.enableIntrinsics", enableIntrinsics);
		// A fixed CPU instead of the features of this one, for which the loop vectorizer and other transforms that ask
		// the target would make other IR.
		options.setOption("mlir.targetCpu", "x86-64");
		// the reference IR is the one of the fixed exploration order
		options.setOption("tracing.exploreSeed", 0);
		if (tweak) {
			tweak(options);
		}
	});
}

void compareLlvmIr(const std::filesystem::path& generated, const std::filesystem::path& reference) {
	REQUIRE(std::filesystem::exists(generated));
	const auto actual = normalizeLlvmIr(readFile(generated));
	const auto expectedFile = goldenVariant(reference);
	if (std::filesystem::exists(expectedFile)) {
		const TemporaryDirectory directory;
		const auto left = directory.path() + "/generated.ll", right = directory.path() + "/reference.ll";
		writeFile(left, actual);
		writeFile(right, normalizeLlvmIr(readFile(expectedFile)));
		if (sameModule(left, right)) {
			return;
		}
		writeFile(mismatches / reference.filename(), actual);
	}
	checkGolden(reference, actual);
}

} // namespace nautilus::testing
