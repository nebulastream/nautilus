// The operators of val<T> have the types and the values of the C++ operators, for two operands of different types that
// are both known only at runtime (LiteralOperandExecutionTest covers an operand that is a constant, ShiftExecutionTest
// the shifts). Every kernel body is instantiated with vals and with the plain C++ types, which gives the expected
// values.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

// The reference expressions compare and combine mixed signedness on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wimplicit-int-float-conversion"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif

namespace nautilus::engine {

namespace {

// ---- types ----------------------------------------------------------------------------------------------------------

#define SAME_TYPE(OP)                                                                                                  \
	std::is_same_v<decltype(std::declval<val<L>>() OP std::declval<val<R>>()),                                         \
	               val<decltype(std::declval<L>() OP std::declval<R>())>>

template <typename L, typename R>
constexpr bool typesMatch() {
	bool same = SAME_TYPE(+) && SAME_TYPE(-) && SAME_TYPE(*) && SAME_TYPE(/) && SAME_TYPE(==) && SAME_TYPE(!=) &&
	            SAME_TYPE(<) && SAME_TYPE(<=) && SAME_TYPE(>) && SAME_TYPE(>=);
	if constexpr (std::is_integral_v<L> && std::is_integral_v<R>) {
		same = same && SAME_TYPE(%);
		// `&`, `|` and `^` of two operands of one narrow type keep that type, where C++ promotes to int
		if constexpr (!std::is_same_v<L, R> || sizeof(L) >= sizeof(int)) {
			same = same && SAME_TYPE(&) && SAME_TYPE(|) && SAME_TYPE(^);
		}
	}
	return same;
}
template <typename L, typename... Rs>
constexpr bool typesMatchForAll() {
	return (typesMatch<L, Rs>() && ...);
}
template <typename... Ts>
constexpr bool allTypesMatch() {
	return (typesMatchForAll<Ts, Ts...>() && ...);
}
static_assert(
    allTypesMatch<int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t, int64_t, uint64_t, float, double>());

// ---- values ---------------------------------------------------------------------------------------------------------

template <typename T>
struct Raw {
	using type = T;
};
template <typename T>
struct Raw<val<T>> {
	using type = T;
};
template <typename T>
using raw_t = typename Raw<std::remove_cvref_t<T>>::type;

template <typename To, typename T>
val<To> convert(const val<T>& value) {
	return static_cast<val<To>>(value);
}
template <typename To, typename T>
    requires(std::is_arithmetic_v<T>)
To convert(T value) {
	return static_cast<To>(value);
}

// Signed addition, subtraction and multiplication wrap in traced code, and are undefined in C++ where they overflow.
#define WRAPPING(NAME, OP)                                                                                             \
	template <typename A, typename B>                                                                                  \
	auto NAME(const A& a, const B& b) {                                                                                \
		using C = decltype(std::declval<raw_t<A>>() OP std::declval<raw_t<B>>());                                      \
		if constexpr (std::is_arithmetic_v<A> && std::is_integral_v<C>) {                                              \
			using U = std::make_unsigned_t<C>;                                                                         \
			return static_cast<C>(static_cast<U>(a) OP static_cast<U>(b));                                             \
		} else {                                                                                                       \
			return a OP b;                                                                                             \
		}                                                                                                              \
	}                                                                                                                  \
	template <typename A, typename B>                                                                                  \
	A NAME##Assign(A a, const B& b) {                                                                                  \
		if constexpr (std::is_arithmetic_v<A>) {                                                                       \
			return static_cast<A>(NAME(a, b));                                                                         \
		} else {                                                                                                       \
			a OP## = b;                                                                                                \
			return a;                                                                                                  \
		}                                                                                                              \
	}
WRAPPING(add, +)
WRAPPING(sub, -)
WRAPPING(mul, *)

constexpr size_t maxResults = 32;

// Integers and floating-point values go to arrays of their own, so that every value of both is stored exactly.
struct Results {
	std::array<int64_t, maxResults> integers {};
	std::array<double, maxResults> floats {};
};

template <typename Integers, typename Floats>
struct Sink {
	Integers integers;
	Floats floats;
	int next = 0;

	template <typename T>
	void operator()(const T& value) {
		if constexpr (std::is_floating_point_v<raw_t<T>>) {
			floats[next++] = convert<double>(value);
		} else {
			integers[next++] = convert<int64_t>(value);
		}
	}
};

template <typename A, typename B, typename Integers, typename Floats>
void arithmeticBody(A a, B b, Integers integers, Floats floats) {
	using L = raw_t<A>;
	using R = raw_t<B>;
	Sink<Integers, Floats> sink {integers, floats};
	sink(add(a, b));
	sink(sub(a, b));
	sink(mul(a, b));
	sink(a == b);
	sink(a != b);
	sink(a < b);
	sink(a <= b);
	sink(a > b);
	sink(a >= b);
	// the result feeds an operator of another type
	sink(add(mul(a, b), a) < b);
	if constexpr (std::is_integral_v<L> && std::is_integral_v<R>) {
		sink(a & b);
		sink(a | b);
		sink(a ^ b);
		A x = a;
		x &= b;
		sink(x);
		x = a;
		x |= b;
		sink(x);
		x = a;
		x ^= b;
		sink(x);
	}
	// a floating-point value that does not fit the integer it is converted to is undefined in C++
	if constexpr (std::is_floating_point_v<L> || std::is_integral_v<R>) {
		sink(addAssign(a, b));
		sink(subAssign(a, b));
		sink(mulAssign(a, b));
	}
	if constexpr (std::is_integral_v<L> || std::is_floating_point_v<R>) {
		sink(convert<R>(a));
	}
}

template <typename A, typename B, typename Integers, typename Floats>
void divisionBody(A a, B b, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	sink(a / b);
	A x = a;
	x /= b;
	sink(x);
	if constexpr (std::is_integral_v<raw_t<A>> && std::is_integral_v<raw_t<B>>) {
		sink(a % b);
		x = a;
		x %= b;
		sink(x);
	}
}

template <typename T>
std::vector<T> operandValues() {
	if constexpr (std::is_floating_point_v<T>) {
		return {T(0),
		        T(-0.0),
		        T(1.5),
		        T(-1),
		        T(200),
		        T(16777217),
		        std::numeric_limits<T>::infinity(),
		        std::numeric_limits<T>::quiet_NaN()};
	} else {
		return {T(0),
		        T(1),
		        T(3),
		        T(-1),
		        T(100),
		        T(-100),
		        std::numeric_limits<T>::min(),
		        std::numeric_limits<T>::max(),
		        static_cast<T>(std::numeric_limits<T>::max() / 2 + 1)};
	}
}

template <typename L, typename R>
bool divisionIsDefined(L a, R b) {
	using C = decltype(a / b);
	if constexpr (std::is_integral_v<C>) {
		const bool overflows = std::is_signed_v<C> && static_cast<C>(b) == static_cast<C>(-1) &&
		                       static_cast<C>(a) == std::numeric_limits<C>::min();
		return static_cast<C>(b) != 0 && !overflows;
	} else if constexpr (std::is_integral_v<L>) {
		// `x /= b` converts the quotient back to the integer
		const auto quotient = static_cast<double>(a / b);
		return std::isfinite(quotient) && quotient > static_cast<double>(std::numeric_limits<L>::min()) &&
		       quotient < static_cast<double>(std::numeric_limits<L>::max());
	} else {
		return true;
	}
}

// The first slot that differs, or -1. The sign of a zero counts, the payload of a NaN does not.
int firstDifference(const Results& got, const Results& expected) {
	for (size_t i = 0; i < maxResults; ++i) {
		const double g = got.floats[i], e = expected.floats[i];
		const bool sameFloat =
		    std::bit_cast<uint64_t>(g) == std::bit_cast<uint64_t>(e) || (std::isnan(g) && std::isnan(e));
		if (got.integers[i] != expected.integers[i] || !sameFloat) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

template <typename L, typename R>
void checkPair(NautilusEngine& engine) {
	auto arithmetic = engine.registerFunction(&arithmeticBody<val<L>, val<R>, val<int64_t*>, val<double*>>);
	auto division = engine.registerFunction(&divisionBody<val<L>, val<R>, val<int64_t*>, val<double*>>);
	for (const L a : operandValues<L>()) {
		for (const R b : operandValues<R>()) {
			INFO("a = " << +a << " (" << typeid(L).name() << "), b = " << +b << " (" << typeid(R).name() << ")");
			Results got, expected;
			arithmetic(a, b, got.integers.data(), got.floats.data());
			arithmeticBody<L, R, int64_t*, double*>(a, b, expected.integers.data(), expected.floats.data());
			REQUIRE(firstDifference(got, expected) == -1);
			if (divisionIsDefined(a, b)) {
				Results gotQuotient, expectedQuotient;
				division(a, b, gotQuotient.integers.data(), gotQuotient.floats.data());
				divisionBody<L, R, int64_t*, double*>(a, b, expectedQuotient.integers.data(),
				                                      expectedQuotient.floats.data());
				REQUIRE(firstDifference(gotQuotient, expectedQuotient) == -1);
			}
		}
	}
}

template <typename L>
void checkWithAll(NautilusEngine& engine) {
	checkPair<L, int8_t>(engine);
	checkPair<L, uint16_t>(engine);
	checkPair<L, int32_t>(engine);
	checkPair<L, uint32_t>(engine);
	checkPair<L, int64_t>(engine);
	checkPair<L, uint64_t>(engine);
	checkPair<L, float>(engine);
	checkPair<L, double>(engine);
}

// ---- pointers -------------------------------------------------------------------------------------------------------

template <typename P, typename I, typename Out>
void pointerBody(P p, I i, Out out) {
	P q = p + i;
	out[0] = convert<int64_t>(q - p);
	out[1] = convert<int64_t>((p - i) - p);
	out[2] = convert<int64_t>((i + p) - p);
	out[3] = convert<int64_t>(q > p);
	out[4] = p[i];
	out[5] = *(p + i);
	q = p;
	q += i;
	out[6] = convert<int64_t>(q - p);
	q -= i;
	q -= i;
	out[7] = convert<int64_t>(q - p);
	P old = q++;
	out[8] = convert<int64_t>(q - old);
	old = --q;
	out[9] = convert<int64_t>(q - old);
}

template <typename I>
void checkPointerOffset(NautilusEngine& engine) {
	std::array<int64_t, 512> elements {};
	for (size_t i = 0; i < elements.size(); ++i) {
		elements[i] = static_cast<int64_t>(i * 7);
	}
	int64_t* middle = elements.data() + elements.size() / 2;
	auto f = engine.registerFunction(&pointerBody<val<int64_t*>, val<I>, val<int64_t*>>);
	for (const int offset : {0, 1, 5, 127, -1, -5, -128}) {
		if (offset < 0 && std::is_unsigned_v<I>) {
			continue;
		}
		INFO("offset = " << offset << " (" << typeid(I).name() << ")");
		std::array<int64_t, 10> got {}, expected {};
		f(middle, static_cast<I>(offset), got.data());
		pointerBody<int64_t*, I, int64_t*>(middle, static_cast<I>(offset), expected.data());
		REQUIRE(got == expected);
	}
}

} // namespace

TEST_CASE("Mixed types: a narrow left operand") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkWithAll<int8_t>(engine);
		checkWithAll<uint16_t>(engine);
	});
}

TEST_CASE("Mixed types: a 32-bit left operand") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkWithAll<int32_t>(engine);
		checkWithAll<uint32_t>(engine);
	});
}

TEST_CASE("Mixed types: a 64-bit left operand") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkWithAll<int64_t>(engine);
		checkWithAll<uint64_t>(engine);
	});
}

TEST_CASE("Mixed types: a floating-point left operand") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkWithAll<float>(engine);
		checkWithAll<double>(engine);
	});
}

TEST_CASE("Mixed types: pointer offsets of every integer type") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkPointerOffset<int8_t>(engine);
		checkPointerOffset<uint8_t>(engine);
		checkPointerOffset<int16_t>(engine);
		checkPointerOffset<uint16_t>(engine);
		checkPointerOffset<int32_t>(engine);
		checkPointerOffset<uint32_t>(engine);
		checkPointerOffset<int64_t>(engine);
		checkPointerOffset<uint64_t>(engine);
	});
}

} // namespace nautilus::engine
