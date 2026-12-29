#pragma once
#include "nautilus/JITCompiler.hpp"
#include "nautilus/options.hpp"
#include <filesystem>
#include <functional>
#include <map>
#include <string_view>
namespace nautilus::compiler {

class DumpHandler {
public:
	DumpHandler(const engine::Options& options, const CompilationUnitID& id);
	void dump(std::string_view dumpName, std::string_view extension,
	          const std::function<std::string()>& dumpFunction) const;
	void forceDump(std::string_view dumpName, std::string_view extension, const std::string& content) const;
	[[nodiscard]] const std::map<std::string, std::string>& getGeneratedFiles() const;

	/// Returns whether a dump with the given name is currently enabled. Backends can use this to
	/// avoid the cost of producing dump content (e.g. attaching an AsmJit logger) when not requested.
	[[nodiscard]] bool shouldDump(std::string_view dumpName) const;

private:
	[[nodiscard]] bool dumpToConsole() const;
	[[nodiscard]] bool dumpToFile() const;
	const engine::Options& options;
	const CompilationUnitID& id;
	/// The folder of the dump files, resolved only when an option `dump.*` is set: resolving it queries the
	/// environment and builds a path, which a compile without dumps, the common one, must not pay for twice.
	std::filesystem::path rootPath;
	bool hasRootPath = false;
	/// Set by the first dump that is written to a file, which creates the folder.
	mutable bool folderCreated = false;
	mutable std::map<std::string, std::string> generatedFilesByType;
};

} // namespace nautilus::compiler
