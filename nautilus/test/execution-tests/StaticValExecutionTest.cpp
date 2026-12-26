// The operators of static_val<T>: they give the type and the value the operators of T give, for every type of the other
// operand, and none of them is an operation of the trace. The expected values and types come from the plain C++ types.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

// The reference expressions compare and combine mixed signedness on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wsign-compare"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wbool-compare"
#pragma GCC diagnostic ignored "-Wint-in-bool-context"
#endif

namespace nautilus::engine {

namespace {

// ---- types ----------------------------------------------------------------------------------------------------------

#define SAME_TYPE(OP)                                                                                                  \
	(std::is_same_v<decltype(std::declval<const static_val<L>&>() OP std::declval<R>()),                               \
	                decltype(std::declval<L>() OP std::declval<R>())> &&                                               \
	 std::is_same_v<decltype(std::declval<R>() OP std::declval<const static_val<L>&>()),                               \
	                decltype(std::declval<R>() OP std::declval<L>())>)

template <typename L, typename R>
constexpr bool typesMatch() {
	bool same = SAME_TYPE(+) && SAME_TYPE(-) && SAME_TYPE(*) && SAME_TYPE(/) && SAME_TYPE(==) && SAME_TYPE(!=) &&
	            SAME_TYPE(<) && SAME_TYPE(<=) && SAME_TYPE(>) && SAME_TYPE(>=);
	if constexpr (std::is_integral_v<R>) {
		same = same && SAME_TYPE(%) && SAME_TYPE(&) && SAME_TYPE(|) && SAME_TYPE(^) && SAME_TYPE(<<) && SAME_TYPE(>>);
		// two static_vals
		same = same &&
		       std::is_same_v<decltype(std::declval<const static_val<L>&>() + std::declval<const static_val<R>&>()),
		                      decltype(std::declval<L>() + std::declval<R>())> &&
		       std::is_same_v<decltype(std::declval<const static_val<L>&>() < std::declval<const static_val<R>&>()),
		                      bool> &&
		       std::is_same_v<decltype(std::declval<const static_val<L>&>() == std::declval<const static_val<R>&>()),
		                      bool>;
	}
	return same;
}
template <typename L>
constexpr bool typesMatchForAll() {
	return typesMatch<L, bool>() && typesMatch<L, char>() && typesMatch<L, int8_t>() && typesMatch<L, uint8_t>() &&
	       typesMatch<L, int16_t>() && typesMatch<L, uint16_t>() && typesMatch<L, int32_t>() &&
	       typesMatch<L, uint32_t>() && typesMatch<L, int64_t>() && typesMatch<L, uint64_t>() &&
	       typesMatch<L, long long>() && typesMatch<L, unsigned long long>() && typesMatch<L, float>() &&
	       typesMatch<L, double>();
}
static_assert(typesMatchForAll<bool>() && typesMatchForAll<char>());
static_assert(typesMatchForAll<int8_t>() && typesMatchForAll<uint8_t>());
static_assert(typesMatchForAll<int16_t>() && typesMatchForAll<uint16_t>());
static_assert(typesMatchForAll<int32_t>() && typesMatchForAll<uint32_t>());
static_assert(typesMatchForAll<int64_t>() && typesMatchForAll<uint64_t>());
static_assert(typesMatchForAll<long long>() && typesMatchForAll<unsigned long long>());

// Assignments and the prefix operators return the static_val itself, the postfix ones the old value.
static_assert(std::is_same_v<decltype(std::declval<static_val<int64_t>&>() = 1), static_val<int64_t>&>);
static_assert(std::is_same_v<decltype(std::declval<static_val<int64_t>&>() += 1), static_val<int64_t>&>);
static_assert(std::is_same_v<decltype(++std::declval<static_val<int64_t>&>()), static_val<int64_t>&>);
static_assert(std::is_same_v<decltype(--std::declval<static_val<int64_t>&>()), static_val<int64_t>&>);
static_assert(std::is_same_v<decltype(std::declval<static_val<int64_t>&>()++), int64_t>);
static_assert(std::is_same_v<decltype(std::declval<static_val<int64_t>&>()--), int64_t>);

// The value of a val is not known when the trace is recorded, so none can go into a static_val.
template <typename T, typename Arg>
concept compoundAssignable = requires(static_val<T>& s, Arg a) { s += a; };
template <typename T, typename Arg>
concept assignable = requires(static_val<T>& s, Arg a) { s = a; };
static_assert(compoundAssignable<int, int64_t> && compoundAssignable<int, double> &&
              compoundAssignable<int, static_val<uint8_t>>);
static_assert(!compoundAssignable<int, val<int>> && !compoundAssignable<int, val<bool>> &&
              !compoundAssignable<int, int*>);
static_assert(!assignable<int, val<int>>);
template <typename T, typename Arg>
concept remainderAssignable = requires(static_val<T>& s, Arg a) { s %= a; };
static_assert(remainderAssignable<int, int64_t> && !remainderAssignable<int, double>);

// ---- values ---------------------------------------------------------------------------------------------------------

template <typename T, typename R>
void checkOperators(T l, R r) {
	const static_val<T> s = l;
	INFO("l = " << +l << ", r = " << +r);
	CHECK((s < r) == (l < r));
	CHECK((s <= r) == (l <= r));
	CHECK((s > r) == (l > r));
	CHECK((s >= r) == (l >= r));
	CHECK((s == r) == (l == r));
	CHECK((s != r) == (l != r));
	CHECK((r < s) == (r < l));
	CHECK((r == s) == (r == l));
	CHECK((r != s) == (r != l));
	if constexpr (std::is_unsigned_v<decltype(l + r)> || std::is_floating_point_v<R> || sizeof(l + r) == 8) {
		CHECK((s + r) == (l + r));
		if constexpr (std::is_floating_point_v<R>) {
			CHECK((r - s) == (r - l));
		} else if (decltype(r - l) difference; !__builtin_sub_overflow(r, l, &difference)) {
			CHECK((r - s) == difference);
		}
	}
	if constexpr (std::is_integral_v<R>) {
		const static_val<R> t = r;
		CHECK((s & r) == (l & r));
		CHECK((s < t) == (l < r));
		CHECK((s == t) == (l == r));
		CHECK((t != s) == (r != l));
	}
}

template <typename T, typename R>
void checkCompound(T l, R r) {
	INFO("l = " << +l << ", r = " << +r);
#define COMPOUND(OP)                                                                                                   \
	{                                                                                                                  \
		static_val<T> s = l;                                                                                           \
		T expected = l;                                                                                                \
		s OP r;                                                                                                        \
		expected OP r;                                                                                                 \
		CHECK(static_cast<T>(s) == expected);                                                                          \
	}
	COMPOUND(+=)
	COMPOUND(-=)
	COMPOUND(*=)
	COMPOUND(/=)
	if constexpr (std::is_integral_v<R>) {
		COMPOUND(%=)
		COMPOUND(&=)
		COMPOUND(|=)
		COMPOUND(^=)
		COMPOUND(<<=)
		COMPOUND(>>=)
		static_val<T> s = l;
		T expected = l;
		s += static_val<R>(r);
		expected += r;
		CHECK(static_cast<T>(s) == expected);
	}
#undef COMPOUND
}

// ---- traced code ----------------------------------------------------------------------------------------------------

// Every loop is unrolled: the counter and the bound have different types, and the steps are compound assignments.
val<int64_t> countersOfEveryType(val<int64_t> x) {
	val<int64_t> sum = 0;
	std::vector<int> four(4);
	for (static_val<int64_t> i = 0; i < 4; ++i) {
		sum = sum * 3 + x + i;
	}
	for (static_val<uint8_t> i = 0; i < 4L; i += 2) {
		sum = sum * 3 - i;
	}
	for (static_val<size_t> i = 10; i > 4u; i -= 3) {
		sum ^= i;
	}
	for (static_val<int> i = 1; i < 100LL; i *= 4) {
		sum += x * i;
	}
	for (static_val<int16_t> i = 64; i != 0; i >>= 2) {
		sum += i;
	}
	for (static_val<uint64_t> i = 0; i < four.size(); i++) {
		sum += four[i] + i;
	}
	return sum;
}

int64_t countersOfEveryTypeReference(int64_t x) {
	int64_t sum = 0;
	for (int64_t i = 0; i < 4; ++i) {
		sum = sum * 3 + x + i;
	}
	for (int64_t i = 0; i < 4; i += 2) {
		sum = sum * 3 - i;
	}
	for (int64_t i = 10; i > 4; i -= 3) {
		sum ^= i;
	}
	for (int64_t i = 1; i < 100; i *= 4) {
		sum += x * i;
	}
	for (int64_t i = 64; i != 0; i >>= 2) {
		sum += i;
	}
	return sum + 6;
}

// The value a static_val has when it is assigned to a val, converted to the type of the val.
template <typename T>
val<T> assignedFromStaticVal(val<T> x, val<T*> out) {
	static_val<int64_t> s = 40;
	val<T> y = x;
	y = s;
	s += 1; // y keeps the value s had
	*out = x;
	x = s;
	val<T> z(s);
	return y + x + z;
}

val<int32_t> assignedInALoop(val<int32_t> x) {
	val<int32_t> last = x;
	for (static_val<uint16_t> i = 1; i <= 5; ++i) {
		if (x > i) {
			last = i;
		}
	}
	return last;
}

} // namespace

TEST_CASE("static_val: operators with another type") {
	checkOperators<int64_t>(5, 9);
	checkOperators<int64_t>(int64_t {1} << 40, 9);
	checkOperators<int32_t>(1, int64_t {1} << 40);
	checkOperators<int32_t>(-1, 1U);
	checkOperators<int32_t>(-1, uint64_t {1});
	checkOperators<int32_t>(3, 2.5);
	checkOperators<int32_t>(3, 2.5f);
	checkOperators<int8_t>(-128, uint8_t {128});
	checkOperators<uint8_t>(200, 100);
	checkOperators<uint8_t>(200, 100U);
	checkOperators<uint16_t>(0, -1);
	checkOperators<uint32_t>(0, -1);
	checkOperators<uint64_t>(std::numeric_limits<uint64_t>::max(), -1);
	checkOperators<uint64_t>(std::numeric_limits<uint64_t>::max(), 1);
	checkOperators<int64_t>(std::numeric_limits<int64_t>::min(), uint8_t {1});
	checkOperators<bool>(true, 1);
	checkOperators<bool>(true, true);
	checkOperators<bool>(true, false);
	checkOperators<bool>(false, 0L);
	checkOperators<bool>(true, 2U);

	// the sum has the promoted type, the operand is not converted to that of the static_val
	const static_val<uint8_t> narrow = 200;
	CHECK(narrow + 100 == 300);
	const static_val<int32_t> one = 1;
	CHECK(one + (int64_t {1} << 40) == (int64_t {1} << 40) + 1);
	CHECK(one + 0.5 == 1.5);
}

TEST_CASE("static_val: compound assignment") {
	checkCompound<int8_t>(100, 3);
	checkCompound<uint8_t>(200, 3);
	checkCompound<uint8_t>(3, int64_t {5});
	checkCompound<int16_t>(-300, int8_t {7});
	checkCompound<uint16_t>(60000, 2U);
	checkCompound<int32_t>(-17, uint8_t {4});
	checkCompound<uint32_t>(4000000000U, 5);
	checkCompound<int64_t>(-(int64_t {1} << 40), 3);
	checkCompound<uint64_t>(std::numeric_limits<uint64_t>::max(), 3U);
	checkCompound<int32_t>(7, 1.5);
	checkCompound<int64_t>(7, 0.75f);

	static_val<int> chained = 2;
	(chained += 3) *= 4;
	CHECK(static_cast<int>(chained) == 20);
	++(++chained);
	CHECK(static_cast<int>(chained) == 22);
	--(--chained);
	(chained = 5) -= 1;
	CHECK(static_cast<int>(chained) == 4);
	chained += chained;
	CHECK(static_cast<int>(chained) == 8);
	chained -= chained;
	CHECK(static_cast<int>(chained) == 0);
	static_val<uint8_t> wraps = 255;
	CHECK(wraps++ == 255);
	CHECK(static_cast<uint8_t>(wraps) == 0);
	--wraps;
	CHECK(static_cast<uint8_t>(wraps) == 255);
}

TEST_CASE("static_val: loop counters of every type") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(countersOfEveryType);
		for (const int64_t x : {int64_t {0}, int64_t {7}, int64_t {-3}, int64_t {1} << 33}) {
			CHECK(f(x) == countersOfEveryTypeReference(x));
		}
	});
}

template <typename T>
void checkAssignedFromStaticVal(NautilusEngine& engine) {
	auto f = engine.registerFunction(assignedFromStaticVal<T>);
	T out = 0;
	CHECK(f(T {3}, &out) == T {122});
	CHECK(out == T {3});
}

TEST_CASE("static_val: assignment to a val") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAssignedFromStaticVal<int8_t>(engine);
		checkAssignedFromStaticVal<uint16_t>(engine);
		checkAssignedFromStaticVal<int32_t>(engine);
		checkAssignedFromStaticVal<uint64_t>(engine);
		checkAssignedFromStaticVal<float>(engine);
		checkAssignedFromStaticVal<double>(engine);
		auto loop = engine.registerFunction(assignedInALoop);
		CHECK(loop(1) == 1);
		CHECK(loop(4) == 3);
		CHECK(loop(9) == 5);
	});
	// converted as in C++
	val<uint8_t> narrow = 0;
	narrow = static_val<int32_t>(0x1FF);
	CHECK(nautilus::details::RawValueResolver<uint8_t>::getRawValue(narrow) == 0xFF);
	val<float> rounded = 0.0f;
	rounded = static_val<int64_t>(16777217);
	CHECK(nautilus::details::RawValueResolver<float>::getRawValue(rounded) == 16777216.0f);
}

TEST_CASE("static_val: assigned to a val<bool>", "[static]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto last = engine.registerFunction(+[](val<bool> x) {
			for (static_val<int> i = 2; i >= 0; --i) {
				x = i;
			}
			return x;
		});
		CHECK(last(true) == false);
		auto assigned = engine.registerFunction(+[](val<bool> x) {
			static_val<bool> on = true;
			x = on;
			return x;
		});
		CHECK(assigned(false) == true);
	});
}

} // namespace nautilus::engine
