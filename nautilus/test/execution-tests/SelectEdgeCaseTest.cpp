#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>
#include <vector>

// select() with every operand type, literals, elements of memory and operands of two types. The reference is the
// conditional operator of C++. SelectExecutionTest.cpp has the basic cases, FunctionPtrEdgeCaseTest.cpp the function
// pointers.

namespace nautilus::engine {

namespace {

struct Base {
	int32_t a;
};
struct Derived : Base {
	int32_t b;
};

// ---- result types ---------------------------------------------------------------------------------------------------

template <typename A, typename B>
using selected_t = decltype(select(std::declval<val<bool>&>(), std::declval<A>(), std::declval<B>()));

/// select() gives a val of the type that `?:` gives the plain operands.
template <typename A, typename B>
inline constexpr bool matches =
    std::is_same_v<selected_t<val<A>, val<B>>, val<std::decay_t<decltype(true ? A() : B())>>> &&
    std::is_same_v<selected_t<val<A>, B>, val<std::decay_t<decltype(true ? A() : B())>>> &&
    std::is_same_v<selected_t<A, const val<B>&>, val<std::decay_t<decltype(true ? A() : B())>>> &&
    std::is_same_v<selected_t<A, B>, val<std::decay_t<decltype(true ? A() : B())>>>;

static_assert(matches<int32_t, int32_t>);
static_assert(matches<int8_t, int8_t>); // no promotion for one type
static_assert(matches<bool, bool>);
static_assert(matches<int8_t, int32_t>);
static_assert(matches<int8_t, uint8_t>); // an int
static_assert(matches<bool, int32_t>);
static_assert(matches<int64_t, int32_t>);
static_assert(matches<uint32_t, int32_t>);
static_assert(matches<uint32_t, int64_t>);
static_assert(matches<int32_t, float>);
static_assert(matches<float, double>);
static_assert(matches<int32_t*, const int32_t*>);
static_assert(matches<int32_t*, void*>);
static_assert(matches<const int32_t*, void*>);
static_assert(std::is_same_v<selected_t<val<int32_t*>, std::nullptr_t>, val<int32_t*>>);
static_assert(std::is_same_v<selected_t<std::nullptr_t, val<const void*>>, val<const void*>>);
static_assert(std::is_same_v<selected_t<val<Derived*>, val<Base*>>, val<Base*>>);
static_assert(std::is_same_v<selected_t<val<int16_t&>, val<int16_t&>>, val<int16_t>>);
static_assert(std::is_same_v<selected_t<static_val<int64_t>, int>, val<int64_t>>);

// ---- one type -------------------------------------------------------------------------------------------------------

constexpr size_t SLOTS = 14;

template <typename T>
void sameTypeKernel(val<bool> c, val<T*> in, val<T*> out) {
	const val<T> x = in[0];
	const val<T> y = in[1];
	int slot = 0;
	out[slot++] = select(c, x, y);
	out[slot++] = select(!c, x, y);
	out[slot++] = select(c, x, x);
	// the result replaces one of its operands; the other one and the condition stay
	val<T> a = x;
	val<T> b = y;
	a = select(c, a, b);
	b = select(c, b, a);
	out[slot++] = a;
	out[slot++] = b;
	a = select(c, y, a);
	out[slot++] = a;
	// literals
	out[slot++] = select(c, x, T {1});
	out[slot++] = select(c, T {1}, y);
	out[slot++] = select(c, T {1}, T {0});
	// nested, in every position
	out[slot++] = select(c, select(!c, x, y), x);
	out[slot++] = select(c, x, select(!c, y, x));
	out[slot++] = select(select(c, val<bool>(false), val<bool>(true)), x, y);
	// elements of memory
	out[slot++] = select(c, in[0], in[1]);
	out[slot++] = select(c, in[1], x);
}

template <typename T>
std::array<T, SLOTS> sameTypeExpected(bool c, T x, T y) {
	const T a = c ? x : y;
	return {c ? x : y, c ? y : x,       x, a, c ? y : a, c ? y : a, c ? x : T {1}, c ? T {1} : y,
	        T(c),      c ? y : x, c ? x : y, c ? y : x, c ? x : y,       c ? y : x};
}

template <typename T>
void checkSameType(const std::vector<T>& values) {
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto f = engine.registerFunction(sameTypeKernel<T>);
		for (T x : values) {
			for (T y : values) {
				for (bool c : {true, false}) {
					T in[] = {x, y};
					T out[SLOTS] = {};
					f(c, in, out);
					const auto expected = sameTypeExpected(c, x, y);
					for (size_t slot = 0; slot < SLOTS; ++slot) {
						CAPTURE(c, x, y, slot);
						// bit for bit: a NaN keeps its payload, -0.0 its sign
						CHECK(std::memcmp(&out[slot], &expected[slot], sizeof(T)) == 0);
					}
				}
			}
		}
	});
}

} // namespace

TEMPLATE_TEST_CASE("select: integers", "[select]", char, int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t, int64_t,
                   uint64_t) {
	using Limits = std::numeric_limits<TestType>;
	checkSameType<TestType>({TestType {0}, TestType {5}, static_cast<TestType>(-1), Limits::min(), Limits::max()});
}

TEST_CASE("select: bools", "[select]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(sameTypeKernel<bool>);
		for (int bits = 0; bits < 8; ++bits) {
			const bool c = bits & 1;
			bool in[] = {(bits & 2) != 0, (bits & 4) != 0};
			std::array<bool, SLOTS> out {};
			f(c, in, out.data());
			CAPTURE(c, in[0], in[1]);
			CHECK(out == sameTypeExpected(c, in[0], in[1]));
		}
	});
}

TEST_CASE("select: floats keep every bit", "[select]") {
	checkSameType<float>({0.0f, -0.0f, 1.5f, std::numeric_limits<float>::denorm_min(),
	                      -std::numeric_limits<float>::infinity(), std::bit_cast<float>(0x7FC01234u),
	                      std::bit_cast<float>(0xFFC00001u)});
	checkSameType<double>({0.0, -0.0, 1.5, std::numeric_limits<double>::max(), std::numeric_limits<double>::infinity(),
	                       std::bit_cast<double>(uint64_t {0x7FF8000012345678}),
	                       std::bit_cast<double>(uint64_t {0xFFF8000000000001})});
}

// ---- two types and literals -----------------------------------------------------------------------------------------

namespace {

template <typename T>
using Plain = T;

int32_t pick(bool c, int32_t a, int32_t b) {
	return c ? a : b;
}

/// Uses select() for vals and `?:` for the reference.
#define CHOOSE(C, A, B)                                                                                                \
	[&] {                                                                                                              \
		if constexpr (std::is_same_v<std::remove_cvref_t<decltype(C)>, bool>) {                                        \
			return (C) ? (A) : (B);                                                                                    \
		} else {                                                                                                       \
			return select(C, A, B);                                                                                    \
		}                                                                                                              \
	}()

template <template <typename> typename Value, typename Out>
void mixedKernel(Value<bool> c, Value<int8_t> i8, Value<uint8_t> u8, Value<int32_t> i, Value<uint32_t> u,
                 Value<int64_t> l, Value<float> f, Value<double> d, Out out) {
	int slot = 0;
	out[slot++] = CHOOSE(c, i8, i);
	out[slot++] = CHOOSE(c, i8, u8);
	out[slot++] = CHOOSE(c, i, l);
	out[slot++] = CHOOSE(c, u, l);
	out[slot++] = CHOOSE(c, i, u); // unsigned int: -1 becomes 4294967295
	out[slot++] = CHOOSE(c, i, d);
	out[slot++] = CHOOSE(c, f, d);
	out[slot++] = CHOOSE(c, i8, f);
	out[slot++] = CHOOSE(c, c, i);
	out[slot++] = CHOOSE(c, i, 7);
	out[slot++] = CHOOSE(c, 7, i);
	out[slot++] = CHOOSE(c, i8, 1000); // an int, not a truncated int8_t
	out[slot++] = CHOOSE(c, -1, u);
	out[slot++] = CHOOSE(c, l, -1);
	out[slot++] = CHOOSE(c, int64_t {1} << 40, i);
	out[slot++] = CHOOSE(c, i, 0.5);
	out[slot++] = CHOOSE(c, 0, d);
	out[slot++] = CHOOSE(c, f, 0.1); // a double
	out[slot++] = CHOOSE(c, 1, 2.5);
	out[slot++] = CHOOSE(c, true, i);
	out[slot++] = CHOOSE(i > 0, 1, 0);
	out[slot++] = CHOOSE(c, CHOOSE(i > 0, i, 1), CHOOSE(l > 0, 2, l));
	out[slot++] = CHOOSE(c, i + 1, u8 + 1);
}
constexpr size_t MIXED_SLOTS = 23;

} // namespace

TEST_CASE("select: operands of two types and literals", "[select]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(mixedKernel<val, val<double*>>);
		for (bool c : {true, false}) {
			for (int32_t i : {-1, 0, 1, 200, std::numeric_limits<int32_t>::max() - 1}) {
				const auto i8 = static_cast<int8_t>(i);
				const auto u8 = static_cast<uint8_t>(i);
				const auto u = static_cast<uint32_t>(i);
				const int64_t l = int64_t {i} * 1000;
				std::array<double, MIXED_SLOTS> got {};
				std::array<double, MIXED_SLOTS> want {};
				f(c, i8, u8, i, u, l, 0.25f, -3.75, got.data());
				mixedKernel<Plain, double*>(c, i8, u8, i, u, l, 0.25f, -3.75, want.data());
				for (size_t slot = 0; slot < MIXED_SLOTS; ++slot) {
					CAPTURE(c, i, slot);
					CHECK(got[slot] == want[slot]);
				}
			}
		}
	});
}

TEST_CASE("select: elements, static values and conditions of other types", "[select]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto elements = engine.registerFunction(+[](val<bool*> flags, val<int32_t*> p, val<int64_t> l) {
			// the condition is an element too; the elements are loaded, not referred to
			auto first = select(flags[0], p[0], p[1]);
			p[0] = 100;
			p[1] = 200;
			return first * 1000000 + select(flags[1], p[0], l) * 1000 + select(flags[1], 3, p[1]);
		});
		for (bool c : {true, false}) {
			for (bool d : {true, false}) {
				CAPTURE(c, d);
				bool flags[] = {c, d};
				int32_t data[] = {1, 2};
				CHECK(elements(flags, data, 9) ==
				      int64_t {c ? 1 : 2} * 1000000 + int64_t {d ? 100 : 9} * 1000 + (d ? 3 : 200));
			}
		}

		auto statics = engine.registerFunction(+[](val<int32_t> x) {
			val<int64_t> result = 0;
			for (static_val<int32_t> i = 0; i < 5; ++i) {
				result = result * 10 + select(x == i, i, 9);
			}
			return result;
		});
		CHECK(statics(3) == 99939);
		CHECK(statics(7) == 99999);

		// a native condition is a constant one
		auto native = engine.registerFunction(
		    +[](val<int32_t> x, val<int32_t> y) { return select(true, x, y) * 10 + select(false, x, 4); });
		CHECK(native(2, 3) == 24);
	});
}

// ---- pointers -------------------------------------------------------------------------------------------------------

TEST_CASE("select: pointers", "[select]") {
	std::array<int32_t, 2> data {10, 20};
	int32_t* p = &data[0];
	int32_t* q = &data[1];
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto same = engine.registerFunction(+[](val<bool> c, val<int32_t*> a, val<int32_t*> b) {
			val<int32_t*> r = select(c, a, b);
			a = select(c, b, a); // assigned to one of its operands
			*r = *r + 1;
			++r; // the result is a pointer of its own
			return select(c, a, b);
		});
		CHECK(same(true, p, q) == q);
		CHECK(data[0] == 11);
		CHECK(same(false, p, q) == q);
		CHECK(data[1] == 21);
		data = {10, 20};

		auto constant = engine.registerFunction(+[](val<bool> c, val<const int32_t*> a, val<const int32_t*> b) {
			return select(c, a, b) == select(!c, b, a);
		});
		CHECK(constant(true, p, q));
		CHECK(constant(false, p, q));

		auto erased = engine.registerFunction(
		    +[](val<bool> c, val<void*> a, val<int32_t*> b) { return select(c, a, select(c, nullptr, b)); });
		CHECK(erased(true, p, q) == p);
		CHECK(erased(false, p, q) == q);
		CHECK(erased(true, nullptr, q) == nullptr);

		auto nullable = engine.registerFunction(+[](val<bool> c, val<int32_t*> a, val<int32_t> fallback) {
			val<int32_t*> chosen = select(c, a, nullptr);
			val<int32_t> result = fallback;
			if (chosen != nullptr) {
				result = *chosen;
			}
			return result;
		});
		CHECK(nullable(true, p, -1) == 10);
		CHECK(nullable(false, p, -1) == -1);
		CHECK(nullable(true, nullptr, -1) == -1);

		// a T* next to a const T*, a raw pointer and an element that is a pointer
		static const int32_t fixed = 77;
		auto mixed = engine.registerFunction(+[](val<bool> c, val<int32_t*> a, val<int32_t**> table) {
			val<const int32_t*> r = select(c, a, &fixed);
			return val<int32_t>(*r) * 100 + *select(c, table[0], a);
		});
		std::array<int32_t*, 1> table {q};
		CHECK(mixed(true, p, table.data()) == 1020);
		CHECK(mixed(false, p, table.data()) == 7710);

		auto base = engine.registerFunction(+[](val<bool> c, val<Derived*> d, val<Base*> b) {
			val<Base*> chosen = select(c, d, b);
			return val<int32_t>(chosen.get(&Base::a));
		});
		Derived derived {{1}, 2};
		Base plain {3};
		CHECK(base(true, &derived, &plain) == 1);
		CHECK(base(false, &derived, &plain) == 3);
	});
}

// ---- in control flow ------------------------------------------------------------------------------------------------

namespace {

int32_t evaluated = 0;
int32_t countEvaluation(int32_t x) {
	++evaluated;
	return x;
}

} // namespace

TEST_CASE("select: in loops, branches and as a condition", "[select]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// loop-carried minimum, maximum and the position of the maximum
		auto extremes = engine.registerFunction(+[](val<int32_t*> p, val<int64_t> n, val<int64_t*> out) {
			val<int32_t> smallest = std::numeric_limits<int32_t>::max();
			val<int32_t> largest = std::numeric_limits<int32_t>::min();
			val<int64_t> position = -1;
			for (val<int64_t> i = 0; i < n; i = i + 1) {
				val<int32_t> x = p[i];
				val<bool> larger = x > largest;
				position = select(larger, i, position);
				largest = select(larger, x, largest);
				smallest = select(x < smallest, x, smallest);
			}
			out[0] = smallest;
			out[1] = largest;
			out[2] = position;
		});
		std::array<int32_t, 6> data {3, -7, 12, 12, 0, 5};
		std::array<int64_t, 3> out {};
		extremes(data.data(), 6, out.data());
		CHECK(out == std::array<int64_t, 3> {-7, 12, 2});
		extremes(data.data(), 0, out.data());
		CHECK(out == std::array<int64_t, 3> {std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::min(),
		                                     -1});

		auto clamp = engine.registerFunction(+[](val<int32_t> x) { return select(x < 0, 0, select(x > 100, 100, x)); });
		for (int32_t x : {-5, 0, 1, 99, 100, 101}) {
			CHECK(clamp(x) == std::clamp(x, 0, 100));
		}

		// the condition is used again, by a branch and after it was assigned to
		auto reused = engine.registerFunction(+[](val<int32_t> x, val<int32_t> y) {
			val<bool> c = x < y;
			val<int32_t> result = select(c, x, y);
			if (c) {
				result = result * 10 + select(c, 1, 2);
			} else {
				result = result * 10 + select(c, 3, 4);
			}
			c = select(c, false, c == false);
			return select(c, result, -result);
		});
		CHECK(reused(5, 6) == -51);
		CHECK(reused(6, 5) == 54);

		// a select as the condition of a branch
		auto condition = engine.registerFunction(+[](val<bool> c, val<int32_t> x) {
			val<int32_t> result = 1;
			if (select(c, x > 3, x < 3)) {
				result = 2;
			}
			return result;
		});
		for (bool c : {true, false}) {
			for (int32_t x : {2, 3, 4}) {
				CAPTURE(c, x);
				CHECK(condition(c, x) == pick(c ? x > 3 : x < 3, 2, 1));
			}
		}

		// unlike `?:`, both operands are evaluated
		auto both = engine.registerFunction(+[](val<bool> c, val<int32_t> x) {
			return select(c, invoke(countEvaluation, x), invoke(countEvaluation, x + 1));
		});
		evaluated = 0;
		CHECK(both(true, 4) == 4);
		CHECK(both(false, 4) == 5);
		CHECK(evaluated == 4);
	});
}

} // namespace nautilus::engine
