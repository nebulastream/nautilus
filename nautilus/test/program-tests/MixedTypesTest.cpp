// The operators of val<T> have the types and the values of the C++ operators, for two operands of different types that
// are both known only at runtime (LiteralOperandExecutionTest covers an operand that is a constant, ShiftExecutionTest
// the shifts), for the unary operators, and for an array element as the left operand. Every kernel body is instantiated
// with vals and with the plain C++ types, which gives the expected values.

#include "ProgramTest.hpp"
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
static_assert(allTypesMatch<int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t, int64_t, uint64_t, float, double>());

template <typename... Ts>
constexpr bool complementTypesMatch() {
	return (std::is_same_v<decltype(~std::declval<val<Ts>>()), val<decltype(~std::declval<Ts>())>> && ...);
}
static_assert(
    complementTypesMatch<char, int8_t, uint8_t, int16_t, uint16_t, char16_t, int32_t, uint32_t, int64_t, uint64_t>());
static_assert(std::is_same_v<decltype(~std::declval<val<bool>>()), val<int>>);

template <typename... Ts>
constexpr bool negationTypesMatch() {
	return (std::is_same_v<decltype(-std::declval<val<Ts>>()), val<decltype(-std::declval<Ts>())>> && ...);
}
static_assert(negationTypesMatch<char, int8_t, uint8_t, int16_t, uint16_t, char16_t, int32_t, uint32_t, int64_t,
                                 uint64_t, float, double>());

// char has the signedness of the platform: signed on x86-64, unsigned on AArch64 Linux.
static_assert(tracing::TypeResolver<char>::to_type() == (std::is_signed_v<char> ? Type::i8 : Type::ui8));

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

// The operands come from memory, so that every pair of types has the same signature. A signature is what makes a test
// expensive to compile: with one per pair, this file took a compiler 5 GB.
template <typename L, typename R>
void arithmeticProgram(val<void*> a, val<void*> b, val<int64_t*> integers, val<double*> floats) {
	arithmeticBody<val<L>, val<R>>(*static_cast<val<L*>>(a), *static_cast<val<R*>>(b), integers, floats);
}
template <typename L, typename R>
void divisionProgram(val<void*> a, val<void*> b, val<int64_t*> integers, val<double*> floats) {
	divisionBody<val<L>, val<R>>(*static_cast<val<L*>>(a), *static_cast<val<R*>>(b), integers, floats);
}

template <typename L, typename R>
void checkPair(testing::Stage& stage) {
	auto arithmetic = stage.registerFunction(&arithmeticProgram<L, R>);
	auto division = stage.registerFunction(&divisionProgram<L, R>);
	for (L a : operandValues<L>()) {
		for (R b : operandValues<R>()) {
			INFO("a = " << +a << " (" << typeid(L).name() << "), b = " << +b << " (" << typeid(R).name() << ")");
			Results got, expected;
			arithmetic(&a, &b, got.integers.data(), got.floats.data());
			arithmeticBody<L, R, int64_t*, double*>(a, b, expected.integers.data(), expected.floats.data());
			REQUIRE(firstDifference(got, expected) == -1);
			if (divisionIsDefined(a, b)) {
				Results gotQuotient, expectedQuotient;
				division(&a, &b, gotQuotient.integers.data(), gotQuotient.floats.data());
				divisionBody<L, R, int64_t*, double*>(a, b, expectedQuotient.integers.data(),
				                                      expectedQuotient.floats.data());
				REQUIRE(firstDifference(gotQuotient, expectedQuotient) == -1);
			}
		}
	}
}

template <typename L, typename... Rs>
void checkWith(testing::Stage& stage) {
	(checkPair<L, Rs>(stage), ...);
}

// ---- unary operators
// -------------------------------------------------------------------------------------------------

template <typename A, typename Integers, typename Floats>
void negateBody(A a, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	sink(-a);
	sink(-(-a));
	sink(-a < a);
	A stored = a;
	stored = -a;
	sink(stored);
}

template <typename T>
void checkNegation(testing::Stage& stage) {
	auto negate = stage.registerFunction(&negateBody<val<T>, val<int64_t*>, val<double*>>);
	for (const T a : operandValues<T>()) {
		// the negation of the smallest int wraps in traced code, and is undefined in C++
		if (std::is_integral_v<T> && std::is_signed_v<T> && sizeof(T) >= sizeof(int) &&
		    a == std::numeric_limits<T>::min()) {
			continue;
		}
		INFO("a = " << +a << " (" << typeid(T).name() << ")");
		Results got, expected;
		negate(a, got.integers.data(), got.floats.data());
		negateBody<T, int64_t*, double*>(a, expected.integers.data(), expected.floats.data());
		REQUIRE(firstDifference(got, expected) == -1);
	}
}

template <typename A, typename Integers, typename Floats>
void complementBody(A a, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	sink(~a);
	sink(~(~a));
	sink(~a < 0);
	sink(~(a & a));
	sink((~a) >> 1);
}

template <typename T>
void checkComplement(testing::Stage& stage) {
	auto complement = stage.registerFunction(&complementBody<val<T>, val<int64_t*>, val<double*>>);
	for (const T a : operandValues<T>()) {
		INFO("a = " << +a << " (" << typeid(T).name() << ")");
		Results got, expected;
		complement(a, got.integers.data(), got.floats.data());
		complementBody<T, int64_t*, double*>(a, expected.integers.data(), expected.floats.data());
		REQUIRE(firstDifference(got, expected) == -1);
	}
}

// 200 is negative in a signed char. The operands are constants of the trace.
template <typename C, typename Integers, typename Floats>
void charConstantBody(C c, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	const char high = static_cast<char>(200);
	sink(c + high);
	sink(c < high);
	sink(c == high);
	sink(c == 'a');
	sink(c / 2);
	sink(c >> 1);
	C stored = high;
	sink(stored);
	sink(stored + 0);
}

// ---- array elements as the left operand -----------------------------------------------------------------------------

// Every operator and every compound assignment, on elements that all hold the same value.
template <typename P, typename B, typename Integers, typename Floats>
void elementBody(P p, B b, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	sink(p[0] + b);
	sink(p[0] - b);
	sink(p[0] * b);
	sink(p[0] == b);
	sink(p[0] != b);
	sink(p[0] < b);
	sink(p[0] <= b);
	sink(p[0] > b);
	sink(p[0] >= b);
	p[1] += b;
	p[2] -= b;
	p[3] *= b;
	if constexpr (std::is_integral_v<std::remove_pointer_t<raw_t<P>>> && std::is_integral_v<raw_t<B>>) {
		sink(p[0] & b);
		sink(p[0] | b);
		sink(p[0] ^ b);
		p[4] &= b;
		p[5] |= b;
		p[6] ^= b;
	}
}

template <typename P, typename B>
void elementDivisionBody(P p, B b) {
	p[1] /= b;
	if constexpr (std::is_integral_v<std::remove_pointer_t<raw_t<P>>> && std::is_integral_v<raw_t<B>>) {
		p[2] %= b;
	}
}

enum LargeEnumerator { Large = 300 };

// Operands that are constants of the trace. @p StaticInt is static_val<int> in traced code.
template <typename StaticInt, typename P, typename Integers, typename Floats>
void elementConstantBody(P p, Integers integers, Floats floats) {
	Sink<Integers, Floats> sink {integers, floats};
	sink(p[0] + 1.5);
	sink(p[0] * 1.5);
	sink(p[0] < 0.5);
	sink(p[0] == 1.5f);
	sink(p[0] + 300);
	sink(p[0] < 300);
	sink(p[0] == 300);
	sink(p[0] > -1);
	sink(p[0] - 5000000000LL);
	sink(p[0] < 3000000000u);
	sink(p[0] + true);
	StaticInt large(300);
	sink(p[0] + large);
	sink(p[0] < large);
	p[1] /= 1.5;
	p[2] -= 0.5;
	p[3] /= 300;
	p[4] /= large;
	p[6] /= 4294967298LL;
	p[7] += 300;
	// arithmetic of a floating-point value and an enumerator is deprecated
	if constexpr (std::is_integral_v<std::remove_pointer_t<raw_t<P>>>) {
		sink(p[0] + Large);
		sink(p[0] < Large);
		p[5] /= Large;
	}
}

template <typename E>
using Elements = std::array<E, 8>;

template <typename E, typename R>
void elementProgram(val<void*> elements, val<void*> b, val<int64_t*> integers, val<double*> floats) {
	elementBody<val<E*>, val<R>>(static_cast<val<E*>>(elements), *static_cast<val<R*>>(b), integers, floats);
}
template <typename E, typename R>
void elementDivisionProgram(val<void*> elements, val<void*> b) {
	elementDivisionBody<val<E*>, val<R>>(static_cast<val<E*>>(elements), *static_cast<val<R*>>(b));
}

template <typename E, typename R>
void checkElementPair(testing::Stage& stage) {
	auto operators = stage.registerFunction(&elementProgram<E, R>);
	auto division = stage.registerFunction(&elementDivisionProgram<E, R>);
	for (const double element : {0.0, 1.0, 9.0, 100.0, -1.0, -8.0}) {
		for (const double operand : {0.0, 1.0, 1.5, 7.0, 257.0, 4294967298.0, -2.0}) {
			// Only values both types hold. A floating-point result has to fit an integer element.
			if (static_cast<double>(static_cast<E>(element < 0 && std::is_unsigned_v<E> ? 0 : element)) != element ||
			    (operand < 0 && std::is_unsigned_v<R>) ||
			    (std::is_integral_v<R> &&
			     (operand != std::floor(operand) || operand > static_cast<double>(std::numeric_limits<R>::max())))) {
				continue;
			}
			const E a = static_cast<E>(element);
			R b = static_cast<R>(operand);
			INFO("element = " << +a << " (" << typeid(E).name() << "), b = " << +b << " (" << typeid(R).name() << ")");
			const bool storesFloat = std::is_integral_v<E> && std::is_floating_point_v<R>;
			const auto fits = [](double v) {
				return v >= 0 && v <= 127;
			};
			// 100 * 4294967298 overflows no 64-bit product, and the 32-bit ones here stay below 2^31
			if (!storesFloat || (fits(element + operand) && fits(element - operand) && fits(element * operand))) {
				Elements<E> got, expected;
				got.fill(a);
				expected.fill(a);
				Results gotResults, expectedResults;
				operators(got.data(), &b, gotResults.integers.data(), gotResults.floats.data());
				elementBody<E*, R, int64_t*, double*>(expected.data(), b, expectedResults.integers.data(),
				                                      expectedResults.floats.data());
				REQUIRE(firstDifference(gotResults, expectedResults) == -1);
				REQUIRE(got == expected);
			}
			if (b != R(0) && (!storesFloat || element / operand >= 0 || std::is_signed_v<E>) ) {
				Elements<E> got, expected;
				got.fill(a);
				expected.fill(a);
				division(got.data(), &b);
				elementDivisionBody<E*, R>(expected.data(), b);
				REQUIRE(got == expected);
			}
		}
	}
}

// Every element type with one integer and one floating-point operand, and each of these with several element types.
template <typename E, typename... Rs>
void checkElement(testing::Stage& stage) {
	(checkElementPair<E, Rs>(stage), ...);

	auto constants =
	    stage.registerFunction(&elementConstantBody<static_val<int>, val<E*>, val<int64_t*>, val<double*>>);
	for (const int element : {0, 1, 9, 100, -1, -8}) {
		if (element < 0 && std::is_unsigned_v<E>) {
			continue;
		}
		INFO("element = " << element << " (" << typeid(E).name() << ")");
		Elements<E> got, expected;
		got.fill(static_cast<E>(element));
		expected = got;
		Results gotResults, expectedResults;
		constants(got.data(), gotResults.integers.data(), gotResults.floats.data());
		elementConstantBody<int, E*, int64_t*, double*>(expected.data(), expectedResults.integers.data(),
		                                                expectedResults.floats.data());
		REQUIRE(firstDifference(gotResults, expectedResults) == -1);
		REQUIRE(got == expected);
	}
}

// The right operand is an element too.
template <typename P, typename Q>
void elementByElementBody(P p, Q q) {
	p[1] /= q[0];
	p[2] += q[0];
	p[3] *= q[0];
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
void checkPointerOffset(testing::Stage& stage) {
	std::array<int64_t, 512> elements {};
	for (size_t i = 0; i < elements.size(); ++i) {
		elements[i] = static_cast<int64_t>(i * 7);
	}
	int64_t* middle = elements.data() + elements.size() / 2;
	auto f = stage.registerFunction(&pointerBody<val<int64_t*>, val<I>, val<int64_t*>>);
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

TEST_CASE("Mixed types: char has the signedness of the platform") {
	testing::forEachStage([](testing::Stage& stage) {
		checkPair<char, char>(stage);
		checkPair<char, int32_t>(stage);
		checkPair<char, uint32_t>(stage);
		checkPair<char, uint8_t>(stage);
		checkPair<char, int8_t>(stage);
		checkPair<int64_t, char>(stage);
		checkPair<double, char>(stage);
		auto constants = stage.registerFunction(&charConstantBody<val<char>, val<int64_t*>, val<double*>>);
		for (const char c : operandValues<char>()) {
			INFO("c = " << +c);
			Results got, expected;
			constants(c, got.integers.data(), got.floats.data());
			charConstantBody<char, int64_t*, double*>(c, expected.integers.data(), expected.floats.data());
			REQUIRE(firstDifference(got, expected) == -1);
		}
	});
}

TEST_CASE("The negation of a small type is an int") {
	testing::forEachStage([](testing::Stage& stage) {
		checkNegation<char>(stage);
		checkNegation<int8_t>(stage);
		checkNegation<uint8_t>(stage);
		checkNegation<int16_t>(stage);
		checkNegation<uint16_t>(stage);
		checkNegation<int32_t>(stage);
		checkNegation<uint32_t>(stage);
		checkNegation<int64_t>(stage);
		checkNegation<uint64_t>(stage);
		checkNegation<float>(stage);
		checkNegation<double>(stage);
	});
}

TEST_CASE("The complement of a small type is an int") {
	testing::forEachStage([](testing::Stage& stage) {
		checkComplement<char>(stage);
		checkComplement<int8_t>(stage);
		checkComplement<uint8_t>(stage);
		checkComplement<int16_t>(stage);
		checkComplement<uint16_t>(stage);
		checkComplement<int32_t>(stage);
		checkComplement<uint32_t>(stage);
		checkComplement<int64_t>(stage);
		checkComplement<uint64_t>(stage);
		auto complement = stage.registerFunction(+[](val<bool> a) { return ~a; });
		REQUIRE(complement(false) == -1);
		REQUIRE(complement(true) == -2);
	});
}

TEST_CASE("Mixed types: an element of a narrow integer array as the left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkElement<char, int32_t, float>(stage);
		checkElement<int8_t, uint16_t, float>(stage);
		checkElement<uint8_t, uint32_t, double>(stage);
		checkElement<uint16_t, int8_t, float>(stage);
	});
}

TEST_CASE("Mixed types: an element of an int, uint or int64 array as the left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkElement<int32_t, int64_t, double>(stage);
		checkElement<uint32_t, int32_t, float>(stage);
		checkElement<int64_t, uint32_t, double>(stage);
	});
}

TEST_CASE("Mixed types: an element of a floating-point array as the left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkElement<float, int64_t, double>(stage);
		checkElement<double, int8_t, float>(stage);
	});
}

TEST_CASE("Mixed types: an element of an array as either operand") {
	testing::forEachStage([](testing::Stage& stage) {
		auto f = stage.registerFunction(&elementByElementBody<val<int32_t*>, val<double*>>);
		std::array<int32_t, 4> got {9, 9, 9, 9}, expected {9, 9, 9, 9};
		std::array<double, 1> operand {1.5};
		f(got.data(), operand.data());
		elementByElementBody<int32_t*, double*>(expected.data(), operand.data());
		REQUIRE(got == expected);
		auto g = stage.registerFunction(&elementByElementBody<val<uint8_t*>, val<int32_t*>>);
		std::array<uint8_t, 4> gotBytes {200, 200, 200, 200}, expectedBytes {200, 200, 200, 200};
		std::array<int32_t, 1> divisor {256};
		g(gotBytes.data(), divisor.data());
		elementByElementBody<uint8_t*, int32_t*>(expectedBytes.data(), divisor.data());
		REQUIRE(gotBytes == expectedBytes);
	});
}

// An operator converts both operands to their common type and works on that. So there are several pairs for each common
// type, with the conversion on either side, and not all 64: the types of the results are checked for every pair above,
// and CastTest has the conversions between every two types.
TEST_CASE("Mixed types: a narrow left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkWith<int8_t, int8_t, uint16_t, uint32_t, uint64_t, double>(stage);
		checkWith<uint16_t, uint16_t, int32_t, float>(stage);
	});
}

TEST_CASE("Mixed types: a 32-bit left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkWith<int32_t, int8_t, int64_t, double>(stage);
		checkWith<uint32_t, int32_t, int64_t, float>(stage);
	});
}

TEST_CASE("Mixed types: a 64-bit left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkWith<int64_t, uint16_t, uint64_t, float>(stage);
		checkWith<uint64_t, uint32_t, int64_t, double>(stage);
	});
}

TEST_CASE("Mixed types: a floating-point left operand") {
	testing::forEachStage([](testing::Stage& stage) {
		checkWith<float, int32_t, uint64_t, double>(stage);
		checkWith<double, int8_t, int64_t, float>(stage);
	});
}

TEST_CASE("Mixed types: pointer offsets of every integer type") {
	testing::forEachStage([](testing::Stage& stage) {
		checkPointerOffset<int8_t>(stage);
		checkPointerOffset<uint8_t>(stage);
		checkPointerOffset<int16_t>(stage);
		checkPointerOffset<uint16_t>(stage);
		checkPointerOffset<int32_t>(stage);
		checkPointerOffset<uint32_t>(stage);
		checkPointerOffset<int64_t>(stage);
		checkPointerOffset<uint64_t>(stage);
	});
}

} // namespace nautilus::engine
