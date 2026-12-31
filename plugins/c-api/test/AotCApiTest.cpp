#include "CApiTestUtil.hpp"
#include "nautilus/c/aot.h"

/// Compiling ahead of time through the C API. (nautilus/test/aot-tests links and calls such objects.)
namespace nautilus::capi::test {

namespace {

constexpr auto I64 = NAUTILUS_TYPE_I64;

int64_t unnamed(int64_t x) {
	return x;
}

struct Emitted {
	NautilusStatus status;
	std::string object;
	std::string header;
};

Emitted emitted(NautilusExecutableRef executable, const NautilusAotOptions* options = nullptr) {
	NautilusBytes object {};
	NautilusString header {};
	Emitted result {nautilus_executable_emit_object(executable, options, &object, &header), {}, {}};
	if (result.status == NAUTILUS_OK) {
		result.object.assign(reinterpret_cast<const char*>(object.data), object.length);
		result.header.assign(header.data, header.length);
		nautilus_bytes_dispose(object);
		nautilus_string_dispose(header);
	}
	return result;
}

/// Whether the bytes start like an ELF or a 64-bit Mach-O file.
bool isObject(std::string_view bytes) {
	using namespace std::string_view_literals;
	return bytes.starts_with("\177ELF"sv) || bytes.starts_with("\xcf\xfa\xed\xfe"sv);
}

/// Whether this build makes objects on this platform.
bool makesObjects(NautilusExecutableRef executable) {
	const auto result = emitted(executable);
	if (result.status == NAUTILUS_OK) {
		return true;
	}
	CHECK(result.status == NAUTILUS_ERROR_UNAVAILABLE);
	const auto code = nautilus_last_error_diagnostic();
	CHECK(std::string(code.data, code.length) == "NAUT-A007");
	return false;
}

} // namespace

TEST_CASE("C API: a module compiled ahead of time", "[c-api][aot]") {
	Module module(nautilus_module_create());
	const auto f = addFunction(module, "add", I64, {I64});
	const auto x = nautilus_build_param(f, 0);
	nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_ADD, x, nautilus_build_int(f, I64, 1)));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	const Engine engine(nautilus_engine_create(nullptr));
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	if (!makesObjects(executable.get())) {
		return;
	}

	const auto plain = emitted(executable.get());
	CHECK(isObject(plain.object));
	CHECK(plain.header.find("int64_t add(int64_t p0);") != std::string::npos);
	CHECK(plain.header.find("$call") == std::string::npos); // no function that the C API added for itself
	NautilusAotOptions options {};
	options.prefix = str("mine_");
	CHECK(emitted(executable.get(), &options).header.find("int64_t mine_add(int64_t p0);") != std::string::npos);
	options.bindings = 7;
	CHECK(emitted(executable.get(), &options).status == NAUTILUS_ERROR_INVALID_ARGUMENT);
	options.bindings = NAUTILUS_AOT_BINDINGS_CONTEXT;
	options.output = 7;
	CHECK(emitted(executable.get(), &options).status == NAUTILUS_ERROR_INVALID_ARGUMENT);
	options.output = NAUTILUS_AOT_OUTPUT_CPP;
	if (const auto source = emitted(executable.get(), &options); source.status == NAUTILUS_OK) {
		CHECK(source.object.find("\"mine_add\"") != std::string::npos);
		CHECK(source.header.find("int64_t mine_add(int64_t p0);") != std::string::npos);
	} else {
		CHECK(source.status == NAUTILUS_ERROR_UNAVAILABLE); // without the backend `cpp`
	}
}

TEST_CASE("C API: an address without a name cannot be compiled ahead of time", "[c-api][aot]") {
	Module module(nautilus_module_create());
	const auto f = addFunction(module, "f", I64, {I64});
	const auto x = nautilus_build_param(f, 0);
	nautilus_build_return(
	    f, nautilus_build_call_native(f, reinterpret_cast<NautilusFunctionPointer>(&unnamed), I64, &x, 1));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	const Engine engine(nautilus_engine_create(nullptr));
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	REQUIRE(executable != nullptr);
	CHECK(emitted(executable.get()).status == NAUTILUS_ERROR_UNAVAILABLE);
	const auto code = nautilus_last_error_diagnostic();
	CHECK(std::string(code.data, code.length).starts_with("NAUT-A"));
}

TEST_CASE("C API: NIR compiled ahead of time", "[c-api][aot]") {
	const std::string text = "nir 1.0\nfunc export @one : () -> i32 {\n^b0:\n  ret 1:i32\n}\n";
	const auto module = nautilus_ir_parse(str(text.c_str()));
	INFO(lastError());
	REQUIRE(module != nullptr);
	NautilusBytes object {};
	const auto status = nautilus_ir_emit_object(module, nullptr, &object, nullptr);
	if (status == NAUTILUS_OK) {
		CHECK(isObject({reinterpret_cast<const char*>(object.data), object.length}));
		nautilus_bytes_dispose(object);
	} else {
		CHECK(status == NAUTILUS_ERROR_UNAVAILABLE);
	}
	nautilus_ir_module_dispose(module);
}

} // namespace nautilus::capi::test
