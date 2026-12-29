#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// val<R (*)(Args...)>: calls with every argument type, literals and converted arguments, comparisons, casts, pointers
// in memory, and callees that throw. FunctionPtrExecutionTest.cpp has the basic cases.

namespace nautilus::engine {

namespace {

using Unary = int32_t (*)(int32_t);
using Binary = int32_t (*)(int32_t, int32_t);
using UnaryNoexcept = int32_t (*)(int32_t) noexcept;

int32_t twice(int32_t x) {
	return x * 2;
}
int32_t negated(int32_t x) {
	return -x;
}
int32_t plusOne(int32_t x) noexcept {
	return x + 1;
}

enum class Level : uint8_t { Low = 1, High = 200 };

struct Handler {
	int32_t id;
	Unary callback;
	UnaryNoexcept quick;
};

template <typename T>
bool sameBits(T a, T b) {
	return std::memcmp(&a, &b, sizeof(T)) == 0;
}

// ---- result types ---------------------------------------------------------------------------------------------------

static_assert(std::is_same_v<decltype(std::declval<const val<Unary>&>()(10)), val<int32_t>>);
static_assert(std::is_same_v<decltype((*std::declval<val<Unary>&>())(10)), val<int32_t>>);
static_assert(std::is_void_v<decltype(std::declval<val<void (*)(int)>&>()(10))>);
static_assert(std::is_same_v<decltype(std::declval<val<Level (*)()>&>()()), val<Level>>);
static_assert(std::is_same_v<decltype(nullptr != std::declval<val<Unary>&>()), val<bool>>);
static_assert(std::is_same_v<decltype(twice == std::declval<val<Unary>&>()), val<bool>>);

// what C++ rejects: a wrong number of arguments, pointers of another type, a call without exception handling through a
// pointer that does not promise it, and, on purpose, the implicit test for null
static_assert(!std::is_invocable_v<val<Unary>&, val<int32_t>, val<int32_t>>);
static_assert(!std::is_invocable_v<val<Unary>&>);
static_assert(!std::is_convertible_v<val<Unary>, val<Binary>>);
static_assert(std::is_convertible_v<val<UnaryNoexcept>, val<Unary>>);
static_assert(!std::is_convertible_v<val<Unary>, val<UnaryNoexcept>>);
static_assert(!std::is_constructible_v<bool, val<Unary>>);
template <typename L, typename R>
concept equalityComparable = requires(L l, R r) { l == r; };
static_assert(equalityComparable<val<Unary>, val<UnaryNoexcept>>);
static_assert(!equalityComparable<val<Unary>, val<Binary>>);

// ---- one argument of every type -------------------------------------------------------------------------------------

template <typename T>
T echo(T x) {
	return x;
}

/// Sees all 64 bits a narrow argument arrives with.
template <typename T>
int64_t widened(T x) {
	return static_cast<int64_t>(x);
}

template <typename T>
void checkEcho(testing::Stage& stage, const std::vector<T>& inputs) {
	auto f = stage.registerFunction(+[](val<T (*)(T)> callee, val<T*> in, val<T*> out) { *out = callee(val<T>(*in)); });
	for (T input : inputs) {
		T memory = input;
		T result {};
		f(echo<T>, &memory, &result);
		CAPTURE(sizeof(T), input);
		CHECK(sameBits(result, input));
	}
}

template <typename T>
void checkInteger(testing::Stage& stage) {
	const std::vector<T> inputs {T {0}, T {1}, static_cast<T>(-1), std::numeric_limits<T>::min(),
	                             std::numeric_limits<T>::max()};
	checkEcho<T>(stage, inputs);
	auto f = stage.registerFunction(+[](val<int64_t (*)(T)> callee, val<T> x) { return callee(x); });
	for (T input : inputs) {
		CAPTURE(sizeof(T), input);
		CHECK(f(widened<T>, input) == static_cast<int64_t>(input));
	}
}

template <typename T>
void checkFloat(testing::Stage& stage) {
	using Limits = std::numeric_limits<T>;
	checkEcho<T>(stage, {T {0}, -T {0}, T {1.5}, Limits::lowest(), Limits::max(), Limits::denorm_min(),
	                     Limits::infinity(), -Limits::infinity(), Limits::quiet_NaN()});
}

} // namespace

TEST_CASE("Calls through a function pointer: argument and result types", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		checkInteger<int8_t>(stage);
		checkInteger<uint8_t>(stage);
		checkInteger<int16_t>(stage);
		checkInteger<uint16_t>(stage);
		checkInteger<int32_t>(stage);
		checkInteger<uint32_t>(stage);
		checkInteger<int64_t>(stage);
		checkInteger<uint64_t>(stage);
		checkFloat<float>(stage);
		checkFloat<double>(stage);

		auto boolean = stage.registerFunction(
		    +[](val<bool (*)(bool)> f, val<bool> x) { return static_cast<val<int32_t>>(f(x)) * 10 + f(!x); });
		CHECK(boolean(echo<bool>, true) == 10);
		CHECK(boolean(echo<bool>, false) == 1);

		std::array<int32_t, 2> data {3, 4};
		auto pointer =
		    stage.registerFunction(+[](val<int32_t* (*) (int32_t*)> f, val<int32_t*> p) { return f(p + 1); });
		CHECK(pointer(echo<int32_t*>, data.data()) == &data[1]);

		auto level = stage.registerFunction(+[](val<Level (*)(Level)> f, val<Level> x) { return f(x) == x; });
		CHECK(level(echo<Level>, Level::Low));
		CHECK(level(echo<Level>, Level::High));
	});
}

// ---- literals and converted arguments -------------------------------------------------------------------------------

namespace {

double halved(double x) {
	return x / 2;
}
const char* skipped(const char* text, int8_t n) {
	return text + n;
}
int64_t firstOr(const int32_t* p, int64_t fallback) {
	return p == nullptr ? fallback : *p;
}
bool isNull(const void* p) {
	return p == nullptr;
}

/// Calls each callee with literals and with values that C++ converts to the parameter.
template <template <typename> typename Value, typename Out>
void convertingCalls(Value<Unary> f, Value<double (*)(double)> d, Value<int64_t (*)(int8_t)> narrow,
                     Value<int64_t (*)(uint16_t)> narrowUnsigned, Value<bool (*)(bool)> b, Value<int32_t> i,
                     Value<int64_t> l, Value<double> x, Value<bool> flag, Out out) {
	int slot = 0;
	out[slot++] = f(10);
	out[slot++] = f(-7);
	out[slot++] = f(int8_t {-3});
	out[slot++] = f(uint16_t {65535});
	out[slot++] = f(true);
	out[slot++] = f(i);
	out[slot++] = f(l); // the low 32 bits
	out[slot++] = f(x);
	out[slot++] = f(flag);
	out[slot++] = f(flag == false);
	out[slot++] = f(i + 1);
	out[slot++] = d(1);
	out[slot++] = d(1.5f);
	out[slot++] = d(i);
	out[slot++] = d(l);
	out[slot++] = d(x);
	out[slot++] = d(flag);
	out[slot++] = narrow(i); // the low 8 bits, sign-extended
	out[slot++] = narrow(l);
	out[slot++] = narrow(-128);
	out[slot++] = narrowUnsigned(i);
	out[slot++] = narrowUnsigned(-1);
	out[slot++] = b(i); // not zero
	out[slot++] = b(256);
	out[slot++] = b(x);
	out[slot++] = b(true);
}

template <typename T>
using Plain = T;

} // namespace

// Calls through a function pointer: literal and converted arguments.
PROGRAM_TEST("function-ptr-tests/convertingCalls", convertingCalls<val, val<double*>>) {
	for (int32_t i : {0, 1, -1, 200, 256, 70000}) {
		for (double x : {0.0, -0.5, 100.75}) {
			const int64_t l = (int64_t {i} << 32) + i;
			std::array<double, 26> got {};
			std::array<double, 26> want {};
			f(twice, halved, widened<int8_t>, widened<uint16_t>, echo<bool>, i, l, x, i > 0, got.data());
			convertingCalls<Plain, double*>(twice, halved, widened<int8_t>, widened<uint16_t>, echo<bool>, i, l, x,
			                                i > 0, want.data());
			for (size_t slot = 0; slot < want.size(); ++slot) {
				CAPTURE(i, x, slot);
				CHECK(got[slot] == want[slot]);
			}
		}
	}
}

TEST_CASE("Calls through a function pointer: pointers, elements and static values", "[function-ptr]") {
	std::array<int32_t, 3> data {5, 6, 7};
	testing::forEachStage([&](testing::Stage& stage) {
		auto pointers =
		    stage.registerFunction(+[](val<int64_t (*)(const int32_t*, int64_t)> f, val<int32_t*> p, val<int32_t> i) {
			    // a val<T*> for a const T*, nullptr, and an int for an int64_t
			    return f(p, i) * 100 + f(nullptr, i) * 10 + f(p + 1, 0);
		    });
		CHECK(pointers(firstOr, data.data(), -2) == 500 - 20 + 6);

		auto erased = stage.registerFunction(+[](val<bool (*)(const void*)> f, val<int32_t*> p) {
			return static_cast<val<int32_t>>(f(p)) * 10 + f(nullptr);
		});
		CHECK(erased(isNull, data.data()) == 1);
		CHECK(erased(isNull, nullptr) == 11);

		static const char text[] = "nautilus";
		auto literalPointer = stage.registerFunction(
		    +[](val<const char* (*) (const char*, int8_t)> f) { return f(static_cast<const char*>(text), 3); });
		CHECK(literalPointer(skipped) == text + 3);

		auto elements =
		    stage.registerFunction(+[](val<Unary> f, val<double (*)(double)> d, val<int32_t*> p, val<int64_t> i) {
			    val<double> sum = d(p[i]); // an element that is converted
			    for (static_val<int> k = 0; k < 3; ++k) {
				    sum += f(p[k]) + f(k);
			    }
			    return sum;
		    });
		CHECK(elements(twice, halved, data.data(), 1) == 3 + 2 * (5 + 6 + 7) + 2 * (0 + 1 + 2));
	});
}

// ---- many arguments -------------------------------------------------------------------------------------------------

namespace {

int64_t tenIntegers(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h, int64_t i,
                    int64_t j) {
	return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
double tenDoubles(double a, double b, double c, double d, double e, double f, double g, double h, double i, double j) {
	return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
double mixed(int8_t a, double b, uint8_t c, float d, int16_t e, double f, uint16_t g, float h, int32_t i, double j,
             uint32_t k, float l, int64_t m, double n, bool o, double p, int8_t q, double r, uint8_t s, float t) {
	return a + 2.0 * b + 3.0 * c + 4.0 * d + 5.0 * e + 6.0 * f + 7.0 * g + 8.0 * h + 9.0 * i + 10.0 * j + 11.0 * k +
	       12.0 * l + 13.0 * static_cast<double>(m) + 14.0 * n + 15.0 * o + 16.0 * p + 17.0 * q + 18.0 * r + 19.0 * s +
	       20.0 * t;
}

} // namespace

TEST_CASE("Calls through a function pointer: many arguments", "[function-ptr]") {
	testing::forEachStage(
	    [](testing::Stage& stage) {
		    auto integers = stage.registerFunction(+[](val<decltype(&tenIntegers)> f, val<int64_t> x, val<int32_t> y) {
			    return f(x, 1, y, x + 1, -5, x, 7, y, x, y + 10);
		    });
		    const int64_t big = int64_t {1} << 40;
		    CHECK(integers(tenIntegers, big, -3) == tenIntegers(big, 1, -3, big + 1, -5, big, 7, -3, big, 7));

		    auto doubles = stage.registerFunction(+[](val<decltype(&tenDoubles)> f, val<double> x, val<int32_t> y) {
			    return f(x, 1, y, x + 1, -5.5, x, 7, y, x, y + 10);
		    });
		    CHECK(doubles(tenDoubles, 0.25, -3) == tenDoubles(0.25, 1, -3, 1.25, -5.5, 0.25, 7, -3, 0.25, 7));

		    auto all = stage.registerFunction(+[](val<decltype(&mixed)> f, val<int8_t> a, val<double> b, val<uint8_t> c,
		                                          val<float> d, val<uint32_t> e, val<bool> flag) {
			    return f(a, b, c, d, a, b, c, d, a, b, e, d, a, b, flag, 2, a, b, c, 1.5f);
		    });
		    CHECK(all(mixed, int8_t {-128}, 0.5, uint8_t {255}, 0.25f, UINT32_MAX, true) ==
		          mixed(-128, 0.5, 255, 0.25f, -128, 0.5, 255, 0.25f, -128, 0.5, UINT32_MAX, 0.25f, -128, 0.5, true, 2,
		                -128, 0.5, 255, 1.5f));
	    },
	    {.evaluator = false}); // which passes at most eight floats
}

TEST_CASE("Calls through a function pointer: void, no arguments, callbacks", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto store = stage.registerFunction(+[](val<void (*)(int32_t*, int32_t)> f, val<int32_t*> p, val<int32_t> n) {
			f(p, 1);
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				(*f)(p, i);
			}
		});
		int32_t sum = 0;
		store(+[](int32_t* p, int32_t x) { *p += x; }, &sum, 4);
		CHECK(sum == 7);

		static int32_t calls = 0;
		calls = 0;
		auto none = stage.registerFunction(+[](val<void (*)()> f, val<int32_t (*)()> g) {
			f();
			f();
			val<int32_t> first = g();
			return first * 10 + g();
		});
		CHECK(none(+[] { ++calls; }, +[] { return calls++; }) == 23);

		// a callback as an argument, as a literal, and as a result
		auto callback = stage.registerFunction(
		    +[](val<int32_t (*)(Unary, int32_t)> apply, val<Unary> f, val<Unary (*)(bool)> choose, val<int32_t> x) {
			    return apply(f, x) * 100 + apply(twice, 4) * 10 + choose(x > 0)(1);
		    });
		const auto apply = +[](Unary f, int32_t x) {
			return f(x);
		};
		const auto choose = +[](bool positive) -> Unary {
			return positive ? twice : negated;
		};
		CHECK(callback(apply, negated, choose, 3) == -300 + 80 + 2);
		CHECK(callback(apply, twice, choose, -3) == -600 + 80 - 1);
	});
}

// ---- the pointer as a value -----------------------------------------------------------------------------------------

TEST_CASE("Function pointers are copied, assigned and swapped", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto swapped = stage.registerFunction(+[](val<Unary> f, val<Unary> g, val<int32_t> x) {
			std::swap(f, g);
			return f(x) * 100 + g(x);
		});
		CHECK(swapped(twice, negated, 3) == -300 + 6);

		auto assigned = stage.registerFunction(+[](val<Unary> f, val<Unary> g, val<int32_t> x) {
			const val<Unary> original = f;
			val<Unary> moved = std::move(f);
			f = g; // neither copy follows
			val<int32_t> result = original(x) * 1000 + moved(x) * 100 + f(x) * 10;
			(moved = g) = plusOne;
			f = +[](int32_t v) {
				return v + 5;
			};
			return result + moved(x) + (*f)(x) + (**g)(0);
		});
		CHECK(assigned(twice, negated, 3) == 6000 + 600 - 30 + 4 + 8);

		// loop-carried: the two pointers change places in every iteration
		auto alternating = stage.registerFunction(+[](val<Unary> f, val<Unary> g, val<int32_t> n) {
			val<int32_t> x = 1;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				x = f(x);
				val<Unary> next = g;
				g = f;
				f = next;
			}
			return x;
		});
		CHECK(alternating(twice, plusOne, 0) == 1);
		CHECK(alternating(twice, plusOne, 1) == 2);
		CHECK(alternating(twice, plusOne, 5) == 14); // 2 3 6 7 14

		auto lambda = stage.registerFunction(+[](val<int32_t> x) {
			val<Unary> f = [](int32_t v) {
				return v * v;
			};
			val<Unary> g([](int32_t v) noexcept { return v - 1; });
			return f(x) * 10 + g(x);
		});
		CHECK(lambda(-3) == 90 - 4);

		auto results = stage.registerFunction(+[](val<bool> first, val<Unary> f) {
			val<Unary> result = nullptr;
			if (first) {
				result = f;
			}
			return result;
		});
		CHECK(results(true, twice) == twice);
		CHECK(results(false, twice) == nullptr);
	});
}

TEST_CASE("Function pointers chosen by select and by branches", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto selected = stage.registerFunction(+[](val<bool> c, val<Unary> f, val<Unary> g, val<int32_t> x) {
			val<int32_t> result = select(c, f, g)(x);
			result = result * 10 + select(c, f, plusOne)(x);
			result = result * 10 + select(c, twice, g)(x);
			return result * 10 + (select(c, f, nullptr) == nullptr);
		});
		CHECK(selected(true, twice, negated, 3) == 6660);
		CHECK(selected(false, twice, negated, 3) == ((-3 * 10 + 4) * 10 - 3) * 10 + 1);

		auto dispatched = stage.registerFunction(+[](val<int32_t> kind, val<int32_t> x) {
			val<Unary> f = nullptr;
			if (kind == 0) {
				f = twice;
			} else if (kind == 1) {
				f = negated;
			}
			val<int32_t> result = -1000;
			if (f != nullptr) {
				result = f(x);
			}
			return result;
		});
		CHECK(dispatched(0, 21) == 42);
		CHECK(dispatched(1, 21) == -21);
		CHECK(dispatched(2, 21) == -1000);
	});
}

TEST_CASE("Function pointers compare", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto compare = stage.registerFunction(+[](val<Unary> f, val<Unary> g, val<bool*> out) {
			const val<Unary> cf = f;
			const val<Unary> cg = g;
			int slot = 0;
			out[slot++] = f == g;
			out[slot++] = cf == cg;
			out[slot++] = !(f != g);
			out[slot++] = !(cf != g);
			out[slot++] = (f <= g) & (f >= g);
			out[slot++] = !((cf < cg) | (cf > cg));
			out[slot++] = f == nullptr;
			out[slot++] = nullptr == cf;
			out[slot++] = !(cf != nullptr);
			out[slot++] = !(nullptr != f);
			out[slot++] = f == twice;
			out[slot++] = twice == f;
			out[slot++] = &twice == cf;
			out[slot++] = !(cf != twice);
			out[slot++] = !(&twice != f);
			out[slot++] = !(twice != cf);
		});
		const std::array<Unary, 3> functions {twice, negated, nullptr};
		for (Unary f : functions) {
			for (Unary g : functions) {
				std::array<bool, 16> out {};
				compare(f, g, out.data());
				for (size_t slot = 0; slot < out.size(); ++slot) {
					CAPTURE(f == twice, f == nullptr, g == twice, g == nullptr, slot);
					CHECK(out[slot] == (slot < 6 ? f == g : slot < 10 ? f == nullptr : f == twice));
				}
			}
		}

		// the order is the one of the addresses
		auto less = stage.registerFunction(+[](val<Unary> f, val<Unary> g) { return f < g; });
		CHECK(less(nullptr, twice));
		CHECK_FALSE(less(twice, nullptr));
		CHECK(less(twice, negated) == std::less<> {}(twice, negated));
		CHECK(less(negated, twice) == std::less<> {}(negated, twice));
	});
}

TEST_CASE("Function pointer casts", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto erased = stage.registerFunction(+[](val<Unary> f, val<int32_t> x) {
			val<void*> opaque = f;
			val<Unary> again = static_cast<val<Unary>>(opaque);
			f = nullptr; // the casts are values of their own
			return again(x) * 10 + (opaque != nullptr);
		});
		CHECK(erased(twice, 4) == 81);

		auto toVoid = stage.registerFunction(+[](val<Unary> f) { return static_cast<val<void*>>(f); });
		CHECK(toVoid(twice) == reinterpret_cast<void*>(twice));
		CHECK(toVoid(nullptr) == nullptr);

		auto toInteger = stage.registerFunction(+[](val<Unary> f) { return static_cast<val<uintptr_t>>(f); });
		CHECK(toInteger(twice) == reinterpret_cast<uintptr_t>(twice));
		auto fromInteger = stage.registerFunction(
		    +[](val<uintptr_t> address, val<int32_t> x) { return static_cast<val<Unary>>(address)(x); });
		CHECK(fromInteger(reinterpret_cast<uintptr_t>(negated), 4) == -4);

		// there and back through another function pointer type
		auto other = stage.registerFunction(+[](val<Unary> f, val<int32_t> x) {
			auto disguised = static_cast<val<void (*)()>>(f);
			return static_cast<val<Unary>>(disguised)(x);
		});
		CHECK(other(twice, 4) == 8);
	});
}

// ---- pointers in memory ---------------------------------------------------------------------------------------------

namespace {

/// `table[i]` for a val<Unary*>, once val<T*> has the operator for elements that are function pointers.
template <typename Table>
val<int32_t> callThroughSubscript(Table table, val<int64_t> i, val<int32_t> x) {
	if constexpr (requires { table[i](x); }) {
		table[0] = table[i];
		return (*table)(x) + select(table[i] == table[0], 1000, 0) + select(nullptr == table[2], 100, 0);
	} else {
		auto slots = static_cast<val<void**>>(table);
		slots[0] = slots[i];
		val<void*> first = *slots;
		return static_cast<val<Unary>>(first)(x) + 1000 + select(val<void*>(slots[2]) == nullptr, 100, 0);
	}
}

} // namespace

TEST_CASE("Function pointers in memory", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		// an array of function pointers, walked as an array of addresses
		auto table = stage.registerFunction(+[](val<Unary*> functions, val<int64_t> n, val<int32_t> x) {
			val<void**> slots = static_cast<val<void**>>(functions);
			for (val<int64_t> i = 0; i < n; i = i + 1) {
				val<void*> address = slots[i];
				x = static_cast<val<Unary>>(address)(x);
			}
			return x;
		});
		std::array<Unary, 3> functions {twice, plusOne, negated};
		CHECK(table(functions.data(), 0, 5) == 5);
		CHECK(table(functions.data(), 3, 5) == -11);

		auto subscript = stage.registerFunction(callThroughSubscript<val<Unary*>>);
		functions = {twice, plusOne, nullptr};
		CHECK(subscript(functions.data(), 1, 5) == 6 + 1000 + 100);
		CHECK(functions[0] == plusOne);

		auto fields = stage.registerFunction(+[](val<Handler*> h, val<int32_t> x) {
			val<Unary> f = h.get(&Handler::callback);
			val<int32_t> result = f(x) * 100;
			result += h.get(&Handler::callback)(1) * 10; // a load and a call
			result += (*h.get(&Handler::quick))(x);
			return result;
		});
		Handler handler {1, twice, plusOne};
		CHECK(fields(&handler, 3) == 600 + 20 + 4);

		auto exchange = stage.registerFunction(+[](val<Handler*> a, val<Handler*> b, val<Unary> f) {
			val<Unary> old = a.get(&Handler::callback);
			a.get(&Handler::callback) = b.get(&Handler::callback); // copies the pointer, not the reference
			Unary native = negated;
			b.get(&Handler::callback) = native; // an lvalue is not taken for the element
			b.get(&Handler::callback) = f;
			b.set(&Handler::id, 7);
			return old;
		});
		Handler other {2, negated, plusOne};
		CHECK(exchange(&handler, &other, plusOne) == twice);
		CHECK(handler.callback == negated);
		CHECK(other.callback == plusOne);
		CHECK(other.id == 7);

		auto set = stage.registerFunction(+[](val<Handler*> h, val<Unary> f) {
			h.set(&Handler::callback, f);
			h.set(&Handler::quick, plusOne);
		});
		handler = {};
		set(&handler, twice);
		CHECK(handler.callback == twice);
		CHECK(handler.quick == plusOne);

		auto literals = stage.registerFunction(+[](val<Handler*> h, val<Handler*> cleared) {
			h.get(&Handler::callback) = negated;
			cleared.get(&Handler::callback) = nullptr;
		});
		literals(&handler, &other);
		CHECK(handler.callback == negated);
		CHECK(other.callback == nullptr);

		auto compare = stage.registerFunction(+[](val<Handler*> a, val<Handler*> b, val<Unary> f, val<bool*> out) {
			int slot = 0;
			out[slot++] = a.get(&Handler::callback) == nullptr;
			out[slot++] = nullptr == a.get(&Handler::callback);
			out[slot++] = a.get(&Handler::callback) == b.get(&Handler::callback);
			out[slot++] = a.get(&Handler::callback) != b.get(&Handler::callback);
			out[slot++] = a.get(&Handler::callback) == f;
			out[slot++] = f != a.get(&Handler::callback);
			out[slot++] = negated == a.get(&Handler::callback);
		});
		std::array<bool, 7> out {};
		compare(&handler, &other, twice, out.data());
		CHECK(out == std::array {false, false, false, true, false, true, true});
		compare(&other, &other, nullptr, out.data());
		CHECK(out == std::array {true, true, true, false, true, false, false});
	});
}

// ---- callees that throw ---------------------------------------------------------------------------------------------

namespace {

int32_t throwsAboveTen(int32_t x) {
	if (x > 10) {
		throw std::out_of_range("above ten: " + std::to_string(x));
	}
	return x;
}

int32_t destroyed = 0;

struct Guard {
	int32_t value = 1;
	~Guard() {
		++destroyed;
	}
};

} // namespace

TEST_CASE("A callee that throws through a function pointer", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto call = stage.registerFunction(+[](val<Unary> f, val<int32_t> x) { return f(x) + f(1); });
		CHECK(call(throwsAboveTen, 3) == 4);
		CHECK_THROWS_WITH(call(throwsAboveTen, 11), "above ten: 11");
		CHECK_THROWS_AS(call(throwsAboveTen, 12), std::out_of_range);
		CHECK(call(throwsAboveTen, 10) == 11); // still works
		CHECK(call(twice, 11) == 24);

		// nothing after the throwing call runs
		auto store = stage.registerFunction(+[](val<void (*)(int32_t)> f, val<int32_t> n, val<int32_t*> out) {
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				f(i);
				*out = i;
			}
		});
		const auto throwing = +[](int32_t x) {
			if (x == 3) {
				throw std::runtime_error("three");
			}
		};
		int32_t last = -1;
		store(throwing, 3, &last);
		CHECK(last == 2);
		last = -1;
		CHECK_THROWS_WITH(store(throwing, 9, &last), "three");
		CHECK(last == 2);

		// live values are destroyed
		auto guarded = stage.registerFunction(+[](val<Unary> f, val<int32_t> x) {
			val<Guard> guard;
			return f(x) + val<int32_t>(guard.get(&Guard::value));
		});
		destroyed = 0;
		CHECK(guarded(throwsAboveTen, 5) == 6);
		CHECK(destroyed == 1);
		CHECK_THROWS_AS(guarded(throwsAboveTen, 50), std::out_of_range);
		CHECK(destroyed == 2);
	});
}

TEST_CASE("Pointers to noexcept functions", "[function-ptr]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto call = stage.registerFunction(+[](val<UnaryNoexcept> f, val<int32_t> x) {
			val<Unary> general = f; // as in C++, the promise can be dropped
			return f(x) * 100 + general(1) * 10 + (general == f);
		});
		CHECK(call(plusOne, 3) == 400 + 20 + 1);

		auto chosen = stage.registerFunction(+[](val<UnaryNoexcept> f, val<bool> same, val<int32_t> x) {
			val<Unary> g = select(same, plusOne, twice);
			val<int32_t> result = 0;
			if (f != nullptr) {
				result = f(x);
			}
			return result * 10 + (f == g) + (nullptr == f) * 2;
		});
		CHECK(chosen(plusOne, true, 3) == 41);
		CHECK(chosen(plusOne, false, 3) == 40);
		CHECK(chosen(nullptr, false, 3) == 2);
	});
}

} // namespace nautilus::engine
