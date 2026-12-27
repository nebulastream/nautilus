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

namespace {

[[maybe_unused]] std::filesystem::path shortCircuitVariant(const std::filesystem::path& file) {
	auto variant = file;
	return variant.replace_filename(file.stem().string() + ".shortcircuit" + file.extension().string());
}

} // namespace

std::filesystem::path goldenVariant(const std::filesystem::path& file) {
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	if (std::filesystem::exists(shortCircuitVariant(file))) {
		return shortCircuitVariant(file);
	}
#endif
	return file;
}

void checkGolden(const std::filesystem::path& file, const std::string& actual) {
	const auto update = goldenUpdate();
	const auto reference = goldenVariant(file);
	const bool exists = std::filesystem::exists(reference);
	if (exists && readFile(reference) == actual) {
		return;
	}
	if (update == GoldenUpdate::All || (update == GoldenUpdate::Existing && exists)) {
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
		// the default file is that of the other configuration
		writeFile(exists ? shortCircuitVariant(file) : file, actual);
#else
		writeFile(reference, actual);
#endif
		return;
	}
	UNSCOPED_INFO("NAUTILUS_UPDATE_GOLDEN=" << (exists ? "1" : "new") << " writes this file: " << reference.string());
	REQUIRE(exists);
	REQUIRE(actual == readFile(reference));
}

void checkGoldenIfPresent(const std::filesystem::path& file, const std::string& actual) {
	if (goldenUpdate() == GoldenUpdate::All || std::filesystem::exists(goldenVariant(file))) {
		checkGolden(file, actual);
	}
}

} // namespace nautilus::testing
