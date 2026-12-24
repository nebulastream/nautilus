#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_func.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <nautilus/val_ptr.hpp>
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

// More arguments than tbc places itself on any target, so that they go through dyncall.
int64_t manyIntegers(int64_t a, int8_t b, int64_t c, uint8_t d, int64_t e, int16_t f, int64_t g, uint16_t h, int64_t i,
                     int32_t j, int64_t k, int8_t l, int64_t m, uint8_t n, int64_t o, int16_t p, int64_t q, int64_t r,
                     int64_t s, double t) {
	const int64_t values[] = {a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, static_cast<int64_t>(t)};
	uint64_t result = 0; // wraps
	for (auto value : values) {
		result = result * 31 + static_cast<uint64_t>(value);
	}
	return static_cast<int64_t>(result);
}

template <typename F>
val<int64_t> passManyTo(const F& f, val<int64_t> x, val<int8_t> y, val<uint16_t> z) {
	return f(x, y, x + 1, static_cast<val<uint8_t>>(y), x + 2, static_cast<val<int16_t>>(z), x + 3, z, x + 4,
	         static_cast<val<int32_t>>(x), x + 5, y, x + 6, static_cast<val<uint8_t>>(y), x + 7,
	         static_cast<val<int16_t>>(z), x + 8, x + 9, x + 10, val<double>(2.5));
}
val<int64_t> passMany(val<int64_t> x, val<int8_t> y, val<uint16_t> z) {
	return passManyTo([](auto... arguments) { return invoke(manyIntegers, arguments...); }, x, y, z);
}
val<int64_t> passManyIndirect(val<decltype(&manyIntegers)> target, val<int64_t> x, val<int8_t> y, val<uint16_t> z) {
	return passManyTo([&](auto... arguments) { return target(arguments...); }, x, y, z);
}

// More floats than registers of any ABI.
double manyFloats(double a, float b, double c, float d, double e, float f, double g, float h, double i, float j,
                  double k, int32_t l) {
	return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l;
}
val<double> passFloats(val<double> x, val<float> y, val<int32_t> z) {
	return invoke(manyFloats, x, y, x + 1.0, y + 1.0f, x + 2.0, y + 2.0f, x + 3.0, y + 3.0f, x + 4.0, y + 4.0f, x + 5.0,
	              z);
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

TEST_CASE("Native calls with more arguments than registers") {
	const std::string backend = GENERATE("tbc", "tbc-jit");
	CAPTURE(backend);
	const auto available = nautilus::testing::availableBackends();
	if (std::find(available.begin(), available.end(), backend) == available.end()) {
		SKIP("not in this build");
	}
	auto engine = nautilus::testing::makeEngine(backend);
	auto direct = engine.registerFunction(passMany);
	auto indirect = engine.registerFunction(passManyIndirect);
	auto floats = engine.registerFunction(passFloats);
	for (int64_t x : {int64_t {0}, int64_t {-1}, int64_t {1} << 40}) {
		for (int y : {0, 127, -128}) {
			for (int z : {1, 32768, 65535}) {
				const auto i8 = static_cast<int8_t>(y);
				const auto u8 = static_cast<uint8_t>(y);
				const auto u16 = static_cast<uint16_t>(z);
				const auto i16 = static_cast<int16_t>(z);
				INFO(x << ", " << y << ", " << z);
				const auto expected =
				    manyIntegers(x, i8, x + 1, u8, x + 2, i16, x + 3, u16, x + 4, static_cast<int32_t>(x), x + 5, i8,
				                 x + 6, u8, x + 7, i16, x + 8, x + 9, x + 10, 2.5);
				REQUIRE(direct(x, i8, u16) == expected);
				REQUIRE(indirect(&manyIntegers, x, i8, u16) == expected);
			}
		}
	}
	REQUIRE(floats(0.5, 0.25f, -7) == manyFloats(0.5, 0.25f, 1.5, 1.25f, 2.5, 2.25f, 3.5, 3.25f, 4.5, 4.25f, 5.5, -7));
}
#endif

#ifdef ENABLE_TRACING
TEST_CASE("Narrow Call Argument Compiler Test") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { narrowCallArgumentTest(engine); }, true);
}
#endif

} // namespace nautilus::engine
