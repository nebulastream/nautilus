#pragma once

#include "nautilus/compiler/backends/cpp/ExecutablePath.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace nautilus::common {
class File;
}

namespace nautilus::compiler::cpp {
class CPPCompilerFlags;

class ClangFormat;

class SharedLibrary;

/**
 * @brief A @LanguageCompiler for C++.
 */
class CPPCompiler {
public:
	CPPCompiler();

	~CPPCompiler() noexcept;

	/**
	 * @brief Creates a new instance of the cpp compiler.
	 * @return std::shared_ptr<LanguageCompiler>
	 */
	static std::shared_ptr<CPPCompiler> create();

	/**
	 * @brief Compiles `code` to a shared library and loads it. Thread safe.
	 * @param identifier part of the name of the temporary files
	 * @param codegenFlags the optimization and debug flags; what the code needs to be compiled at all is always passed
	 */
	[[nodiscard]] std::shared_ptr<SharedLibrary> compile(const std::string& identifier, const std::string& code,
	                                                     const std::vector<std::string>& codegenFlags = {}) const;

private:
	/**
	 * @brief Compiles a source code file to a shared lib.
	 * @param flags compilation flags
	 * @param sourceFile the source code file
	 * @param libraryFileName the target lib name
	 */
	void compileSharedLib(CPPCompilerFlags flags, std::shared_ptr<common::File> sourceFile,
	                      std::string libraryFileName) const;

	ExecutablePath::RuntimePathConfig runtimePathConfig;
};

} // namespace nautilus::compiler::cpp
