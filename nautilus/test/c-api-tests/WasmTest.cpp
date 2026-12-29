// What WebAssembly does differently; the other tests of the C API run there as they are.
#include "CApiTestUtil.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/core.hpp"
#include <catch2/catch_all.hpp>

namespace nautilus::capi::test {

val<int32_t> addOne(val<int32_t> x) {
	return x + 1;
}

TEST_CASE("WebAssembly: tracing a C++ function fails with an explanation", "[c-api][wasm]") {
	engine::Options options;
	options.setOption("engine.backend", "tbc");
	const auto engine = engine::NautilusEngine(options);
	REQUIRE_THROWS_WITH(engine.registerFunction(addOne), Catch::Matchers::ContainsSubstring("C API"));
}

} // namespace nautilus::capi::test
