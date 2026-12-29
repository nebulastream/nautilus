#pragma once

#include "TemporaryDirectory.hpp"
#include "nautilus/wasm/wasm.hpp"
#include <catch2/catch_all.hpp>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <vector>

namespace nautilus::wasm {

/// The lines that a script of this directory prints with @p arguments, which hold no quotes. Skips the test where there
/// is no Node that runs the modules.
inline std::vector<std::string> runInNode([[maybe_unused]] const std::string& script,
                                          [[maybe_unused]] const std::vector<std::string>& arguments) {
#ifndef NAUTILUS_WASM_NODE
	if (const char* required = std::getenv("NAUTILUS_WASM_REQUIRE_NODE");
	    required != nullptr && std::string(required) == "1") {
		FAIL("CMake found no Node.js");
	}
	SKIP("CMake found no Node.js");
#else
	std::string command = "'" NAUTILUS_WASM_NODE "' '" NAUTILUS_WASM_TEST_DIRECTORY "/" + script + "'";
	for (const auto& argument : arguments) {
		command += " '" + argument + "'";
	}
	auto* pipe = ::popen(command.c_str(), "r");
	REQUIRE(pipe != nullptr);
	std::string output;
	char buffer[256];
	while (const size_t count = std::fread(buffer, 1, sizeof(buffer), pipe)) {
		output.append(buffer, count);
	}
	const int status = ::pclose(pipe);
	if (WIFEXITED(status) && WEXITSTATUS(status) == 77) {
		SKIP("this Node.js lacks the exception handling of WebAssembly 3.0");
	}
	INFO(output);
	REQUIRE(status == 0);
	std::vector<std::string> lines;
	std::istringstream in(output);
	for (std::string line; std::getline(in, line);) {
		lines.push_back(line);
	}
	return lines;
#endif
}

inline void writeModule(const Module& module, const std::string& file) {
	std::ofstream(file, std::ios::binary)
	    .write(reinterpret_cast<const char*>(module.bytes.data()), static_cast<std::streamsize>(module.bytes.size()));
}

/// The lines that call.mjs prints for the calls.
inline std::vector<std::string> callInNode(const Module& module, std::vector<std::string> calls) {
	const testing::TemporaryDirectory directory;
	calls.insert(calls.begin(), directory.path() + "/module.wasm");
	writeModule(module, calls.front());
	return runInNode("call.mjs", calls);
}

} // namespace nautilus::wasm
