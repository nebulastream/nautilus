// Images and artifacts of released versions load and run in every later build of 0.4 (D12, plan M5.9).
// The files are in nautilus/test/nir-tests/compat, whose README says how they are written.
#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/data.hpp"
#include "nautilus/select.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING) // images are compiled, and written from traced functions

namespace nautilus::engine {
namespace {

namespace fs = std::filesystem;

int64_t compatTriple(int64_t x) noexcept {
	return 3 * x;
}

int64_t compatThrow(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return x;
}

int released = 0;

void compatRelease(int64_t* value) noexcept {
	++released;
	*value = 0;
}

/// Every address is named, thunks as well: a build id would tie the image to one build.
/// The names are part of the released files and stay.
SymbolTable compatSymbols() {
	SymbolTable table;
	table.add("compat.triple", compatTriple);
	table.add("compat.throw", compatThrow);
	table.add("compat.release", compatRelease);
	table.add("compat.thunk.i64_i64", reinterpret_cast<const void*>(&compiler::captureThrowingCall<int64_t, int64_t>));
	return table;
}

// ---- calls ---------------------------------------------------------------------------------------------------------

val<int64_t> loop(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + invoke(compatTriple, i);
	}
	return sum;
}

val<int64_t> throws(val<int64_t*> state, val<int64_t> x) {
	*state = x;
	val<int64_t> result = invoke(compatThrow, x);
	invoke(compatRelease, state);
	return result;
}

val<int64_t> divide(val<int64_t> a, val<int64_t> b) {
	return a / b;
}

val<int32_t> lookup(val<int64_t> i) {
	return constData(std::array<int32_t, 5> {2, 3, 5, 7, 11})[i];
}

CompiledModule compileCalls(NautilusEngine& engine) {
	RuntimeBindings bindings;
	static int64_t unused = 0;
	auto state = bindings.bind<int64_t>("compat.state", &unused);
	auto module = engine.createModule("compat.calls");
	module.setRuntimeBindings(bindings);
	module.registerFunction("loop", loop);
	module.registerFunction("throws", throws);
	module.registerFunction("divide", divide);
	module.registerFunction("lookup", lookup);
	module.registerFunction<val<int64_t>(val<int64_t>)>("add", [state](val<int64_t> x) -> val<int64_t> {
		*state.get() += x;
		return *state.get();
	});
	return module.compile();
}

void checkCalls(NautilusEngine& engine, std::span<const uint8_t> bytes) {
	int64_t state = 100;
	RuntimeBindings bindings;
	(void) bindings.bind<int64_t>("compat.state", &state);
	auto module = loadModule(engine, bytes, bindings);
	CHECK(module.getFunction<int64_t(int64_t)>("loop")(5) == 30);
	auto f = module.getFunction<int64_t(int64_t*, int64_t)>("throws");
	int64_t value = 0;
	released = 0;
	CHECK(f(&value, 7) == 7);
	CHECK(released == 1);
	CHECK(value == 0);
	CHECK_THROWS_AS(f(&value, -7), std::runtime_error);
	CHECK(released == 1);
	CHECK(value == -7);
	auto d = module.getFunction<int64_t(int64_t, int64_t)>("divide");
	CHECK(d(-42, 5) == -8);
	CHECK_THROWS(d(1, 0));
	CHECK(module.getFunction<int32_t(int64_t)>("lookup")(3) == 7);
	CHECK(module.getFunction<int64_t(int64_t)>("add")(11) == 111);
	CHECK(state == 111);
}

// ---- types ---------------------------------------------------------------------------------------------------------

val<int8_t> narrow(val<int8_t> a, val<int8_t> b) {
	return a + b;
}

val<uint16_t> halves(val<uint16_t> a) {
	return a >> val<uint16_t>(1);
}

val<uint64_t> widen(val<uint32_t> a) {
	return static_cast<val<uint64_t>>(a) * val<uint64_t>(3);
}

val<int32_t> truncates(val<double> x) {
	return static_cast<val<int32_t>>(x);
}

val<float> mixes(val<float> a, val<int32_t> b) {
	return a * static_cast<val<float>>(b);
}

val<int64_t> larger(val<int64_t> a, val<int64_t> b) {
	return select(a > b, a, b);
}

CompiledModule compileTypes(NautilusEngine& engine) {
	auto module = engine.createModule("compat.types");
	module.registerFunction("narrow", narrow);
	module.registerFunction("halves", halves);
	module.registerFunction("widen", widen);
	module.registerFunction("truncates", truncates);
	module.registerFunction("mixes", mixes);
	module.registerFunction("larger", larger);
	return module.compile();
}

void checkTypes(NautilusEngine& engine, std::span<const uint8_t> bytes) {
	auto module = loadModule(engine, bytes);
	CHECK(module.getFunction<int8_t(int8_t, int8_t)>("narrow")(127, 1) == -128);
	CHECK(module.getFunction<uint16_t(uint16_t)>("halves")(65535) == 32767);
	CHECK(module.getFunction<uint64_t(uint32_t)>("widen")(0xFFFFFFFFu) == 3ull * 0xFFFFFFFFull);
	auto t = module.getFunction<int32_t(double)>("truncates");
	CHECK(t(-3.9) == -3);
	CHECK(t(1e30) == std::numeric_limits<int32_t>::max()); // D11: casts saturate
	CHECK(module.getFunction<float(float, int32_t)>("mixes")(1.5f, 3) == 4.5f);
	CHECK(module.getFunction<int64_t(int64_t, int64_t)>("larger")(-1, 4) == 4);
}

std::vector<uint8_t> readFile(const fs::path& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeFile(const fs::path& path, const std::vector<uint8_t>& bytes) {
	std::ofstream out(path, std::ios::binary);
	out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	REQUIRE(out.good());
}

void configure(NautilusEngine& engine) {
	const auto table = compatSymbols();
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver());
}

Options optionsFor(const std::string& backend) {
	Options options;
	if (!backend.empty()) {
		options.setOption("engine.backend", backend);
	}
	return options;
}

} // namespace

TEST_CASE("Compatibility: the files of every version load and run", "[compat]") {
	std::vector<fs::path> files;
	for (const auto& file : fs::recursive_directory_iterator(NAUTILUS_COMPAT_DIR)) {
		if (file.path().extension() == ".nimg" || file.path().extension() == ".nart") {
			files.push_back(file.path());
		}
	}
	std::sort(files.begin(), files.end());
	REQUIRE_FALSE(files.empty());
	auto backends = testing::availableBackends();
	backends.emplace_back(""); // tiered
	for (const auto& path : files) {
		const auto bytes = readFile(path);
		const auto info = inspectModule(bytes);
		CHECK(info.portable());
		CHECK(info.pointersByBuildId == 0);
		for (const auto& backend : backends) {
			if (!backend.empty() && backend != "tbc" && backend != "cpp" && backend != "asmjit" && backend != "mlir") {
				continue; // the pseudo-backends of the tests
			}
			DYNAMIC_SECTION(path.parent_path().filename().string()
			                << "/" << path.filename().string() << " on '" << backend << "'") {
				NautilusEngine engine(optionsFor(backend));
				configure(engine);
				if (path.stem() == "calls") {
					checkCalls(engine, bytes);
				} else {
					REQUIRE(path.stem() == "types");
					checkTypes(engine, bytes);
				}
			}
		}
	}
}

#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
TEST_CASE("Compatibility: the payload of another build is rejected, its image used", "[compat]") {
	for (const auto& file : fs::recursive_directory_iterator(NAUTILUS_COMPAT_DIR)) {
		if (file.path().extension() != ".nart") {
			continue;
		}
		const auto bytes = readFile(file.path());
		REQUIRE(inspectModule(bytes).payloads.size() == 1);
		NautilusEngine engine(optionsFor("mlir"));
		configure(engine);
		RuntimeBindings bindings;
		int64_t state = 0;
		(void) bindings.bind<int64_t>("compat.state", &state);
		const auto module = loadModule(engine, bytes, bindings);
		const auto statistics = module.getStatistics();
		const auto* reason = statistics->find("cache.payloadRejected");
		REQUIRE(reason != nullptr);
		CHECK(std::get<std::string>(*reason) == "buildId");
		CHECK_FALSE(statistics->contains("artifact.payload"));
		checkCalls(engine, bytes);
	}
}
#endif

// hidden: runs only when named, with the directory to write to (README.md of the fixtures), and only where there are
// payloads: Linux with mlir
TEST_CASE("Compatibility: write the files of this version", "[.][compat-write]") {
	const char* out = std::getenv("NAUTILUS_COMPAT_OUT");
	REQUIRE(out != nullptr);
	fs::create_directories(out);
	NautilusEngine engine(optionsFor("tbc"));
	configure(engine);
	const auto calls = compileCalls(engine);
	REQUIRE(inspectModule(saveModule(calls)).portable());
	writeFile(fs::path(out) / "calls.nimg", saveModule(calls));
	writeFile(fs::path(out) / "types.nimg", saveModule(compileTypes(engine)));
	const auto artifact = saveArtifact(calls, {"generic"});
	INFO(artifact.ineligibleReason);
	REQUIRE(artifact.hasPayload());
	writeFile(fs::path(out) / "calls.nart", artifact.bytes);
}

} // namespace nautilus::engine

#endif
