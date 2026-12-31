#pragma once

// The backends of this build, for the tests and the benchmarks. Needs nothing but the definitions of the build
// (ENABLE_*_BACKEND), so that a benchmark includes it without the test harness.

#include "nautilus/config.hpp"
#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

#ifdef ENABLE_TBC_JIT
namespace nautilus::compiler::tbc::jit {
// Declared here (defined in libnautilus) so the test harness can gate the
// "tbc-jit" pseudo-backend on actual runtime availability without pulling
// internal headers into every test target.
bool jitRuntimeAvailable();
} // namespace nautilus::compiler::tbc::jit
#endif

namespace nautilus::testing {

/// The backends of this build. "tbc-jit" is tbc with its copy-and-patch JIT (`backendOptions` in ExecutionTest.hpp
/// turns a name into options).
inline std::vector<std::string> availableBackends(bool include_asmjit = true) {
	std::vector<std::string> backends;
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
#ifdef ENABLE_C_BACKEND
	backends.emplace_back("cpp");
#endif
#ifdef __EMSCRIPTEN__
	backends.emplace_back("wasm"); // plugins/wasm/engine
#endif
#ifdef ENABLE_TBC_BACKEND
	backends.emplace_back("tbc");
#endif
#ifdef ENABLE_TBC_JIT
	// Pseudo-backend: tbc with its copy-and-patch JIT mode. Strict
	// (tbc.mode=jit throws rather than degrades), so the whole suite runs on
	// stitched code — but only when this build can execute it.
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		backends.emplace_back("tbc-jit");
	}
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	if (include_asmjit) {
		backends.emplace_back("asmjit");
	}
#else
	(void) include_asmjit;
#endif
	return backends;
}

/// Those of @p wanted that this build has, in the order of @p wanted: for a test of what only some backends do.
inline std::vector<std::string> availableBackends(std::initializer_list<const char*> wanted) {
	const auto available = availableBackends();
	std::vector<std::string> backends;
	for (const auto* backend : wanted) {
		if (std::find(available.begin(), available.end(), backend) != available.end()) {
			backends.emplace_back(backend);
		}
	}
	return backends;
}

} // namespace nautilus::testing
