// `a << b` and `a >> b` have the promoted type of `a` alone, whatever the type of `b` is, and wrap at its width (NIR
// spec D10/D11). These tests shift a val by a val amount of the same, a narrower and a wider type, for every width and
// signedness of the shifted value, on every backend, and compare with plain C++. The amounts stay below the width of
// the promoted type: C++ does not define the others, and masking them is the business of the NIR tests.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace nautilus::engine {

namespace {

template <typename T, typename A>
void shiftKernel(val<T> x, val<A> amount, val<int64_t*> out) {
	out[0] = static_cast<val<int64_t>>(x << amount);
	out[1] = static_cast<val<int64_t>>(x >> amount);
}

template <typename T, typename A>
void checkShifts(NautilusEngine& engine) {
	using Promoted = decltype(+std::declval<T>());
	using UnsignedPromoted = std::make_unsigned_t<Promoted>;
	constexpr int bits = sizeof(Promoted) * 8;
	auto f = engine.registerFunction(&shiftKernel<T, A>);

	std::vector<T> values;
	for (long long v : {0LL, 1LL, -1LL, 2LL, 3LL, 100LL, -100LL, 127LL, -128LL, 255LL, 0x5555LL, 0x7fffLL, -0x8000LL,
	                    0xffffLL, 0x55555555LL, 0x7fffffffLL, -0x80000000LL, 0xffffffffLL, 0x7fffffffffffffffLL}) {
		values.push_back(static_cast<T>(v));
	}
	values.push_back(std::numeric_limits<T>::min());
	values.push_back(std::numeric_limits<T>::max());

	for (const T x : values) {
		for (int k = 0; k < bits; ++k) {
			const auto amount = static_cast<A>(k);
			std::array<int64_t, 2> got {};
			f(x, amount, got.data());
			// the left shift in the unsigned type: wrapping is what is defined of it
			const auto left = static_cast<Promoted>(static_cast<UnsignedPromoted>(static_cast<Promoted>(x)) << k);
			const auto right = static_cast<Promoted>(static_cast<Promoted>(x) >> k);
			INFO("x = " << +x << ", amount = " << k << ", x is " << typeid(T).name() << ", amount is "
			            << typeid(A).name());
			CHECK(got[0] == static_cast<int64_t>(left));
			CHECK(got[1] == static_cast<int64_t>(right));
		}
	}
}

template <typename T>
void checkAllAmounts(NautilusEngine& engine) {
	checkShifts<T, T>(engine);
	checkShifts<T, int32_t>(engine);
	checkShifts<T, uint8_t>(engine);
	checkShifts<T, int64_t>(engine);
	checkShifts<T, uint64_t>(engine);
}

} // namespace

TEST_CASE("Shifts: narrow shifted values") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int8_t>(engine);
		checkAllAmounts<uint8_t>(engine);
		checkAllAmounts<int16_t>(engine);
		checkAllAmounts<uint16_t>(engine);
	});
}

// An int32_t shifted out of its 32 bits keeps 32 bits.
TEST_CASE("Shifts: 32-bit shifted values wrap") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int32_t>(engine);
		checkAllAmounts<uint32_t>(engine);
	});
}

TEST_CASE("Shifts: 64-bit shifted values") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkAllAmounts<int64_t>(engine);
		checkAllAmounts<uint64_t>(engine);
	});
}

namespace {

// In C++ the operands of a shift are promoted separately and the result has the promoted type of the left operand:
// the right operand never changes the signedness or the width of the value that is shifted.

val<int32_t> shiftRightSignedByUnsigned(val<int32_t> x, val<uint32_t> n) {
	return x >> n;
}

val<int64_t> shiftRightSigned64ByUnsigned64(val<int64_t> x, val<uint64_t> n) {
	return x >> n;
}

val<int64_t> shiftRightSignedBySizeThenWiden(val<int32_t> x, val<size_t> n) {
	return static_cast<val<int64_t>>(x >> n);
}

val<uint64_t> shiftLeftUnsignedBySigned64ThenWiden(val<uint32_t> x, val<int64_t> n) {
	return static_cast<val<uint64_t>>(x << n);
}

val<int64_t> shiftLeftSignedBySigned64ThenWiden(val<int32_t> x, val<int64_t> n) {
	return static_cast<val<int64_t>>(x << n);
}

// The amount must be narrowed to the promoted type of a narrower left operand.
val<int32_t> shiftRightInt8ByUnsigned64(val<int8_t> x, val<uint64_t> n) {
	return x >> n;
}

val<int32_t> shiftRightSignedByUnsigned8(val<int32_t> x, val<uint8_t> n) {
	return x >> n;
}

val<int32_t> shiftRightCompoundByUnsigned64(val<int32_t> x, val<uint64_t> n) {
	x >>= n;
	return x;
}

// A literal follows the same rule: on the left it decides the type of the shift, on the right it does not.
val<uint64_t> shiftLeftLiteralUnsigned64BySigned(val<int32_t> n) {
	return uint64_t {1} << n;
}

val<int64_t> shiftRightLiteralSignedByUnsignedThenWiden(val<uint32_t> n) {
	return static_cast<val<int64_t>>(int32_t {-8} >> n);
}

val<uint64_t> shiftLeftLiteralUnsignedByUnsigned64ThenWiden(val<uint64_t> n) {
	return static_cast<val<uint64_t>>(0x80000000u << n);
}

val<int32_t> shiftRightSignedByLiteralUnsigned64(val<int32_t> x) {
	return x >> uint64_t {1};
}

template <typename Left, typename Right>
using shift_left_t = decltype(std::declval<Left>() << std::declval<Right>());

static_assert(std::is_same_v<shift_left_t<uint64_t, val<int32_t>>, val<uint64_t>>);
static_assert(std::is_same_v<shift_left_t<uint32_t, val<int32_t>>, val<uint32_t>>);
static_assert(std::is_same_v<shift_left_t<int32_t, val<uint32_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<int32_t, val<uint64_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<uint8_t, val<uint64_t>>, val<int32_t>>);
static_assert(std::is_same_v<shift_left_t<val<int32_t>, uint64_t>, val<int32_t>>);

} // namespace

TEST_CASE("Shift result keeps the type of the left operand") {
	nautilus::testing::forEachBackend([](engine::NautilusEngine& engine) {
		SECTION("int32 >> uint32") {
			auto f = engine.registerFunction(shiftRightSignedByUnsigned);
			REQUIRE(f(-8, 1u) == (-8 >> 1u));
			REQUIRE(f(INT32_MIN, 31u) == (INT32_MIN >> 31u));
			REQUIRE(f(100, 2u) == (100 >> 2u));
		}
		SECTION("int64 >> uint64") {
			auto f = engine.registerFunction(shiftRightSigned64ByUnsigned64);
			REQUIRE(f(int64_t {-8}, uint64_t {1}) == (int64_t {-8} >> uint64_t {1}));
			REQUIRE(f(INT64_MIN, uint64_t {63}) == (INT64_MIN >> uint64_t {63}));
		}
		SECTION("int32 >> size_t, widened") {
			auto f = engine.registerFunction(shiftRightSignedBySizeThenWiden);
			REQUIRE(f(-8, size_t {1}) == static_cast<int64_t>(-8 >> size_t {1}));
		}
		SECTION("uint32 << int64, widened") {
			auto f = engine.registerFunction(shiftLeftUnsignedBySigned64ThenWiden);
			REQUIRE(f(0x80000000u, int64_t {1}) == static_cast<uint64_t>(0x80000000u << int64_t {1}));
			REQUIRE(f(3u, int64_t {4}) == static_cast<uint64_t>(3u << int64_t {4}));
		}
		SECTION("int32 << int64, widened") {
			auto f = engine.registerFunction(shiftLeftSignedBySigned64ThenWiden);
			REQUIRE(f(0x40000000, int64_t {1}) == static_cast<int64_t>(int32_t(0x40000000u << 1)));
		}
		SECTION("int8 >> uint64") {
			auto f = engine.registerFunction(shiftRightInt8ByUnsigned64);
			REQUIRE(f(int8_t {-8}, uint64_t {1}) == -4);
		}
		SECTION("int32 >> uint8") {
			auto f = engine.registerFunction(shiftRightSignedByUnsigned8);
			REQUIRE(f(-8, uint8_t {1}) == -4);
		}
		SECTION("int32 >>= uint64") {
			auto f = engine.registerFunction(shiftRightCompoundByUnsigned64);
			REQUIRE(f(-8, uint64_t {1}) == -4);
		}
		SECTION("uint64 literal << int32") {
			auto f = engine.registerFunction(shiftLeftLiteralUnsigned64BySigned);
			REQUIRE(f(40) == uint64_t {1} << 40);
		}
		SECTION("int32 literal >> uint32, widened") {
			auto f = engine.registerFunction(shiftRightLiteralSignedByUnsignedThenWiden);
			REQUIRE(f(1u) == -4);
		}
		SECTION("uint32 literal << uint64, widened") {
			auto f = engine.registerFunction(shiftLeftLiteralUnsignedByUnsigned64ThenWiden);
			REQUIRE(f(uint64_t {1}) == 0);
		}
		SECTION("int32 >> uint64 literal") {
			auto f = engine.registerFunction(shiftRightSignedByLiteralUnsigned64);
			REQUIRE(f(-8) == -4);
		}
	});
}

// ---- operands that are not a plain val of a plain integer
// ------------------------------------------------------------
//
// Every body below is instantiated twice: with vals, which is the kernel, and with the plain C++ types, which is what
// the kernel has to compute. No amount reaches the width of the promoted type.

namespace {

template <typename T>
val<int64_t> widen(const val<T>& value) {
	return static_cast<val<int64_t>>(value);
}
template <typename T>
    requires(std::is_integral_v<T>)
int64_t widen(T value) {
	return static_cast<int64_t>(value);
}

template <typename T>
using Plain = T;
template <typename T>
using Traced = val<T>;
template <typename T>
using TracedStatic = static_val<T>;

constexpr size_t maxResults = 8;
using Results = std::array<int64_t, maxResults>;

template <typename T>
std::vector<T> shiftedValues() {
	return {T {0},
	        T {1},
	        T {3},
	        static_cast<T>(-8),
	        static_cast<T>(0x55),
	        std::numeric_limits<T>::min(),
	        std::numeric_limits<T>::max()};
}

// The result of `a << b` and `a >> b` in C++, for every mix of raw and traced operands.
template <typename L, typename R>
constexpr bool shiftTypesMatch() {
	using Left = decltype(std::declval<L>() << std::declval<R>());
	using Right = decltype(std::declval<L>() >> std::declval<R>());
	return std::is_same_v<decltype(std::declval<val<L>>() << std::declval<val<R>>()), val<Left>> &&
	       std::is_same_v<decltype(std::declval<val<L>>() << std::declval<R>()), val<Left>> &&
	       std::is_same_v<decltype(std::declval<L>() << std::declval<val<R>>()), val<Left>> &&
	       std::is_same_v<decltype(std::declval<static_val<L>>() << std::declval<val<R>>()), val<Left>> &&
	       std::is_same_v<decltype(std::declval<val<L>>() << std::declval<static_val<R>>()), val<Left>> &&
	       std::is_same_v<decltype(std::declval<val<L>>() >> std::declval<val<R>>()), val<Right>> &&
	       std::is_same_v<decltype(std::declval<val<L>>() >> std::declval<R>()), val<Right>> &&
	       std::is_same_v<decltype(std::declval<L>() >> std::declval<val<R>>()), val<Right>> &&
	       std::is_same_v<decltype(std::declval<static_val<L>>() >> std::declval<val<R>>()), val<Right>> &&
	       std::is_same_v<decltype(std::declval<val<L>>() >> std::declval<static_val<R>>()), val<Right>>;
}
template <typename L, typename... Rs>
constexpr bool shiftTypesMatchForAll() {
	return (shiftTypesMatch<L, Rs>() && ...);
}
template <typename... Ts>
constexpr bool allShiftTypesMatch() {
	return (shiftTypesMatchForAll<Ts, Ts...>() && ...);
}
static_assert(allShiftTypesMatch<int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t, int64_t, uint64_t>());

// `x <<= n` shifts in the promoted type and converts back to the type of x.
template <typename X, typename N, typename Out>
void compoundBody(X x, N n, Out out) {
	X left = x;
	left <<= n;
	out[0] = widen(left);
	X right = x;
	right >>= n;
	out[1] = widen(right);
	X both = x;
	both <<= n;
	both >>= n;
	out[2] = widen(both);
}

template <typename T, typename A>
void checkCompound(NautilusEngine& engine) {
	auto f = engine.registerFunction(&compoundBody<val<T>, val<A>, val<int64_t*>>);
	for (const T x : shiftedValues<T>()) {
		for (int k = 0; k < static_cast<int>(sizeof(+x) * 8); ++k) {
			Results got {}, expected {};
			f(x, static_cast<A>(k), got.data());
			compoundBody<T, A, int64_t*>(x, static_cast<A>(k), expected.data());
			INFO("x = " << +x << ", amount = " << k << ", x is " << typeid(T).name() << ", amount is "
			            << typeid(A).name());
			REQUIRE(got == expected);
		}
	}
}

// An operand C++ knows while it traces: a literal (Static = Plain) or a static_val.
template <typename T, typename C, C Value, template <typename> typename Static, typename X, typename Out>
void knownOperandBody(X x, X n, Out out) {
	const Static<C> amount = static_cast<C>(sizeof(C) * 8 - 3 < 29 ? sizeof(C) * 8 - 3 : 29);
	out[0] = widen(x << amount);
	out[1] = widen(x >> amount);
	const Static<C> shifted = Value;
	out[2] = widen(shifted << n);
	out[3] = widen(shifted >> n);
}

template <typename T, typename C, C Value>
void checkKnownOperand(NautilusEngine& engine) {
	auto literal = engine.registerFunction(&knownOperandBody<T, C, Value, Plain, val<T>, val<int64_t*>>);
	auto staticVal = engine.registerFunction(&knownOperandBody<T, C, Value, TracedStatic, val<T>, val<int64_t*>>);
	for (const T x : shiftedValues<T>()) {
		for (const int k : {0, 1, 7, 31}) {
			Results gotLiteral {}, gotStatic {}, expected {};
			literal(x, static_cast<T>(k), gotLiteral.data());
			staticVal(x, static_cast<T>(k), gotStatic.data());
			knownOperandBody<T, C, Value, Plain, T, int64_t*>(x, static_cast<T>(k), expected.data());
			INFO("x = " << +x << ", amount = " << k << ", x is " << typeid(T).name() << ", the known operand is "
			            << typeid(C).name());
			REQUIRE(gotLiteral == expected);
			REQUIRE(gotStatic == expected);
		}
	}
}

template <typename T>
void checkKnownOperands(NautilusEngine& engine) {
	checkKnownOperand<T, int8_t, int8_t {-8}>(engine);
	checkKnownOperand<T, uint8_t, uint8_t {0x81}>(engine);
	checkKnownOperand<T, int32_t, int32_t {-8}>(engine);
	checkKnownOperand<T, uint32_t, uint32_t {0x80000001u}>(engine);
	checkKnownOperand<T, int64_t, std::numeric_limits<int64_t>::min() + 5>(engine);
	checkKnownOperand<T, uint64_t, uint64_t {0x8000000000000001u}>(engine);
}

template <typename Bool, typename X, typename N, typename Out>
void boolBody(Bool b, X x, N n, Out out) {
	out[0] = widen(b << n);
	out[1] = widen(b >> n);
	out[2] = widen(x << b);
	out[3] = widen(x >> b);
	out[4] = widen(true << n);
	out[5] = widen(x << true);
	out[6] = widen(x >> true);
	out[7] = widen(b << b);
}

// The amount is an element of an array, which the operators take where it converts to the type of the shifted value.
template <typename X, typename Elements, typename Out>
void elementBody(X x, Elements amounts, Out out) {
	out[0] = widen(x << amounts[0]);
	out[1] = widen(x >> amounts[0]);
	out[2] = widen(x << amounts[1]);
	out[3] = widen(x >> amounts[1]);
}

template <typename T>
void checkElements(NautilusEngine& engine) {
	auto f = engine.registerFunction(&elementBody<val<T>, val<T*>, val<int64_t*>>);
	for (const T x : shiftedValues<T>()) {
		for (const int k : {0, 1, 7, 31}) {
			Results got {}, expected {};
			std::array<T, 2> amounts {static_cast<T>(k), T {5}};
			f(x, amounts.data(), got.data());
			elementBody<T, T*, int64_t*>(x, amounts.data(), expected.data());
			INFO("x = " << +x << ", amount = " << k << ", the type is " << typeid(T).name());
			REQUIRE(got == expected);
		}
	}
}

// Both operands are constants of the trace, so that the compiler evaluates the shift.
template <template <typename> typename Value, typename T, typename A, typename Out>
void constantBody(Out out) {
	constexpr int last = static_cast<int>(sizeof(decltype(+T {})) * 8) - 1;
	const Value<T> low = std::numeric_limits<T>::min();
	const Value<T> high = std::numeric_limits<T>::max();
	const Value<A> one = A {1};
	const Value<A> all = static_cast<A>(last);
	out[0] = widen(low << one);
	out[1] = widen(low >> one);
	out[2] = widen(high << one);
	out[3] = widen(high >> one);
	out[4] = widen(low << all);
	out[5] = widen(low >> all);
	out[6] = widen(high << all);
	out[7] = widen(high >> all);
}

template <typename T, typename A>
void checkConstants(NautilusEngine& engine) {
	Results got {}, expected {};
	engine.registerFunction (&constantBody<Traced, T, A, val<int64_t*>>)(got.data());
	constantBody<Plain, T, A, int64_t*>(expected.data());
	INFO("x is " << typeid(T).name() << ", amount is " << typeid(A).name());
	REQUIRE(got == expected);
}

// Shifts by constants that follow each other. The sum of the amounts can reach the width, where a single shift by the
// sum would be masked: `(x << 20) << 20` is 0 and not `x << 8`.
template <int First, int Second, typename X, typename Out>
void chainBody(X x, Out out) {
	out[0] = widen((x << First) << Second);
	out[1] = widen((x >> First) >> Second);
	out[2] = widen((x << First) >> First);
	out[3] = widen((x >> First) << First);
	out[4] = widen((x << First) >> Second);
	out[5] = widen((x >> First) << Second);
}

template <typename T, int First, int Second>
void checkChain(NautilusEngine& engine) {
	auto f = engine.registerFunction(&chainBody<First, Second, val<T>, val<int64_t*>>);
	for (const T x : shiftedValues<T>()) {
		Results got {}, expected {};
		f(x, got.data());
		chainBody<First, Second, T, int64_t*>(x, expected.data());
		INFO("x = " << +x << ", amounts " << First << " and " << Second << ", x is " << typeid(T).name());
		REQUIRE(got == expected);
	}
}

template <typename T>
void checkChains(NautilusEngine& engine) {
	constexpr int bits = sizeof(decltype(+T {})) * 8;
	checkChain<T, 3, 5>(engine);
	checkChain<T, bits / 2, bits / 2>(engine);
	checkChain<T, bits / 2 + 4, bits / 2 + 4>(engine);
	checkChain<T, bits - 1, bits - 1>(engine);
	checkChain<T, bits - 8, bits - 8>(engine);
}

} // namespace

TEST_CASE("Shifts: compound assignment") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkCompound<int8_t, uint64_t>(engine);
		checkCompound<uint8_t, int32_t>(engine);
		checkCompound<int16_t, uint8_t>(engine);
		checkCompound<uint16_t, int64_t>(engine);
		checkCompound<int32_t, uint32_t>(engine);
		checkCompound<uint32_t, int64_t>(engine);
		checkCompound<int64_t, uint8_t>(engine);
		checkCompound<uint64_t, int32_t>(engine);
	});
}

TEST_CASE("Shifts: literals and static_vals") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkKnownOperands<int8_t>(engine);
		checkKnownOperands<uint32_t>(engine);
		checkKnownOperands<int32_t>(engine);
		checkKnownOperands<uint64_t>(engine);
	});
}

// The literal stays a constant of its own type, and the shift traces the cast.
TEST_CASE("Shifts: literals and static_vals without folding") {
	nautilus::testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    checkKnownOperands<uint8_t>(engine);
		    checkKnownOperands<int32_t>(engine);
		    checkKnownOperands<int64_t>(engine);
	    },
	    true, [](Options& options) { options.setOption("engine.foldStaticConstants", false); });
}

TEST_CASE("Shifts: bool operands") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(&boolBody<val<bool>, val<int32_t>, val<uint64_t>, val<int64_t*>>);
		for (const bool b : {false, true}) {
			for (const int32_t x : shiftedValues<int32_t>()) {
				for (const uint64_t n : {0, 1, 7, 31}) {
					Results got {}, expected {};
					f(b, x, n, got.data());
					boolBody<bool, int32_t, uint64_t, int64_t*>(b, x, n, expected.data());
					INFO("b = " << b << ", x = " << x << ", n = " << n);
					REQUIRE(got == expected);
				}
			}
		}
	});
}

TEST_CASE("Shifts: amounts that are array elements") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkElements<int8_t>(engine);
		checkElements<uint16_t>(engine);
		checkElements<int32_t>(engine);
		checkElements<uint32_t>(engine);
		checkElements<int64_t>(engine);
	});
}

TEST_CASE("Shifts: constants of the trace") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkConstants<int8_t, uint64_t>(engine);
		checkConstants<uint8_t, int64_t>(engine);
		checkConstants<int16_t, uint8_t>(engine);
		checkConstants<uint16_t, uint32_t>(engine);
		checkConstants<int32_t, uint64_t>(engine);
		checkConstants<uint32_t, int64_t>(engine);
		checkConstants<int64_t, uint8_t>(engine);
		checkConstants<uint64_t, int32_t>(engine);
	});
}

TEST_CASE("Shifts: chains of constant amounts") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkChains<int8_t>(engine);
		checkChains<uint16_t>(engine);
		checkChains<int32_t>(engine);
		checkChains<uint32_t>(engine);
		checkChains<int64_t>(engine);
		checkChains<uint64_t>(engine);
	});
}

} // namespace nautilus::engine
