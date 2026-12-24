#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>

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

// The eight 64-bit arguments fill the argument registers, so the narrow ones that follow are passed on the
// stack. AAPCS64 gives each of them an 8-byte slot; Apple arm64 packs them by their own size and alignment.
int64_t sumStackArguments(int64_t a0, int64_t a1, int64_t a2, int64_t a3, int64_t a4, int64_t a5, int64_t a6,
                          int64_t a7, int8_t s0, int8_t s1, int16_t s2, uint8_t s3, uint32_t s4, int32_t s5) {
	return a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + s0 * int64_t {10} + s1 * int64_t {100} + s2 * int64_t {1000} +
	       s3 * int64_t {100000} + s4 * int64_t {10000000} + s5 * int64_t {100000000};
}

int64_t sumStackArgumentsNoexcept(int64_t a0, int64_t a1, int64_t a2, int64_t a3, int64_t a4, int64_t a5, int64_t a6,
                                  int64_t a7, int8_t s0, int8_t s1, int16_t s2, uint8_t s3, uint32_t s4,
                                  int32_t s5) noexcept {
	return sumStackArguments(a0, a1, a2, a3, a4, a5, a6, a7, s0, s1, s2, s3, s4, s5);
}

val<int64_t> passStackArguments(val<int64_t> a, val<int8_t> s0, val<int8_t> s1, val<int16_t> s2, val<uint8_t> s3,
                                val<uint32_t> s4, val<int32_t> s5) {
	return invoke(sumStackArguments, a, a, a, a, a, a, a, a, s0, s1, s2, s3, s4, s5);
}

val<int64_t> passStackArgumentsNoexcept(val<int64_t> a, val<int8_t> s0, val<int8_t> s1, val<int16_t> s2,
                                        val<uint8_t> s3, val<uint32_t> s4, val<int32_t> s5) {
	return invoke(sumStackArgumentsNoexcept, a, a, a, a, a, a, a, a, s0, s1, s2, s3, s4, s5);
}

// The same arguments received by a compiled function instead of passed by it.
val<int64_t> receiveStackArguments(val<int64_t> a0, val<int64_t> a1, val<int64_t> a2, val<int64_t> a3, val<int64_t> a4,
                                   val<int64_t> a5, val<int64_t> a6, val<int64_t> a7, val<int8_t> s0, val<int8_t> s1,
                                   val<int16_t> s2, val<uint8_t> s3, val<uint32_t> s4, val<int32_t> s5) {
	return a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + val<int64_t>(s0) * 10 + val<int64_t>(s1) * 100 +
	       val<int64_t>(s2) * 1000 + val<int64_t>(s3) * 100000 + val<int64_t>(s4) * 10000000 +
	       val<int64_t>(s5) * 100000000;
}

void narrowStackArgumentTest(NautilusEngine& engine) {
	const int8_t s0 = -3;
	const int8_t s1 = 7;
	const int16_t s2 = -300;
	const uint8_t s3 = 100;
	const uint32_t s4 = 3;
	const int32_t s5 = -9;
	const int64_t expected = sumStackArguments(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5);

	SECTION("invoke") {
		auto f = engine.registerFunction(passStackArguments);
		REQUIRE(f(1, s0, s1, s2, s3, s4, s5) == expected);
	}
	SECTION("invoke noexcept") {
		auto f = engine.registerFunction(passStackArgumentsNoexcept);
		REQUIRE(f(1, s0, s1, s2, s3, s4, s5) == expected);
	}
	SECTION("function arguments") {
		auto f = engine.registerFunction(receiveStackArguments);
		REQUIRE(f(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5) == expected);
	}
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
	auto engine = nautilus::testing::makeEngine("tbc");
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

TEST_CASE("Narrow Stack Argument Interpreter Test") {
	auto engine = nautilus::testing::makeEngine("interpreter");
	narrowStackArgumentTest(engine);
}

#ifdef ENABLE_TRACING
TEST_CASE("Narrow Call Argument Compiler Test") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { narrowCallArgumentTest(engine); }, true);
}

TEST_CASE("Narrow Stack Argument Compiler Test") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) { narrowStackArgumentTest(engine); }, true);
}
#endif

} // namespace nautilus::engine
