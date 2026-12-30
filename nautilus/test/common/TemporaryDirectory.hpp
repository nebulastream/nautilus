#pragma once

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h> // mkdtemp on macOS

namespace nautilus::testing {

/// A new private directory, removed with everything in it at the end.
class TemporaryDirectory {
public:
	TemporaryDirectory() {
		// the caches reject a path with a symbolic link in it (/tmp on macOS is one)
		auto pattern =
		    (std::filesystem::canonical(std::filesystem::temp_directory_path()) / "nautilus-test-XXXXXX").string();
		if (::mkdtemp(pattern.data()) == nullptr) {
			throw std::runtime_error("mkdtemp failed");
		}
		path_ = pattern;
	}
	~TemporaryDirectory() {
		if (keep_) {
			return;
		}
		std::error_code ignored;
		std::filesystem::permissions(path_, std::filesystem::perms::owner_all, ignored);
		std::filesystem::remove_all(path_, ignored);
	}
	TemporaryDirectory(const TemporaryDirectory&) = delete;
	TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

	[[nodiscard]] const std::string& path() const {
		return path_;
	}

	/// Removes what is in it.
	void clear() const {
		std::error_code ignored;
		for (const auto& entry : std::filesystem::directory_iterator(path_, ignored)) {
			std::filesystem::remove_all(entry.path(), ignored);
		}
	}

	/// Leaves it behind, for whoever looks into a failure.
	void keep() {
		keep_ = true;
	}

private:
	std::string path_;
	bool keep_ = false;
};

/// A new directory that is the process's temporary directory while this object lives.
class ProcessTemporaryDirectory {
public:
	ProcessTemporaryDirectory() {
		if (const char* value = std::getenv("TMPDIR")) {
			previous_ = value;
		}
		::setenv("TMPDIR", directory_.path().c_str(), 1);
	}
	~ProcessTemporaryDirectory() {
		if (previous_) {
			::setenv("TMPDIR", previous_->c_str(), 1);
		} else {
			::unsetenv("TMPDIR");
		}
	}
	ProcessTemporaryDirectory(const ProcessTemporaryDirectory&) = delete;
	ProcessTemporaryDirectory& operator=(const ProcessTemporaryDirectory&) = delete;

	[[nodiscard]] std::filesystem::path path() const {
		return directory_.path();
	}

private:
	TemporaryDirectory directory_;
	std::optional<std::string> previous_;
};

/// The same, and the working directory while it exists. A profiling compile writes the text form of the module to the
/// working directory, where it outlives the process on purpose (`perf annotate` reads it later), and tests that run at
/// the same time share the working directory ctest starts them in.
class ScratchDirectory {
public:
	ScratchDirectory() : previous_(std::filesystem::current_path()) {
		std::filesystem::current_path(directory_.path());
	}
	~ScratchDirectory() {
		std::error_code ignored;
		std::filesystem::current_path(previous_, ignored);
	}
	ScratchDirectory(const ScratchDirectory&) = delete;
	ScratchDirectory& operator=(const ScratchDirectory&) = delete;

private:
	TemporaryDirectory directory_;
	std::filesystem::path previous_;
};

} // namespace nautilus::testing
