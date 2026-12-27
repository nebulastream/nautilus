#pragma once

// The LLVM IR that the MLIR backend makes of a function, compared with a reference file by llvm-diff. Built with
// ENABLE_LLVM_IR_TEST. A PROGRAM_TEST does this by itself if it has a reference (ProgramTest.hpp); the tests of the
// plugins call checkLlvmIr.

#include "ExecutionTest.hpp"
#include "TemporaryDirectory.hpp"
#include <filesystem>
#include <string>

namespace nautilus::testing {

/// An engine that dumps comparable LLVM IR to @p dumpPath: the same on every x86-64 machine and in every run.
engine::NautilusEngine makeLlvmIrEngine(const std::string& dumpPath, bool enableIntrinsics, const OptionsTweak& tweak);

/// Requires that the LLVM IR in the file @p generated is that of @p reference, or updates it (Golden.hpp).
void compareLlvmIr(const std::filesystem::path& generated, const std::filesystem::path& reference);

/// Requires that the LLVM IR of @p function is that of @p reference.
template <typename F>
void checkLlvmIr(const std::filesystem::path& reference, const F& function, bool enableIntrinsics = true,
                 const OptionsTweak& tweak = {}) {
	const TemporaryDirectory directory;
	auto engine = makeLlvmIrEngine(directory.path(), enableIntrinsics, tweak);
	auto compiled = engine.registerFunction(function);
	compareLlvmIr(compiled.getExecutable()->getGeneratedFile("after_llvm_generation"), reference);
}

} // namespace nautilus::testing
