// Conversions between every two arithmetic types and bool, at the values where they round, truncate or extend, and the
// construction, copy and assignment of a val<T>. One kernel per source type stores the results of all targets in
// memory with the size of the target, so that no later conversion hides a wrong one. The kernels are instantiated with
// vals and with the plain C++ types, which gives the expected values. The floating-point values an integer cannot hold
// are undefined in C++ and are left out (ArithmeticSemanticsTest covers them).

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

// The reference expressions convert between types on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wimplicit-const-int-float-conversion"
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#endif

namespace nautilus::engine {

namespace {

// ---- conversions of one value to all types --------------------------------------------------------------------------

template <typename... Ts>
struct Types {
	static constexpr size_t size = sizeof...(Ts);
};
using Everything = Types<bool, char, int8_t, uint8_t, int16_t, uint16_t, char16_t, int32_t, uint32_t, wchar_t, int64_t,
                         uint64_t, long long, unsigned long long, float, double>;
using FloatsAndBool = Types<bool, float, double>;
using SignedIntegers = Types<int8_t, int16_t, int32_t, int64_t>;
using WideIntegers = Types<int32_t, uint32_t, int64_t, uint64_t>;
using LongIntegers = Types<int64_t, uint64_t>;
using UnsignedLong = Types<uint64_t>;

using Slots = std::array<int64_t, Everything::size>;

template <typename From, typename... Tos>
void castKernel(val<From> x, val<int64_t*> out, Types<Tos...>) {
	int slot = 0;
	((*static_cast<val<Tos*>>(static_cast<val<void*>>(out + slot++)) = static_cast<val<Tos>>(x)), ...);
}
template <typename From, typename... Tos>
void castNatively(From x, Slots& out, Types<Tos...>) {
	int slot = 0;
	const auto store = [&](auto value) {
		std::memcpy(&out[slot++], &value, sizeof(value));
	};
	(store(static_cast<Tos>(x)), ...);
}

template <typename From, typename Tos>
void checkCasts(NautilusEngine& engine, const std::vector<From>& values) {
	auto f = engine.registerFunction(+[](val<From> x, val<int64_t*> out) { castKernel<From>(x, out, Tos {}); });
	for (const From x : values) {
		INFO(typeid(From).name() << " " << +x);
		Slots got {}, expected {};
		f(x, got.data());
		castNatively<From>(x, expected, Tos {});
		for (size_t slot = 0; slot < Tos::size; ++slot) {
			INFO("slot " << slot);
			CHECK(got[slot] == expected[slot]);
		}
	}
}

template <typename T>
std::vector<T> integerValues() {
	using Limits = std::numeric_limits<T>;
	std::vector<T> values {T(0),
	                       T(1),
	                       static_cast<T>(-1),
	                       Limits::min(),
	                       static_cast<T>(Limits::min() + 1),
	                       Limits::max(),
	                       static_cast<T>(Limits::max() - 1),
	                       static_cast<T>(Limits::max() / 2 + 1)};
	// the limits of the smaller types and the values around them, and the ones a float or a double rounds: a tie goes
	// to the even neighbour, one more to the upper one
	for (const int64_t v :
	     {int64_t {127}, int64_t {128}, int64_t {255}, int64_t {256}, int64_t {32767}, int64_t {32768}, int64_t {65535},
	      int64_t {65536}, int64_t {2147483647}, int64_t {2147483648}, int64_t {4294967295}, int64_t {4294967296},
	      (int64_t {1} << 24) + 1, (int64_t {1} << 24) + 3, (int64_t {1} << 25) + 6, (int64_t {1} << 53) + 1,
	      (int64_t {1} << 53) + 3, (int64_t {1} << 54) + 2, (int64_t {1} << 54) + 3,
	      (int64_t {1} << 62) + (int64_t {1} << 38),     // a tie for float
	      (int64_t {1} << 62) + (int64_t {1} << 38) + 1, // and just above it: no rounding to double
	                                                     // on the way
	      (int64_t {1} << 40) + 0x80}) {
		values.push_back(static_cast<T>(v));
		values.push_back(static_cast<T>(-v));
	}
	return values;
}

template <typename T>
std::vector<T> smallFloats() {
	return {T(0), T(-0.0), T(0.5), T(0.999), T(1), T(1.5), T(100.9), T(126.99), T(127), T(-0.5), T(-0.999)};
}

template <typename T>
void checkFloatCasts(NautilusEngine& engine) {
	using Limits = std::numeric_limits<T>;
	auto values = smallFloats<T>();
	checkCasts<T, Everything>(engine, values);
	values.insert(values.end(), {Limits::denorm_min(), -Limits::denorm_min(), Limits::min(), Limits::infinity(),
	                             -Limits::infinity(), Limits::quiet_NaN(), T(0.1), T(16777217), T(3.5e30), T(1e-30)});
	checkCasts<T, FloatsAndBool>(engine, values);
	checkCasts<T, SignedIntegers>(engine, {T(-1), T(-1.5), T(-100.9), T(-128), T(-128.5)});
	checkCasts<T, WideIntegers>(engine, {T(128), T(65535.5), T(65536), T(16777217), T(2147483520)});
	checkCasts<T, LongIntegers>(
	    engine, {T(2147483648), T(4294967296), T(9007199254740993), T(4611686018427387904), T(9223371487098961920)});
	checkCasts<T, UnsignedLong>(engine,
	                            {T(9223372036854775808ULL), T(9223373136366403584ULL), T(18446742974197923840ULL)});
	checkCasts<T, Types<int64_t>>(engine, {T(-9223372036854775807 - 1), T(-4294967297.5), T(-9007199254740993)});
}

// ---- implicit conversions -------------------------------------------------------------------------------------------

val<int64_t> takesLong(val<int64_t> x) {
	return x;
}
val<double> takesDouble(val<double> x) {
	return x;
}

// The value passes through a narrower type that has to be extended again in a register.
template <typename From, typename Via>
val<int64_t> through(val<From> x) {
	val<Via> narrow = x;
	val<int64_t> assigned;
	assigned = narrow;
	return assigned + takesLong(narrow) + takesLong(x) * 3;
}
template <typename From, typename Via>
int64_t throughNatively(From x) {
	return static_cast<int64_t>(static_cast<Via>(x)) * 2 + static_cast<int64_t>(x) * 3;
}

template <typename From, typename Via>
void checkThrough(NautilusEngine& engine) {
	auto f = engine.registerFunction(through<From, Via>);
	for (const From x : {From(0), From(1), From(-1), From(127), From(128), From(255), From(300), From(-129),
	                     From(40000), From(70000), From(3000000000)}) {
		INFO(typeid(From).name() << " through " << typeid(Via).name() << ": " << +x);
		CHECK(f(x) == throughNatively<From, Via>(x));
	}
}

// ---- construction, copy and assignment ------------------------------------------------------------------------------

template <typename T>
val<T> defaultConstructed() {
	val<T> x;
	return x;
}
template <typename T>
val<T> defaultAccumulator(val<T> x) {
	val<T> sum {};
	for (val<int32_t> i = 0; i < 3; ++i) {
		sum = sum + x;
	}
	return sum;
}
template <typename T>
val<T> selfAssigned(val<T> x) {
	x = x;
	val<T>& same = x;
	same = x;
	return x;
}
template <typename T>
val<T> copyIsIndependent(val<T> x, val<T> y) {
	val<T> copy = x;
	val<T> second(copy);
	copy = y;
	second = second + copy;
	return x + second; // x + x + y
}
template <typename T>
val<T> chained(val<T> x, val<T> y) {
	val<T> a, b;
	a = b = x;
	(a = y) = b; // x
	b = y;
	a = a = a;
	return a - b; // x - y
}
// A chain converts at every step: the value of `y = x` is that of y.
template <typename T>
val<double> chainThroughNarrow(val<double> x) {
	val<T> narrow;
	val<double> wide;
	wide = narrow = x;
	return wide;
}
template <typename T>
val<T> sourceIsAssignedLater(val<T> x, val<T> n) {
	val<T> previous = x;
	val<T> current = x;
	while (current < n) {
		previous = current;
		current = current + current;
	}
	return previous;
}

template <typename T>
void checkConstruction(NautilusEngine& engine) {
	INFO(typeid(T).name());
	const T zero = engine.registerFunction(defaultConstructed<T>)();
	CHECK(zero == T(0));
	if constexpr (std::is_floating_point_v<T>) {
		CHECK(!std::signbit(zero));
	}
	CHECK(engine.registerFunction(defaultAccumulator<T>)(T(7)) == T(21));
	CHECK(engine.registerFunction(selfAssigned<T>)(T(7)) == T(7));
	CHECK(engine.registerFunction(copyIsIndependent<T>)(T(7), T(20)) == T(34));
	CHECK(engine.registerFunction(chained<T>)(T(20), T(7)) == T(13));
	CHECK(engine.registerFunction(chainThroughNarrow<T>)(20.75) == static_cast<double>(static_cast<T>(20.75)));
	CHECK(engine.registerFunction(sourceIsAssignedLater<T>)(T(3), T(50)) == T(48));
}

} // namespace

TEST_CASE("Casts from bool and narrow integers to every type", "[cast]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkCasts<bool, Everything>(engine, {false, true});
		checkCasts<char, Everything>(engine, integerValues<char>());
		checkCasts<int8_t, Everything>(engine, integerValues<int8_t>());
		checkCasts<uint8_t, Everything>(engine, integerValues<uint8_t>());
		checkCasts<int16_t, Everything>(engine, integerValues<int16_t>());
		checkCasts<uint16_t, Everything>(engine, integerValues<uint16_t>());
		checkCasts<char16_t, Everything>(engine, integerValues<char16_t>());
	});
}

TEST_CASE("Casts from wide integers to every type", "[cast]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkCasts<int32_t, Everything>(engine, integerValues<int32_t>());
		checkCasts<uint32_t, Everything>(engine, integerValues<uint32_t>());
		checkCasts<int64_t, Everything>(engine, integerValues<int64_t>());
		checkCasts<uint64_t, Everything>(engine, integerValues<uint64_t>());
		checkCasts<unsigned long long, Everything>(engine, integerValues<unsigned long long>());
	});
}

TEST_CASE("Casts from floating point to every type", "[cast]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		SECTION("float") {
			checkFloatCasts<float>(engine);
		}
		SECTION("double") {
			checkFloatCasts<double>(engine);
			// values that a float rounds: down, a tie to even, up, and to infinity
			checkCasts<double, FloatsAndBool>(engine, {16777217.0, 16777219.0, 1.0 + 0x1p-24, 1.0 + 0x1p-24 + 0x1p-52,
			                                           0x1p-149, 0x1p-150, 0x1.8p-150, 3.4028235677973366e38});
		}
	});
}

TEST_CASE("Implicit conversions through a narrower type", "[cast]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkThrough<int32_t, int8_t>(engine);
		checkThrough<int64_t, uint8_t>(engine);
		checkThrough<int64_t, int16_t>(engine);
		checkThrough<uint32_t, uint16_t>(engine);
		checkThrough<uint64_t, int32_t>(engine);
		checkThrough<int64_t, uint32_t>(engine);
		auto toDouble = engine.registerFunction(
		    +[](val<int32_t> x, val<float> y) -> val<double> { return takesDouble(x) + takesDouble(y); });
		CHECK(toDouble(std::numeric_limits<int32_t>::min(), 0.1f) == -2147483648.0 + static_cast<double>(0.1f));
	});
}

TEST_CASE("Construction, copy and assignment of a val", "[cast]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkConstruction<int8_t>(engine);
		checkConstruction<uint8_t>(engine);
		checkConstruction<int16_t>(engine);
		checkConstruction<uint32_t>(engine);
		checkConstruction<int64_t>(engine);
		checkConstruction<uint64_t>(engine);
		checkConstruction<float>(engine);
		checkConstruction<double>(engine);
	});
}

} // namespace nautilus::engine
