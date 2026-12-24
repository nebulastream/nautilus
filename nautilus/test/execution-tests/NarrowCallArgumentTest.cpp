#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <string>

/**
 * @file
 * @brief Narrow integer arguments of native calls must arrive with their own
 * signedness: a uint8_t 255 is 255 in the callee, not -1.
 *
 * The values are loaded from memory or passed in as function arguments and then
 * handed to a native function that widens them to 64 bit, so the callee
 * observes exactly what the backend put into the argument register.
 */
namespace nautilus::engine {

namespace {

template <typename T>
auto widen(T value) {
	if constexpr (std::is_signed_v<T>) {
		return static_cast<int64_t>(value);
	} else {
		return static_cast<uint64_t>(value);
	}
}

template <typename T>
auto passLoaded(val<T*> ptr) {
	val<T> value = *ptr;
	return invoke(widen<T>, value);
}

template <typename T>
auto passArgument(val<T> value) {
	return invoke(widen<T>, value);
}

template <typename T>
void checkNarrowArgument(NautilusEngine& engine, const std::string& name, std::initializer_list<T> inputs) {
	DYNAMIC_SECTION(name) {
		auto loaded = engine.registerFunction(passLoaded<T>);
		auto argument = engine.registerFunction(passArgument<T>);
		for (T in : inputs) {
			T memory = in;
			INFO("input " << +in);
			REQUIRE(loaded(&memory) == widen<T>(in));
			REQUIRE(argument(in) == widen<T>(in));
		}
	}
}

void narrowCallArgumentTest(NautilusEngine& engine) {
	checkNarrowArgument<uint8_t>(engine, "ui8", {0, 1, 127, 128, 255});
	checkNarrowArgument<uint16_t>(engine, "ui16", {0, 1, 32767, 32768, 65535});
	checkNarrowArgument<uint32_t>(engine, "ui32", {0, 1, 2147483647u, 2147483648u, 4294967295u});
	checkNarrowArgument<int8_t>(engine, "i8", {0, 1, -1, 127, -128});
	checkNarrowArgument<int16_t>(engine, "i16", {0, 1, -1, 32767, -32768});
	checkNarrowArgument<int32_t>(engine, "i32", {0, 1, -1, INT32_MAX, INT32_MIN});
}

} // namespace

TEST_CASE("Narrow Call Argument Interpreter Test") {
	auto engine = nautilus::testing::makeEngine("interpreter");
	narrowCallArgumentTest(engine);
}

#ifdef ENABLE_TBC_BACKEND
namespace {

// The last arguments do not fit into the registers of any ABI; floats do not count towards the integer registers.
uint64_t mixedArguments(uint8_t a, float, uint16_t b, int8_t c, double, int16_t d, uint8_t e, uint16_t f, uint8_t g,
                        uint16_t h, uint8_t i, uint16_t j, int8_t k, uint8_t l) {
	const int64_t values[] = {a, b, c, d, e, f, g, h, i, j, k, l};
	uint64_t result = 0; // wraps
	for (auto value : values) {
		result = result * 31 + static_cast<uint64_t>(value);
	}
	return result;
}

val<uint64_t> passMixed(val<uint8_t> a, val<uint16_t> b, val<int8_t> c, val<int16_t> d) {
	return invoke(mixedArguments, a, val<float>(1.0f), b, c, val<double>(2.0), d, a, b, a, b, a, b, c, a);
}

} // namespace

// tbc places the arguments itself, and on Apple arm64 a narrow one differently in a register and on the stack
TEST_CASE("Narrow Call Argument in registers and on the stack") {
	const std::string backend = GENERATE("tbc", "tbc-jit");
	CAPTURE(backend);
	const auto available = nautilus::testing::availableBackends();
	if (std::find(available.begin(), available.end(), backend) == available.end()) {
		SKIP("not in this build"); // stitched code needs Clang
	}
	auto engine = nautilus::testing::makeEngine(backend);
	auto compiled = engine.registerFunction(passMixed);
	for (int a : {0, 127, 128, 255}) {
		for (int b : {1, 32768, 65535}) {
			const auto u8 = static_cast<uint8_t>(a);
			const auto u16 = static_cast<uint16_t>(b);
			const auto i8 = static_cast<int8_t>(a);
			const auto i16 = static_cast<int16_t>(b);
			INFO(a << ", " << b);
			REQUIRE(compiled(u8, u16, i8, i16) ==
			        mixedArguments(u8, 1.0f, u16, i8, 2.0, i16, u8, u16, u8, u16, u8, u16, i8, u8));
		}
	}
}
#endif

#ifdef ENABLE_TRACING
TEST_CASE("Narrow Call Argument Compiler Test") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { narrowCallArgumentTest(engine); }, true);
}
#endif

} // namespace nautilus::engine
