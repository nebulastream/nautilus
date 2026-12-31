#include "ExecutionTest.hpp"
#include "HostFunctions.h"
#include "TemporaryDirectory.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/aot/Emit.hpp"
#include "nautilus/aot/Header.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/Parser.hpp"
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#ifdef ENABLE_MLIR_BACKEND
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#endif

// Only the core is here; the kernels that run are in Generator.cpp and LinkedTest.cpp, and the stage `aot` runs every
// PROGRAM_TEST.

namespace nautilus {
namespace {

using aot::RequiredSymbol;
using engine::NautilusEngine;

/// A function without a link symbol.
__attribute__((noinline)) int32_t localFunction(int32_t x) {
	return x ^ 1;
}

int32_t namedIntrinsic(int32_t x) {
	return x + 3;
}

struct Extensions {
	Extensions() {
		ext::TypeInfo type;
		type.name = "aottest.wide";
		type.size = 32;
		type.align = 32;
		type.regClass = ext::RegClass::Vector;
		type.cabi = "aottest_wide"; // or the verifier rejects the signature before anyone else sees it
		ext::ExtensionRegistry::instance().registerType(type);
		ext::registerIntrinsicFor("aottest.named", &namedIntrinsic, 0, ext::Owner::Plugin);
	}
};
const Extensions extensions;

val<int32_t> increment(val<int32_t> x) {
	return x + 1;
}

struct Names {
	SymbolNamer namer;
	SymbolResolver resolver;
};

[[maybe_unused]] Names linkNames() {
	return {aot::linkSymbolNamer(), dlSymbolResolver()};
}

/// A module of one function `f`, on the first backend that is quick to compile.
engine::CompiledModule compile(const std::function<val<int32_t>(val<int32_t>)>& function, const Names& names = {},
                               const std::function<void(engine::Options&)>& tweak = {}, const std::string& name = {}) {
	auto engine = testing::makeEngine(testing::availableBackends({"tbc", "asmjit", "mlir", "cpp"}).front(), tweak);
	if (names.namer) {
		engine.setSymbolNamer(names.namer);
		engine.setSymbolResolver(names.resolver);
	}
	auto module = engine.createModule(name);
	module.registerFunction("f", function);
	return module.compile();
}

/// The error that `emit` throws, which the tests below look at.
template <class Module>
aot::EmitError errorOf(const Module& module, const aot::EmitOptions& options = {}) {
	try {
		(void) aot::emit(module, options);
	} catch (const aot::EmitError& e) {
		return e;
	}
	FAIL("the module was emitted");
	throw std::logic_error("unreachable");
}

/// The image of a module in the text form.
std::vector<uint8_t> imageOf(const std::string& text) {
	const auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.module.has_value());
	return nir::writeImage(*parsed.module);
}

val<int32_t> callsLocal(val<int32_t> x) {
	return invoke(localFunction, x);
}

} // namespace

TEST_CASE("aot: an address without a name is NAUT-A001") {
	const auto compiled = compile(callsLocal);
	const auto error = errorOf(compiled);
	CHECK(error.code() == "NAUT-A001");
	REQUIRE(error.diagnostics().size() == 1);
	const auto& diagnostic = error.diagnostics().front();
	CHECK(diagnostic.message.find("the called function ") != std::string::npos);
	CHECK(diagnostic.message.find("in function 'f'") != std::string::npos);
	CHECK(diagnostic.hint.find("linkSymbolNamer") != std::string::npos);
	CHECK(std::string(error.what()).starts_with("NAUT-A001: "));

	SECTION("also in an image, wherever it comes from") {
		CHECK(errorOf(std::span<const uint8_t>(saveModule(compiled))).code() == "NAUT-A001");
	}
	SECTION("every one is reported") {
		static int32_t object = 0;
		const auto two = compile([](val<int32_t> x) { return invoke(localFunction, x) + *val<int32_t*>(&object); });
		const auto all = errorOf(two);
		REQUIRE(all.diagnostics().size() == 2);
		CHECK(all.diagnostics()[1].code == "NAUT-A001");
	}
}

#ifdef __linux__
TEST_CASE("aot: an address by build id is NAUT-A002") {
	const auto compiled =
	    compile(callsLocal, {}, [](engine::Options& options) { options.setOption("engine.pointers.buildId", true); });
	CHECK(errorOf(compiled).code() == "NAUT-A002");
	// what a program gets that has a namer and calls a static function
	CHECK(errorOf(compile(callsLocal, linkNames())).code() == "NAUT-A002");
}
#endif

TEST_CASE("aot: an integer that is an address is NAUT-A003") {
	static int64_t object = 0;
	const auto compiled = compile([](val<int32_t> x) {
		return static_cast<val<int32_t>>(val<uint64_t>(reinterpret_cast<uintptr_t>(&object)) +
		                                 static_cast<val<uint64_t>>(x));
	});
	CHECK(errorOf(compiled).code() == "NAUT-A003");
}

TEST_CASE("aot: a name that is no symbol is NAUT-A004") {
	SECTION("of what is called") {
		SymbolTable table;
		table.add("hash function", &localFunction);
		const auto error = errorOf(compile(callsLocal, {table.namer(), table.resolver()}));
		CHECK(error.code() == "NAUT-A004");
		CHECK(std::string(error.what()).find("'hash function'") != std::string::npos);
	}
	SECTION("of an exported function") {
		const auto compiled = compile(increment);
		CHECK(errorOf(compiled, {.prefix = "7"}).code() == "NAUT-A004");
		CHECK(errorOf(compiled, {.prefix = "i"}).code() == "NAUT-A004"); // `if`
		CHECK(errorOf(compile(increment, {}, {}, "my-module")).code() == "NAUT-A004");
	}
	SECTION("an exported function with the name of what the module calls") {
		SymbolTable table;
		table.add("host_f", &localFunction);
		const auto compiled = compile(callsLocal, {table.namer(), table.resolver()});
		CHECK(errorOf(compiled, {.prefix = "host_"}).code() == "NAUT-A004");
	}
}

TEST_CASE("aot: a value of an extension type in a signature is NAUT-A006") {
	const auto image = imageOf("nir 1.0\n"
	                           "extension \"aottest.wide@1\"\n"
	                           "func export @f : (!aottest.wide) -> i64 {\n"
	                           "^b0(%0: !aottest.wide):\n"
	                           "  ret 1:i64\n"
	                           "}\n");
	CHECK(errorOf(std::span<const uint8_t>(image)).code() == "NAUT-A006");
}

TEST_CASE("aot: a module that runs interpreted is NAUT-A007") {
	auto engine = testing::makeEngine("interpreter");
	auto module = engine.createModule();
	module.registerFunction("f", increment);
	CHECK(errorOf(module.compile()).code() == "NAUT-A007");
}

#ifdef NAUTILUS_AOT_OBJECTS
TEST_CASE("aot: runtime bindings are a parameter or symbols") {
	int32_t value = 10;
	RuntimeBindings bindings;
	auto state = bindings.bind<int32_t>("state", &value);
	auto engine = testing::makeEngine(testing::availableBackends().front());
	auto module = engine.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int32_t>()>("f", [state]() -> val<int32_t> { return *state.get(); });
	const auto compiled = module.compile();
	const auto context = aot::emit(compiled);
	INFO(context.header);
	CHECK(context.header.find("typedef struct bindings {\n\tvoid* state; /* 'state', 4 bytes, aligned to 4 */\n") !=
	      std::string::npos);
	CHECK(context.header.find("int32_t f(const bindings* bindings);") != std::string::npos);
	const auto isBinding = [](const auto& symbol) {
		return symbol.provider == aot::RequiredSymbol::Provider::Application;
	};
	CHECK(std::none_of(context.requiredSymbols.begin(), context.requiredSymbols.end(), isBinding));
	CHECK(context.object == aot::emit(saveModule(compiled)).object);

	const auto symbols = aot::emit(compiled, {.bindings = aot::EmitOptions::Bindings::Symbols});
	INFO(symbols.header);
	const auto name = runtime_binding::symbolName("state");
	CHECK(symbols.header.find("#define binding_state " + name + "\n") != std::string::npos);
	CHECK(symbols.header.find("int32_t f(void);") != std::string::npos);
	const auto symbol = std::find_if(symbols.requiredSymbols.begin(), symbols.requiredSymbols.end(), isBinding);
	REQUIRE(symbol != symbols.requiredSymbols.end());
	CHECK(symbol->name == name);
}

TEST_CASE("aot: the fields of the bindings are names in C") {
	int32_t values[5] = {};
	RuntimeBindings bindings;
	std::vector<RuntimeBinding<int32_t>> handles;
	const char* identities[] = {"a/b", "a.b", "7*/", "while", "z"};
	handles.reserve(5);
	for (int i = 0; i < 5; ++i) {
		handles.push_back(bindings.bind<int32_t>(identities[i], &values[i]));
	}
	auto engine = testing::makeEngine(testing::availableBackends().front());
	auto module = engine.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int32_t>()>("f", [handles]() -> val<int32_t> {
		val<int32_t> sum = 0;
		for (static_val<size_t> i = 0; i < handles.size(); ++i) {
			sum += *handles[i].get();
		}
		return sum;
	});
	const auto header = aot::emit(module.compile()).header;
	INFO(header);
	for (const char* field :
	     {"void* _7__; /* '7?/',", "void* a_b; /* 'a.b',", "void* a_b_2; /* 'a/b',", "void* while_;", "void* z;"}) {
		CHECK(header.find(field) != std::string::npos);
	}
}

TEST_CASE("aot: a function with bindings whose address is taken is NAUT-A009") {
	int64_t value = 10;
	RuntimeBindings bindings;
	auto state = bindings.bind<int64_t>("state", &value);
	auto engine = testing::makeEngine(testing::availableBackends().front());
	auto module = engine.createModule();
	module.setRuntimeBindings(bindings);
	NautilusFunction callback {"callback", [state](val<int64_t> a) -> val<int64_t> { return a + *state.get(); }};
	module.registerFunction<val<int64_t>(val<int64_t>)>("f", [&callback](val<int64_t> a) -> val<int64_t> {
		val<int64_t (*)(int64_t)> pointer = callback.getFuncPtr();
		return pointer(a);
	});
	const auto compiled = module.compile();
	CHECK(errorOf(compiled).code() == "NAUT-A009");
	CHECK_FALSE(aot::emit(compiled, {.bindings = aot::EmitOptions::Bindings::Symbols}).object.empty());
}
#endif

TEST_CASE("aot: functions of the C library have the name that a linker knows") {
	// with glibc the address of many of them is that of an implementation for this CPU, without a name
	const auto namer = aot::linkSymbolNamer();
	const auto named = [&](auto* function) {
		return namer(reinterpret_cast<const void*>(function)).value_or("");
	};
	CHECK(named(static_cast<double (*)(double)>(&::expm1)) == "expm1");
	CHECK(named(static_cast<double (*)(double, double)>(&::fmod)) == "fmod");
	CHECK(named(static_cast<float (*)(float)>(&::sinf)) == "sinf");
	CHECK(named(static_cast<size_t (*)(const char*)>(&::strlen)) == "strlen");
	CHECK(named(&::free) == "free");
	CHECK(named(static_cast<double (*)(double, double)>(&::remainder)) == "remainder");
	CHECK(named(&::memcmp) == "memcmp");
	CHECK(named(&aot_test_add) == "aot_test_add");
	CHECK(named(&localFunction).empty());
}

#ifdef NAUTILUS_AOT_SOURCE
TEST_CASE("aot: C++ source") {
	const aot::EmitOptions options {.output = aot::EmitOptions::Output::Source};
	SymbolTable table;
	table.add("host_function", &localFunction);
	const auto compiled = compile(callsLocal, {table.namer(), table.resolver()}, {}, "module");
	const auto emitted = aot::emit(compiled, options);
	CHECK(emitted.object.empty());
	CHECK_THAT(emitted.source, Catch::Matchers::ContainsSubstring("\"module_f\"") &&
	                               Catch::Matchers::ContainsSubstring("\"host_function\"") &&
	                               !Catch::Matchers::ContainsSubstring("0x7"));
	CHECK_THAT(emitted.header, Catch::Matchers::ContainsSubstring("int32_t module_f(int32_t p0);") &&
	                               !Catch::Matchers::ContainsSubstring("CPU"));
	std::vector<std::string> required;
	required.reserve(emitted.requiredSymbols.size());
	for (const auto& symbol : emitted.requiredSymbols) {
		required.push_back(symbol.name);
	}
	CHECK(required == std::vector<std::string> {"host_function", "nautilus_rt_abi_1"});
	CHECK(aot::emit(compiled, options).source == emitted.source);

	auto reserved = options;
	reserved.prefix = "abort";
	CHECK_NOTHROW(aot::emit(compiled, reserved)); // abortf
	CHECK(errorOf(compile(callsLocal), options).code() == "NAUT-A001");

	const auto image = imageOf("nir 1.0\n"
	                           "callee #c0 = intrinsic aottest.named : (i32 sext) -> i32 sext\n"
	                           "func export @f : (i32) -> i32 {\n"
	                           "^b0(%0: i32):\n"
	                           "  %1 = call #c0(%0)\n"
	                           "  ret %1\n"
	                           "}\n");
	CHECK(errorOf(std::span<const uint8_t>(image), options).code() == "NAUT-A005");
}
#endif

TEST_CASE("aot: bytes that are no image") {
	const std::vector<uint8_t> bytes(64, 1);
	CHECK_THROWS_AS(aot::emit(std::span<const uint8_t>(bytes)), ImageError);
}

#ifndef NAUTILUS_AOT_OBJECTS

TEST_CASE("aot: a build that makes no objects is NAUT-A007") {
	CHECK(errorOf(compile(increment)).code() == "NAUT-A007");
}

#else

TEST_CASE("aot: an intrinsic that is a call is NAUT-A005") {
	const auto image = imageOf("nir 1.0\n"
	                           "callee #c0 = intrinsic aottest.named : (i32 sext) -> i32 sext\n"
	                           "func export @f : (i32) -> i32 {\n"
	                           "^b0(%0: i32):\n"
	                           "  %1 = call #c0(%0)\n"
	                           "  ret %1\n"
	                           "}\n");
	const auto error = errorOf(std::span<const uint8_t>(image));
	CHECK(error.code() == "NAUT-A005");
	CHECK(std::string(error.what()).find("aottest.named") != std::string::npos);
}

TEST_CASE("aot: an exported function with the name of a library function is NAUT-A004") {
	const auto compiled = compile(increment);
	CHECK(errorOf(compiled, {.prefix = "er"}).code() == "NAUT-A004"); // erf
	CHECK_NOTHROW(aot::emit(compiled, {.prefix = "my_er"}));
}

TEST_CASE("aot: code that a plugin splices in is NAUT-A008") {
	auto& hooks = compiler::mlir::getLLVMBackendHooks();
	const auto previous = hooks.preOptModuleTransform;
	hooks.preOptModuleTransform = [](llvm::Module&) {
	};
	const auto error = errorOf(
	    compile(increment, {}, [](engine::Options& options) { options.setOption("mlir.inline_invoke_calls", true); }));
	hooks.preOptModuleTransform = previous;
	CHECK(error.code() == "NAUT-A008");
}

TEST_CASE("aot: equal modules give equal bytes") {
	const auto calls = [](val<int32_t> x) {
		return invoke(twice, x) + x;
	};
	const auto compiled = compile(calls, linkNames());
	const auto first = aot::emit(compiled);
	const auto check = [&](const aot::Emitted& other) {
		CHECK(other.object == first.object);
		CHECK(other.header == first.header);
	};
	check(aot::emit(compiled));
	check(aot::emit(compile(calls, linkNames())));
	// what the module runs on, and whether it was saved in between, makes no difference
	check(aot::emit(
	    compile(calls, linkNames(), [](engine::Options& options) { options.setOption("engine.backend", "mlir"); })));
	check(aot::emit(std::span<const uint8_t>(saveModule(compiled))));
	check(aot::emit(std::span<const uint8_t>(saveArtifact(compiled).bytes)));
}

TEST_CASE("aot: an image needs nothing that it names") {
	const auto image = imageOf("nir 1.0\n"
	                           "module \"remote\"\n"
	                           "pointer #p0 = callee symbol \"function_of_another_program\"\n"
	                           "callee #c0 = external #p0 : () -> i64\n"
	                           "func export @f : () -> i64 {\n"
	                           "^b0:\n"
	                           "  %0 = call #c0()\n"
	                           "  ret %0\n"
	                           "}\n");
	const auto emitted = aot::emit(std::span<const uint8_t>(image));
	CHECK(emitted.header.find("int64_t remote_f(void);") != std::string::npos);
	REQUIRE(!emitted.requiredSymbols.empty());
	CHECK(emitted.requiredSymbols.front().name == "function_of_another_program");
	CHECK(emitted.requiredSymbols.front().signature == "int64_t (void)");
}

TEST_CASE("aot: the header and the required symbols") {
	SymbolTable table;
	table.add("host_function", &localFunction);
	const auto compiled = compile(callsLocal, {table.namer(), table.resolver()}, {}, "module");
	const auto emitted = aot::emit(compiled);

	std::vector<std::string> names;
	names.reserve(emitted.requiredSymbols.size());
	for (const auto& symbol : emitted.requiredSymbols) {
		names.push_back(symbol.name);
	}
	// nothing that the module does needs the C library
	CHECK(names == std::vector<std::string> {"host_function", "nautilus_rt_abi_1"});
	CHECK(emitted.requiredSymbols[0].provider == RequiredSymbol::Provider::Application);
	CHECK(emitted.requiredSymbols[0].signature == "int32_t (int32_t)");
	CHECK(emitted.requiredSymbols[1].provider == RequiredSymbol::Provider::Runtime);

	CHECK(emitted.header.starts_with("/* Generated by Nautilus " NAUTILUS_VERSION " for "));
	CHECK(emitted.header.find(", CPU generic. Do not edit.") != std::string::npos);
	const auto from = emitted.header.find(" * Link with");
	REQUIRE(from != std::string::npos);
	CHECK(emitted.header.substr(from) == " * Link with nautilus-rt, and with what defines:\n"
	                                     " *   host_function: int32_t (int32_t)\n"
	                                     " */\n"
	                                     "#pragma once\n"
	                                     "\n"
	                                     "#include <stdbool.h>\n"
	                                     "#include <stdint.h>\n"
	                                     "\n"
	                                     "#ifdef __cplusplus\n"
	                                     "extern \"C\" {\n"
	                                     "#endif\n"
	                                     "\n"
	                                     "int32_t module_f(int32_t p0);\n"
	                                     "\n"
	                                     "#ifdef __cplusplus\n"
	                                     "}\n"
	                                     "#endif\n");

	SECTION("a prefix, also none") {
		CHECK(aot::emit(compiled, {.prefix = ""}).header.find("int32_t f(int32_t p0);") != std::string::npos);
		CHECK(aot::emit(compiled, {.prefix = "my_"}).header.find("int32_t my_f(int32_t p0);") != std::string::npos);
	}
	SECTION("written to files") {
		const testing::TemporaryDirectory directory;
		emitted.writeTo(directory.path() + "/kernels.v1");
		std::ifstream header(directory.path() + "/kernels.v1.h");
		CHECK(std::string(std::istreambuf_iterator<char>(header), {}) == emitted.header);
		CHECK(std::filesystem::file_size(directory.path() + "/kernels.v1.o") == emitted.object.size());
		CHECK_THROWS_AS(emitted.writeTo(directory.path() + "/missing/kernels"), RuntimeException);
	}
	SECTION("another CPU") {
		CHECK_THROWS_AS(aot::emit(compiled, {.targetCpu = ""}), std::invalid_argument);
		CHECK_THROWS(aot::emit(compiled, {.targetCpu = "no-such-cpu"}));
	}
}

TEST_CASE("aot: a function that is called with several signatures is one symbol") {
	SymbolTable table;
	table.add("host_function", &localFunction);
	const auto compiled = compile(
	    [](val<int32_t> x) {
		    // the same address as another type
		    auto* other = reinterpret_cast<uint32_t (*)(uint32_t)>(&localFunction);
		    return invoke(localFunction, x) + static_cast<val<int32_t>>(invoke(other, static_cast<val<uint32_t>>(x)));
	    },
	    {table.namer(), table.resolver()});
	const auto emitted = aot::emit(compiled);
	REQUIRE(emitted.requiredSymbols.size() == 2);
	CHECK(emitted.requiredSymbols[0].name == "host_function");
	const auto& signature = emitted.requiredSymbols[0].signature;
	INFO(signature);
	CHECK(signature.find("int32_t (int32_t)") != std::string::npos);
	CHECK(signature.find("uint32_t (uint32_t)") != std::string::npos);
	CHECK(signature.find("; ") != std::string::npos);
}

#endif

} // namespace nautilus
