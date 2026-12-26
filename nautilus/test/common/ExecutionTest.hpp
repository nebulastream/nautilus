#pragma once

#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <functional>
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

using OptionsTweak = std::function<void(engine::Options&)>;

/// Applies the `NAUTILUS_IR_VERIFY=1` corpus gate (V7): when set, every
/// engine built through `makeEngine` verifies the IR after each pass and
/// throws on the first violation, turning any test run into a verifier
/// sweep over whatever IR shapes that run exercises. Off by default so
/// ordinary test runs pay no extra verification cost.
inline void applyIrVerifyEnvHook(engine::Options& options) {
	const char* verify = std::getenv("NAUTILUS_IR_VERIFY");
	if (verify != nullptr && std::string(verify) == "1") {
		options.setOption("ir.verifyAfterEachPass", true);
		options.setOption("ir.failOnVerifyError", true);
	}
}

inline std::vector<std::string> availableBackends(bool include_asmjit = true) {
	std::vector<std::string> backends;
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
#ifdef ENABLE_C_BACKEND
	backends.emplace_back("cpp");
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
#ifdef ENABLE_TBC_BACKEND
	// Pseudo-backends of the chain 0.3 tracer -> NIR -> conversion -> tbc on NIR (tracing.nirChain). The other
	// backends run the default pipeline: the direct NIR tracer and the conversion (a NIR backend, or the bridge to the
	// 0.3 IR for the rest).
	backends.emplace_back("nir-tbc");
	// the 0.3 pipeline (tracing.nirTracer=false), the fallback of the cut-over, on tbc
	backends.emplace_back("legacy-tbc");
#ifdef ENABLE_TBC_JIT
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		backends.emplace_back("nir-tbc-jit");
	}
#endif
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	if (include_asmjit) {
		backends.emplace_back("asmjit");
		// the 0.3 pipeline on asmjit
		backends.emplace_back("legacy-asmjit");
	}
#else
	(void) include_asmjit;
#endif
	return backends;
}

inline engine::NautilusEngine makeEngine(const std::string& backend, const OptionsTweak& tweak = {}) {
	engine::Options options;
	if (backend == "interpreter") {
		options.setOption("engine.Compilation", false);
	} else if (backend == "tbc-jit") {
		options.setOption("engine.backend", std::string("tbc"));
		options.setOption("tbc.mode", std::string("jit"));
	} else if (backend == "nir-tbc" || backend == "nir-tbc-jit") {
		// the 0.3 tracer, mapped to NIR and converted
		options.setOption("engine.backend", std::string("nirtbc"));
		options.setOption("tracing.nirTracer", false);
		options.setOption("tracing.nirChain", true);
		options.setOption("tbc.mode", std::string(backend == "nir-tbc-jit" ? "jit" : "interp"));
	} else if (backend == "legacy-tbc" || backend == "legacy-asmjit") {
		// the 0.3 pipeline: the 0.3 tracer and the IR passes
		options.setOption("engine.backend", backend.substr(std::string("legacy-").size()));
		options.setOption("tracing.nirTracer", false);
		options.setOption("tbc.mode", std::string("interp"));
	} else {
		options.setOption("engine.backend", backend);
		options.setOption("tbc.mode", std::string("interp")); // "tbc-jit" is the other mode
	}
	applyIrVerifyEnvHook(options);
	if (tweak) {
		tweak(options);
	}
	return engine::NautilusEngine(options);
}

// Runs `body(engine)` once per available backend (and once for the interpreter
// when `include_interpreter` is true), each inside its own Catch2
// DYNAMIC_SECTION named after the backend. `tweak` lets callers layer extra
// options (e.g. mlir intrinsics) on top of the defaults.
template <typename Body>
inline void forEachBackend(Body&& body, bool include_interpreter = true, const OptionsTweak& tweak = {},
                           bool include_asmjit = true) {
	if (include_interpreter) {
		DYNAMIC_SECTION("interpreter") {
			auto engine = makeEngine("interpreter", tweak);
			body(engine);
		}
	}
#ifdef ENABLE_TRACING
	for (const auto& backend : availableBackends(include_asmjit)) {
		DYNAMIC_SECTION(backend) {
			auto engine = makeEngine(backend, tweak);
			body(engine);
		}
	}
#else
	(void) include_asmjit;
#endif
}

} // namespace nautilus::testing
