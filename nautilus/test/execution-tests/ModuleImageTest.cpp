// Runtime bindings, eligibility, and saving, inspecting and loading modules (plan M5.1-M5.5).
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>

// the tests compile modules: a build without the compiler or tracing runs them interpreted
#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

namespace nautilus::engine {
namespace {

extern "C" int64_t imageTestTriple(int64_t x) noexcept {
	return 3 * x;
}

/// The backends that compile NIR: the pseudo-backends of the test harness (legacy, nir-tbc, tbc-jit) are no engines.
std::vector<std::string> nirBackends() {
	std::vector<std::string> result;
	for (const auto& name : testing::availableBackends()) {
		if (name == "tbc" || name == "cpp" || name == "asmjit" || name == "mlir") {
			result.push_back(name);
		}
	}
	return result;
}

Options backendOptions(const std::string& backend) {
	Options options;
	options.setOption("engine.backend", backend);
	return options;
}

val<int64_t> callTriple(val<int64_t> x) {
	return invoke(imageTestTriple, x) + val<int64_t>(1);
}

val<int64_t> plusTen(val<int64_t> x) {
	return x + val<int64_t>(10);
}

} // namespace

TEST_CASE("RuntimeBindings: state is reached through the registry, per backend", "[runtime-bindings]") {
	for (const auto& backend : nirBackends()) {
		DYNAMIC_SECTION(backend) {
			int64_t value = 10;
			RuntimeBindings bindings;
			auto state = bindings.bind<int64_t>("state", &value);
			NautilusEngine engine(backendOptions(backend));
			auto module = engine.createModule();
			module.setRuntimeBindings(bindings);
			module.registerFunction<val<int64_t>(val<int64_t>)>("add", [state](val<int64_t> delta) -> val<int64_t> {
				*state.get() += delta;
				return *state.get();
			});
			auto compiled = module.compile();
			auto add = compiled.getFunction<int64_t(int64_t)>("add");
			CHECK(add(4) == 14);
			CHECK(value == 14);
		}
	}
}

TEST_CASE("RuntimeBindings: a handle of another registry is rejected", "[runtime-bindings]") {
	int64_t value = 1;
	RuntimeBindings bindings, foreign;
	auto state = bindings.bind<int64_t>("state", &value);
	(void) foreign.bind<int64_t>("state", &value);
	NautilusEngine engine(backendOptions("tbc"));
	auto module = engine.createModule();
	module.setRuntimeBindings(foreign);
	module.registerFunction<val<int64_t>()>("get", [state]() -> val<int64_t> { return *state.get(); });
	CHECK_THROWS_AS(module.compile(), std::invalid_argument);
}

TEST_CASE("Eligibility: a raw callee makes the module ineligible, a constant table does not", "[artifact]") {
	NautilusEngine engine(backendOptions("tbc"));
	auto raw = engine.createModule();
	raw.registerFunction("f", callTriple);
	auto rawCompiled = raw.compile();
	CHECK(rawCompiled.explain().persistability.status == "ineligible");
	const auto* reason = rawCompiled.getStatistics()->find("artifact.ineligibleReason");
	REQUIRE(reason != nullptr);
	CHECK(std::get<std::string>(*reason) == "pointer.processLocal");

	auto plain = engine.createModule();
	plain.registerFunction("g", plusTen);
	auto plainCompiled = plain.compile();
	CHECK(plainCompiled.explain().persistability.status == "eligible");
}

TEST_CASE("Images: save on one backend, load on every backend, same bytes on re-save", "[artifact][image]") {
	SymbolTable symbols;
	symbols.add("imageTestTriple", reinterpret_cast<const void*>(&imageTestTriple));
	Options producer = backendOptions("tbc");
	NautilusEngine source(producer);
	source.setSymbolNamer(symbols.namer());
	source.setSymbolResolver(symbols.resolver());
	auto module = source.createModule("image.test");
	module.registerFunction("f", callTriple);
	auto compiled = module.compile();
	CHECK(compiled.explain().persistability.status == "eligible");
	const auto image = saveModule(compiled);

	const auto info = inspectModule(image);
	CHECK(info.name == "image.test");
	CHECK(info.portable());
	CHECK(info.pointersByName == 1);
	REQUIRE(!info.functions.empty());
	CHECK(info.functions.front().signatureText == "i64 (i64)");

	for (const auto& backend : nirBackends()) {
		DYNAMIC_SECTION(backend) {
			NautilusEngine target(backendOptions(backend));
			target.setSymbolResolver(symbols.resolver());
			auto loaded = loadModule(target, image);
			auto f = loaded.getFunction<int64_t(int64_t)>("f");
			CHECK(f(5) == 16);
			CHECK(saveModule(loaded) == image);
			// the signature is checked: width and extension
			CHECK_THROWS_AS(loaded.getFunction<int32_t(int32_t)>("f"), ImageError);
		}
	}
}

TEST_CASE("Images: a raw address is process-local, a save-time namer can name it", "[artifact][image]") {
	NautilusEngine source(backendOptions("tbc"));
	auto module = source.createModule();
	module.registerFunction("f", callTriple);
	auto compiled = module.compile();
	const auto local = saveModule(compiled);
	CHECK_FALSE(inspectModule(local).portable());

	SymbolTable symbols;
	symbols.add("imageTestTriple", reinterpret_cast<const void*>(&imageTestTriple));
	const auto named = saveModule(compiled, symbols.namer());
	const auto info = inspectModule(named);
	CHECK(info.portable());
	CHECK(info.pointersProcessLocal == 0);

	NautilusEngine target(backendOptions("tbc"));
	CHECK_THROWS_AS(loadModule(target, named), ImageError); // no resolver
	auto loaded = loadModule(target, named, {}, symbols.resolver());
	CHECK(loaded.getFunction<int64_t(int64_t)>("f")(2) == 7);
}

TEST_CASE("Images: bindings are supplied by each load", "[artifact][image][runtime-bindings]") {
	int64_t first = 1, second = 100;
	RuntimeBindings producer;
	auto state = producer.bind<int64_t>("counter", &first);
	NautilusEngine source(backendOptions("tbc"));
	auto module = source.createModule();
	module.setRuntimeBindings(producer);
	module.registerFunction<val<int64_t>(val<int64_t>)>("bump", [state](val<int64_t> d) -> val<int64_t> {
		*state.get() += d;
		return *state.get();
	});
	const auto image = saveModule(module.compile());

	NautilusEngine target(backendOptions("tbc"));
	CHECK_THROWS_AS(loadModule(target, image), ImageError); // the binding is missing
	RuntimeBindings consumer;
	(void) consumer.bind<int64_t>("counter", &second);
	auto loaded = loadModule(target, image, consumer);
	CHECK(loaded.getFunction<int64_t(int64_t)>("bump")(5) == 105);
	CHECK(second == 105);
	CHECK(first == 1);
}

TEST_CASE("Images: an importer is saved with its exporter bundled", "[artifact][image]") {
	NautilusEngine source(backendOptions("tbc"));
	auto lib = source.createModule("lib.math");
	lib.registerFunction("plusTen", plusTen);
	auto libCompiled = lib.compile();
	auto user = source.createModule("app");
	auto plus = user.importFunction<int64_t(int64_t)>("lib.math", "plusTen");
	user.registerFunction<val<int64_t>(val<int64_t>)>("run",
	                                                  [plus](val<int64_t> x) { return plus(x) * val<int64_t>(2); });
	auto userCompiled = user.compile();
	const auto image = saveModule(userCompiled);
	CHECK(inspectModule(image).imports.empty());

	NautilusEngine other(backendOptions("tbc")); // has never seen lib.math
	auto loaded = loadModule(other, image);
	CHECK(loaded.getFunction<int64_t(int64_t)>("run")(1) == 22);
}

namespace {
enum class ImageTestEnum : int32_t { a = 1, b = 2 };
val<int32_t> enumArgument(val<int32_t> x) {
	return x + val<int32_t>(1);
}
} // namespace

TEST_CASE("Images: getFunction accepts a type that has no NIR type word", "[artifact][image]") {
	NautilusEngine source(backendOptions("tbc"));
	auto module = source.createModule();
	module.registerFunction("f", enumArgument);
	const auto image = saveModule(module.compile());
	NautilusEngine target(backendOptions("tbc"));
	auto loaded = loadModule(target, image);
	// an enum has no type word: that position is not checked, the result still is
	auto f = loaded.getFunction<int32_t(ImageTestEnum)>("f");
	CHECK(f(ImageTestEnum::b) == 3);
	CHECK_THROWS_AS(loaded.getFunction<int64_t(ImageTestEnum)>("f"), ImageError);
}

} // namespace nautilus::engine

#endif
