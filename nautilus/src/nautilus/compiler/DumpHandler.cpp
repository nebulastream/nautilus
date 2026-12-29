#include "nautilus/compiler/DumpHandler.hpp"
#include "fmt/format.h"
#include "nautilus/common/File.hpp"
#include <filesystem>

namespace nautilus::compiler {

namespace {
std::filesystem::path rootPathOf(const CompilationUnitID& id) {
	return std::filesystem::temp_directory_path() / "dump" / id;
}
} // namespace

DumpHandler::DumpHandler(const engine::Options& options, const nautilus::compiler::CompilationUnitID& id)
    : options(options), id(id) {
	if (options.hasDumpOptions()) {
		rootPath = rootPathOf(id);
		hasRootPath = true;
	}
}

void DumpHandler::dump(std::string_view dumpName, std::string_view extension,
                       const std::function<std::string()>& dumpFunction) const {
	if (shouldDump(dumpName)) {
		const auto content = dumpFunction();
		forceDump(dumpName, extension, content);
	}
}

void DumpHandler::forceDump(std::string_view dumpName, std::string_view extension, const std::string& content) const {
	if (dumpToConsole()) {
		fmt::println("{} -- {}", dumpName, id);
		fmt::println("{}", content);
	}
	if (dumpToFile()) {
		// The folder is created by the first dump that is written to a file. Which dumps there are is known to the
		// stages that write them (backends and plugins have their own), not here.
		const auto root = hasRootPath ? rootPath : rootPathOf(id);
		if (!folderCreated) {
			std::error_code ignored; // a folder that cannot be created shows as the file that cannot be written
			std::filesystem::create_directories(root, ignored);
			folderCreated = true;
		}
		auto filePath = root / fmt::format("{}.{}", dumpName, extension);
		common::File::createFile(filePath.string(), content);
		fmt::println("{} -- {} -- file://{}", dumpName, id, filePath.native());
		generatedFilesByType[std::string(dumpName)] = filePath.string();
	}
}

bool DumpHandler::shouldDump(std::string_view dumpName) const {
	if (!options.hasDumpOptions()) {
		return false;
	}
	return options.getOptionOrDefault("dump.all", false) ||
	       options.getOptionOrDefault("dump." + std::string(dumpName), false);
}

bool DumpHandler::dumpToConsole() const {
	return options.getOptionOrDefault("dump.console", false);
}

bool DumpHandler::dumpToFile() const {
	return options.getOptionOrDefault("dump.file", true);
}

const std::map<std::string, std::string>& DumpHandler::getGeneratedFiles() const {
	return generatedFilesByType;
}

} // namespace nautilus::compiler
