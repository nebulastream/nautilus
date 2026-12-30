// What WebAssembly does differently for C++; the tests of the C API (nautilus/test/c-api-tests) run there as they are.
#include "nautilus/Engine.hpp"
#include "nautilus/core.hpp"
#include <catch2/catch_all.hpp>

namespace nautilus::wasm::test {

val<int32_t> addOne(val<int32_t> x) {
	return x + 1;
}

TEST_CASE("WebAssembly: tracing a C++ function fails with an explanation", "[wasm]") {
	engine::Options options;
	options.setOption("engine.backend", "wasm");
	const auto engine = engine::NautilusEngine(options);
	REQUIRE_THROWS_WITH(engine.registerFunction(addOne), Catch::Matchers::ContainsSubstring("C API"));
}

} // namespace nautilus::wasm::test
