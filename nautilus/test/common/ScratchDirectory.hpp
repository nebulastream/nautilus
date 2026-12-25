#pragma once

#include <filesystem>
#include <string>
#include <system_error>
#include <unistd.h>

namespace nautilus::testing {

/// Makes an empty directory of its own the working directory, and removes it at the end. A profiling compile writes the
/// text form of the module to the working directory, where it outlives the process on purpose (`perf annotate` reads it
/// later), and tests that run at the same time share the working directory ctest starts them in.
class ScratchDirectory {
public:
	ScratchDirectory() : previous_(std::filesystem::current_path()) {
		path_ = std::filesystem::temp_directory_path() /
		        ("nautilus_scratch_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++));
		std::filesystem::create_directories(path_);
		std::filesystem::current_path(path_);
	}
	~ScratchDirectory() {
		std::error_code ignored;
		std::filesystem::current_path(previous_, ignored);
		std::filesystem::remove_all(path_, ignored);
	}
	ScratchDirectory(const ScratchDirectory&) = delete;
	ScratchDirectory& operator=(const ScratchDirectory&) = delete;

private:
	static inline int counter_ = 0;
	std::filesystem::path previous_, path_;
};

} // namespace nautilus::testing
