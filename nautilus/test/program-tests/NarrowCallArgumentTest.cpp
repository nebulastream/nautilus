#include "ProgramTest.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_func.hpp"
#include <cstdint>
#include <functional>
#include <limits>
#include <nautilus/val_ptr.hpp>
#include <nautilus/val_std.hpp>
#include <stdexcept>
#include <string>
#include <vector>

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
void checkNarrowArgument(const std::string& name, std::initializer_list<T> inputs) {
	testing::checkProgram("call-argument-tests/loaded_" + name, passLoaded<T>, [&](auto& f) {
		for (T in : inputs) {
			INFO("input " << +in);
			REQUIRE(f(&in) == widen<T>(in));
		}
	});
	testing::checkProgram("call-argument-tests/argument_" + name, passArgument<T>, [&](auto& f) {
		for (T in : inputs) {
			INFO("input " << +in);
			REQUIRE(f(in) == widen<T>(in));
		}
	});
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

constexpr int8_t s0 = -3, s1 = 7;
constexpr int16_t s2 = -300;
constexpr uint8_t s3 = 100;
constexpr uint32_t s4 = 3;
constexpr int32_t s5 = -9;

} // namespace

TEST_CASE("Narrow arguments of native calls", "[program]") {
	checkNarrowArgument<uint8_t>("ui8", {0, 1, 127, 128, 255});
	checkNarrowArgument<uint16_t>("ui16", {0, 1, 32767, 32768, 65535});
	checkNarrowArgument<uint32_t>("ui32", {0, 1, 2147483647u, 2147483648u, 4294967295u});
	checkNarrowArgument<int8_t>("i8", {0, 1, -1, 127, -128});
	checkNarrowArgument<int16_t>("i16", {0, 1, -1, 32767, -32768});
	checkNarrowArgument<int32_t>("i32", {0, 1, -1, INT32_MAX, INT32_MIN});
}

PROGRAM_TEST("call-argument-tests/passStackArguments", passStackArguments) {
	REQUIRE(f(1, s0, s1, s2, s3, s4, s5) == sumStackArguments(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5));
}

PROGRAM_TEST("call-argument-tests/passStackArgumentsNoexcept", passStackArgumentsNoexcept) {
	REQUIRE(f(1, s0, s1, s2, s3, s4, s5) == sumStackArguments(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5));
}

PROGRAM_TEST("call-argument-tests/receiveStackArguments", receiveStackArguments) {
	REQUIRE(f(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5) ==
	        sumStackArguments(1, 1, 1, 1, 1, 1, 1, 1, s0, s1, s2, s3, s4, s5));
}

namespace {

// ---- constant arguments: asmjit moves them into the argument registers after it allocated the others --------------

template <typename... Ts>
uint64_t mixValues(Ts... values) {
	uint64_t result = 17; // wraps
	((result = result * 31 + static_cast<uint64_t>(static_cast<int64_t>(values))), ...);
	return result;
}

uint64_t mixNarrow(int8_t a, uint8_t b, int16_t c, uint16_t d, int32_t e, uint32_t f) {
	return mixValues(a, b, c, d, e, f);
}
uint64_t mixNarrowNoexcept(int8_t a, uint8_t b, int16_t c, uint16_t d, int32_t e, uint32_t f) noexcept {
	return mixValues(a, b, c, d, e, f);
}
uint64_t mixWide(int64_t a, int64_t b, bool c, int64_t d, double e, uint64_t f) noexcept {
	return mixValues(a, b, c, d, e, f);
}
uint64_t mixFour(int64_t a, int64_t b, int64_t c, int64_t d) noexcept {
	return mixValues(a, b, c, d);
}
uint64_t mixFourOrThrow(int64_t a, int64_t b, int64_t c, int64_t d) {
	if (a == d) {
		throw std::runtime_error(std::to_string(mixValues(a, b, c, d)));
	}
	return mixValues(a, b, c, d);
}
// eight or more integers: the last ones are on the stack
uint64_t mixStack(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h, int64_t i,
                  int8_t j, uint8_t k, int16_t l, int32_t m, int64_t n, int64_t o) noexcept {
	return mixValues(a, b, c, d, e, f, g, h, i, j, k, l, m, n, o);
}

val<uint64_t> constantNarrow() {
	return invoke(mixNarrow, val<int8_t>(-3), val<uint8_t>(200), val<int16_t>(-300), val<uint16_t>(65000),
	              val<int32_t>(INT32_MIN), val<uint32_t>(UINT32_MAX));
}
val<uint64_t> constantNarrowNoexcept() {
	return invoke(mixNarrowNoexcept, val<int8_t>(127), val<uint8_t>(0), val<int16_t>(INT16_MIN), val<uint16_t>(1),
	              val<int32_t>(-1), val<uint32_t>(1u << 31));
}
val<uint64_t> constantWide() {
	return invoke(mixWide, val<int64_t>(INT64_MIN), val<int64_t>(-1), val<bool>(true), val<int64_t>(int64_t {1} << 32),
	              val<double>(3.0), val<uint64_t>(UINT32_MAX));
}
// the variables are in the registers of the constants, live after the calls, and an argument more than once
val<uint64_t> constantsBetweenVariables(val<int64_t> x, val<int64_t> y, val<int64_t> z) {
	auto r = invoke(mixFour, val<int64_t>(5), x, val<int64_t>(-7), y);
	r = r * 3 + invoke(mixFour, y, val<int64_t>(11), y, y);
	r = r * 3 + invoke(mixFour, z, y, x, val<int64_t>(0));
	return r * 3 + static_cast<val<uint64_t>>(x + y * 2 + z * 4);
}
val<uint64_t> constantsOnTheStack(val<int64_t> x) {
	return invoke(mixStack, x, val<int64_t>(2), x, val<int64_t>(4), x, val<int64_t>(6), x, val<int64_t>(-8), x,
	              val<int8_t>(-10), val<uint8_t>(250), val<int16_t>(-1200), val<int32_t>(-13),
	              val<int64_t>(int64_t {-14} * (int64_t {1} << 40)), val<int64_t>(int64_t {15} << 33));
}
// more values than registers live across the calls
val<uint64_t> constantsUnderPressure(val<int64_t> x) {
	std::vector<val<int64_t>> live;
	for (static_val<int> i = 0; i < 20; i++) {
		live.push_back(x * val<int64_t>(i + 3));
	}
	val<uint64_t> r = 0;
	for (val<int64_t> n = 0; n < val<int64_t>(3); n = n + 1) {
		r = r + invoke(mixFour, val<int64_t>(1), live[7], val<int64_t>(3), n);
		r = r + invoke(mixFourOrThrow, live[2], val<int64_t>(-2), n, val<int64_t>(1000));
	}
	for (static_val<int> i = 0; i < 20; i++) {
		r = r * 31 + static_cast<val<uint64_t>>(live[i]);
	}
	return r;
}
val<uint64_t> constantsIndirect(val<decltype(&mixFourOrThrow)> target, val<int64_t> x) {
	return target(val<int64_t>(1), val<int64_t>(2), x, val<int64_t>(4)) +
	       target(x, val<int64_t>(-1), x, val<int64_t>(9));
}
val<uint64_t> constantsThrowing(val<int64_t> x) {
	return invoke(mixFourOrThrow, x, val<int64_t>(8), val<int64_t>(-9), val<int64_t>(42));
}
val<int64_t> internalNarrowImpl(val<int8_t> a, val<uint16_t> b, val<int64_t> c) {
	return static_cast<val<int64_t>>(a) * 1000000 + static_cast<val<int64_t>>(b) + c;
}
auto internalNarrow = NautilusFunction {"constant_arguments_internal", internalNarrowImpl};
val<int64_t> constantsToInternal(val<int64_t> x) {
	return internalNarrow(val<int8_t>(-5), val<uint16_t>(65535), x) +
	       internalNarrow(val<int8_t>(5), val<uint16_t>(0), x);
}

} // namespace

PROGRAM_TEST("call-argument-tests/constantNarrow", constantNarrow) {
	REQUIRE(f() == mixNarrow(-3, 200, -300, 65000, INT32_MIN, UINT32_MAX));
}

PROGRAM_TEST("call-argument-tests/constantNarrowNoexcept", constantNarrowNoexcept) {
	REQUIRE(f() == mixNarrow(127, 0, INT16_MIN, 1, -1, 1u << 31));
}

PROGRAM_TEST("call-argument-tests/constantWide", constantWide) {
	REQUIRE(f() == mixWide(INT64_MIN, -1, true, int64_t {1} << 32, 3.0, UINT32_MAX));
}

PROGRAM_TEST("call-argument-tests/constantsBetweenVariables", constantsBetweenVariables) {
	const int64_t x = 1001, y = -2002, z = 3003;
	auto expected = mixFour(5, x, -7, y);
	expected = expected * 3 + mixFour(y, 11, y, y);
	expected = expected * 3 + mixFour(z, y, x, 0);
	expected = expected * 3 + static_cast<uint64_t>(x + y * 2 + z * 4);
	REQUIRE(f(x, y, z) == expected);
}

// (the evaluator calls functions of up to 14 integers)
PROGRAM_TEST_WITH("call-argument-tests/constantsOnTheStack", ({.evaluator = false}), constantsOnTheStack) {
	REQUIRE(f(-77) == mixStack(-77, 2, -77, 4, -77, 6, -77, -8, -77, -10, 250, -1200, -13,
	                           int64_t {-14} * (int64_t {1} << 40), int64_t {15} << 33));
}

PROGRAM_TEST("call-argument-tests/constantsUnderPressure", constantsUnderPressure) {
	const int64_t x = 7;
	uint64_t expected = 0;
	for (int64_t n = 0; n < 3; n++) {
		expected += mixFour(1, x * 10, 3, n) + mixFourOrThrow(x * 5, -2, n, 1000);
	}
	for (int i = 0; i < 20; i++) {
		expected = expected * 31 + static_cast<uint64_t>(x * (i + 3));
	}
	REQUIRE(f(x) == expected);
}

PROGRAM_TEST("call-argument-tests/constantsIndirect", constantsIndirect) {
	REQUIRE(f(&mixFourOrThrow, 10) == mixFour(1, 2, 10, 4) + mixFour(10, -1, 10, 9));
}

PROGRAM_TEST("call-argument-tests/constantsThrowing", constantsThrowing) {
	REQUIRE(f(1) == mixFour(1, 8, -9, 42));
	REQUIRE_THROWS_WITH(f(42), std::to_string(mixFour(42, 8, -9, 42)));
}

PROGRAM_TEST("call-argument-tests/constantsToInternal", constantsToInternal) {
	REQUIRE(f(3) == 65535 + 6);
}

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
PROGRAM_TEST("call-argument-tests/passMixed", passMixed) {
	for (int a : {0, 127, 128, 255}) {
		for (int b : {1, 32768, 65535}) {
			const auto u8 = static_cast<uint8_t>(a);
			const auto u16 = static_cast<uint16_t>(b);
			const auto i8 = static_cast<int8_t>(a);
			const auto i16 = static_cast<int16_t>(b);
			INFO(a << ", " << b);
			REQUIRE(f(u8, u16, i8, i16) ==
			        mixedArguments(u8, 1.0f, u16, i8, 2.0, i16, u8, u16, u8, u16, u8, u16, i8, u8));
		}
	}
}

namespace {

int64_t manyExpected(int64_t x, int8_t i8, uint16_t u16) {
	const auto u8 = static_cast<uint8_t>(i8);
	const auto i16 = static_cast<int16_t>(u16);
	return manyIntegers(x, i8, x + 1, u8, x + 2, i16, x + 3, u16, x + 4, static_cast<int32_t>(x), x + 5, i8, x + 6, u8,
	                    x + 7, i16, x + 8, x + 9, x + 10, 2.5);
}

void checkMany(const std::function<int64_t(int64_t, int8_t, uint16_t)>& call) {
	for (int64_t x : {int64_t {0}, int64_t {-1}, int64_t {1} << 40}) {
		for (int y : {0, 127, -128}) {
			for (int z : {1, 32768, 65535}) {
				INFO(x << ", " << y << ", " << z);
				const auto i8 = static_cast<int8_t>(y);
				const auto u16 = static_cast<uint16_t>(z);
				REQUIRE(call(x, i8, u16) == manyExpected(x, i8, u16));
			}
		}
	}
}

} // namespace

// More arguments than registers, and more than the evaluator passes.
PROGRAM_TEST_WITH("call-argument-tests/passMany", ({.evaluator = false}), passMany) {
	checkMany([&](int64_t x, int8_t y, uint16_t z) { return f(x, y, z); });
}

PROGRAM_TEST_WITH("call-argument-tests/passManyIndirect", ({.evaluator = false}), passManyIndirect) {
	checkMany([&](int64_t x, int8_t y, uint16_t z) { return f(&manyIntegers, x, y, z); });
}

PROGRAM_TEST_WITH("call-argument-tests/passFloats", ({.evaluator = false}), passFloats) {
	REQUIRE(f(0.5, 0.25f, -7) == manyFloats(0.5, 0.25f, 1.5, 1.25f, 2.5, 2.25f, 3.5, 3.25f, 4.5, 4.25f, 5.5, -7));
}

namespace {

// ---- floats on the stack: each takes a slot of 8 bytes, but for Apple arm64, which packs them ---------------------

/// The arguments by their positions; exact for the small multiples of 1/4 below.
template <typename... Ts>
double sumByPosition(Ts... values) {
	double result = 0;
	int position = 0;
	((result += ++position * static_cast<double>(values)), ...);
	return result;
}

// The first eight floats and eight integers fill the registers of every ABI.
double stackFloats(double a0, double a1, double a2, double a3, double a4, double a5, double a6, double a7, int64_t b0,
                   int64_t b1, int64_t b2, int64_t b3, int64_t b4, int64_t b5, int64_t b6, int64_t b7, float s0,
                   double s1, double s2, float s3, float s4, float s5, int8_t s6, double s7, float s8, int32_t s9,
                   double s10) {
	return sumByPosition(a0, a1, a2, a3, a4, a5, a6, a7, b0, b1, b2, b3, b4, b5, b6, b7, s0, s1, s2, s3, s4, s5, s6, s7,
	                     s8, s9, s10);
}
double stackFloatsNoexcept(double a0, double a1, double a2, double a3, double a4, double a5, double a6, double a7,
                           int64_t b0, int64_t b1, int64_t b2, int64_t b3, int64_t b4, int64_t b5, int64_t b6,
                           int64_t b7, float s0, double s1, double s2, float s3, float s4, float s5, int8_t s6,
                           double s7, float s8, int32_t s9, double s10) noexcept {
	return sumByPosition(a0, a1, a2, a3, a4, a5, a6, a7, b0, b1, b2, b3, b4, b5, b6, b7, s0, s1, s2, s3, s4, s5, s6, s7,
	                     s8, s9, s10);
}
// the same in compiled code
val<double> receiveStackFloats(val<double> a0, val<double> a1, val<double> a2, val<double> a3, val<double> a4,
                               val<double> a5, val<double> a6, val<double> a7, val<int64_t> b0, val<int64_t> b1,
                               val<int64_t> b2, val<int64_t> b3, val<int64_t> b4, val<int64_t> b5, val<int64_t> b6,
                               val<int64_t> b7, val<float> s0, val<double> s1, val<double> s2, val<float> s3,
                               val<float> s4, val<float> s5, val<int8_t> s6, val<double> s7, val<float> s8,
                               val<int32_t> s9, val<double> s10) {
	const auto d = [](auto value) {
		return static_cast<val<double>>(value);
	};
	return a0 + a1 * 2.0 + a2 * 3.0 + a3 * 4.0 + a4 * 5.0 + a5 * 6.0 + a6 * 7.0 + a7 * 8.0 + d(b0) * 9.0 +
	       d(b1) * 10.0 + d(b2) * 11.0 + d(b3) * 12.0 + d(b4) * 13.0 + d(b5) * 14.0 + d(b6) * 15.0 + d(b7) * 16.0 +
	       d(s0) * 17.0 + s1 * 18.0 + s2 * 19.0 + d(s3) * 20.0 + d(s4) * 21.0 + d(s5) * 22.0 + d(s6) * 23.0 +
	       s7 * 24.0 + d(s8) * 25.0 + d(s9) * 26.0 + s10 * 27.0;
}
auto internalStackFloats = NautilusFunction {"stack_floats_internal", receiveStackFloats};

/// Calls `f` with arguments made of the five values, which are plain ones or `val`s.
template <typename F, typename Double, typename Float, typename Int64, typename Int32, typename Int8>
auto callWithStackFloats(F&& f, Double d, Float s, Int64 l, Int32 i, Int8 b) {
	return f(d, d + 1.0, d + 2.0, d + 3.0, d + 4.0, d + 5.0, d + 6.0, d + 7.0, l, l + 1, l + 2, l + 3, l + 4, l + 5,
	         l + 6, l + 7, s, d + 8.0, d + 9.0, s + 1.0f, s + 2.0f, s + 3.0f, b, d + 10.0, s + 4.0f, i, d + 11.0);
}

val<double> passStackFloats(val<double> d, val<float> s, val<int64_t> l, val<int32_t> i, val<int8_t> b) {
	return callWithStackFloats([](auto... arguments) { return invoke(stackFloats, arguments...); }, d, s, l, i, b);
}
val<double> passStackFloatsNoexcept(val<double> d, val<float> s, val<int64_t> l, val<int32_t> i, val<int8_t> b) {
	return callWithStackFloats([](auto... arguments) { return invoke(stackFloatsNoexcept, arguments...); }, d, s, l, i,
	                           b);
}
val<double> passStackFloatsIndirect(val<decltype(&stackFloats)> target, val<double> d, val<float> s, val<int64_t> l,
                                    val<int32_t> i, val<int8_t> b) {
	return callWithStackFloats([&](auto... arguments) { return target(arguments...); }, d, s, l, i, b);
}
val<double> passStackFloatsInternal(val<double> d, val<float> s, val<int64_t> l, val<int32_t> i, val<int8_t> b) {
	return callWithStackFloats([](auto... arguments) { return internalStackFloats(arguments...); }, d, s, l, i, b);
}
val<double> passConstantStackFloats() {
	return passStackFloatsNoexcept(val<double>(-20.5), val<float>(0.25f), val<int64_t>(-3), val<int32_t>(-70000),
	                               val<int8_t>(-128));
}

template <typename F>
void checkStackFloats(F&& call) {
	for (double d : {-20.5, 0.75}) {
		for (float s : {0.25f, -1024.0f}) {
			INFO(d << ", " << s);
			REQUIRE(call(d, s, int64_t {-3}, -70000, int8_t {-128}) ==
			        callWithStackFloats(stackFloats, d, s, int64_t {-3}, -70000, int8_t {-128}));
		}
	}
}

} // namespace

// (the evaluator calls functions of up to 14 integers and 8 floats)
PROGRAM_TEST_WITH("call-argument-tests/passStackFloats", ({.evaluator = false}), passStackFloats) {
	checkStackFloats(f);
}

PROGRAM_TEST_WITH("call-argument-tests/passStackFloatsNoexcept", ({.evaluator = false}), passStackFloatsNoexcept) {
	checkStackFloats(f);
}

PROGRAM_TEST_WITH("call-argument-tests/passStackFloatsIndirect", ({.evaluator = false}), passStackFloatsIndirect) {
	checkStackFloats([&](auto... arguments) { return f(&stackFloats, arguments...); });
}

PROGRAM_TEST_WITH("call-argument-tests/passConstantStackFloats", ({.evaluator = false}), passConstantStackFloats) {
	REQUIRE(f() == callWithStackFloats(stackFloats, -20.5, 0.25f, int64_t {-3}, -70000, int8_t {-128}));
}

PROGRAM_TEST("call-argument-tests/passStackFloatsInternal", passStackFloatsInternal) {
	checkStackFloats(f);
}

PROGRAM_TEST("call-argument-tests/receiveStackFloats", receiveStackFloats) {
	checkStackFloats([&](auto... values) { return callWithStackFloats(f, values...); });
}

namespace {

// ---- narrowed values: their register still holds the wide value, so an argument that is not extended is noticed ----

// Each narrow type once in a register and once on the stack, on every ABI.
template <bool IsNoexcept>
uint64_t mixNarrowTwice(int8_t a, uint8_t b, int16_t c, uint16_t d, bool e, int64_t f, int64_t g, int64_t h, int8_t i,
                        uint8_t j, int16_t k, uint16_t l, bool m) noexcept(IsNoexcept) {
	const auto result = mixValues(a, b, c, d, e, f, g, h, i, j, k, l, m);
	if constexpr (!IsNoexcept) {
		if (f == 0) {
			throw std::runtime_error(std::to_string(result));
		}
	}
	return result;
}

template <typename F>
val<uint64_t> passNarrowedTo(const F& f, val<int64_t> x) {
	const auto i8 = static_cast<val<int8_t>>(x);
	const auto u8 = static_cast<val<uint8_t>>(x);
	const auto i16 = static_cast<val<int16_t>>(x);
	const auto u16 = static_cast<val<uint16_t>>(x);
	const val<bool> positive = x > 0;
	return f(i8, u8, i16, u16, positive, x, x, x, i8, u8, i16, u16, positive);
}

int cleanups = 0;
struct Cleanup {
	int32_t value = 1;
	~Cleanup() {
		++cleanups;
	}
};

template <bool IsNoexcept>
val<uint64_t> passNarrowedIndirect(val<decltype(&mixNarrowTwice<IsNoexcept>)> target, val<int64_t> x) {
	return passNarrowedTo(target, x);
}
// While an object with a destructor is live, a call that may throw is an `invoke` with a landing pad in LLVM.
val<uint64_t> passNarrowedIndirectWithCleanup(val<decltype(&mixNarrowTwice<false>)> target, val<int64_t> x) {
	val<Cleanup> cleanup;
	return passNarrowedTo(target, x);
}
val<uint64_t> passNarrowedWithCleanup(val<int64_t> x) {
	val<Cleanup> cleanup;
	return passNarrowedTo([](auto... arguments) { return invoke(mixNarrowTwice<false>, arguments...); }, x);
}

constexpr int64_t narrowedInputs[] = {1, 127, 128, 255, 32767, 32768, 65535, -1, -128, -32768, 0x123456789abcdef0};

uint64_t narrowedExpected(int64_t x) {
	const auto i8 = static_cast<int8_t>(x);
	const auto u8 = static_cast<uint8_t>(x);
	const auto i16 = static_cast<int16_t>(x);
	const auto u16 = static_cast<uint16_t>(x);
	return mixValues(i8, u8, i16, u16, x > 0, x, x, x, i8, u8, i16, u16, x > 0);
}

// The ABIs do not promise that the callee extends its result; GCC returns these with the bits of the wide value.
template <typename T>
T narrowedResult(int64_t x) {
	if (x == 0) {
		throw std::runtime_error("zero");
	}
	return static_cast<T>(x);
}
bool lowBit(int64_t x) {
	return (x & 1) != 0;
}

template <typename T>
using ResultOf = val<T (*)(int64_t)>;

val<uint64_t> mixResults(ResultOf<int8_t> i8, ResultOf<uint8_t> u8, ResultOf<int16_t> i16, ResultOf<uint16_t> u16,
                         ResultOf<bool> boolean, val<int64_t> x) {
	val<uint64_t> result = 17; // wraps
	result = result * 31 + static_cast<val<uint64_t>>(static_cast<val<int64_t>>(i8(x)));
	result = result * 31 + static_cast<val<uint64_t>>(static_cast<val<int64_t>>(u8(x)));
	result = result * 31 + static_cast<val<uint64_t>>(static_cast<val<int64_t>>(i16(x)));
	result = result * 31 + static_cast<val<uint64_t>>(static_cast<val<int64_t>>(u16(x)));
	result = result * 31 + static_cast<val<uint64_t>>(static_cast<val<int64_t>>(boolean(x)));
	return result;
}
val<uint64_t> mixResultsWithCleanup(ResultOf<int8_t> i8, ResultOf<uint8_t> u8, ResultOf<int16_t> i16,
                                    ResultOf<uint16_t> u16, ResultOf<bool> boolean, val<int64_t> x) {
	val<Cleanup> cleanup;
	return mixResults(i8, u8, i16, u16, boolean, x);
}
// the narrow result of the callee is the one of the function, whose caller may rely on its extension
val<int16_t> returnResult(ResultOf<int16_t> target, val<int64_t> x) {
	return target(x);
}

uint64_t resultsExpected(int64_t x) {
	return mixValues(static_cast<int8_t>(x), static_cast<uint8_t>(x), static_cast<int16_t>(x), static_cast<uint16_t>(x),
	                 (x & 1) != 0);
}

} // namespace

PROGRAM_TEST("call-argument-tests/passNarrowedIndirect", passNarrowedIndirect<false>) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&mixNarrowTwice<false>, x) == narrowedExpected(x));
	}
	REQUIRE_THROWS_WITH(f(&mixNarrowTwice<false>, 0), std::to_string(narrowedExpected(0)));
}

PROGRAM_TEST("call-argument-tests/passNarrowedIndirectNoexcept", passNarrowedIndirect<true>) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&mixNarrowTwice<true>, x) == narrowedExpected(x));
	}
}

PROGRAM_TEST("call-argument-tests/passNarrowedIndirectWithCleanup", passNarrowedIndirectWithCleanup) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&mixNarrowTwice<false>, x) == narrowedExpected(x));
	}
	cleanups = 0;
	REQUIRE_THROWS_WITH(f(&mixNarrowTwice<false>, 0), std::to_string(narrowedExpected(0)));
	REQUIRE(cleanups == 1);
}

PROGRAM_TEST("call-argument-tests/passNarrowedWithCleanup", passNarrowedWithCleanup) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(x) == narrowedExpected(x));
	}
	cleanups = 0;
	REQUIRE_THROWS_WITH(f(0), std::to_string(narrowedExpected(0)));
	REQUIRE(cleanups == 1);
}

PROGRAM_TEST("call-argument-tests/mixResults", mixResults) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&narrowedResult<int8_t>, &narrowedResult<uint8_t>, &narrowedResult<int16_t>,
		          &narrowedResult<uint16_t>, &lowBit, x) == resultsExpected(x));
	}
}

PROGRAM_TEST("call-argument-tests/mixResultsWithCleanup", mixResultsWithCleanup) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&narrowedResult<int8_t>, &narrowedResult<uint8_t>, &narrowedResult<int16_t>,
		          &narrowedResult<uint16_t>, &lowBit, x) == resultsExpected(x));
	}
	cleanups = 0;
	REQUIRE_THROWS_WITH(f(&narrowedResult<int8_t>, &narrowedResult<uint8_t>, &narrowedResult<int16_t>,
	                      &narrowedResult<uint16_t>, &lowBit, 0),
	                    "zero");
	REQUIRE(cleanups == 1);
}

PROGRAM_TEST("call-argument-tests/returnResult", returnResult) {
	for (int64_t x : narrowedInputs) {
		INFO(x);
		REQUIRE(f(&narrowedResult<int16_t>, x) == static_cast<int16_t>(x));
	}
}

} // namespace nautilus::engine
