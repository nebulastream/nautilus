// The tracer names each `pointers` entry as it creates it (docs/plans/nautilus-0.4/07-serialization.md §3, plan M5.1):
// a pointer named by the engine's namer is mode 1 in the pre-SSA module, before any save.
#include "NirTracerCorpus.hpp"
#include "nautilus/Symbols.hpp"
#include <catch2/catch_all.hpp>

using namespace nautilus;
using namespace nautilus::testing::nirtracer;

namespace {

nir::Module traceWith(const std::function<void()>& wrapper, common::Arena& arena, const engine::Options& options) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", wrapper);
	return std::move(tracing::nirtrace::NirTracer::Trace(functions, options, arena).module);
}

std::shared_ptr<engine::details::SymbolEnvironment> environmentWith(const SymbolTable& table) {
	auto env = std::make_shared<engine::details::SymbolEnvironment>();
	env->setNamer(table.namer());
	return env;
}

} // namespace

TEST_CASE("without a namer every pointer entry is a raw address and the module is process-local",
          "[nir-tracer][pointers]") {
	common::Arena arena;
	const auto module = traceDirect(engine::details::createFunctionWrapper(runtimeCalls), arena);
	REQUIRE(module.pointers.size() == 2);
	for (const auto& p : module.pointers) {
		REQUIRE(p.mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal));
	}
	REQUIRE(module.module.processToken != 0);
}

TEST_CASE("a namer makes the entries it names mode 1, and the module portable", "[nir-tracer][pointers]") {
	SymbolTable table;
	table.add("first", reinterpret_cast<const void*>(&nirTracerCorpusFirst));
	table.add("second", reinterpret_cast<const void*>(&nirTracerCorpusSecond));
	engine::Options options;
	options.setSymbolEnvironment(environmentWith(table));
	common::Arena arena;
	const auto module = traceWith(engine::details::createFunctionWrapper(runtimeCalls), arena, options);
	REQUIRE(diagnostics(module).empty());
	REQUIRE(module.pointers.size() == 2);
	std::vector<std::string> names;
	for (const auto& p : module.pointers) {
		REQUIRE(p.mode == static_cast<uint8_t>(nir::PointerMode::PortableByName));
		REQUIRE(p.address == 0);
		names.emplace_back(module.name(p.nameId));
	}
	std::sort(names.begin(), names.end());
	REQUIRE(names == std::vector<std::string> {"first", "second"});
	REQUIRE(module.module.processToken == 0);
}

TEST_CASE("an address the namer does not know falls back to the build id, else stays raw", "[nir-tracer][pointers]") {
	SymbolTable table;
	table.add("first", reinterpret_cast<const void*>(&nirTracerCorpusFirst));
	engine::Options options;
	options.setSymbolEnvironment(environmentWith(table));
	common::Arena arena;
	const auto module = traceWith(engine::details::createFunctionWrapper(runtimeCalls), arena, options);
	size_t raw = 0, named = 0, byBuildId = 0;
	for (const auto& p : module.pointers) {
		if (p.mode == static_cast<uint8_t>(nir::PointerMode::PortableByName)) {
			++named;
		} else if (p.mode == static_cast<uint8_t>(nir::PointerMode::PortableBuildId)) {
			++byBuildId;
		} else {
			++raw;
		}
	}
	// with a namer installed the build id is tried next (mode 2); an object without one stays mode 0
	REQUIRE(named == 1);
	REQUIRE(raw + byBuildId == 1);
	REQUIRE((module.module.processToken != 0) == (raw == 1));
}
