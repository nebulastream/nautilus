#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#endif
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <list>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

/// Assignments, compound assignments, increments and decrements of an element (`p[i]`, a `val<T&>`), compound
/// assignments with an element on the right, and elements where C++ allows any lvalue. The bodies are templates that
/// also run on native pointers and values, where C++ computes the expected results.
namespace nautilus::engine {

namespace {

template <typename T>
struct Raw {
	using type = T;
};
template <typename T>
struct Raw<val<T>> {
	using type = std::remove_cvref_t<T>;
};
template <typename T>
using raw_t = typename Raw<std::remove_cvref_t<T>>::type;

template <typename Element, typename Operand>
concept can_add_assign = requires(const val<Element&>& element, const Operand& operand) { element += operand; };
template <typename Element, typename Operand>
concept can_shift_assign = requires(const val<Element&>& element, const Operand& operand) { element <<= operand; };
template <typename Element, typename Operand>
concept can_assign = requires(const val<Element&>& element, const Operand& operand) { element = operand; };
template <typename Element>
concept can_increment = requires(const val<Element&>& element) { ++element; };

// what C++ rejects does not compile either
static_assert(can_assign<int32_t, double> && !can_assign<const int32_t, int32_t> &&
              !can_assign<const int32_t, val<int32_t>> && !can_assign<const int32_t, val<const int32_t&>>);
static_assert(can_add_assign<int32_t, double> && !can_add_assign<const int32_t, int32_t>);
static_assert(can_shift_assign<uint8_t, int64_t> && !can_shift_assign<double, int32_t> &&
              !can_shift_assign<int32_t, double>);
static_assert(can_increment<uint8_t> && can_increment<int32_t*> && !can_increment<bool> && !can_increment<const int> &&
              !can_increment<void*>);
static_assert(can_assign<int32_t*, std::nullptr_t> && !can_assign<int32_t*, val<const int32_t*>>);
static_assert(std::is_constructible_v<bool, val<bool&>> && std::is_constructible_v<bool, val<const double&>> &&
              !std::is_constructible_v<bool, val<int32_t*&>>);
// a val<bool&> refers to an object of the caller, never to a copy
static_assert(!std::is_constructible_v<val<bool&>, bool>);

// the prefix operators and the assignments return the reference, the postfix operators the old value
static_assert(std::is_same_v<decltype(++std::declval<val<int8_t&>>()), const val<int8_t&>&>);
static_assert(std::is_same_v<decltype(std::declval<val<int8_t&>>()++), val<int8_t>>);
static_assert(std::is_same_v<decltype(std::declval<val<int8_t&>>() = 1), const val<int8_t&>&>);
static_assert(std::is_same_v<decltype(std::declval<val<int8_t&>>() += 1), const val<int8_t&>&>);

// ---- compound assignments -------------------------------------------------------------------------------------------

constexpr size_t slots = 64;

/// Applies `OP=` in every operand form, each to a slot of its own, which starts as `p[0]` or x.
#define ASSIGN_FORMS(OP)                                                                                               \
	out[n] = x;                                                                                                        \
	out[n++] OP## = y;                                                                                                 \
	out[n] = x;                                                                                                        \
	out[n++] OP## = p[1];                                                                                              \
	out[n] = x;                                                                                                        \
	out[n++] OP## = c[1];                                                                                              \
	out[n] = x;                                                                                                        \
	out[n++] OP## = constRef;                                                                                          \
	out[n] = x;                                                                                                        \
	out[n++] OP## = 3;                                                                                                 \
	out[n] = x;                                                                                                        \
	out[n++] OP## = T(5);                                                                                              \
	{                                                                                                                  \
		Value local = x;                                                                                               \
		local OP## = p[1];                                                                                             \
		out[n++] = local;                                                                                              \
	}                                                                                                                  \
	{                                                                                                                  \
		Value local = p[0];                                                                                            \
		local OP## = constRef;                                                                                         \
		out[n++] = local;                                                                                              \
	}

#define ASSIGNMENT_BODY(NAME, ...)                                                                                     \
	template <typename Pointer, typename ConstPointer, typename Value>                                                 \
	void NAME(Pointer p, ConstPointer c, Value x, Value y, Pointer out) {                                              \
		using T = raw_t<Value>;                                                                                        \
		const auto& constRef = c[1];                                                                                   \
		int n = 0;                                                                                                     \
		__VA_ARGS__                                                                                                    \
	}

ASSIGNMENT_BODY(arithmeticAssignments, ASSIGN_FORMS(+) ASSIGN_FORMS(-) ASSIGN_FORMS(*))
ASSIGNMENT_BODY(divisionAssignments, ASSIGN_FORMS(/))
ASSIGNMENT_BODY(remainderAssignments, ASSIGN_FORMS(%))
ASSIGNMENT_BODY(bitwiseAssignments, ASSIGN_FORMS(&) ASSIGN_FORMS(|) ASSIGN_FORMS(^))
ASSIGNMENT_BODY(shiftAssignments, ASSIGN_FORMS(<<) ASSIGN_FORMS(>>))

/// Assignment, increments, decrements and what they return.
template <typename Pointer, typename ConstPointer, typename Value>
void incrementsAndChains(Pointer p, ConstPointer c, Value x, Value, Pointer out) {
	using T = raw_t<Value>;
	int n = 0;
	out[n] = x;
	out[n + 1] = ++out[n];
	out[n + 2] = out[n];
	n += 3;
	out[n] = x;
	out[n + 1] = out[n]++;
	out[n + 2] = out[n];
	n += 3;
	out[n] = x;
	out[n + 1] = --out[n];
	out[n + 2] = out[n];
	n += 3;
	out[n] = x;
	out[n + 1] = out[n]--;
	out[n + 2] = out[n];
	n += 3;
	out[n] = x;
	++(++out[n]);
	n++;
	out[n] = x;
	(out[n] += T(1)) *= T(2);
	n++;
	out[n] = out[n + 1] = p[0];
	n += 2;
	out[n] = c[0];
	out[n] = out[n];
	n++;
	*(out + n) = T(9);
	(*(out + n))++;
	n++;
	Value viaValue = p[0]++;
	out[n++] = viaValue;
	out[n++] = p[0];
}

template <typename T>
bool sameValues(const std::array<T, slots>& got, const std::array<T, slots>& expected) {
	return std::equal(got.begin(), got.end(), expected.begin(), [](T a, T b) { return a == b || (a != a && b != b); });
}

template <typename T>
void checkAssignments(const std::vector<T>& values) {
	testing::forEachBackend([&](NautilusEngine& engine) {
		const auto check = [&]<auto Traced, auto Native>(const std::vector<T>& rightValues) {
			auto f = engine.registerFunction(Traced);
			for (T a : values) {
				for (T b : rightValues) {
					std::array<T, 2> data {a, b}, expectedData = data;
					std::array<T, slots> got {}, expected {};
					f(data.data(), data.data(), a, b, got.data());
					Native(expectedData.data(), expectedData.data(), a, b, expected.data());
					CAPTURE(+a, +b, got, expected);
					REQUIRE(sameValues(got, expected));
					REQUIRE((data == expectedData || std::isnan(static_cast<double>(a)) ||
					         std::isnan(static_cast<double>(b))));
				}
			}
		};
#define CHECK_BODY(BODY, RIGHT)                                                                                        \
	check.template operator()<&BODY<val<T*>, val<const T*>, val<T>>, &BODY<T*, const T*, T>>(RIGHT);
		// 65535 * 65535 overflows the int that C++ computes the product of two uint16_t in
		std::vector<T> factors;
		std::copy_if(values.begin(), values.end(), std::back_inserter(factors),
		             [](T value) { return !std::is_same_v<T, uint16_t> || value < 32768; });
		CHECK_BODY(arithmeticAssignments, factors)
		CHECK_BODY(incrementsAndChains, values)
		std::vector<T> divisors;
		std::copy_if(values.begin(), values.end(), std::back_inserter(divisors), [](T value) { return value != 0; });
		CHECK_BODY(divisionAssignments, divisors)
		if constexpr (std::is_integral_v<T>) {
			CHECK_BODY(remainderAssignments, divisors)
			CHECK_BODY(bitwiseAssignments, values)
			const std::vector<T> amounts {T(0), T(1), T(7), T(std::min<size_t>(sizeof(T), 4) * 8 - 1)};
			CHECK_BODY(shiftAssignments, amounts)
		}
#undef CHECK_BODY
	});
}

// ---- operands of another type ---------------------------------------------------------------------------------------

/// `ints[0] OP= y` computes in the type C++ computes in and converts the result.
template <typename Bytes, typename Ints, typename Longs, typename Doubles>
void mixedAssignments(Bytes bytes, Ints ints, Longs longs, Doubles doubles) {
	ints[0] += bytes[0];
	ints[1] *= doubles[0];
	ints[2] -= longs[0];
	ints[3] = longs[0];
	ints[4] = doubles[0];
	ints[5] <<= bytes[1];
	ints[6] >>= longs[1];
	ints[7] += 1.75;
	bytes[2] += ints[8];
	bytes[3] += 300;
	bytes[4] <<= 5;
	bytes[5] = 2.0;
	bytes[6] >>= longs[1];
	longs[2] |= ints[8];
	longs[3] = bytes[0];
	longs[4] ^= bytes[0];
	doubles[1] += ints[8];
	doubles[2] /= bytes[0];
	doubles[3] = bytes[0];
	doubles[4] = 3;
	doubles[5] += doubles[0] * ints[8] - bytes[0];
}

// ---- aliasing -------------------------------------------------------------------------------------------------------

template <typename Pointer>
void aliasing(Pointer p, Pointer q) {
	p[0] = p[0];
	p[1] += p[1];
	p[2] = p[3];
	q[2] *= p[2];
	p[4] -= q[4];
	q[5] = p[5] = 8;
	p[6] ^= q[7];
	q[7] ^= p[6];
	p[6] ^= q[7];
	auto&& element = p[8];
	q[8] = 4;
	q[8] = q[8] + element;
	element = element + q[8];
	p[9] = q[9]++ + 1;
}

/// The reference keeps its address when the pointer or the index it was made from changes.
template <typename Pointer, typename Index>
void referenceOutlivesPointer(Pointer p, Index i) {
	auto&& first = p[i];
	auto&& last = *p;
	i = i + 1;
	p = p + 3;
	first = 100;
	last += 7;
	p[i] = first;
}

// ---- number of memory accesses --------------------------------------------------------------------------------------

struct Accesses {
	size_t loads;
	size_t stores;
	bool operator==(const Accesses&) const = default;
};

#ifdef ENABLE_TRACING
size_t countOf(const std::string& text, const std::string& word) {
	size_t count = 0;
	for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
		count++;
	}
	return count;
}

/// The loads and stores that the trace of @p body records.
template <typename Body>
Accesses accessesOf(Body body) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", std::function<void()> {details::createFunctionWrapper(body)});
	common::Arena arena;
	const auto text = nir::print(tracing::nirtrace::NirTracer::Trace(functions, engine::Options(), arena).module);
	return {countOf(text, " load "), countOf(text, " store ")};
}
#endif

} // namespace

TEMPLATE_TEST_CASE("Elements: assignments and increments of narrow integers", "[element]", int8_t, uint8_t, int16_t,
                   uint16_t) {
	using Limits = std::numeric_limits<TestType>;
	checkAssignments<TestType>({0, 1, 3, static_cast<TestType>(-1), 100, Limits::min(), Limits::max()});
}

// no value whose sum, product or increment overflows a signed type, which is undefined in C++
TEMPLATE_TEST_CASE("Elements: assignments and increments of 32- and 64-bit integers", "[element]", int32_t, uint32_t,
                   int64_t, uint64_t) {
	std::vector<TestType> values {0, 1, 3, static_cast<TestType>(-1), 100, static_cast<TestType>(-1000)};
	if constexpr (std::is_unsigned_v<TestType>) {
		values.push_back(std::numeric_limits<TestType>::max() / 2 + 1);
	}
	checkAssignments<TestType>(values);
}

TEMPLATE_TEST_CASE("Elements: assignments and increments of floating-point values", "[element]", float, double) {
	using Limits = std::numeric_limits<TestType>;
	checkAssignments<TestType>({TestType(0), TestType(-0.0), TestType(1.5), TestType(-3), Limits::max(),
	                            Limits::denorm_min(), Limits::infinity(), Limits::quiet_NaN()});
}

TEST_CASE("Elements: assignments of a value of another type", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(&mixedAssignments<val<uint8_t*>, val<int32_t*>, val<int64_t*>, val<double*>>);
		std::array<uint8_t, 7> bytes {200, 3, 250, 100, 255, 9, 128};
		std::array<int32_t, 9> ints {1, -10, 5, 0, 0, 3, -100, 5, 7};
		std::array<int64_t, 5> longs {-(int64_t {1} << 32) + 3, 2, 16, 0, -1};
		std::array<double, 6> doubles {2.5, 0.25, 100, 0, 0, 0.5};
		auto expectedBytes = bytes;
		auto expectedInts = ints;
		auto expectedLongs = longs;
		auto expectedDoubles = doubles;
		f(bytes.data(), ints.data(), longs.data(), doubles.data());
		mixedAssignments(expectedBytes.data(), expectedInts.data(), expectedLongs.data(), expectedDoubles.data());
		CHECK(bytes == expectedBytes);
		CHECK(ints == expectedInts);
		CHECK(longs == expectedLongs);
		CHECK(doubles == expectedDoubles);
	});
}

TEST_CASE("Elements: assignments between aliasing elements", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(&aliasing<val<int32_t*>>);
		std::array<int32_t, 20> data;
		// the two pointers are equal, overlap, or do not
		for (int distance : {0, 1, 10}) {
			for (int i = 0; i < 20; i++) {
				data[i] = i * i - 7;
			}
			auto expected = data;
			f(data.data(), data.data() + distance);
			aliasing<int32_t*>(expected.data(), expected.data() + distance);
			CAPTURE(distance);
			CHECK(data == expected);
		}
	});
}

TEST_CASE("Elements: a reference does not follow the pointer it was made from", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(&referenceOutlivesPointer<val<int32_t*>, val<int32_t>>);
		std::array<int32_t, 6> data {1, 2, 3, 4, 5, 6};
		auto expected = data;
		f(data.data(), 1);
		referenceOutlivesPointer<int32_t*, int32_t>(expected.data(), 1);
		CHECK(data == expected);
		CHECK(data == std::array<int32_t, 6> {8, 100, 3, 4, 5, 100});
	});
}

#ifdef ENABLE_TRACING
TEST_CASE("Elements: an operand is loaded once and an assignment stores once", "[element]") {
	using P = val<int32_t*>;
	using X = val<int32_t>;
	CHECK(accessesOf(+[](P p, P) { p[0]; }) == Accesses {0, 0});
	CHECK(accessesOf(+[](P p, P) { return p[0] + 1; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P) { return 1 - p[0]; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P) { return -p[0]; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P) { return !p[0]; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P) { return 1 << p[0]; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P q) { return p[0] * q[0]; }) == Accesses {2, 0});
	CHECK(accessesOf(+[](P p, P q) { return p[0] == q[0]; }) == Accesses {2, 0});
	CHECK(accessesOf(+[](P p, X x) { return x < p[0]; }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, X x) { p[0] = x; }) == Accesses {0, 1});
	CHECK(accessesOf(+[](P p, P q) { p[0] = q[0]; }) == Accesses {1, 1});
	CHECK(accessesOf(+[](P p, X x) { p[0] += x; }) == Accesses {1, 1});
	CHECK(accessesOf(+[](P p, P q) { p[0] <<= q[0]; }) == Accesses {2, 1});
	CHECK(accessesOf(+[](P p, P) { p[0] += p[0]; }) == Accesses {2, 1});
	CHECK(accessesOf(+[](P p, X x) {
		      x &= p[0];
		      return x;
	      }) == Accesses {1, 0});
	CHECK(accessesOf(+[](P p, P) { ++p[0]; }) == Accesses {1, 1});
	CHECK(accessesOf(+[](P p, P) { p[0]--; }) == Accesses {1, 1});
	CHECK(accessesOf(+[](P p, P) { return p[0]++; }) == Accesses {1, 1});
}
#endif

} // namespace nautilus::engine
