// Tests of the lint checks. Every case file is named after its check and marks each line that must produce a warning
// with
// `// WARN`. Each file runs twice: through the clang-tidy library in this process, and through clang with the compiler
// plugin NautilusClangPlugin. Both must report exactly the marked lines.
//
// cases/ holds self-contained cases with small stand-ins for the Nautilus types; real-headers/ holds cases against the
// real Nautilus headers, measured on compiled code (see the comments there), with their compile commands from the
// build.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <clang-tidy/ClangTidy.h>
#include <clang-tidy/ClangTidyDiagnosticConsumer.h>
#include <clang-tidy/ClangTidyOptions.h>
#include <clang/Tooling/CompilationDatabase.h>
#include <clang/Tooling/JSONCompilationDatabase.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <llvm/Support/VirtualFileSystem.h>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path& path) {
	std::ifstream stream(path);
	std::stringstream content;
	content << stream.rdbuf();
	return content.str();
}

/// The lines of a case file that end with `// WARN`
std::set<unsigned> markedLines(const fs::path& path) {
	std::set<unsigned> lines;
	std::istringstream content(readFile(path));
	std::string line;
	for (unsigned number = 1; std::getline(content, line); ++number) {
		if (line.ends_with("// WARN")) {
			lines.insert(number);
		}
	}
	return lines;
}

/// The case files of a directory, sorted by name
std::vector<fs::path> caseFiles(const fs::path& directory) {
	std::vector<fs::path> files;
	for (const auto& entry : fs::directory_iterator(directory)) {
		if (entry.path().extension() == ".cpp") {
			files.push_back(entry.path());
		}
	}
	std::ranges::sort(files);
	return files;
}

std::string checkOf(const fs::path& file) {
	return "nautilus-" + file.stem().string();
}

/// The lines on which the check reports, run through the clang-tidy library
std::set<unsigned> runClangTidy(const fs::path& file, const clang::tooling::CompilationDatabase& database) {
	const std::string check = checkOf(file);
	clang::tidy::ClangTidyOptions options = clang::tidy::ClangTidyOptions::getDefaults();
	options.Checks = "-*," + check;
	clang::tidy::ClangTidyContext context(
	    std::make_unique<clang::tidy::DefaultOptionsProvider>(clang::tidy::ClangTidyGlobalOptions {}, options));
	const auto fileSystem = llvm::makeIntrusiveRefCnt<llvm::vfs::OverlayFileSystem>(llvm::vfs::getRealFileSystem());
	const auto errors =
	    clang::tidy::runClangTidy(context, database, {file.string()}, fileSystem, false, false, "", true);
	/// A case file that does not compile could still produce the expected warnings: refuse it
	for (const auto& error : errors) {
		INFO(error.Message.FilePath << ": " << error.Message.Message);
		CHECK(error.DiagnosticName != "clang-diagnostic-error");
	}

	const std::string content = readFile(file);
	std::set<unsigned> lines;
	for (const auto& error : errors) {
		if (error.DiagnosticName != check || error.Message.FilePath.empty() ||
		    !fs::equivalent(error.Message.FilePath, file)) {
			continue;
		}
		const auto offset = std::min<size_t>(error.Message.FileOffset, content.size());
		lines.insert(1 + std::count(content.begin(), content.begin() + offset, '\n'));
	}
	return lines;
}

std::string shellQuote(const std::string& argument) {
	std::string quoted = "'";
	for (const char c : argument) {
		quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
	}
	return quoted + "'";
}

/// The lines on which the check reports when clang compiles the file with the compiler plugin
std::set<unsigned> runCompilerPlugin(const fs::path& file, const clang::tooling::CompileCommand& command) {
	std::string commandLine = "cd " + shellQuote(command.Directory) + " &&";
	for (size_t i = 0; i < command.CommandLine.size(); ++i) {
		const std::string& argument = command.CommandLine[i];
		if (argument == "-o" || argument == "-MF" || argument == "-MT" || argument == "-MQ") {
			++i;
			continue;
		}
		if (argument == "-c" || argument == "-MD" || argument == "-MMD") {
			continue;
		}
		commandLine += " " + shellQuote(argument);
	}
	commandLine += " -fsyntax-only -fplugin=" + shellQuote(NAUTILUS_LINT_COMPILER_PLUGIN) +
	               " -Xclang -add-plugin -Xclang clang-tidy -Xclang -plugin-arg-clang-tidy -Xclang " +
	               shellQuote("-checks=-*," + checkOf(file)) + " 2>&1";

	std::string output;
	std::array<char, 4096> buffer {};
	FILE* pipe = popen(commandLine.c_str(), "r");
	REQUIRE(pipe != nullptr);
	while (fgets(buffer.data(), buffer.size(), pipe) != nullptr) {
		output += buffer.data();
	}
	pclose(pipe);

	const std::regex finding(file.filename().string() + R"(:(\d+):\d+: (warning|error): .*\[)" + checkOf(file) +
	                         R"(\])");
	std::set<unsigned> lines;
	std::istringstream stream(output);
	std::string line;
	while (std::getline(stream, line)) {
		if (std::smatch match; std::regex_search(line, match, finding)) {
			lines.insert(std::stoul(match[1]));
		}
	}
	INFO(output);
	return lines;
}

clang::tooling::CompileCommand standaloneCommand(const fs::path& file) {
	return clang::tooling::CompileCommand(
	    file.parent_path().string(), file.string(),
	    {NAUTILUS_LINT_CLANG, "-std=c++20", "-resource-dir", NAUTILUS_LINT_CLANG_RESOURCE_DIR, file.string()}, "");
}

} // namespace

TEST_CASE("Lint checks on cases with stand-in types", "[lint]") {
	for (const auto& file : caseFiles(fs::path(NAUTILUS_LINT_TEST_DIR) / "cases")) {
		const auto command = standaloneCommand(file);
		/// The compiler arguments without the compiler and the file
		const std::vector<std::string> arguments(command.CommandLine.begin() + 1, command.CommandLine.end() - 1);
		const clang::tooling::FixedCompilationDatabase database(command.Directory, arguments);
		DYNAMIC_SECTION("clang-tidy: " << file.filename().string()) {
			CHECK(runClangTidy(file, database) == markedLines(file));
		}
		DYNAMIC_SECTION("compiler plugin: " << file.filename().string()) {
			CHECK(runCompilerPlugin(file, command) == markedLines(file));
		}
	}
}

TEST_CASE("Lint checks on cases with the real Nautilus headers", "[lint]") {
	std::string error;
	const auto database =
	    clang::tooling::JSONCompilationDatabase::loadFromDirectory(NAUTILUS_LINT_COMPILE_DATABASE_DIR, error);
	REQUIRE(database != nullptr);
	for (const auto& file : caseFiles(fs::path(NAUTILUS_LINT_TEST_DIR) / "real-headers")) {
		const auto commands = database->getCompileCommands(file.string());
		REQUIRE(commands.size() == 1);
		DYNAMIC_SECTION("clang-tidy: real-headers/" << file.filename().string()) {
			CHECK(runClangTidy(file, *database) == markedLines(file));
		}
		DYNAMIC_SECTION("compiler plugin: real-headers/" << file.filename().string()) {
			CHECK(runCompilerPlugin(file, commands.front()) == markedLines(file));
		}
	}
}
