#pragma once

#include <filesystem>
#include <vector>

namespace nautilus::wasm::test {

/// The .nir programs with `; run` directives, of the core and of this plugin.
inline std::vector<std::filesystem::path> nirPrograms() {
	std::vector<std::filesystem::path> files;
	for (const auto* directory : {NAUTILUS_NIR_RUN_DIRECTORY, NAUTILUS_WASM_NIR_RUN_DIRECTORY}) {
		for (const auto& file : std::filesystem::directory_iterator(directory)) {
			files.push_back(file.path());
		}
	}
	return files;
}

} // namespace nautilus::wasm::test
