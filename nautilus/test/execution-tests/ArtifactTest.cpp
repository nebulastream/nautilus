// Native payloads: `saveArtifact` and `loadModule` of an artifact (plan M5.6, 07-serialization.md §2.1, §2.2).
#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/config.hpp"
#include "nautilus/data.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_memcpy.hpp"
#include "nautilus/val_std.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <functional>
#include <map>
#include <stdexcept>

// payloads are ELF only
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"
#include "nautilus/compiler/backends/mlir/SymbolPolicy.hpp"

namespace nautilus::engine {
namespace {

int64_t artifactTriple(int64_t x) noexcept {
	return 3 * x;
}

int64_t artifactThrow(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return x;
}

int liveGuards = 0;

struct Guard {
	int64_t value = 0;
	Guard() noexcept {
		++liveGuards;
	}
	~Guard() noexcept {
		--liveGuards;
	}
};

val<int64_t> callsAndLoops(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + invoke(artifactTriple, i);
	}
	return sum;
}

val<int64_t> throwsPastGuard(val<int64_t> x) {
	val<Guard> guard;
	guard.set(&Guard::value, x);
	return invoke(artifactThrow, x) + guard.get(&Guard::value);
}

auto guardedCallee = NautilusFunction {"guardedCallee", throwsPastGuard};

/// Nothing to clean up here, so the call is a plain call that the MLIR inliner replaces by the callee.
val<int64_t> callsGuardedCallee(val<int64_t> x) {
	return guardedCallee(x);
}

val<int64_t> divides(val<int64_t> a, val<int64_t> b) {
	return a / b;
}

/// The copy is a call of `memcpy`, a system symbol.
val<int64_t> copies(val<int64_t*> to, val<int64_t*> from, val<uint64_t> bytes) {
	nautilus::memcpy(static_cast<val<void*>>(to), static_cast<val<const void*>>(from), bytes);
	return *to;
}

Options optionsFor(const std::string& backend) {
	Options options;
	if (!backend.empty()) {
		options.setOption("engine.backend", backend);
	}
	options.setOption("engine.pointers.buildId", true);
	return options;
}

CompiledModule compileSample(NautilusEngine& engine) {
	auto module = engine.createModule("artifact.test");
	module.registerFunction("loop", callsAndLoops);
	module.registerFunction("guard", throwsPastGuard);
	module.registerFunction("divide", divides);
	module.registerFunction("copy", copies);
	return module.compile();
}

void checkSample(CompiledModule& module) {
	CHECK(module.getFunction<int64_t(int64_t)>("loop")(5) == 30);
	auto guard = module.getFunction<int64_t(int64_t)>("guard");
	CHECK(guard(4) == 8);
	CHECK(liveGuards == 0);
	CHECK_THROWS_AS(guard(-1), std::runtime_error);
	CHECK(liveGuards == 0); // the destructor ran while the exception passed through
	auto divide = module.getFunction<int64_t(int64_t, int64_t)>("divide");
	CHECK(divide(42, 6) == 7);
	CHECK_THROWS(divide(1, 0));
	int64_t from[3] = {17, 18, 19}, to[3] = {};
	CHECK(module.getFunction<int64_t(int64_t*, int64_t*, uint64_t)>("copy")(to, from, sizeof(from)) == 17);
	CHECK(to[2] == 19);
}

std::string statistic(const CompiledModule& module, const std::string& name) {
	const auto statistics = module.getStatistics();
	const auto* value = statistics == nullptr ? nullptr : statistics->find(name);
	if (value == nullptr) {
		return "";
	}
	if (const auto* text = std::get_if<std::string>(value)) {
		return *text;
	}
	const auto* number = std::get_if<int64_t>(value);
	return number != nullptr ? std::to_string(*number) : "?";
}

std::vector<uint8_t> sampleArtifact(const std::string& cpu = "") {
	NautilusEngine engine(optionsFor("tbc"));
	auto saved = saveArtifact(compileSample(engine), {cpu});
	INFO(saved.ineligibleReason);
	REQUIRE(saved.hasPayload());
	return saved.bytes;
}

} // namespace

TEST_CASE("Artifacts: the payload is linked instead of compiled", "[artifact][payload]") {
	for (const auto* cpu : {"", "generic"}) {
		const auto bytes = sampleArtifact(cpu);
		const auto info = inspectModule(bytes);
		REQUIRE(info.artifact);
		REQUIRE(info.payloads.size() == 1);
		CHECK(info.artifactError.empty());
		if (std::string(cpu) == "generic") {
			CHECK(info.payloads[0].cpu == "generic");
			CHECK(info.payloads[0].features.find("avx") == std::string::npos);
		}
		// single-tier mlir, and the default tiers: tier 0 is skipped
		for (const auto* backend : {"mlir", ""}) {
			DYNAMIC_SECTION("cpu '" << cpu << "', backend '" << backend << "'") {
				NautilusEngine engine(optionsFor(backend));
				auto loaded = loadModule(engine, bytes);
				CHECK(statistic(loaded, "cache.payloadRejected") == "");
				CHECK(statistic(loaded, "artifact.payload") == "1");
				CHECK(statistic(loaded, "tier") == "tier1");
				checkSample(loaded);
				CHECK_THROWS_AS((loaded.getFunction<int32_t(int32_t)>("loop")), ImageError);
				CHECK(saveArtifact(loaded).bytes == bytes);
			}
		}
	}
}

// The MLIR inliner moves the landing pad of `guardedCallee` into `callsGuardedCallee`, which has none of its own, and
// erases the callee, the only function that named the personality routine. The caller must then get the personality
// of a payload (`nautilus_rt_personality`), not `__gxx_personality_v0`, which a persistable module does not declare:
// translating a reference to it crashed `saveArtifact`.
TEST_CASE("Artifacts: a landing pad that only inlining brings into a function", "[artifact][payload]") {
	NautilusEngine engine(optionsFor("tbc"));
	auto module = engine.createModule();
	module.registerFunction("outer", callsGuardedCallee);
	const auto saved = saveArtifact(module.compile());
	INFO(saved.ineligibleReason);
	REQUIRE(saved.hasPayload());
	NautilusEngine receiver(optionsFor("mlir"));
	auto loaded = loadModule(receiver, saved.bytes);
	CHECK(statistic(loaded, "artifact.payload") == "1");
	auto outer = loaded.getFunction<int64_t(int64_t)>("outer");
	CHECK(outer(4) == 8);
	CHECK_THROWS_AS(outer(-1), std::runtime_error);
	CHECK(liveGuards == 0); // the destructor ran in the inlined landing pad
}

#if defined(__x86_64__)
TEST_CASE("Artifacts: a payload is placed like compiled code", "[artifact][payload]") {
	const auto callee = reinterpret_cast<uint64_t>(&artifactTriple);
	if (callee < (uint64_t {1} << 32)) {
		SKIP("a position-dependent executable has no room below it");
	}
	NautilusEngine engine(optionsFor("mlir"));
	auto module = engine.createModule();
	module.registerFunction("loop", callsAndLoops);
	const auto saved = saveArtifact(module.compile());
	REQUIRE(saved.hasPayload());
	auto loaded = loadModule(engine, saved.bytes);
	REQUIRE(statistic(loaded, "artifact.payload") == "1");
	REQUIRE(loaded.getFunction<int64_t(int64_t)>("loop")(5) == 30);
	// in reach of a direct call, not behind a stub (NearCodeMemoryManager.hpp)
	auto& executable = const_cast<compiler::Executable&>(*loaded.getExecutable());
	const auto code = reinterpret_cast<uint64_t>(executable.getInvocableFunctionPtr("loop"));
	CHECK((code < callee ? callee - code : code - callee) < (uint64_t {1} << 31));
}
#endif

TEST_CASE("Artifacts: other backends compile the image", "[artifact][payload]") {
	const auto bytes = sampleArtifact();
	for (const auto& backend : testing::availableBackends()) {
		if (backend != "tbc" && backend != "cpp" && backend != "asmjit") {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			NautilusEngine engine(optionsFor(backend));
			auto loaded = loadModule(engine, bytes);
			CHECK(statistic(loaded, "artifact.payload") == "");
			checkSample(loaded);
		}
	}
}

TEST_CASE("Artifacts: a payload that does not fit is rejected and the image compiled", "[artifact][payload]") {
	const auto bytes = sampleArtifact();
	struct Case {
		const char* name;
		const char* reason;
		std::function<void(nir::Artifact&)> change;
	};
	const auto first = [](nir::Artifact& a) -> nir::NativePayload& {
		return a.payloads.at(0);
	};
	const std::vector<Case> cases = {
	    {"another build", "buildId",
	     [](nir::Artifact& a) { a.set(nir::DescriptorKey::CoreBuildId, std::vector<uint8_t>(20, 1)); }},
	    {"no build id", "descriptor",
	     [](nir::Artifact& a) { a.descriptor.erase(static_cast<uint16_t>(nir::DescriptorKey::CoreBuildId)); }},
	    {"no structural hash", "descriptor",
	     [](nir::Artifact& a) { a.descriptor.erase(static_cast<uint16_t>(nir::DescriptorKey::StructuralHash)); }},
	    {"another backend", "backend", [&](nir::Artifact& a) { first(a).backend = "other"; }},
	    {"another LLVM", "llvmVersion", [&](nir::Artifact& a) { first(a).llvmVersion = "21.0.0"; }},
	    {"another target", "target", [&](nir::Artifact& a) { first(a).triple = "riscv64-unknown-linux-gnu"; }},
	    {"another data layout", "target", [&](nir::Artifact& a) { first(a).dataLayout = "E"; }},
	    {"another cpu", "cpu", [&](nir::Artifact& a) { first(a).cpu = "i486"; }},
	    {"a feature the host lacks", "cpuFeature", [&](nir::Artifact& a) { first(a).features += ",+no-such-feature"; }},
	    {"spliced bitcode", "inlining", [&](nir::Artifact& a) { first(a).inlinedBitcode.emplace(16, uint8_t {1}); }},
	    {"no object", "object", [&](nir::Artifact& a) { first(a).object.clear(); }},
	    {"half an object", "object", [&](nir::Artifact& a) { first(a).object.resize(first(a).object.size() / 2); }},
	    {"an import is missing", "import", [&](nir::Artifact& a) { first(a).imports.pop_back(); }},
	    {"an import twice", "import", [&](nir::Artifact& a) { first(a).imports.push_back(first(a).imports.front()); }},
	    {"an index out of bounds", "import",
	     [&](nir::Artifact& a) {
		     for (auto& i : first(a).imports) {
			     i.index += i.cls == nir::ImportClass::Pointer ? 1000 : 0;
		     }
	     }},
	    {"a system symbol that is not on the list", "import",
	     [&](nir::Artifact& a) { first(a).imports.push_back({"system", nir::ImportClass::SystemSymbol, 0}); }},
	    {"a stub", "import", [&](nir::Artifact& a) { first(a).imports.push_back({"s", nir::ImportClass::Stub, 0}); }},
	};
	for (const auto& c : cases) {
		DYNAMIC_SECTION(c.name) {
			auto artifact = *nir::readArtifact(bytes).artifact;
			c.change(artifact);
			NautilusEngine engine(optionsFor("mlir"));
			auto loaded = loadModule(engine, nir::writeArtifact(artifact));
			const auto reason = statistic(loaded, "cache.payloadRejected");
			INFO(reason);
			CHECK(reason.substr(0, reason.find(':')) == c.reason);
			CHECK(statistic(loaded, "artifact.payload") == "");
			checkSample(loaded);
		}
	}
	SECTION("a damaged container still gives its image") {
		auto damaged = bytes;
		damaged.back() ^= 0xFF;
		damaged[damaged.size() - 9] ^= 0xFF;
		NautilusEngine engine(optionsFor("mlir"));
		auto loaded = loadModule(engine, damaged);
		CHECK(statistic(loaded, "cache.payloadRejected") == "container: checksum mismatch");
		checkSample(loaded);
	}
	SECTION("debug information asks for a compile") {
		auto options = optionsFor("mlir");
		options.setOption("debug", true);
		NautilusEngine engine(options);
		auto loaded = loadModule(engine, bytes);
		CHECK(statistic(loaded, "cache.payloadRejected") == "debugInfo");
		checkSample(loaded);
	}
}

TEST_CASE("Artifacts: bindings and data objects are those of the load", "[artifact][payload]") {
	int64_t value = 10;
	RuntimeBindings bindings;
	auto state = bindings.bind<int64_t>("state", &value);
	NautilusEngine source(optionsFor("tbc"));
	auto module = source.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int64_t>(val<int64_t>)>("add", [state](val<int64_t> delta) -> val<int64_t> {
		const auto table = constData(std::array<int64_t, 4> {5, 7, 11, 13});
		*state.get() += table[delta];
		return *state.get();
	});
	const auto saved = saveArtifact(module.compile());
	INFO(saved.ineligibleReason);
	REQUIRE(saved.hasPayload());

	NautilusEngine target(optionsFor("mlir"));
	int64_t one = 1, two = 2;
	RuntimeBindings first, second;
	(void) first.bind<int64_t>("state", &one);
	(void) second.bind<int64_t>("state", &two);
	auto a = loadModule(target, saved.bytes, first);
	auto b = loadModule(target, saved.bytes, second);
	CHECK(statistic(a, "artifact.payload") == "1");
	CHECK(a.getFunction<int64_t(int64_t)>("add")(1) == 8);
	CHECK(b.getFunction<int64_t(int64_t)>("add")(3) == 15);
	CHECK(one == 8);
	CHECK(two == 15);
	CHECK(value == 10);
}

TEST_CASE("Artifacts: two bindings may be one object", "[artifact][payload]") {
	// LLVM takes two symbols for two objects; the lowering must not let it (MLIRNirLowering.cpp, importedAddress)
	RuntimeBindings bindings;
	int64_t x = 0, y = 0;
	auto a = bindings.bind<int64_t>("a", &x);
	auto b = bindings.bind<int64_t>("b", &y);
	NautilusEngine source(optionsFor("tbc"));
	auto module = source.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int64_t>()>("f", [a, b]() -> val<int64_t> {
		*a.get() = val<int64_t>(1);
		*b.get() = val<int64_t>(2);
		return *a.get();
	});
	module.registerFunction<val<bool>()>("same", [a, b]() -> val<bool> { return a.get() == b.get(); });
	const auto saved = saveArtifact(module.compile());
	REQUIRE(saved.hasPayload());

	int64_t shared = 0;
	RuntimeBindings aliased;
	(void) aliased.bind<int64_t>("a", &shared);
	(void) aliased.bind<int64_t>("b", &shared);
	NautilusEngine target(optionsFor("mlir"));
	auto loaded = loadModule(target, saved.bytes, aliased);
	REQUIRE(statistic(loaded, "artifact.payload") == "1");
	CHECK(loaded.getFunction<int64_t()>("f")() == 2);
	CHECK(loaded.getFunction<bool()>("same")());
}

TEST_CASE("Artifacts: a module that is not portable has no payload", "[artifact][payload]") {
	Options options;
	options.setOption("engine.backend", std::string("tbc"));
	NautilusEngine engine(options); // names no pointers
	auto module = engine.createModule();
	module.registerFunction("loop", callsAndLoops);
	const auto saved = saveArtifact(module.compile());
	CHECK_FALSE(saved.hasPayload());
	CHECK(saved.ineligibleReason == "pointer.processLocal");
	auto loaded = loadModule(engine, saved.bytes);
	CHECK(loaded.getFunction<int64_t(int64_t)>("loop")(5) == 30);
}

TEST_CASE("Artifacts: an unknown CPU name fails", "[artifact][payload]") {
	NautilusEngine engine(optionsFor("tbc"));
	const auto compiled = compileSample(engine);
	CHECK_THROWS_WITH(saveArtifact(compiled, {"no-such-cpu"}), Catch::Matchers::ContainsSubstring("no-such-cpu"));
	CHECK_THROWS_WITH(saveArtifact(compiled, {"i486"}), Catch::Matchers::ContainsSubstring("i486"));
	auto options = optionsFor("mlir");
	options.setOption("engine.mlir.targetCpu", std::string("generic"));
	NautilusEngine generic(options);
	auto module = compileSample(generic);
	checkSample(module);
}

#if defined(__aarch64__)
// Linux does not report every extension of a CPU (07 §2.1): what the code uses beyond the baseline is listed in the
// payload whether the host detection knows its name or not, so that a CPU without it rejects the payload.
TEST_CASE("Artifacts: the payload lists every extension of its CPU", "[artifact][payload]") {
	const auto featuresFor = [](const std::string& cpu) {
		return "," + inspectModule(sampleArtifact(cpu)).payloads.at(0).features + ",";
	};
	const auto neoverse = featuresFor("neoverse-v2");
	CAPTURE(neoverse);
	for (const auto* feature : {"neon", "lse", "sve2", "rcpc", "fp16fml", "v8.2a"}) {
		CAPTURE(feature);
		CHECK(neoverse.find("+" + std::string(feature) + ",") != std::string::npos);
	}
	CHECK(neoverse.find("fuse") == std::string::npos); // tuning, which every CPU can run
	const auto generic = featuresFor("generic");
	CAPTURE(generic);
	CHECK(generic.find("+neon,") != std::string::npos);
	CHECK(generic.find("lse") == std::string::npos);
	CHECK(generic.find("fuse") == std::string::npos);
}
#endif

TEST_CASE("Artifacts: any bytes in place of the object are read safely", "[artifact][payload]") {
	const auto object = nir::readArtifact(sampleArtifact()).artifact->payloads.at(0).object;
	CHECK(compiler::mlir::inspectPayloadObject(object).error.empty());
	for (size_t size = 0; size < object.size(); size += 7) {
		(void) compiler::mlir::inspectPayloadObject(std::span(object).first(size));
	}
	auto changed = object;
	for (size_t i = 0; i < object.size(); ++i) {
		for (const uint8_t value : {uint8_t {0xFF}, uint8_t {0x7F}, uint8_t(object[i] + 1)}) {
			changed[i] = value;
			(void) compiler::mlir::inspectPayloadObject(changed);
		}
		changed[i] = object[i];
	}
}

// The names are in the code of every stored payload and in the documentation (07 §2.1).
TEST_CASE("Artifacts: the symbols of the loader policy", "[artifact][payload]") {
	using Use = compiler::mlir::SymbolReference::Use;
	const auto& policy = compiler::mlir::loaderSymbolPolicy();
	const nir::Module module;
	CHECK(policy.external(module, {nir::ImportClass::Pointer, 3, Use::Call}) == "__nautilus_ptr_3");
	CHECK(policy.external(module, {nir::ImportClass::Pointer, 3, Use::Call, 2}) == "__nautilus_ptr_3.2");
	CHECK(policy.external(module, {nir::ImportClass::Pointer, 3, Use::Address}) == "__nautilus_ptr_3.addr");
	CHECK(policy.external(module, {nir::ImportClass::Binding, 0, Use::Address}) == "__nautilus_bind_0.addr");
	CHECK(policy.external(module, {nir::ImportClass::Data, 1, Use::Address}) == "__nautilus_data_1.addr");
	CHECK(policy.external(module, {nir::ImportClass::Intrinsic, 12, Use::Call}) == "__nautilus_intr_12");
	CHECK_THROWS_AS(policy.external(module, {nir::ImportClass::RuntimeHelper, 0, Use::Call}), std::logic_error);
	CHECK(std::string(policy.personality()) == "nautilus_rt_personality");
}

TEST_CASE("Artifacts: a payload refers to the outside by the names of the loader policy", "[artifact][payload]") {
	int64_t value = 0;
	RuntimeBindings bindings;
	auto state = bindings.bind<int64_t>("state", &value);
	NautilusEngine engine(optionsFor("tbc"));
	auto module = engine.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int64_t>(val<int64_t>)>("f", [state](val<int64_t> x) -> val<int64_t> {
		const auto table = constData(std::array<int64_t, 4> {5, 7, 11, 13});
		*state.get() += table[x];
		return throwsPastGuard(x) / *state.get();
	});
	const auto saved = saveArtifact(module.compile());
	INFO(saved.ineligibleReason);
	REQUIRE(saved.hasPayload());

	const auto payload = nir::readArtifact(saved.bytes).artifact->payloads.at(0);
	std::map<std::string, nir::ImportClass> imports;
	for (const auto& import : payload.imports) {
		CAPTURE(import.symbol);
		CHECK(imports.emplace(import.symbol, import.cls).second);
		if (import.cls == nir::ImportClass::Pointer) {
			CHECK(import.symbol.starts_with("__nautilus_ptr_" + std::to_string(import.index)));
		}
	}
	CHECK(imports.contains("__nautilus_ptr_0"));
	CHECK(imports.at("__nautilus_bind_0.addr") == nir::ImportClass::Binding);
	CHECK(imports.at("__nautilus_data_0.addr") == nir::ImportClass::Data);
	CHECK(imports.at("nautilus_rt_throw_arith") == nir::ImportClass::RuntimeHelper);
	CHECK(imports.at("nautilus_rt_personality") == nir::ImportClass::RuntimeHelper);
	CHECK(compiler::mlir::inspectPayloadObject(payload.object).functions == std::vector<std::string> {"f"});
}

} // namespace nautilus::engine

#endif
