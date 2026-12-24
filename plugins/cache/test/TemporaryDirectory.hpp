#pragma once

#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unistd.h> // mkdtemp on macOS

/// A new private directory, removed with everything in it at the end.
class TemporaryDirectory {
public:
	TemporaryDirectory() {
		// the caches reject a path with a symbolic link in it (/tmp on macOS is one)
		auto pattern =
		    (std::filesystem::canonical(std::filesystem::temp_directory_path()) / "nautilus-cache-XXXXXX").string();
		if (::mkdtemp(pattern.data()) == nullptr) {
			throw std::runtime_error("mkdtemp failed");
		}
		path_ = pattern;
	}
	~TemporaryDirectory() {
		std::error_code ignored;
		std::filesystem::permissions(path_, std::filesystem::perms::owner_all, ignored);
		std::filesystem::remove_all(path_, ignored);
	}
	TemporaryDirectory(const TemporaryDirectory&) = delete;
	TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

	[[nodiscard]] const std::string& path() const {
		return path_;
	}

private:
	std::string path_;
};
