#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

// The arguments and results of invoke(), function() and memberFunc(): an argument converts to the type of the parameter
// as in C++, whatever the type of the val is. CallConversionExecutionTest.cpp has the calls of NautilusFunctions.

namespace nautilus::engine {

namespace {

enum class Level : uint8_t { Low = 1, High = 200 };
enum class Offset : int8_t { Before = -128, None = 0, After = 127 };
enum class Wide : int64_t { Lowest = INT64_MIN, MinusOne = -1, Large = INT64_C(1) << 40 };
enum class Switch : bool { Off = false, On = true };
enum Color : uint16_t { Red = 3, Blue = 65535 };

/// What a callee saw: an integer with all its 64 bits, so that a narrow one that was not extended shows, and a floating
/// point value as the bits of a double. Every NaN is the same one.
template <typename T>
uint64_t observed(T value) {
	if constexpr (std::is_floating_point_v<T>) {
		return std::isnan(value) ? ~uint64_t {0} : std::bit_cast<uint64_t>(static_cast<double>(value));
	} else {
		return static_cast<uint64_t>(value);
	}
}

using ArithmeticTypes = std::tuple<int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t, int64_t, uint64_t, float,
                                   double, bool, char, long, unsigned long long>;
constexpr size_t TypeCount = std::tuple_size_v<ArithmeticTypes>;
using Observations = std::array<uint64_t, TypeCount>;

template <typename Body>
void forEachType(Body&& body) {
	[&]<size_t... I>(std::index_sequence<I...>) {
		(body.template operator()<I, std::tuple_element_t<I, ArithmeticTypes>>(), ...);
	}(std::make_index_sequence<TypeCount> {});
}

/// C++ leaves the conversion of a floating point value that the integer type cannot hold undefined.
template <typename To, typename From>
bool conversionIsDefined(From value) {
	if constexpr (std::is_floating_point_v<From> && std::is_integral_v<To> && !std::is_same_v<To, bool>) {
		const double truncated = std::trunc(static_cast<double>(value));
		return truncated >= static_cast<double>(std::numeric_limits<To>::min()) &&
		       truncated < std::ldexp(1.0, std::numeric_limits<To>::digits);
	} else {
		return true;
	}
}

template <typename T>
std::vector<T> boundaryValues() {
	using Limits = std::numeric_limits<T>;
	if constexpr (std::is_same_v<T, bool>) {
		return {false, true};
	} else if constexpr (std::is_integral_v<T>) {
		return {T {0},
		        T {1},
		        static_cast<T>(-1),
		        Limits::min(),
		        Limits::max(),
		        static_cast<T>(Limits::max() - 1),
		        static_cast<T>(0x80),
		        static_cast<T>(0x8000),
		        static_cast<T>(INT64_C(0x80000000)),
		        static_cast<T>(INT64_C(0x100000000)),
		        static_cast<T>(300)};
	} else {
		return {T {0},
		        -T {0},
		        T {0.5},
		        T {-0.5},
		        T {1.5},
		        T {-1.5},
		        T {127.75},
		        T {200},
		        T {-300.5},
		        T {70000},
		        T {-3e9},
		        T {4e9},
		        T {1e15},
		        Limits::max(),
		        Limits::lowest(),
		        Limits::denorm_min(),
		        Limits::min(),
		        Limits::epsilon(),
		        Limits::infinity(),
		        -Limits::infinity(),
		        Limits::quiet_NaN()};
	}
}

/// Passes a value of each type to a parameter of every type with the call that @p Call makes.
template <typename Call>
void checkEveryConversion(NautilusEngine& engine) {
	forEachType([&]<size_t, typename From>() {
		// one argument per parameter type: a conversion that C++ does not define for x gets a 0 instead
		auto passToAll = engine.registerFunction(+[](val<From*> in, val<uint64_t*> out) {
			forEachType([&]<size_t To, typename Parameter>() {
				const val<From> x = in[static_cast<int>(To)];
				out[static_cast<int>(To)] = Call::template to<Parameter>(x);
			});
		});
		for (const From x : boundaryValues<From>()) {
			std::array<From, std::tuple_size_v<Observations>> in {};
			forEachType(
			    [&]<size_t To, typename Parameter>() { in[To] = conversionIsDefined<Parameter>(x) ? x : From {}; });
			Observations out {};
			passToAll(in.data(), out.data());
			forEachType([&]<size_t To, typename Parameter>() {
				if (conversionIsDefined<Parameter>(x)) {
					CAPTURE(typeid(From).name(), typeid(Parameter).name(), x);
					CHECK(out[To] == observed<Parameter>(static_cast<Parameter>(x)));
				}
			});
		}
	});
}

struct Invoke {
	template <typename Parameter, typename From>
	static val<uint64_t> to(const val<From>& x) {
		return invoke(observed<Parameter>, x);
	}
};

} // namespace

TEST_CASE("invoke converts a val of every type to a parameter of every type", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) { checkEveryConversion<Invoke>(engine); });
}

// ---- the ways to spell a call ---------------------------------------------------------------------------------------

namespace {

double half(double x) {
	return x / 2;
}
double halfNoexcept(double x) noexcept {
	return x / 2;
}
int64_t mixed(int8_t a, uint16_t b, double c, bool d) {
	return a * int64_t {1000000} + b * int64_t {10} + static_cast<int64_t>(c * 4) + d;
}

static_assert(std::is_same_v<decltype(invoke(half, std::declval<val<int32_t>&>())), val<double>>);
static_assert(std::is_same_v<decltype(function(half)(3)), val<double>>);
static_assert(std::is_same_v<decltype(function(observed<int8_t>)(3)), val<uint64_t>>);
template <typename Callable, typename... Arguments>
concept callable = requires(Callable f, Arguments... arguments) { f(arguments...); };
static_assert(callable<decltype(function(half)), val<int8_t>>);
static_assert(!callable<decltype(function(half))>);
static_assert(!callable<decltype(function(half)), val<double>, val<double>>);

void everySpelling(val<int32_t> x, val<double*> out) {
	constexpr FunctionAttributes readOnly {ModRefInfo::Ref};
	int slot = 0;
	out[slot++] = invoke(half, x);
	out[slot++] = invoke(halfNoexcept, x);
	out[slot++] = invoke(readOnly, half, x);
	out[slot++] = invoke(readOnly, halfNoexcept, x);
	out[slot++] = invoke<no_throw>(half, x);
	out[slot++] = invoke<pure, no_throw>(half, x);
	out[slot++] = invoke<pure>(halfNoexcept, x);
	out[slot++] = invoke(std::function<double(double)>(half), x);
	out[slot++] = invoke(readOnly, std::function<double(double)>(halfNoexcept), x);
	out[slot++] = invoke<double, double>(half, x);
	out[slot++] = invoke(+[](double d) { return d / 2; }, x);
	auto callable = function(half);
	out[slot++] = callable(x);
	out[slot++] = callable.invoke(3);
	out[slot++] = function(halfNoexcept)(x);
	out[slot++] = function<pure, no_throw>(half)(x);
	out[slot++] = function<pure>(halfNoexcept)(x);
	out[slot++] = make_fn_val(half)(x);
	out[slot++] = invoke(half, invoke(+[](double d) { return static_cast<int32_t>(d); }, x));
}

} // namespace

TEST_CASE("Every way to call a function converts the arguments", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(everySpelling);
		std::array<double, 18> out {};
		f(3, out.data());
		for (size_t i = 0; i < out.size(); ++i) {
			CAPTURE(i);
			CHECK(out[i] == 1.5);
		}
	});
}

TEST_CASE("A std::function without a function pointer cannot be invoked", "[call-argument]") {
	int captured = 1;
	std::function<int(int)> function = [captured](int x) {
		return x + captured;
	};
	CHECK_THROWS_AS(invoke(function, val<int>(1)), std::invalid_argument);
	CHECK_THROWS_AS(invoke(std::function<int(int)>(), val<int>(1)), std::invalid_argument);
}

// ---- literals, elements and constants -------------------------------------------------------------------------------

namespace {

int64_t firstOr(const int32_t* p, int64_t fallback) noexcept {
	return p == nullptr ? fallback : *p;
}
int32_t length(const char* text) {
	return static_cast<int32_t>(std::strlen(text));
}
int32_t call(int32_t (*f)(int8_t), int8_t x) {
	return f(x);
}

const int32_t forty = 40;

void literalArguments(val<int32_t> x, val<int64_t*> out) {
	int slot = 0;
	out[slot++] = invoke(mixed, 1, 2, 3, true);
	out[slot++] = invoke(mixed, 300, -1, 0.25f, 256); // 44, 65535, 0.25, true
	out[slot++] = invoke(mixed, x, 7, x, x);
	out[slot++] = invoke(mixed, 'a', int64_t {1} << 33, -2, '\0');
	out[slot++] = invoke(mixed, static_val<int>(-5), static_val<uint64_t>(65536 + 9), static_val<short>(-3), 0.5);
	out[slot++] = invoke(firstOr, &forty, 7);
	out[slot++] = invoke(firstOr, nullptr, x);
	out[slot++] = invoke(length, "literal");
	out[slot++] = invoke(call, [](int8_t a) { return a * 3; }, 257);
	out[slot++] = invoke(call, +[](int8_t a) { return a * 5; }, x);
	int plain = 77;
	const val<int32_t> constant = 300;
	out[slot++] = invoke(mixed, plain, constant, constant, constant);
	out[slot++] = invoke(mixed, constant, val<int32_t>(-1), val<bool>(true), val<float>(-0.0f));
	out[slot++] = invoke(mixed, x + 1, x * 2, x == 4, !(x == 4));
}

struct Record {
	int32_t i;
	double d;
	bool b;
	int8_t narrow;
	uint16_t* p;
};

} // namespace

TEST_CASE("Literal arguments of a call", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(literalArguments);
		std::array<int64_t, 13> out {};
		f(4, out.data());
		CHECK(out[0] == mixed(1, 2, 3, true));
		CHECK(out[1] == mixed(44, 65535, 0.25, true));
		CHECK(out[2] == mixed(4, 7, 4, true));
		CHECK(out[3] == mixed('a', 0, -2, false));
		CHECK(out[4] == mixed(-5, 9, -3, true));
		CHECK(out[5] == 40);
		CHECK(out[6] == 4);
		CHECK(out[7] == 7);
		CHECK(out[8] == 3);
		CHECK(out[9] == 20);
		CHECK(out[10] == mixed(77, 300, 300, true));
		CHECK(out[11] == mixed(44, 65535, 1, false));
		CHECK(out[12] == mixed(5, 8, 1, false));
	});
}

TEST_CASE("Elements and fields as arguments of a call", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(+[](val<Record*> r, val<int32_t*> ints, val<bool*> bools, val<int64_t*> out) {
			int slot = 0;
			out[slot++] = invoke(mixed, ints[0], ints[1], ints[2], ints[3]);
			out[slot++] = invoke(mixed, bools[0], bools[1], bools[0], ints[1]);
			out[slot++] =
			    invoke(mixed, r.get(&Record::i), r.get(&Record::d), r.get(&Record::narrow), r.get(&Record::d));
			out[slot++] = invoke(mixed, r.get(&Record::b), *ints, 1, r.get(&Record::b));
			// the element is read when the call is made, and stays what it is
			invoke(+[](int32_t* p) { *p = 9; }, ints);
			out[slot++] = invoke(mixed, ints[0], *ints, ints[0], ints[0]);
			invoke(+[](uint16_t* p, float x) { *p = static_cast<uint16_t>(x * 2); }, r.get(&Record::p), ints[0]);
		});
		uint16_t target = 0;
		Record record {-7, 2.75, true, -100, &target};
		std::array<int32_t, 4> ints {300, -1, -2, 256};
		std::array<bool, 2> bools {true, false};
		std::array<int64_t, 5> out {};
		f(&record, ints.data(), bools.data(), out.data());
		CHECK(out[0] == mixed(44, 65535, -2, true));
		CHECK(out[1] == mixed(1, 0, 1, true));
		CHECK(out[2] == mixed(-7, 2, -100, true));
		CHECK(out[3] == mixed(1, 300, 1, true));
		CHECK(out[4] == mixed(9, 9, 9, true));
		CHECK(target == 18);
		CHECK(ints == std::array<int32_t, 4> {9, -1, -2, 256});
	});
}

TEST_CASE("The argument of a converting call stays unchanged", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(+[](val<int32_t> x, val<int32_t> n) {
			val<int64_t> sum = 0;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				sum = sum + invoke(observed<uint8_t>, x);
				if (i % 2 == 0) {
					sum = sum + invoke(half, x);
				} else {
					sum = sum + invoke(observed<int8_t>, sum);
				}
				x = x + 200;
			}
			return sum * 1000 + x;
		});
		for (const int32_t n : {0, 1, 5}) {
			int32_t x = -100;
			int64_t sum = 0;
			for (int32_t i = 0; i < n; ++i) {
				sum += static_cast<uint8_t>(x);
				sum = i % 2 == 0 ? static_cast<int64_t>(static_cast<double>(sum) + half(x))
				                 : sum + static_cast<int8_t>(sum);
				x += 200;
			}
			CAPTURE(n);
			CHECK(f(-100, n) == sum * 1000 + x);
		}
	});
}

// ---- pointers -------------------------------------------------------------------------------------------------------

namespace {

struct Shape {
	int32_t id = 5;
};
struct Square : Shape {
	int32_t side = 6;
};

} // namespace

TEST_CASE("Pointer arguments of a call", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto addresses = engine.registerFunction(+[](val<int32_t*> p, val<void**> out) {
			auto same = +[](const void* q) {
				return const_cast<void*>(q);
			};
			out[0] = invoke(same, p);
			out[1] = invoke(same, p + 1);
			out[2] = invoke(+[](const int32_t* q) { return const_cast<int32_t*>(q) + 2; }, p);
			const val<const int32_t*> readOnly = p;
			out[3] = static_cast<val<void*>>(invoke(+[](const volatile int32_t* q) { return q + 3; }, readOnly));
			out[4] = invoke(same, val<int32_t*>(nullptr));
			out[5] = invoke(+[](void* q) { return q; }, out + 5);
		});
		std::array<int32_t, 4> data {1, 2, 3, 4};
		std::array<void*, 6> out {};
		addresses(data.data(), out.data());
		CHECK(out[0] == &data[0]);
		CHECK(out[1] == &data[1]);
		CHECK(out[2] == &data[2]);
		CHECK(out[3] == &data[3]);
		CHECK(out[4] == nullptr);
		CHECK(out[5] == &out[5]);

		// a base class at the address of the object
		auto base = engine.registerFunction(+[](val<Square*> square) {
			return invoke(
			           +[](const Shape* shape) { return shape == nullptr ? -1 : shape->id; }, square) *
			           10 +
			       invoke(+[](const Square* s) { return s == nullptr ? -1 : s->side; }, square);
		});
		Square square;
		CHECK(base(&square) == 56);
		CHECK(base(nullptr) == -11);
	});
}

// ---- enums ----------------------------------------------------------------------------------------------------------

namespace {

template <typename E>
E echoEnum(E e) {
	return e;
}
template <typename E>
E echoEnumNoexcept(E e) noexcept {
	return e;
}

static_assert(std::is_same_v<decltype(invoke(echoEnum<Level>, std::declval<val<Level>&>())), val<Level>>);
static_assert(std::is_same_v<decltype(invoke(echoEnum<Color>, Red)), val<Color>>);

template <typename E>
void checkEnum(NautilusEngine& engine, const std::vector<E>& values) {
	using Underlying = std::underlying_type_t<E>;
	auto echo = engine.registerFunction(+[](val<E> e, val<uint64_t*> out) {
		constexpr FunctionAttributes readOnly {ModRefInfo::Ref};
		out[0] = static_cast<val<Underlying>>(invoke(echoEnum<E>, e));
		out[1] = static_cast<val<Underlying>>(invoke(echoEnumNoexcept<E>, e));
		out[2] = static_cast<val<Underlying>>(invoke(readOnly, echoEnum<E>, e));
		out[3] = static_cast<val<Underlying>>(function<pure, no_throw>(echoEnum<E>)(e));
		// C++ would need a cast for these two, a val<E> converts to and from the val of its underlying type
		out[4] = invoke(observed<Underlying>, e);
		out[5] = static_cast<val<Underlying>>(invoke(echoEnum<E>, static_cast<val<Underlying>>(e)));
		out[6] = invoke(+[](E a, E b) { return a == b; }, e, invoke(echoEnum<E>, e));
		return invoke(echoEnum<E>, e);
	});
	for (const E e : values) {
		std::array<uint64_t, 7> out {};
		CHECK(echo(e, out.data()) == static_cast<Underlying>(e));
		for (size_t i = 0; i < 6; ++i) {
			CAPTURE(i);
			CHECK(out[i] == static_cast<uint64_t>(static_cast<Underlying>(e)));
		}
		CHECK(out[6] == 1);
	}
}

} // namespace

TEST_CASE("Enum arguments and results of a call", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		checkEnum<Level>(engine, {Level::Low, Level::High, static_cast<Level>(0), static_cast<Level>(255)});
		checkEnum<Offset>(engine, {Offset::Before, Offset::None, Offset::After, static_cast<Offset>(-1)});
		checkEnum<Wide>(engine, {Wide::Lowest, Wide::MinusOne, Wide::Large, static_cast<Wide>(INT64_MAX)});
		checkEnum<Switch>(engine, {Switch::Off, Switch::On});
		checkEnum<Color>(engine, {Red, Blue});

		// enumerators, and an unscoped enum for an arithmetic parameter
		auto f = engine.registerFunction(+[](val<Color> color, val<bool> high, val<double*> out) {
			out[0] = invoke(half, color);
			out[1] = invoke(+[](int32_t x) { return x + 1; }, color);
			out[2] = invoke(+[](int8_t x) { return x; }, color);
			out[3] = invoke(half, Red);
			out[4] = invoke(+[](Level x) { return static_cast<int>(x); }, Level::High);
			val<Level> level = invoke(+[](bool h) { return h ? Level::High : Level::Low; }, high);
			if (level == Level::High) {
				level = Level::Low;
			} else {
				level = invoke(echoEnum<Level>, Level::High);
			}
			return level;
		});
		std::array<double, 5> out {};
		CHECK(static_cast<Level>(f(Blue, true, out.data())) == Level::Low);
		CHECK(static_cast<Level>(f(Blue, false, out.data())) == Level::High);
		CHECK(out == std::array<double, 5> {32767.5, 65536, -1, 1.5, 200});
	});
}

// ---- results --------------------------------------------------------------------------------------------------------

namespace {

/// The element @p index of the table at @p values; the index converts.
template <typename R>
R lookup(const R* values, int8_t index) {
	return values[index];
}
template <typename R>
R lookupNoexcept(const R* values, int8_t index) noexcept {
	return values[index];
}

template <typename R>
void checkResults(NautilusEngine& engine, const std::vector<R>& values) {
	auto f = engine.registerFunction(+[](val<const R*> table, val<int32_t> index, val<R*> out) {
		out[0] = invoke(lookup<R>, table, index);
		out[1] = invoke(lookupNoexcept<R>, table, index);
		const val<R> result = invoke(lookup<R>, table, index);
		return invoke(observed<R>, result); // all bits of a narrow result
	});
	for (size_t i = 0; i < values.size(); ++i) {
		CAPTURE(typeid(R).name(), i);
		std::array<R, 2> out {};
		CHECK(f(values.data(), static_cast<int32_t>(i) - 256, out.data()) == observed<R>(values[i]));
		CHECK(std::memcmp(&out[0], &values[i], sizeof(R)) == 0);
		CHECK(std::memcmp(&out[1], &values[i], sizeof(R)) == 0);
	}
}

} // namespace

TEST_CASE("Results of every type", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		forEachType([&]<size_t, typename R>() {
			if constexpr (std::is_same_v<R, bool>) {
				auto f = engine.registerFunction(+[](val<const bool*> table, val<int32_t> index, val<int32_t*> out) {
					const val<bool> result = invoke(lookup<bool>, table, index);
					*out = result;
					return invoke(+[](bool a, bool b) noexcept { return !a && b; }, result, true);
				});
				const std::array values {true, false};
				int32_t out = -1;
				CHECK(!f(values.data(), 256, &out));
				CHECK(out == 1);
				CHECK(f(values.data(), 1, &out));
				CHECK(out == 0);
			} else {
				checkResults<R>(engine, boundaryValues<R>());
			}
		});
	});
}

// ---- many arguments -------------------------------------------------------------------------------------------------

namespace {

std::string describe(int8_t a, double b, uint8_t c, float d, int16_t e, bool f, uint16_t g, double h, int32_t i,
                     float j, uint32_t k, int64_t l, double m, int8_t n, uint8_t o, bool p, double q, double r, float s,
                     uint16_t t, Offset u, const int32_t* v) {
	std::string text;
	auto add = [&](auto x) {
		text += std::to_string(x) + ' ';
	};
	add(a), add(b), add(c), add(d), add(e), add(f), add(g), add(h), add(i), add(j), add(k), add(l), add(m), add(n);
	add(o), add(p), add(q), add(r), add(s), add(t), add(static_cast<int>(u)), add(*v);
	return text;
}

std::string described; // what the callee of the running test was called with

template <typename... Arguments>
int64_t describeThem(Arguments... arguments) {
	described = describe(arguments...);
	return static_cast<int64_t>(described.size());
}
int64_t (*const describeAll)(int8_t, double, uint8_t, float, int16_t, bool, uint16_t, double, int32_t, float, uint32_t,
                             int64_t, double, int8_t, uint8_t, bool, double, double, float, uint16_t, Offset,
                             const int32_t*) = describeThem;

} // namespace

TEST_CASE("Converted arguments in registers and on the stack", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f =
		    engine.registerFunction(+[](val<int32_t> i, val<double> d, val<uint8_t> n, val<Offset> e, val<int32_t*> p) {
			    return invoke(describeAll, i, i, i, i, i, i, i, n, d, d, n, i, n, d, n, d, 7, i, d, -1, e, p);
		    });
		int32_t pointee = 99;
		for (const auto& [i, d] : {std::pair {-300, 2.5}, {70000, -3.75}, {0, 0.0}}) {
			const uint8_t n = 200;
			described.clear();
			const auto result = f(i, d, n, Offset::After, &pointee);
			const auto expected = describe(
			    static_cast<int8_t>(i), i, static_cast<uint8_t>(i), static_cast<float>(i), static_cast<int16_t>(i),
			    i != 0, static_cast<uint16_t>(i), n, static_cast<int32_t>(d), static_cast<float>(d), n, i, n,
			    static_cast<int8_t>(d), n, d != 0, 7, i, static_cast<float>(d), 65535, Offset::After, &pointee);
			CHECK(described == expected);
			CHECK(result == static_cast<int64_t>(expected.size()));
		}
	});
}

namespace {

/// More arguments than the registers and eight stack slots take: `tbc` calls such a function through dyncall.
template <typename R>
R weigh(bool a, int8_t b, uint8_t c, int16_t d, uint16_t e, int32_t f, uint32_t g, int64_t h, uint64_t i, bool j,
        int8_t k, uint8_t l, int16_t m, uint16_t n, int32_t o, uint32_t p, float q, double r, int64_t* last) {
	const int64_t integers[] = {a, b, c, d, e, f, g, h, static_cast<int64_t>(i), j, k, l, m, n, o, p};
	int64_t sum = static_cast<int64_t>(q * 4) + static_cast<int64_t>(r * 2);
	for (int64_t weight = 1; const auto value : integers) {
		sum += weight++ * value;
	}
	*last = sum;
	if constexpr (std::is_same_v<R, bool>) {
		return sum % 2 != 0;
	} else if constexpr (std::is_pointer_v<R>) {
		return last;
	} else if constexpr (!std::is_void_v<R>) {
		return static_cast<R>(sum);
	}
}

template <typename R>
void checkWeigh(NautilusEngine& engine) {
	auto call = engine.registerFunction(+[](val<int32_t> i, val<double> d, val<int64_t*> last) {
		if constexpr (std::is_void_v<R>) {
			invoke(weigh<R>, i, i, i, i, i, i, i, i, i, i, i, i, i, i, i, i, d, d, last);
		} else {
			return val<R>(invoke(weigh<R>, i, i, i, i, i, i, i, i, i, i, i, i, i, i, i, i, d, d, last));
		}
	});
	for (const auto& [i, d] : {std::pair {-300, 2.5}, {70001, -3.75}, {200, 0.0}, {40000, 1e6}}) {
		int64_t last = 0, expectedLast = 0;
		const auto direct = [&](int64_t* out) {
			return weigh<R>(i != 0, static_cast<int8_t>(i), static_cast<uint8_t>(i), static_cast<int16_t>(i),
			                static_cast<uint16_t>(i), i, static_cast<uint32_t>(i), i, static_cast<uint64_t>(i), i != 0,
			                static_cast<int8_t>(i), static_cast<uint8_t>(i), static_cast<int16_t>(i),
			                static_cast<uint16_t>(i), i, static_cast<uint32_t>(i), static_cast<float>(d), d, out);
		};
		CAPTURE(i, d);
		if constexpr (std::is_void_v<R>) {
			call(i, d, &last);
			direct(&expectedLast);
		} else if constexpr (std::is_pointer_v<R>) {
			CHECK(call(i, d, &last) == &last);
			direct(&expectedLast);
		} else {
			CHECK(call(i, d, &last) == direct(&expectedLast));
		}
		CHECK(last == expectedLast);
	}
}

} // namespace

TEST_CASE("Many arguments on the stack, and a result of every type", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		forEachType([&]<size_t, typename R>() { checkWeigh<R>(engine); });
		checkWeigh<void>(engine);
		checkWeigh<int64_t*>(engine);
	});
}

// ---- callees that throw ---------------------------------------------------------------------------------------------

namespace {

double throwing(double x, int8_t y) {
	if (x > 10) {
		throw std::out_of_range(std::to_string(x) + ' ' + std::to_string(y));
	}
	return x / 4 + y;
}
Level throwingEnum(Offset offset) {
	if (offset == Offset::Before) {
		throw std::runtime_error("before");
	}
	return Level::High;
}

} // namespace

TEST_CASE("A callee that throws gets converted arguments", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(+[](val<int32_t> x, val<int64_t> y) { return invoke(throwing, x, y); });
		CHECK(f(5, 257) == 2.25);
		CHECK_THROWS_WITH(f(11, 257), "11.000000 1");
		CHECK_THROWS_AS(f(INT32_MAX, -1), std::out_of_range);
		CHECK(f(10, -1) == 1.5);

		auto enums = engine.registerFunction(+[](val<Offset> x) { return invoke(throwingEnum, x); });
		CHECK(static_cast<Level>(enums(Offset::None)) == Level::High);
		CHECK_THROWS_WITH(enums(Offset::Before), "before");
		CHECK(static_cast<Level>(enums(Offset::After)) == Level::High);
	});
}

// ---- engine.checkDeclarations ---------------------------------------------------------------------------------------

namespace {

std::vector<compiler::DeclarationViolationKind> violations;

int32_t calls = 0;
int32_t unstable(double) {
	return ++calls;
}

} // namespace

TEST_CASE("Checked declarations convert the arguments", "[call-argument][effects]") {
	const auto previous = compiler::setDeclarationViolationHandler(
	    +[](const compiler::DeclarationViolation& violation) { violations.push_back(violation.kind); });
	testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    auto f = engine.registerFunction(+[](val<int32_t> x, val<Level> level, val<double*> out) {
			    out[0] = invoke<pure, no_throw>(half, x);
			    out[1] = invoke<pure>(halfNoexcept, x);
			    out[2] = invoke<readonly, no_throw>(mixed, x, x, x, x);
			    out[3] = invoke<no_throw>(half, 7);
			    return function<pure, no_throw>(echoEnum<Level>)(level);
		    });
		    violations.clear();
		    std::array<double, 4> out {};
		    CHECK(static_cast<Level>(f(-3, Level::High, out.data())) == Level::High);
		    CHECK(out == std::array<double, 4> {-1.5, -1.5, static_cast<double>(mixed(-3, 65533, -3, true)), 3.5});
		    CHECK(violations.empty());

		    auto broken = engine.registerFunction(+[](val<int32_t> x) { return invoke<pure>(unstable, x); });
		    const auto result = broken(1);
		    CHECK(result == calls - (violations.empty() ? 0 : 1));
	    },
	    true, [](engine::Options& options) { options.setOption("engine.checkDeclarations", true); });
	compiler::setDeclarationViolationHandler(previous);
}

} // namespace nautilus::engine
