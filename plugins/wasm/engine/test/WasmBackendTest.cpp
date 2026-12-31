// The backend `wasm` as part of the process that it compiles for. What its code computes is tested by the .nir programs
// and the tests of the C API.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/options.hpp"
#include <catch2/catch_all.hpp>
#include <emscripten.h>
#include <emscripten/stack.h>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace nautilus::wasm::test {

namespace {

std::unique_ptr<compiler::Executable> compile(std::string_view text, void* symbol = nullptr) {
	auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	const engine::Options options;
	const compiler::DumpHandler dumpHandler(options, "test");
	compiler::nirbackend::HostEnvironment host;
	host.resolveSymbol = [symbol](std::string_view) {
		return symbol;
	};
	const auto* backend = compiler::nirbackend::NirBackendRegistry::instance().find("wasm");
	REQUIRE(backend != nullptr);
	return backend->compile(std::make_shared<const nir::Module>(std::move(*parsed.module)),
	                        {dumpHandler, options, nullptr, nullptr, host});
}

template <class F>
F* functionOf(compiler::Executable& executable, const char* name) {
	return reinterpret_cast<F*>(executable.getInvocableFunctionPtr(name));
}

double tableSize() {
	return EM_ASM_DOUBLE({ return Number(wasmTable.length); });
}

constexpr std::string_view ADD_ONE = R"(nir 1.0
func export @addOne : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 1:i64
  ret %1
}
)";

constexpr std::string_view CALL_WITH_SLOT = R"(nir 1.0
pointer #p0 = callee symbol "callee"
pointer #p1 = thunk symbol "callee"
callee #c0 = external #p0 : (i64) -> i64
func export @f : (i64) -> i64 {
  alloca 64 align 32
^b0(%0: i64):
  %1 = alloca 0
  store %1, %0
  %3 = call #c0(%0) unwind caller thunk #p1
  %4 = load %1 : i64
  %5 = add %3, %4
  ret %5
}
)";

int64_t twiceOrThrow(int64_t x) {
	if (x < 0) {
		throw std::runtime_error("negative");
	}
	return 2 * x;
}

int32_t otherSignature(int32_t x) {
	return x;
}

} // namespace

TEST_CASE("WebAssembly: wasm is the default backend", "[wasm]") {
	CHECK(compiler::CompilationBackendRegistry::getInstance()->getDefaultBackendName() == "wasm");
}

TEST_CASE("WebAssembly: a compiled function is a function pointer", "[wasm]") {
	const auto executable = compile(ADD_ONE);
	CHECK(functionOf<int64_t(int64_t)>(*executable, "addOne")(41) == 42);
	CHECK_THROWS_AS(executable->getInvocableFunctionPtr("subtractOne"), RuntimeException);
}

TEST_CASE("WebAssembly: the elements of the function table are used again", "[wasm]") {
	compile(ADD_ONE);
	const auto before = tableSize();
	for (int i = 0; i < 1000; ++i) {
		const auto executable = compile(ADD_ONE);
		REQUIRE(functionOf<int64_t(int64_t)>(*executable, "addOne")(i) == i + 1);
	}
	CHECK(tableSize() == before);

	std::vector<std::unique_ptr<compiler::Executable>> alive;
	for (int i = 0; i < 100; ++i) {
		alive.push_back(compile(ADD_ONE));
	}
	CHECK(tableSize() >= before + 99);
	for (int i = 0; i < 100; ++i) {
		REQUIRE(functionOf<int64_t(int64_t)>(*alive[i], "addOne")(i) == i + 1);
	}
}

TEST_CASE("WebAssembly: a C++ exception passes through compiled code and leaves the stack in order", "[wasm]") {
	const auto executable = compile(CALL_WITH_SLOT, reinterpret_cast<void*>(&twiceOrThrow));
	auto* function = functionOf<int64_t(int64_t)>(*executable, "f");
	CHECK(function(5) == 15);
	const auto stack = emscripten_stack_get_current();
	for (int i = 0; i < 100'000; ++i) {
		REQUIRE_THROWS_AS(function(-1), std::runtime_error);
	}
	CHECK(emscripten_stack_get_current() == stack);
	CHECK(function(5) == 15);
}

TEST_CASE("WebAssembly: a callee with another signature is an error of the compile", "[wasm]") {
	const auto before = (compile(ADD_ONE), tableSize());
	REQUIRE_THROWS_WITH(compile(CALL_WITH_SLOT, reinterpret_cast<void*>(&otherSignature)),
	                    Catch::Matchers::ContainsSubstring("does not fit the functions that it calls"));
	compile(ADD_ONE);
	CHECK(tableSize() == before);
}

} // namespace nautilus::wasm::test
