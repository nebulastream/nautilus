#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>

namespace nautilus::engine {

namespace {

enum class Color : int32_t { Red = 0, Green = 9 };
enum class Small : uint8_t { Low = 1, High = 200 };

template <typename E>
val<E> identity(val<E> x) {
	return x;
}

} // namespace

TEST_CASE("A function that returns val<enum>", "[enum]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// registerFunction names the function by the underlying type
		CHECK(engine.registerFunction(identity<Color>)(Color::Green) == 9);
		CHECK(engine.registerFunction(identity<Small>)(Small::High) == 200);

		auto module = engine.createModule();
		module.registerFunction("identity", identity<Color>);
		auto compiled = module.compile();
		CHECK(compiled.getFunction<int32_t(Color)>("identity")(Color::Green) == 9);
		CHECK(compiled.getFunction<Color(Color)>("identity")(Color::Green) == Color::Green);
	});
}

} // namespace nautilus::engine
