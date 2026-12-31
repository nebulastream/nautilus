#include "Golden.hpp"
#include "nautilus/config.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string_view>

namespace nautilus::testing {

GoldenUpdate goldenUpdate() {
	const char* value = std::getenv("NAUTILUS_UPDATE_GOLDEN");
	if (value == nullptr || *value == '\0' || std::string_view(value) == "0") {
		return GoldenUpdate::No;
	}
	return std::string_view(value) == "new" ? GoldenUpdate::All : GoldenUpdate::Existing;
}

std::string readFile(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	std::stringstream content;
	content << in.rdbuf();
	return content.str();
}

void writeFile(const std::filesystem::path& file, const std::string& content) {
	if (file.has_parent_path()) {
		std::filesystem::create_directories(file.parent_path());
	}
	std::ofstream(file, std::ios::binary) << content;
}

void checkGolden(const std::filesystem::path& file, const std::string& actual) {
	const auto update = goldenUpdate();
	const bool exists = std::filesystem::exists(file);
	if (exists && readFile(file) == actual) {
		return;
	}
	if (update == GoldenUpdate::All || (update == GoldenUpdate::Existing && exists)) {
		writeFile(file, actual);
		return;
	}
	UNSCOPED_INFO("NAUTILUS_UPDATE_GOLDEN=" << (exists ? "1" : "new") << " writes this file: " << file.string());
	REQUIRE(exists);
	REQUIRE(actual == readFile(file));
}

void checkGoldenIfPresent(const std::filesystem::path& file, const std::string& actual) {
	if (goldenUpdate() == GoldenUpdate::All || std::filesystem::exists(file)) {
		checkGolden(file, actual);
	}
}

} // namespace nautilus::testing
