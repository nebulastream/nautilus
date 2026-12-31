#include "ProgramTest.hpp"
#include "nautilus/config.hpp"
#include <algorithm>
#include <variant>

#ifdef ENABLE_TRACING
#include "Golden.hpp"
#include "NirTestUtil.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/aot/Emit.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/rt/runtime.h"
#include <charconv>
#include <cstdlib>
#include <dlfcn.h>
#include <regex>
#include <sstream>
#endif

namespace nautilus::testing {

std::vector<RegisteredProgram>& registeredPrograms() {
	static std::vector<RegisteredProgram> programs;
	return programs;
}

namespace {

void forEachProgram(const std::string& category, const std::function<void(const RegisteredProgram&)>& body) {
	size_t programs = 0;
	for (const auto& program : registeredPrograms()) {
		if (program.name.starts_with(category + "/")) {
			++programs;
			DYNAMIC_SECTION(program.name) {
				body(program);
			}
		}
	}
	REQUIRE(programs > 0);
}

} // namespace

void checkProgramsWith(const std::string& category, const OptionsTweak& tweak) {
	forEachProgram(category, [&](const RegisteredProgram& program) {
		for (const auto& backend : availableBackends()) {
			DYNAMIC_SECTION(backend) {
				auto engine = makeEngine(backend, tweak);
				program.run(engine);
			}
		}
	});
}

void checkProgramsOn(const std::string& category, engine::NautilusEngine& engine) {
	forEachProgram(category, [&](const RegisteredProgram& program) { program.run(engine); });
}

engine::CompiledModule Stage::compile(const details::AddProgram& add) const {
	auto module = engine_->createModule();
	add(module);
	auto compiled = module.compile();
#ifdef ENABLE_TRACING
	if (loader_ != nullptr) {
		return details::reloadSaved(compiled, *loader_, artifact_);
	}
#endif
	return compiled;
}

namespace details {

engine::CompiledModule interpretProgram(const AddProgram& add) {
	auto engine = makeEngine("interpreter");
	auto module = engine.createModule();
	add(module);
	return module.compile();
}

namespace {

/// `<data folder>/<category>/<kind>/<name><extension>`
[[maybe_unused]] std::filesystem::path referenceFile(const ProgramOptions& options, const std::string& name,
                                                     const std::string& kind, const std::string& extension) {
	const auto separator = name.find('/');
	REQUIRE(separator != std::string::npos);
	return std::filesystem::path(options.dataFolder) / name.substr(0, separator) / kind /
	       (name.substr(separator + 1) + extension);
}

} // namespace

#ifdef ENABLE_TRACING

engine::CompiledModule reloadSaved(const engine::CompiledModule& compiled, engine::NautilusEngine& loader,
                                   bool artifact) {
	if (!artifact) {
		const auto image = saveModule(compiled);
		auto loaded = loadModule(loader, image);
		// the image is canonical: what a reader made of it is saved as the same bytes
		REQUIRE(saveModule(loaded) == image);
		return loaded;
	}
	const auto saved = saveArtifact(compiled);
	auto loaded = loadModule(loader, saved.bytes);
	// A module with an address that nothing names has no payload (`ineligibleReason`), and the image is compiled. A
	// payload of this build for this CPU has to be used: one that is rejected would hide what is wrong with it.
	if (saved.hasPayload()) {
		const auto statistics = loaded.getStatistics();
		REQUIRE(statistics != nullptr);
		const auto* rejected = statistics->find("cache.payloadRejected");
		INFO("cache.payloadRejected = " << (rejected != nullptr && std::holds_alternative<std::string>(*rejected)
		                                        ? std::get<std::string>(*rejected)
		                                        : std::string()));
		const auto* used = statistics->find("artifact.payload");
		REQUIRE(used != nullptr);
		REQUIRE(std::holds_alternative<int64_t>(*used));
		REQUIRE(std::get<int64_t>(*used) == 1);
	}
	return loaded;
}

namespace {

/// The names of `nameEveryAddress`: this and the address in hexadecimal.
constexpr std::string_view ADDRESS_NAME = "nautilus_test_at_";

void* addressOfName(std::string_view name) {
	if (!name.starts_with(ADDRESS_NAME)) {
		return nullptr;
	}
	name.remove_prefix(ADDRESS_NAME.size());
	uintptr_t address = 0;
	std::from_chars(name.data(), name.data() + name.size(), address, 16);
	return reinterpret_cast<void*>(address);
}

/// Where a symbol of an emitted object is in this process; null for those that the linker finds.
void* definitionOf(const aot::RequiredSymbol& symbol) {
	if (symbol.provider == aot::RequiredSymbol::Provider::Application) {
		return addressOfName(symbol.name);
	}
	if (symbol.name == "nautilus_rt_throw_arith") {
		return reinterpret_cast<void*>(&nautilus_rt_throw_arith);
	}
	if (symbol.name == "nautilus_rt_abi_1") {
		return const_cast<unsigned char*>(&nautilus_rt_abi_1);
	}
	const auto& registry = ext::ExtensionRegistry::instance();
	for (uint32_t id = 0; id < registry.intrinsicCount(); ++id) {
		if (const auto* intrinsic = registry.intrinsic(id);
		    intrinsic != nullptr && intrinsic->linkName == symbol.name) {
			return intrinsic->fallback;
		}
	}
	return nullptr;
}

} // namespace

void nameEveryAddress(engine::NautilusEngine& engine) {
	engine.setSymbolNamer([](const void* address) -> std::optional<std::string> {
		std::ostringstream name;
		name << ADDRESS_NAME << std::hex << reinterpret_cast<uintptr_t>(address);
		return name.str();
	});
	engine.setSymbolResolver(&addressOfName);
}

void* linkAheadOfTime(const engine::CompiledModule& compiled, std::shared_ptr<void>& library) {
	aot::Emitted emitted;
	try {
		emitted = aot::emit(compiled);
	} catch (const aot::EmitError& e) {
		// A value that depends on this process. Every address has a name here, so that the other codes would be
		// mistakes. An intrinsic for which the backend has code needs no link name, unless that code is switched off.
		const auto& options = compiled.getState()->compileOptions;
		const bool calls = options != nullptr && !options->getOptionOrDefault("mlir.enableIntrinsics", true);
		for (const auto& diagnostic : e.diagnostics()) {
			INFO(e.what());
			REQUIRE((diagnostic.code == "NAUT-A003" || (calls && diagnostic.code == "NAUT-A005")));
		}
		return nullptr;
	}
	static int number = 0;
	const auto stem = std::filesystem::temp_directory_path() / ("aot" + std::to_string(++number));
	emitted.writeTo(stem);
	const auto file = stem.string() + ".so";
	std::ostringstream command;
	command << NAUTILUS_TEST_C_COMPILER << " -shared -o '" << file << "' '" << stem.string() << ".o'";
	for (const auto& symbol : emitted.requiredSymbols) {
		if (void* address = definitionOf(symbol)) {
			command << " -Wl,--defsym=" << symbol.name << "=" << address;
		}
	}
	command << " -lm";
	INFO(command.str());
	REQUIRE(std::system(command.str().c_str()) == 0);
	library = std::shared_ptr<void>(dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL), [](void* handle) {
		if (handle != nullptr) {
			dlclose(handle);
		}
	});
	if (library == nullptr) {
		FAIL(dlerror());
	}
	void* address = dlsym(library.get(), "execute");
	REQUIRE(address != nullptr);
	return address;
}

struct EvaluatedProgram::State {
	explicit State(nir::Module ssa) : module(std::move(ssa)), evaluator(module) {
	}
	nir::Module module;
	nir::test::Evaluator evaluator;
};

EvaluatedProgram::EvaluatedProgram(const std::function<void()>& wrapper, const engine::Options& options)
    : state_(std::make_unique<State>(traceToSsa(wrapper, options))) {
}
EvaluatedProgram::~EvaluatedProgram() = default;

uint64_t EvaluatedProgram::call(std::span<const uint64_t> arguments) {
	return state_->evaluator.call("execute", arguments);
}

namespace {

void checkTrace(const std::string& name, const ProgramOptions& options, const std::function<void()>& wrapper) {
	common::Arena arena;
	engine::Options traceOptions;
	if (options.tweak) {
		options.tweak(traceOptions);
	}
	const auto module = traceToNir(wrapper, arena, traceOptions);
	REQUIRE(nirProblems(module) == "");
	const auto converted = conversion::convert(module);
	REQUIRE(nirProblems(converted) == "");
	// a conversion that may take the tables of the trace makes the same module
	auto consumed = module;
	REQUIRE(nir::print(conversion::convert(std::move(consumed))) == nir::print(converted));
#ifdef __clang__
	// The order in which a compiler evaluates the operands of `a + b * c` is its own, and the trace follows it: the
	// reference dumps are those of Clang.
	if (options.referenceDump != ProgramOptions::Dump::No) {
		const auto file = referenceFile(options, name, "nir", ".nir");
		// host addresses differ from run to run; the dump keeps the shape of the pointers table
		static const std::regex address("0x[0-9a-f]+");
		const auto text = std::regex_replace(nir::print(module), address, "0x0");
		if (options.referenceDump == ProgramOptions::Dump::Required) {
			checkGolden(file, text);
		} else {
			checkGoldenIfPresent(file, text);
		}
	}
#else
	(void) name;
	(void) options;
#endif
}

#if defined(ENABLE_LLVM_IR_TEST) && defined(ENABLE_MLIR_BACKEND)
void checkLlvmIrStage(const ProgramStages& stages) {
	const auto expanded = referenceFile(stages.options, stages.name, "llvm-ir", ".ll");
	const auto called = referenceFile(stages.options, stages.name, "llvm-ir", ".no-intrinsics.ll");
	const bool create = goldenUpdate() == GoldenUpdate::All;
	if (!std::filesystem::exists(expanded) && !std::filesystem::exists(called) && !create) {
		return;
	}
	SECTION("llvm-ir") {
		for (const auto& reference : {expanded, called}) {
			if (std::filesystem::exists(reference) || (create && reference == expanded)) {
				auto engine = makeLlvmIrEngine(reference == expanded, stages.options.tweak);
				auto module = engine.createModule();
				stages.add(module);
				const auto compiled = module.compile();
				compareLlvmIr(std::string(compiled.getExecutable()->getGeneratedFile("after_llvm_generation")),
				              reference);
			}
		}
	}
}
#endif

} // namespace

#endif

void runStages(const ProgramStages& stages) {
#ifdef ENABLE_TRACING
	SECTION("nir") {
		checkTrace(stages.name, stages.options, stages.wrapper);
	}
#if defined(ENABLE_LLVM_IR_TEST) && defined(ENABLE_MLIR_BACKEND)
	checkLlvmIrStage(stages);
#endif
#endif
	forEachStage(stages.onStage, stages.options);
}

void runStagesInSection(const ProgramStages& stages) {
	DYNAMIC_SECTION(stages.name) {
		runStages(stages);
	}
}

} // namespace details

#ifdef ENABLE_TRACING
namespace {

// native payloads are ELF only (07 §2.1)
constexpr bool HAS_PAYLOADS =
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    true;
#else
    false;
#endif

/// The stages `image`, `artifact` and `aot`: the functions run from what `saveModule`, `saveArtifact` and `aot::emit`
/// made.
void runSavedStages(const std::function<void(Stage&)>& body, const ProgramOptions& options) {
	const auto runsOn = [&](const std::string& backend) {
		return std::find(options.notOn.begin(), options.notOn.end(), backend) == options.notOn.end();
	};
	// Every backend compiles the same image, so one is enough, and the fastest to compile comes first.
	std::string backend;
	for (const auto& candidate : availableBackends({"asmjit", "tbc", "mlir", "cpp"})) {
		if (runsOn(candidate)) {
			backend = candidate;
			break;
		}
	}
	if (backend.empty()) {
		return;
	}
	const auto engineFor = [&](const std::string& name) {
		return makeEngine(name, [&](engine::Options& engineOptions) {
			engineOptions.setOption("ir.verifyAfterEachPass", true);
#if defined(__linux__)
			// The functions and thunks that a program calls get the build id of the test and an offset as their name,
			// so its image is portable and its artifact has a payload.
			engineOptions.setOption("engine.pointers.buildId", true);
#endif
			if (options.tweak) {
				options.tweak(engineOptions);
			}
		});
	};
	SECTION("image") {
		auto engine = engineFor(backend);
		auto loader = engineFor(backend);
		Stage stage("image", engine, loader, false);
		body(stage);
	}
	if (HAS_PAYLOADS && runsOn("mlir")) {
		SECTION("artifact") {
			auto engine = engineFor(backend);
			auto loader = engineFor("mlir");
			Stage stage("artifact", engine, loader, true);
			body(stage);
		}
		SECTION("aot") {
			auto engine = engineFor(backend);
			details::nameEveryAddress(engine);
			auto stage = Stage::aheadOfTime(engine);
			body(stage);
		}
	}
}

} // namespace
#endif

void forEachStage(const std::function<void(Stage&)>& body, const ProgramOptions& options) {
	if (options.interpreter) {
		SECTION("interpreter") {
			auto engine = makeEngine("interpreter");
			Stage stage("interpreter", engine);
			body(stage);
		}
	}
#ifdef ENABLE_TRACING
	if (options.evaluator) {
		SECTION("evaluator") {
			Stage stage(options.tweak);
			body(stage);
		}
	}
	for (const auto& backend : availableBackends()) {
		if (std::find(options.notOn.begin(), options.notOn.end(), backend) != options.notOn.end()) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = makeEngine(backend, [&](engine::Options& engineOptions) {
				engineOptions.setOption("dump.all", true);
				engineOptions.setOption("ir.verifyAfterEachPass", true);
				if (options.tweak) {
					options.tweak(engineOptions);
				}
			});
			Stage stage(backend, engine);
			body(stage);
		}
	}
	if (options.image) {
		runSavedStages(body, options);
	}
#endif
}

} // namespace nautilus::testing
