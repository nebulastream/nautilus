#include "ExecutionTest.hpp"
#include "RuntimeCallFunctions.hpp"
#include "nautilus/Engine.hpp"
#include <catch2/catch_all.hpp>

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)
#include "InliningTestAnchors.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/inline.hpp"
#include "nautilus/nir/Artifact.hpp"
#include <algorithm>
#endif

namespace nautilus::engine {

TEST_CASE("Inlining plugin: linkable", "[inlining][smoke]") {
	SUCCEED("nautilus-inlining plugin is built and linkable");
}

#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)

// A host is expected to actually exercise the inlining pass when:
//   the compiler is Clang in the supported 19-22 range.
// On such hosts the pass plugin is always loaded via `nautilus_inline()`
// in the test CMakeLists, so the registry MUST be populated by the time
// the test binary starts running. On any other host we expect the
// registry to be empty. Historically we conditionally asserted "sub is
// registered IFF add is registered", which allowed a silent-skip failure
// mode where the pass ran but added nothing.
#if defined(__clang__) && __clang_major__ >= 19 && __clang_major__ < 23
#define NAUTILUS_INLINING_EXPECTED_ACTIVE 1
#else
#define NAUTILUS_INLINING_EXPECTED_ACTIVE 0
#endif

// Defense-in-depth smoke test: if inlining is actually active, the Clang
// pass plugin registered bitcode for the annotated helpers at program load
// time and the file-scope InliningPluginRegistrar installed closures into
// the core LLVMBackendHooks. Verify both.
TEST_CASE("Inlining plugin installs backend hooks", "[inlining][smoke]") {
	const auto& hooks = nautilus::compiler::mlir::getLLVMBackendHooks();
	REQUIRE(static_cast<bool>(hooks.preOptModuleTransform));
	REQUIRE(static_cast<bool>(hooks.jitSymbolContributor));
	REQUIRE(static_cast<bool>(hooks.callNameOverride));
}

TEST_CASE("InlineFunctionRegistry contains annotated helpers", "[inlining][smoke]") {
	// Reference the helpers so they are definitely instantiated in this TU
	// and the Clang pass finds them during compilation of the test binary.
	REQUIRE(add(1, 2) == 3);
	REQUIRE(sub(5, 2) == 3);
	const bool haveAddBitcode =
	    InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&add));
	const bool haveSubBitcode =
	    InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&sub));
#if NAUTILUS_INLINING_EXPECTED_ACTIVE
	// On a supported toolchain both must be present — a partial registry
	// indicates the pass ran but dropped entries silently.
	REQUIRE(haveAddBitcode);
	REQUIRE(haveSubBitcode);
#else
	// On other hosts the pass didn't run, and the registry is expected to
	// be empty for these helpers. Don't require emptiness though — a user
	// could have linked in a supported-toolchain archive.
	(void) haveAddBitcode;
	(void) haveSubBitcode;
#endif
}

// Drives the annotated helper functions through the engine, exercising the
// full JIT-time inlining path against the plugin's own copies of the common
// RunctimeCallFunctions.hpp helpers (which carry NAUTILUS_INLINE).
static void inlinedFunctionCallTests(engine::NautilusEngine& engine) {
	SECTION("simpleDirectCall") {
		auto f = engine.registerFunction(simpleDirectCall);
		REQUIRE(f(10, 10) == 20);
		REQUIRE(f(0, 1) == 1);
	}

	SECTION("dynCastCall") {
		auto f = engine.registerFunction(dynCastCall);
		REQUIRE(f(&detail::inlining_anchor_derived) == 0);
	}

	SECTION("directCallWithNestedCalls") {
		auto f = engine.registerFunction(directCallWithNestedCalls);
		REQUIRE(f(10, 10) == 20);
		REQUIRE(f(0, 1) == 0);
	}

	SECTION("directCallComplexFunction") {
		auto f = engine.registerFunction(directCallComplexFunction);
		REQUIRE(f(10, 10) == 0);
		REQUIRE(f(100, 100) == 1);
	}

	SECTION("twoDistinctFunctionCalls") {
		auto f = engine.registerFunction(callTwoFunctions);
		REQUIRE(f(10, 10) == 20);
		REQUIRE(f(0, 1) == 0);
	}

	SECTION("loopDirectCall") {
		auto f = engine.registerFunction(loopDirectCall);
		REQUIRE(f(10, 10) == 100);
		REQUIRE(f(1, 1) == 1);
		REQUIRE(f(0, 1) == 0);
	}

	SECTION("loopDirectCall2") {
		auto f = engine.registerFunction(loopDirectCall2);
		REQUIRE(f(10) == 420);
		REQUIRE(f(1) == 42);
		REQUIRE(f(0) == 0);
	}

	SECTION("voidCall") {
		auto f = engine.registerFunction(voidFuncCall);
		REQUIRE_NOTHROW(f(10, 10));
	}

	SECTION("callMemberFunction") {
		auto f = engine.registerFunction(callMemberFunction);
		auto c = Clazz();
		auto res = f(&c);
		REQUIRE(res == 42);
	}

	SECTION("countFuncCall") {
		auto f = engine.registerFunction(callCountFuncCall);
		REQUIRE(f(true) == 1);
		REQUIRE(f(false) == 2);
	}
}

TEST_CASE("Inlined Function Call Test") {
	auto engine = nautilus::testing::makeEngine("mlir", [](engine::Options& opts) {
		opts.setOption("engine.Compilation", true);
		opts.setOption("mlir.enableMultithreading", false);
		opts.setOption("mlir.inline_invoke_calls", true);
	});
	inlinedFunctionCallTests(engine);
}

// --------------------------------------------------------------------------
// Additional coverage tests added in the plugin hardening pass.
// --------------------------------------------------------------------------

// The `callNameOverride` hook installed by the inlining plugin must
// produce a distinct, hex-formatted name per input pointer, and must return
// nullopt for pointers whose bitcode isn't registered. This is the contract
// the MLIR backend relies on when deciding whether to route a call through
// the JIT-time inliner.
TEST_CASE("callNameOverride hook returns stable hex names", "[inlining][unit]") {
	const auto& hooks = nautilus::compiler::mlir::getLLVMBackendHooks();
	REQUIRE(static_cast<bool>(hooks.callNameOverride));

	// An on-stack object cannot be a registered function pointer, so the
	// hook must decline to rename it.
	int localStackObject = 0;
	void* unknownPtr = reinterpret_cast<void*>(&localStackObject);
	REQUIRE_FALSE(hooks.callNameOverride(unknownPtr).has_value());

#if NAUTILUS_INLINING_EXPECTED_ACTIVE
	// For a registered helper the hook must return a stable, non-empty
	// hex-formatted string that round-trips via repeated calls (i.e. the
	// name is deterministic for the same pointer — format drift between
	// call sites would break JIT inlining silently).
	void* addAddr = reinterpret_cast<void*>(&add);
	auto overriddenAdd = hooks.callNameOverride(addAddr);
	REQUIRE(overriddenAdd.has_value());
	REQUIRE(!overriddenAdd->empty());
	REQUIRE(overriddenAdd->rfind("0x", 0) == 0); // starts with "0x"
	REQUIRE(*overriddenAdd == *hooks.callNameOverride(addAddr));

	// Distinct registered functions must yield distinct names (address
	// uniqueness must survive the hex encoding).
	void* subAddr = reinterpret_cast<void*>(&sub);
	auto overriddenSub = hooks.callNameOverride(subAddr);
	REQUIRE(overriddenSub.has_value());
	REQUIRE(*overriddenAdd != *overriddenSub);
#endif
}

// The registry must distinguish "not registered" from "registered as empty
// bitcode" — previously both returned the same `static std::string empty`
// sentinel, which masked genuine miss cases. An unknown pointer must yield
// `std::nullopt`.
TEST_CASE("InlineFunctionRegistry reports misses distinctly", "[inlining][unit]") {
	// Use a stack address that will never be a registered function pointer.
	int localStackObject = 0;
	void* unknownPtr = reinterpret_cast<void*>(&localStackObject);
	const auto bitcode = InlineFunctionRegistry::instance().getBitcode(unknownPtr);
	REQUIRE_FALSE(bitcode.has_value());
	REQUIRE_FALSE(InlineFunctionRegistry::instance().containsFunctionBitcode(unknownPtr));
}

// When `mlir.inline_invoke_calls` is disabled, the engine must still be
// able to compile and execute the same traced functions — falling back to
// the opaque proxy-call path. This is the path that H2 (replacing the
// throw with a skip) protects against: even on the inlining path, any
// per-candidate failure should degrade to this same behaviour.
TEST_CASE("Inlining disabled path still executes correctly", "[inlining][unit]") {
	auto engine = nautilus::testing::makeEngine("mlir", [](engine::Options& opts) {
		opts.setOption("engine.Compilation", true);
		opts.setOption("mlir.enableMultithreading", false);
		opts.setOption("mlir.inline_invoke_calls", false);
	});
	auto f = engine.registerFunction(simpleDirectCall);
	REQUIRE(f(10, 10) == 20);
	REQUIRE(f(1, 2) == 3);
}

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
// Code with inlined calls is saved as a native payload (07-serialization.md §2.1): what the inlined functions refer to
// is found by the name it was registered with, and the hash of the bitcode is in the payload.
TEST_CASE("A module with inlined calls is saved with its native code", "[inlining][payload]") {
	for (const bool inlining : {true, false}) {
		CAPTURE(inlining);
		const auto configure = [inlining](engine::Options& opts) {
			opts.setOption("mlir.enableMultithreading", false);
			opts.setOption("mlir.inline_invoke_calls", inlining);
			opts.setOption("engine.pointers.buildId", true);
		};
		auto engine = nautilus::testing::makeEngine("mlir", configure);
		auto module = engine.createModule();
		module.registerFunction("direct", simpleDirectCall);
		module.registerFunction("nested", directCallWithNestedCalls);
		module.registerFunction("complex", directCallComplexFunction);
		module.registerFunction("loop", loopDirectCall2);
		module.registerFunction("count", callCountFuncCall);
		const auto saved = saveArtifact(module.compile());
		INFO(saved.ineligibleReason);
		REQUIRE(saved.hasPayload());
		const auto artifact = nir::readArtifact(saved.bytes);
		REQUIRE(artifact.error.empty());
		REQUIRE(artifact.artifact->payloads.size() == 1);
		const auto& payload = artifact.artifact->payloads[0];
		CHECK(payload.inlinedBitcode.has_value() == inlining);
		// `add` and the like are in the code, not called; `countFuncCall` has no bitcode and stays a pointer
		const auto pointers = std::count_if(payload.imports.begin(), payload.imports.end(),
		                                    [](const auto& import) { return import.cls == nir::ImportClass::Pointer; });
		if (inlining) {
			CHECK(pointers == 1);
		} else {
			CHECK(pointers > 1);
		}
		for (const auto& import : payload.imports) {
			CHECK(import.symbol.find("0x") == std::string::npos); // no address of this process
		}

		auto other = nautilus::testing::makeEngine("mlir", configure);
		auto loaded = loadModule(other, saved.bytes);
		const auto* used = loaded.getStatistics()->find("artifact.payload");
		const auto* rejected = loaded.getStatistics()->find("cache.payloadRejected");
		INFO((rejected != nullptr ? std::get<std::string>(*rejected) : std::string()));
		REQUIRE(used != nullptr);
		CHECK(std::get<int64_t>(*used) == 1);
		CHECK(loaded.getFunction<int32_t(int32_t, int32_t)>("direct")(10, 10) == 20);
		CHECK(loaded.getFunction<int32_t(int32_t, int32_t)>("nested")(10, 10) == 20);
		CHECK(loaded.getFunction<int32_t(int32_t, int32_t)>("complex")(100, 100) == 1);
		CHECK(loaded.getFunction<int32_t(int32_t)>("loop")(10) == 420);
		// a function with state: the inlined code and the code of the application use the same counter
		const auto before = loaded.getFunction<int32_t(bool)>("count")(true);
		CHECK(loaded.getFunction<int32_t(bool)>("count")(false) == before + 1);

		// code that was compiled with the other setting is not used: it would call what this process inlines
		auto mismatched = nautilus::testing::makeEngine("mlir", [inlining](engine::Options& opts) {
			opts.setOption("mlir.enableMultithreading", false);
			opts.setOption("mlir.inline_invoke_calls", !inlining);
			opts.setOption("engine.pointers.buildId", true);
		});
		auto recompiled = loadModule(mismatched, saved.bytes);
		CHECK(recompiled.getFunction<int32_t(int32_t, int32_t)>("direct")(10, 10) == 20);
	}
}

TEST_CASE("The identity of an inlined function is that of its bitcode", "[inlining][payload]") {
	const auto& identity = nautilus::compiler::mlir::getLLVMBackendHooks().codeIdentity;
	REQUIRE(static_cast<bool>(identity));
	int local = 0;
	CHECK_FALSE(identity(&local).has_value());
	const auto ofAdd = identity(reinterpret_cast<void*>(&add));
	const auto ofSub = identity(reinterpret_cast<void*>(&sub));
	const auto ofBoth = identity(reinterpret_cast<void*>(&addAndSub));
	REQUIRE(ofAdd.has_value());
	REQUIRE(ofSub.has_value());
	REQUIRE(ofBoth.has_value());
	CHECK(*ofAdd != *ofSub);
	CHECK(*ofBoth != *ofAdd);
	CHECK(*ofAdd == *identity(reinterpret_cast<void*>(&add)));
	// no address of this process is in it
	CHECK(ofAdd->find("0x") == std::string::npos);

	const auto& registry = InlineFunctionRegistry::instance();
	const auto& hooks = nautilus::compiler::mlir::getLLVMBackendHooks();
	for (const auto& [name, address] : registry.getSymbolTable()) {
		const auto found = hooks.symbolName(address);
		REQUIRE(found.has_value());
		CHECK(hooks.symbolAddress(*found) == address);
	}
}
#endif

#endif

} // namespace nautilus::engine
