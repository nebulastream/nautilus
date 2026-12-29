// WebAssembly modules of traced functions: what the API says about them, and what they compute in Node.
#include "ExecutionTest.hpp"
#include "WasmLowering.hpp"
#include "WasmTestUtil.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBinding.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/select.hpp"
#include "nautilus/val.hpp"
#include "nautilus/wasm/wasm.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <functional>

namespace nautilus::wasm {
namespace {

int64_t wasmTestTriple(int64_t x) {
	return 3 * x;
}

int64_t wasmTestFail(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return x;
}

val<int64_t> sumTo(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + i;
	}
	return sum;
}

val<int64_t> total(val<int64_t*> values, val<int64_t> count) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		if (values[i] > 0) {
			sum = sum + values[i];
		}
	}
	return sum;
}

val<double> scale(val<double> x, val<int32_t> n) {
	return x * static_cast<val<double>>(n) + 0.5;
}

val<int32_t> quotient(val<int32_t> a, val<int32_t> b) {
	return a / b;
}

val<uint16_t> narrow(val<uint32_t> a, val<int8_t> b, val<bool> c) {
	return static_cast<val<uint16_t>>(select(c, a, static_cast<val<uint32_t>>(b)));
}

val<int64_t> callsNative(val<int64_t> x) {
	return invoke(wasmTestTriple, x) + val<int64_t>(1);
}

val<int64_t> callsFailing(val<int64_t> x) {
	return invoke(wasmTestFail, x) + val<int64_t>(1);
}

SymbolTable symbols() {
	SymbolTable table;
	table.add("wasmTestTriple", &wasmTestTriple);
	table.add("wasmTestFail", &wasmTestFail);
	return table;
}

engine::NautilusEngine makeEngine(bool compilation = true) {
	engine::Options options;
	options.setOption("engine.compilation", compilation);
	if (compilation) {
		options.setOption("engine.backend", testing::availableBackends().back());
	}
	return engine::NautilusEngine(options);
}

nir::Module parse(std::string_view text) {
	auto parsed = nir::parse(text);
	REQUIRE(parsed.ok());
	return std::move(*parsed.module);
}

std::string errorCode(const std::function<void()>& action) {
	try {
		action();
	} catch (const WasmError& e) {
		return e.code();
	}
	return "no error";
}

const Import* findImport(const Module& module, std::string_view name) {
	const auto it =
	    std::find_if(module.imports.begin(), module.imports.end(), [&](const auto& i) { return i.name == name; });
	return it == module.imports.end() ? nullptr : &*it;
}

} // namespace

TEST_CASE("Wasm: traced functions compute in WebAssembly what they compute here", "[wasm]") {
	auto engine = makeEngine();
	const auto table = symbols();
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver());
	auto module = engine.createModule("wasm.test");
	module.registerFunction("sumTo", sumTo);
	module.registerFunction("total", total);
	module.registerFunction("scale", scale);
	module.registerFunction("quotient", quotient);
	module.registerFunction("callsNative", callsNative);
	module.registerFunction("callsFailing", callsFailing);
	auto compiled = module.compile();
	const auto wasm = compileModule(compiled);

	int64_t values[] = {5, -3, 7, 0, 30};
	auto quotientHere = compiled.getFunction<int32_t(int32_t, int32_t)>("quotient");
	CHECK_THROWS_AS(quotientHere(1, 0), ArithmeticException);
	const std::vector<std::string> here = {
	    std::to_string(compiled.getFunction<int64_t(int64_t)>("sumTo")(1000)),
	    std::to_string(compiled.getFunction<int64_t(int64_t*, int64_t)>("total")(values, 5)),
	    std::to_string(quotientHere(-7, 2)),
	    std::to_string(compiled.getFunction<int64_t(int64_t)>("callsNative")(-5)),
	    std::to_string(compiled.getFunction<int64_t(int64_t)>("callsFailing")(8)),
	};
	CHECK(compiled.getFunction<double(double, int32_t)>("scale")(1.5, -2) == -2.5);

	const auto lines = callInNode(wasm, {"sumTo(1000n)", "total(i64[5, -3, 7, 0, 30], 5n)", "quotient(-7, 2)",
	                                     "callsNative(-5n)", "callsFailing(8n)", "scale(1.5, -2)", "quotient(1, 0)",
	                                     "quotient(-2147483648, -1)", "callsFailing(-1n)"});
	REQUIRE(lines.size() == 9);
	CHECK(std::vector(lines.begin(), lines.begin() + 5) == here);
	CHECK(lines[5] == "-2.5");
	CHECK(lines[6] == "throws ArithmeticException");
	CHECK(lines[7] == "throws ArithmeticException");
	CHECK(lines[8] == "throws HostError");
}

TEST_CASE("Wasm: a runtime binding is a global that the host sets", "[wasm]") {
	int64_t value = 10;
	RuntimeBindings bindings;
	auto state = bindings.bind<int64_t>("state", &value);
	auto engine = makeEngine();
	auto module = engine.createModule();
	module.setRuntimeBindings(bindings);
	module.registerFunction<val<int64_t>(val<int64_t>)>("add", [state](val<int64_t> delta) -> val<int64_t> {
		*state.get() += delta;
		return *state.get();
	});
	const auto wasm = compileModule(module.compile());
	const auto* import = findImport(wasm, "state");
	REQUIRE(import != nullptr);
	CHECK(import->kind == Import::Kind::Global);
	CHECK(import->role == Import::Role::Binding);
	CHECK(import->mutableGlobal);
	CHECK(import->size == 8);
	CHECK(import->align == 8);
	// the host starts with zeroed memory, and the value stays from call to call
	CHECK(callInNode(wasm, {"add(4n)", "add(3n)"}) == std::vector<std::string> {"4", "7"});
}

TEST_CASE("Wasm: the description of a module", "[wasm]") {
	auto engine = makeEngine();
	const auto table = symbols();
	engine.setSymbolNamer(table.namer());
	engine.setSymbolResolver(table.resolver());
	auto module = engine.createModule();
	module.registerFunction("total", total);
	module.registerFunction("callsNative", callsNative);
	const auto compiled = module.compile();

	const auto wasm = compileModule(compiled);
	const std::vector<uint8_t> magic = {0, 'a', 's', 'm', 1, 0, 0, 0};
	REQUIRE(wasm.bytes.size() > magic.size());
	CHECK(std::equal(magic.begin(), magic.end(), wasm.bytes.begin()));
	REQUIRE(wasm.exports.size() == 2);
	CHECK(wasm.exports[0].name == "total");
	CHECK(wasm.exports[0].type.toString() == "(i32, i64) -> i64");
	const auto* native = findImport(wasm, "wasmTestTriple");
	REQUIRE(native != nullptr);
	CHECK(native->module == "env");
	CHECK(native->role == Import::Role::NativeFunction);
	CHECK(native->type.toString() == "(i64) -> i64");

	SECTION("64-bit addresses") {
		CHECK(compileModule(compiled, Options {.memory64 = true}).exports[0].type.toString() == "(i64, i64) -> i64");
	}
	SECTION("another import module") {
		const auto other = compileModule(compiled, Options {.importModule = "host"});
		CHECK(findImport(other, "wasmTestTriple")->module == "host");
	}
	SECTION("the section for the JavaScript library") {
		auto named = engine.createModule();
		named.registerFunction("with \"quotes\"", narrow);
		const auto source = named.compile();
		auto contains = [](const Module& binary, std::string_view text) {
			return std::string_view(reinterpret_cast<const char*>(binary.bytes.data()), binary.bytes.size())
			           .find(text) != std::string_view::npos;
		};
		// the sign and the width that the types of the binary do not have
		const auto* description =
		    R"("exports":[{"name":"with \"quotes\"","params":["u32","i8","bool"],"result":"u16"}])";
		CHECK(contains(compileModule(source), description));
		CHECK_FALSE(contains(compileModule(source, Options {.interfaceSection = false}), "\"exports\""));
	}
	SECTION("an image gives the same functions") {
		// not the same bytes: the image orders the functions its own way
		const auto image = compileImage(saveModule(compiled));
		CHECK(image.bytes.size() == wasm.bytes.size());
		CHECK(image.exports.size() == 2);
		CHECK(callInNode(image, {"callsNative(4n)", "total(i64[1, 2], 2n)"}) == std::vector<std::string> {"13", "3"});
	}
	SECTION("the memory of the host") {
		const auto shared = compileModule(compiled, Options {.importMemory = true});
		CHECK(std::any_of(shared.imports.begin(), shared.imports.end(),
		                  [](const auto& i) { return i.kind == Import::Kind::Memory; }));
		CHECK(shared.heapBase == 0);
	}
}

TEST_CASE("Wasm: an address without a name is an error that says so", "[wasm]") {
	auto engine = makeEngine();
	auto module = engine.createModule();
	module.registerFunction("callsNative", callsNative);
	const auto compiled = module.compile();
	CHECK(errorCode([&] { (void) compileModule(compiled); }) == "pointer.processLocal");
	// a namer for this call only
	CHECK(findImport(compileModule(compiled, symbols().namer()), "wasmTestTriple") != nullptr);
}

TEST_CASE("Wasm: what has no NIR is rejected", "[wasm]") {
	auto engine = makeEngine(false);
	auto module = engine.createModule();
	module.registerFunction("sumTo", sumTo);
	const auto compiled = module.compile();
	CHECK(errorCode([&] { (void) compileModule(compiled); }) == "module");
	CHECK(errorCode([] { (void) compileImage(std::vector<uint8_t> {1, 2, 3}); }) == "module");
}

TEST_CASE("Wasm: intrinsics are instructions, or imports if asked", "[wasm]") {
	const auto module = parse(R"(nir 1.0
callee #c0 = intrinsic core.memcpy : (ptr, ptr, i64) -> ptr
func export @copy : (ptr, ptr, i64) -> ptr {
^b0(%0: ptr, %1: ptr, %2: i64):
  %3 = call #c0(%0, %1, %2) unwind caller
  ret %3
}
)");
	CHECK(detail::lower(module, {}).imports.empty());
	const auto imported = detail::lower(module, Options {.inlineIntrinsics = false});
	REQUIRE(imported.imports.size() == 1);
	CHECK(imported.imports[0].name == "core.memcpy@1");
	CHECK(imported.imports[0].role == Import::Role::Intrinsic);
}

TEST_CASE("Wasm: stack slots need a stack", "[wasm]") {
	const auto module = parse(R"(nir 1.0
func export @slot : (i64) -> i64 {
  alloca 8 align 8
^b0(%0: i64):
  %1 = alloca 0
  store %1, %0
  %3 = load %1 : i64
  ret %3
}
)");
	CHECK(errorCode([&] { (void) detail::lower(module, Options {.stackSize = 0}); }) == "unsupported");
	CHECK(detail::lower(module, {}).heapBase >= Options {}.stackSize);
}

TEST_CASE("Wasm: a long chain of blocks and values does not nest without bound", "[wasm]") {
	// each value is used once by the next, and each block branches to the next: neither may recurse per element
	constexpr int count = 20000;
	std::string text = "nir 1.0\nfunc export @chain : (i64) -> i64 {\n^b0(%0: i64):\n";
	for (int i = 1; i <= count; ++i) {
		text += "  %" + std::to_string(i) + " = add %" + std::to_string(i - 1) + ", 1:i64\n";
	}
	text += "  ret %" + std::to_string(count) + "\n}\n";
	const auto lines = callInNode(detail::lower(parse(text), {}), {"chain(5n)"});
	CHECK(lines == std::vector<std::string> {std::to_string(count + 5)});
}

} // namespace nautilus::wasm
