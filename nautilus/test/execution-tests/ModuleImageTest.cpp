// Runtime bindings, eligibility, and saving, inspecting and loading modules (plan M5.1-M5.5).
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/config.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_std.hpp"
#include <catch2/catch_all.hpp>

// the tests compile modules: a build without the compiler or tracing runs them interpreted
#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

namespace nautilus::engine {
namespace {

extern "C" int64_t imageTestTriple(int64_t x) noexcept {
	return 3 * x;
}

/// The backends that compile NIR: the pseudo-backend `tbc-jit` of the test harness is no engine.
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

TEST_CASE("RuntimeBindings: an identity names one object", "[runtime-bindings]") {
	int64_t value = 1, other = 2;
	RuntimeBindings bindings;
	(void) bindings.bind<int64_t>("state", &value);
	CHECK_THROWS_WITH(bindings.bind<int64_t>("state", &other), "Duplicate runtime binding identity: state");
	CHECK_THROWS_AS(bindings.bind<int64_t>("", &other), std::invalid_argument);
	CHECK_THROWS_AS(bindings.bind<int64_t>("null", static_cast<int64_t*>(nullptr)), std::invalid_argument);
	CHECK(bindings.entries().size() == 1);
	CHECK(bindings.entries().at("state")->address == &value);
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

TEST_CASE("Images: an interpreted module has nothing to save, and an interpreting engine loads nothing",
          "[artifact][image]") {
	Options interpreted;
	interpreted.setOption("engine.compilation", false);
	NautilusEngine interpreter(interpreted), engine(backendOptions("tbc"));
	auto first = interpreter.createModule();
	first.registerFunction("f", plusTen);
	CHECK_THROWS_WITH(saveModule(first.compile()), Catch::Matchers::ContainsSubstring("it runs interpreted"));
	auto second = engine.createModule();
	second.registerFunction("f", plusTen);
	const auto image = saveModule(second.compile());
	CHECK_THROWS_WITH(loadModule(interpreter, image), Catch::Matchers::ContainsSubstring("it has no compiler"));
	auto loaded = loadModule(engine, image);
	CHECK(loaded.getFunction<int64_t(int64_t)>("f")(1) == 11);
	CHECK_THROWS_WITH(loaded.getFunction<int64_t(int64_t)>("g"),
	                  Catch::Matchers::ContainsSubstring("the image has no function 'g'"));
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

TEST_CASE("Images: what a compile inlined does not change the image", "[artifact][image]") {
	// the exporter calls a function by its address, which inlining copies into the module that is compiled
	const auto save = [](bool inlining) {
		auto options = backendOptions("tbc");
		options.setOption("ir.runOptimizationPasses", true);
		options.setOption("ir.inline", inlining);
		NautilusEngine engine(options);
		auto lib = engine.createModule("lib");
		lib.registerFunction("f", callTriple);
		const auto exporter = lib.compile();
		auto user = engine.createModule("app");
		auto f = user.importFunction<int64_t(int64_t)>("lib", "f");
		user.registerFunction<val<int64_t>(val<int64_t>)>("run",
		                                                  [f](val<int64_t> x) { return f(x) * val<int64_t>(2); });
		auto compiled = user.compile();
		CHECK(compiled.getFunction<int64_t(int64_t)>("run")(2) == 14);
		CHECK(compiled.explain().inlining.details.empty() == !inlining);
		return saveModule(compiled);
	};
	const auto image = save(true);
	CHECK(image == save(false));
	CHECK_FALSE(inspectModule(image).portable()); // only this process has the address
	NautilusEngine target(backendOptions("tbc"));
	CHECK(loadModule(target, image).getFunction<int64_t(int64_t)>("run")(2) == 14);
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

	// an exporter of the exporter goes along
	auto last = source.createModule("last");
	auto run = last.importFunction<int64_t(int64_t)>("app", "run");
	auto direct = last.importFunction<int64_t(int64_t)>("lib.math", "plusTen");
	last.registerFunction<val<int64_t>(val<int64_t>)>(
	    "both", [run, direct](val<int64_t> x) { return run(x) * val<int64_t>(100) + direct(x); });
	const auto chain = saveModule(last.compile());
	CHECK(inspectModule(chain).imports.empty());
	NautilusEngine third(backendOptions("tbc"));
	CHECK(loadModule(third, chain).getFunction<int64_t(int64_t)>("both")(1) == 2211);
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

// ---- the negative scenarios of 07 §6: encoded addresses, laundering, callbacks and destructors, which fail closed
// ----

namespace nautilus::engine {
namespace {

int64_t imageTestGlobal = 7;

struct ImageTestGuard {
	int32_t value = 0;
	~ImageTestGuard() noexcept {
	}
};

void imageTestWrite(ImageTestGuard* guard, int32_t value) { // may throw: the destructor is a cleanup entry
	guard->value = value;
}

/// An address the host cast to an integer before tracing: a literal as far as the tracer can tell.
val<int64_t> encodedAddress(val<int64_t> x) {
	val<uint64_t> address = val<uint64_t>(reinterpret_cast<uint64_t>(&imageTestGlobal));
	return x + static_cast<val<int64_t>>(address) - static_cast<val<int64_t>>(address);
}

/// A traced address turned into an integer and used in arithmetic that cancels out: folding must not hide it.
val<int64_t> laundered(val<int64_t> x) {
	val<int64_t*> pointer = &imageTestGlobal;
	val<uint64_t> bits = static_cast<val<uint64_t>>(pointer);
	return x + static_cast<val<int64_t>>(bits - bits);
}

/// The only raw address is the destructor of a traced object.
val<int32_t> destructorOnly(val<int32_t> x) {
	val<ImageTestGuard> guard;
	invoke(imageTestWrite, &guard, x);
	return guard.get(&ImageTestGuard::value);
}

/// A function the code merely holds the address of, a callback it never calls.
val<void*> callbackOnly() {
	return val<void*>(reinterpret_cast<void*>(&imageTestTriple));
}

template <typename Registered>
std::string reasonOf(Registered&& registerFunctions) {
	NautilusEngine engine(backendOptions("tbc"));
	auto module = engine.createModule();
	registerFunctions(module);
	auto compiled = module.compile();
	const auto report = compiled.explain();
	return report.persistability.status + "\n" + [&] {
		std::string all;
		for (const auto& d : report.persistability.details) {
			all += d + "\n";
		}
		return all;
	}();
}

} // namespace

TEST_CASE("Eligibility: scenarios that must fail closed", "[artifact][eligibility]") {
	SECTION("an address cast to an integer before tracing") {
		const auto text = reasonOf([](NautilusModule& m) { m.registerFunction("f", encodedAddress); });
		CHECK(text.find("constant.encodedAddress") != std::string::npos);
	}
	SECTION("a traced address laundered through integer arithmetic that folds away") {
		const auto text = reasonOf([](NautilusModule& m) { m.registerFunction("f", laundered); });
		CHECK(text.find("pointer.processLocal") != std::string::npos);
		CHECK(text.find("traced address pointer") != std::string::npos);
	}
	SECTION("a destructor is the only raw address") {
		const auto text = reasonOf([](NautilusModule& m) { m.registerFunction("f", destructorOnly); });
		CHECK(text.find("destructor pointer") != std::string::npos);
	}
	SECTION("a callback whose address is only held") {
		const auto text = reasonOf([](NautilusModule& m) { m.registerFunction("f", callbackOnly); });
		CHECK(text.find("traced address pointer") != std::string::npos);
	}
}

TEST_CASE("Eligibility: naming the addresses makes the same modules portable and they still run",
          "[artifact][eligibility]") {
	SymbolTable table;
	table.add("global", reinterpret_cast<const void*>(&imageTestGlobal));
	NautilusEngine source(backendOptions("tbc"));
	source.setSymbolNamer(table.namer());
	source.setSymbolResolver(table.resolver());
	auto module = source.createModule();
	module.registerFunction("f", laundered);
	auto compiled = module.compile();
	CHECK(compiled.explain().persistability.status == "eligible");
	const auto image = saveModule(compiled);
	CHECK(inspectModule(image).portable());
	NautilusEngine target(backendOptions("tbc"));
	target.setSymbolResolver(table.resolver());
	CHECK(loadModule(target, image).getFunction<int64_t(int64_t)>("f")(9) == 9);
}

} // namespace nautilus::engine

#endif
