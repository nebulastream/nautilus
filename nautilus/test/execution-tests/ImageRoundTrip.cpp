// Saves a module in one process and loads it in another (docs/plans/nautilus-0.4/07-serialization.md §6, plan M5.1):
//
//  - a module with an external callee and a destructor, saved with a namer and the ELF build ids, loads and runs in a
//    fresh process (new process token, new ASLR layout) on every backend, resolving its pointers there;
//  - the same module as an artifact runs its native code in a fresh process of this build, without a compile (M5.6);
//  - a module with raw addresses is rejected by another process (NIR-L014), and loads in the process that wrote it.
//
// `selftest <dir>` runs the steps as separate processes of this executable; the other modes are the steps.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <vector>

extern char** environ;

using namespace nautilus;
using namespace nautilus::engine;

namespace {

std::atomic<int> destroyed {0};

struct Guard {
	int32_t value = 0;
	~Guard() noexcept {
		++destroyed;
	}
};

extern "C" int64_t roundTripTriple(int64_t x) noexcept {
	return 3 * x;
}

void writeGuard(Guard* guard, int32_t value) noexcept {
	guard->value = value;
}

val<int64_t> viaCallee(val<int64_t> x) {
	return invoke(roundTripTriple, x) + val<int64_t>(1);
}

val<int32_t> viaDestructor(val<int32_t> x) {
	val<Guard> guard;
	invoke(writeGuard, &guard, x);
	return guard.get(&Guard::value) + val<int32_t>(1);
}

bool haveBuildIds() {
#if defined(__linux__)
	return true;
#else
	return false;
#endif
}

SymbolTable symbols() {
	SymbolTable table;
	table.add("roundTripTriple", reinterpret_cast<const void*>(&roundTripTriple));
	return table;
}

std::vector<std::string> backends() {
	std::vector<std::string> result;
#ifdef ENABLE_TBC_BACKEND
	result.emplace_back("tbc");
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	result.emplace_back("asmjit");
#endif
#ifdef ENABLE_C_BACKEND
	result.emplace_back("cpp");
#endif
#ifdef ENABLE_MLIR_BACKEND
	result.emplace_back("mlir");
#endif
	return result;
}

Options optionsFor(const std::string& backend) {
	Options options;
	options.setOption("engine.backend", backend);
	return options;
}

void write(const std::string& path, const std::vector<uint8_t>& bytes) {
	std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<uint8_t> read(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int fail(const std::string& message) {
	std::fprintf(stderr, "image-roundtrip: %s\n", message.c_str());
	return 1;
}

constexpr bool HAS_PAYLOADS =
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    true;
#else
    false;
#endif

void addPortableFunctions(NautilusModule& module) {
	module.registerFunction("callee", viaCallee);
	if (haveBuildIds()) {
		module.registerFunction("destructor", viaDestructor);
	}
}

int checkPortable(CompiledModule& loaded, const std::string& backend) {
	if (loaded.getFunction<int64_t(int64_t)>("callee")(5) != 16) {
		return fail("callee returned the wrong value on " + backend);
	}
	if (haveBuildIds()) {
		const int before = destroyed.load();
		if (loaded.getFunction<int32_t(int32_t)>("destructor")(6) != 7 || destroyed.load() != before + 1) {
			return fail("the destructor did not run once on " + backend);
		}
	}
	return 0;
}

/// A portable image: the callee is named by the namer, the thunk and the destructor by the ELF build id.
int savePortable(const std::string& path) {
	auto table = symbols();
	NautilusEngine engine(optionsFor(backends().front()));
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver()); // the producing process resolves the names it wrote too
	auto module = engine.createModule("roundtrip");
	addPortableFunctions(module);
	const auto image = saveModule(module.compile());
	const auto info = inspectModule(image);
	if (!info.portable()) {
		return fail("the image is process-local:\n" + info.toString());
	}
	if (info.pointersByName == 0) {
		return fail("no pointer was named:\n" + info.toString());
	}
	write(path, image);
	return 0;
}

int loadPortable(const std::string& path) {
	const auto image = read(path);
	auto table = symbols();
	for (const auto& backend : backends()) {
		NautilusEngine engine(optionsFor(backend));
		engine.setSymbolResolver(table.resolver());
		auto loaded = loadModule(engine, image);
		if (const int code = checkPortable(loaded, backend); code != 0) {
			return code;
		}
	}
	return 0;
}

int saveNative(const std::string& path) {
	auto table = symbols();
	NautilusEngine engine(optionsFor(backends().front()));
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver());
	auto module = engine.createModule("roundtrip");
	addPortableFunctions(module);
	const auto saved = saveArtifact(module.compile());
	if (saved.hasPayload() != HAS_PAYLOADS) {
		return fail("the artifact has " + (saved.hasPayload() ? "a payload" : "no payload: " + saved.ineligibleReason));
	}
	write(path, saved.bytes);
	return 0;
}

int loadNative(const std::string& path) {
	auto table = symbols();
	NautilusEngine engine(optionsFor(backends().back())); // mlir, the backend with payloads, is the last
	engine.setSymbolResolver(table.resolver());
	auto loaded = loadModule(engine, read(path));
	const auto statistics = loaded.getStatistics();
	if (HAS_PAYLOADS && (statistics == nullptr || statistics->find("artifact.payload") == nullptr)) {
		return fail("a fresh process compiled instead of using the payload:\n" +
		            (statistics == nullptr ? "" : statistics->formatReport("load", "mlir")));
	}
	return checkPortable(loaded, "the payload");
}

int saveLocal(const std::string& path) {
	NautilusEngine engine(optionsFor(backends().front()));
	auto module = engine.createModule();
	module.registerFunction("callee", viaCallee);
	const auto image = saveModule(module.compile());
	if (inspectModule(image).portable()) {
		return fail("a raw address gave a portable image");
	}
	write(path, image);
	// the producing process loads its own image
	auto loaded = loadModule(engine, image);
	if (loaded.getFunction<int64_t(int64_t)>("callee")(5) != 16) {
		return fail("the producing process cannot run its own image");
	}
	return 0;
}

int rejectLocal(const std::string& path) {
	NautilusEngine engine(optionsFor(backends().front()));
	try {
		(void) loadModule(engine, read(path));
	} catch (const ImageError& e) {
		return e.code() == "NIR-L014" ? 0 : fail(std::string("rejected with ") + e.what());
	}
	return fail("another process loaded a process-local image");
}

int run(const std::string& self, const std::vector<std::string>& arguments) {
	std::vector<char*> argv {const_cast<char*>(self.c_str())};
	for (const auto& a : arguments) {
		argv.push_back(const_cast<char*>(a.c_str()));
	}
	argv.push_back(nullptr);
	pid_t pid;
	if (posix_spawn(&pid, self.c_str(), nullptr, nullptr, argv.data(), environ) != 0) {
		return fail("cannot start " + self);
	}
	int status = 0;
	waitpid(pid, &status, 0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int selftest(const std::string& self, const std::string& directory) {
	std::filesystem::create_directories(directory);
	const auto portable = directory + "/portable.nir";
	const auto native = directory + "/native.nart";
	const auto local = directory + "/local.nir";
	for (const auto& step : std::vector<std::vector<std::string>> {{"save-portable", portable},
	                                                               {"load-portable", portable},
	                                                               {"save-native", native},
	                                                               {"load-native", native},
	                                                               {"save-local", local},
	                                                               {"reject-local", local}}) {
		if (const int code = run(self, step); code != 0) {
			return fail("step '" + step[0] + "' failed");
		}
	}
	return 0;
}

} // namespace

int main(int argc, char** argv) {
	if (argc < 3) {
		return fail("usage: image-roundtrip selftest <dir> | "
		            "save-portable|load-portable|save-native|load-native|save-local|reject-local <file>");
	}
	const std::string mode = argv[1];
	const std::string argument = argv[2];
	try {
		if (mode == "selftest") {
			return selftest(argv[0], argument);
		}
		if (mode == "save-portable") {
			return savePortable(argument);
		}
		if (mode == "load-portable") {
			return loadPortable(argument);
		}
		if (mode == "save-native") {
			return saveNative(argument);
		}
		if (mode == "load-native") {
			return loadNative(argument);
		}
		if (mode == "save-local") {
			return saveLocal(argument);
		}
		if (mode == "reject-local") {
			return rejectLocal(argument);
		}
	} catch (const std::exception& e) {
		return fail(e.what());
	}
	return fail("unknown mode " + mode);
}
