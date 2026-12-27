#pragma once

// Reference ("golden") files: what a test produced when it was last reviewed. Every test that compares with one goes
// through this header, so there is one way to update them all (nautilus/test/README.md):
//
//   NAUTILUS_UPDATE_GOLDEN=1    rewrites the reference files that exist
//   NAUTILUS_UPDATE_GOLDEN=new  also writes the ones that are missing
//
// The test passes while it updates; review `git diff` afterwards.

#include <filesystem>
#include <string>

namespace nautilus::testing {

enum class GoldenUpdate { No, Existing, All };

/// What NAUTILUS_UPDATE_GOLDEN asks for.
GoldenUpdate goldenUpdate();

/// The content of @p file; "" for one that cannot be read.
std::string readFile(const std::filesystem::path& file);
void writeFile(const std::filesystem::path& file, const std::string& content);

/// The file that @p file is compared with in this build. A build with ENABLE_SHORT_CIRCUIT_BOOL traces `&&` and `||` as
/// branches; where that changes a file, `<name>.shortcircuit<extension>` next to it takes its place.
std::filesystem::path goldenVariant(const std::filesystem::path& file);

/// Requires that @p actual is the content of @p file, or updates it. A missing file is a failure.
void checkGolden(const std::filesystem::path& file, const std::string& actual);

/// `checkGolden` for a reference that not every test has: a missing file is not compared (and only written by
/// NAUTILUS_UPDATE_GOLDEN=new).
void checkGoldenIfPresent(const std::filesystem::path& file, const std::string& actual);

} // namespace nautilus::testing
