// The binary and unary operators of val<T> at the edges of the types: signed zeros, infinities, NaN and denormals,
// operands that are the same variable or the identity of the operator, comparisons with the limits of the type, the
// signs of quotients and remainders, and the character types. MixedTypesExecutionTest and LiteralOperandExecutionTest
// cover the pairs of types. The kernels are instantiated with vals and with the plain C++ types, which gives the
// expected values; what is undefined there is left out.

#include "ExecutionTest.hpp"
#include "KernelResults.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

// The reference expressions compare a value with itself and with the limits of its type on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wtautological-compare"
#pragma clang diagnostic ignored "-Wtautological-constant-compare"
#pragma clang diagnostic ignored "-Wtautological-unsigned-zero-compare"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wtautological-compare"
#endif

namespace nautilus::engine {

namespace {

using nautilus::testing::raw_t;
using nautilus::testing::Sink;

// ---- floating point -------------------------------------------------------------------------------------------------

template <typename T>
std::vector<T> floatValues() {
	using Limits = std::numeric_limits<T>;
	return {T(0),
	        T(-0.0),
	        T(1),
	        T(-1),
	        T(0.1),
	        T(1) + Limits::epsilon(),
	        Limits::denorm_min(),
	        -Limits::denorm_min(),
	        Limits::min(),
	        Limits::max(),
	        Limits::lowest(),
	        Limits::infinity(),
	        -Limits::infinity(),
	        Limits::quiet_NaN()};
}

template <typename A, typename Out>
void floatPairBody(const A a, const A b, Out out) {
	out(a + b);
	out(a - b);
	out(a * b);
	out(a / b);
	out(a == b);
	out(a != b);
	out(a < b);
	out(a <= b);
	out(a > b);
	out(a >= b);
	// a comparison with a NaN is false, so none of these is the opposite comparison
	out(!(a < b));
	out(!(a <= b));
	out(!(a > b));
	out(!(a >= b));
	out(!(a == b));
	out(!(a != b));
	// the sign of a zero, seen from an operator that keeps it
	out(-(a - b));
	out(-(b - a));
	out(-a * b);
	out(a * -b);
	out(-a - b);
	out(-a + b);
	out(-(-a) - -b);
	out((a + b) - b);
	out((a * b) / b);
}

// Operands that a compiler may be tempted to simplify: almost none of these is the identity for every value.
template <typename A, typename Out>
void floatIdentityBody(const A x, Out out) {
	using T = raw_t<A>;
	out(-x);
	out(+x);
	out(-(-x));
	out(T(0) - x);
	out(T(-0.0) - x);
	out(x + T(0));
	out(x + T(-0.0));
	out(x - T(0));
	out(x - T(-0.0));
	out(T(0) + x);
	out(x * T(1));
	out(x * T(0));
	out(T(-1) * x);
	out(x * T(2));
	out(x / T(1));
	out(x / T(-1));
	out(x / T(4));
	out(x / T(3));
	out(x / T(0));
	out(x / T(-0.0));
	out(T(0) / x);
	out(T(1) / x);
	out(T(1) / (T(1) / x));
	out(x - x);
	out(x + x);
	out(x / x);
	out(x * x);
	out(x == x);
	out(x != x);
	out(x < x);
	out(x <= x);
	out(x >= x);
	out(x == T(0));
	out(x != T(-0.0));
	out(x < T(0));
	out(x > T(-0.0));
	out(x >= T(0));
	out(x < std::numeric_limits<T>::infinity());
	out(x <= std::numeric_limits<T>::max());
	out(x != std::numeric_limits<T>::quiet_NaN());
	out(x == std::numeric_limits<T>::quiet_NaN());
	out(x - 1);
	out(1 - x);
	out(x == 0);
}

// Both operands are known to the compiler.
template <typename A, typename Out>
void floatConstantBody(Out out) {
	using T = raw_t<A>;
	const A zero = T(0), minusZero = T(-0.0), one = T(1), infinity = std::numeric_limits<T>::infinity(),
	        nan = std::numeric_limits<T>::quiet_NaN(), tiny = std::numeric_limits<T>::denorm_min(),
	        big = std::numeric_limits<T>::max();
	out(-zero);
	out(zero - zero);
	out(zero + minusZero);
	out(minusZero + minusZero);
	out(minusZero * one);
	out(one / zero);
	out(one / minusZero);
	out(zero / zero);
	out(infinity - infinity);
	out(infinity * zero);
	out(zero == minusZero);
	out(nan == nan);
	out(nan != nan);
	out(nan < one);
	out(!(nan >= one));
	out(tiny / T(2));
	out(tiny * tiny);
	out(big + big);
	out(-big * T(2));
	out(tiny > zero);
}

template <typename T>
void checkFloatingPoint(NautilusEngine& engine) {
	auto pair = engine.registerFunction(+[](val<T> a, val<T> b, val<int64_t*> integers, val<double*> floats) {
		floatPairBody<val<T>>(a, b, Sink {integers, floats});
	});
	auto identity = engine.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		floatIdentityBody<val<T>>(x, Sink {integers, floats});
	});
	auto constant = engine.registerFunction(
	    +[](val<int64_t*> integers, val<double*> floats) { floatConstantBody<val<T>>(Sink {integers, floats}); });
	for (const T a : floatValues<T>()) {
		INFO("a = " << a);
		CHECK_KERNEL(floatIdentityBody<T>(a, out), identity, a);
		for (const T b : floatValues<T>()) {
			INFO("b = " << b);
			CHECK_KERNEL(floatPairBody<T>(a, b, out), pair, a, b);
		}
	}
	nautilus::testing::Results got, expected;
	constant(got.integers.data(), got.floats.data());
	floatConstantBody<T>(nautilus::testing::RawSink {expected.integers.data(), expected.floats.data()});
	CHECK(nautilus::testing::difference(got, expected) == "");
}

// The result of a function, compared by its bits: a -0.0 that is lost on the way is equal to 0.0.
template <typename T>
void checkSignOfZero(NautilusEngine& engine) {
	auto negate = engine.registerFunction(+[](val<T> x) -> val<T> { return -x; });
	CHECK(std::signbit(negate(T(0))));
	CHECK(!std::signbit(negate(T(-0.0))));
	auto constant = engine.registerFunction(+[]() -> val<T> { return -val<T>(T(0)); });
	CHECK(std::signbit(constant()));
	auto literal = engine.registerFunction(+[]() -> val<T> { return val<T>(T(-0.0)); });
	CHECK(std::signbit(literal()));
	auto denormal = engine.registerFunction(+[](val<T> x) -> val<T> { return x * T(0.5); });
	CHECK(denormal(std::numeric_limits<T>::min()) == std::numeric_limits<T>::min() / 2);
	CHECK(denormal(std::numeric_limits<T>::denorm_min()) == T(0));
}

// ---- integers -------------------------------------------------------------------------------------------------------

template <typename T>
std::vector<T> integerValues() {
	using Limits = std::numeric_limits<T>;
	return {T(0),
	        T(1),
	        static_cast<T>(-1),
	        T(2),
	        static_cast<T>(-2),
	        T(7),
	        static_cast<T>(-7),
	        T(100),
	        Limits::min(),
	        static_cast<T>(Limits::min() + 1),
	        Limits::max(),
	        static_cast<T>(Limits::max() - 1),
	        static_cast<T>(Limits::max() / 2 + 1)};
}

// The operand itself, the identities of the operators and the limits of the type on the right.
template <typename A, typename Out>
void integerIdentityBody(const A x, Out out) {
	using T = raw_t<A>;
	using P = decltype(+T {});
	using Limits = std::numeric_limits<T>;
	constexpr int bits = sizeof(P) * 8;
	out(+x);
	out(~x);
	out(~~x);
	out(!x);
	out(x + T(0));
	out(x - T(0));
	out(x * T(1));
	out(x * T(0));
	out(x / T(1));
	out(x % T(1));
	out(x / T(2));
	out(x % T(2));
	out(x / T(8));
	out(x % T(8));
	out(x / T(10));
	out(x % T(10));
	out(x / Limits::max());
	out(x % Limits::max());
	out(x - x);
	out(x & x);
	out(x | x);
	out(x ^ x);
	out(x & T(0));
	out(x | T(0));
	out(x ^ static_cast<T>(-1));
	out(x & static_cast<T>(-1));
	out(x | static_cast<T>(-1));
	out(x == x);
	out(x != x);
	out(x < x);
	out(x >= x);
	out(x <= Limits::max());
	out(x > Limits::max());
	out(x >= Limits::max());
	out(x < Limits::min());
	out(x <= Limits::min());
	out(Limits::min() <= x);
	out(Limits::max() == x);
	out(x >> 0);
	out(x >> 1);
	out(x >> (bits - 1));
	out(x << 0);
	// of a negative value too, since C++20
	out(x << (bits - 1));
	// converted as in C++: -1 is the largest value of an unsigned common type
	out(x < -1);
	out(x == -1);
	out(x > -1LL);
	out(x < 1U);
	out(x >= 0x80000000U);
	out(x == 0xFFFFFFFFFFFFFFFFULL);
	out(x < 0.5);
	out(x == 0.0f);
	if constexpr (std::is_unsigned_v<P>) {
		// 0 - x and x + x wrap
		out(-x);
		out(-(-x));
		out(T(0) - x);
		out(x + x);
		out(x * x);
		out(x - T(1));
	} else if constexpr (sizeof(T) < sizeof(int)) {
		out(-x);
		out(x + x);
		out(x - T(1));
		out(Limits::min() - x);
	}
}

// Division by constants whose quotient is negative, or whose sign depends on the operand.
template <typename A, typename Out>
void signedDivisionBody(const A x, Out out) {
	using T = raw_t<A>;
	using Limits = std::numeric_limits<T>;
	out(x / T(-2));
	out(x % T(-2));
	out(x / T(-8));
	out(x % T(-8));
	out(x / T(-10));
	out(x % T(-10));
	out(x / Limits::min());
	out(x % Limits::min());
	out(x / (Limits::min() + T(1)));
	out(-(x / T(3)) * T(3) - x % T(3));
	out((x / T(2)) * T(2) == x);
	out(x % T(2) == T(1));
	out(x % T(2) == T(-1));
	out(T(100) / (x | T(1)));
	out(T(-100) % (x | T(1)));
}

template <typename A, typename Out>
void divisionPairBody(const A a, const A b, Out out) {
	out(a / b);
	out(a % b);
	out((a / b) * b + a % b);
}

template <typename T>
void checkIntegers(NautilusEngine& engine) {
	auto identity = engine.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		integerIdentityBody<val<T>>(x, Sink {integers, floats});
	});
	auto division = engine.registerFunction(+[](val<T> a, val<T> b, val<int64_t*> integers, val<double*> floats) {
		divisionPairBody<val<T>>(a, b, Sink {integers, floats});
	});
	for (const T x : integerValues<T>()) {
		INFO(typeid(T).name() << " x = " << +x);
		CHECK_KERNEL(integerIdentityBody<T>(x, out), identity, x);
		for (const T b : integerValues<T>()) {
			const bool overflows =
			    std::is_signed_v<T> && sizeof(T) >= sizeof(int) && b == T(-1) && x == std::numeric_limits<T>::min();
			if (b != 0 && !overflows) {
				INFO("b = " << +b);
				CHECK_KERNEL(divisionPairBody<T>(x, b, out), division, x, b);
			}
		}
	}
	if constexpr (std::is_signed_v<T>) {
		auto signedDivision = engine.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
			signedDivisionBody<val<T>>(x, Sink {integers, floats});
		});
		for (const T x : integerValues<T>()) {
			INFO(typeid(T).name() << " x = " << +x);
			CHECK_KERNEL(signedDivisionBody<T>(x, out), signedDivision, x);
		}
	}
}

} // namespace

TEST_CASE("Floating-point operators at zeros, infinities, NaN and denormals", "[arithmetic]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkFloatingPoint<float>(engine);
		checkFloatingPoint<double>(engine);
		checkSignOfZero<float>(engine);
		checkSignOfZero<double>(engine);
	});
}

TEST_CASE("Integer operators at the limits of a type", "[arithmetic]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkIntegers<int8_t>(engine);
		checkIntegers<uint8_t>(engine);
		checkIntegers<int16_t>(engine);
		checkIntegers<uint16_t>(engine);
		checkIntegers<int32_t>(engine);
		checkIntegers<uint32_t>(engine);
		checkIntegers<int64_t>(engine);
		checkIntegers<uint64_t>(engine);
	});
}

TEST_CASE("Integer operators of the character types and long long", "[arithmetic]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkIntegers<char>(engine);
		checkIntegers<char16_t>(engine);
		checkIntegers<char32_t>(engine);
		checkIntegers<wchar_t>(engine);
		checkIntegers<long long>(engine);
		checkIntegers<unsigned long long>(engine);
	});
}

} // namespace nautilus::engine
