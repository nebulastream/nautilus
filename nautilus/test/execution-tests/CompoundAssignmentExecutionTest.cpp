// The compound assignments of a val<T>: their type, the operand itself on the right, the reference they return, chains,
// literals of another type, a floating-point value assigned to an integer, and loop-carried variables.
// MixedTypesExecutionTest assigns every pair of types with two runtime operands, and ShiftExecutionTest shifts. The
// kernels are instantiated with vals and with the plain C++ types, which gives the expected values.

#include "ExecutionTest.hpp"
#include "KernelResults.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

// The reference expressions convert between types on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif

namespace nautilus::engine {

namespace {

using nautilus::testing::raw_t;
using nautilus::testing::Sink;

// ---- types ----------------------------------------------------------------------------------------------------------

#define COMPOUND(OP) std::is_same_v<decltype(std::declval<val<L>&>() OP std::declval<R>()), val<L>&>

template <typename L, typename R>
constexpr bool returnsTheOperand() {
	bool same = COMPOUND(+=) && COMPOUND(-=) && COMPOUND(*=) && COMPOUND(/=);
	if constexpr (std::is_integral_v<L> && std::is_integral_v<raw_t<R>>) {
		same = same && COMPOUND(%=) && COMPOUND(&=) && COMPOUND(|=) && COMPOUND(^=) && COMPOUND(<<=) && COMPOUND(>>=);
	}
	return same;
}
template <typename L>
constexpr bool returnsTheOperandForAll() {
	return returnsTheOperand<L, L>() && returnsTheOperand<L, const val<L>&>() && returnsTheOperand<L, int>() &&
	       returnsTheOperand<L, const val<int8_t>&>() && returnsTheOperand<L, val<uint64_t>>() &&
	       returnsTheOperand<L, double>() && returnsTheOperand<L, val<float>>() && returnsTheOperand<L, bool>() &&
	       returnsTheOperand<L, static_val<int64_t>>();
}
static_assert(returnsTheOperandForAll<char>() && returnsTheOperandForAll<int8_t>());
static_assert(returnsTheOperandForAll<uint8_t>() && returnsTheOperandForAll<int16_t>());
static_assert(returnsTheOperandForAll<uint16_t>() && returnsTheOperandForAll<int32_t>());
static_assert(returnsTheOperandForAll<uint32_t>() && returnsTheOperandForAll<int64_t>());
static_assert(returnsTheOperandForAll<uint64_t>() && returnsTheOperandForAll<unsigned long long>());
static_assert(returnsTheOperandForAll<float>() && returnsTheOperandForAll<double>());

template <typename L, typename R>
concept addAssignable = requires(L l, R r) { l += r; };
static_assert(!addAssignable<const val<int>&, int>);
static_assert(!addAssignable<int&, val<int>>);

// ---- values ---------------------------------------------------------------------------------------------------------

// The operand itself on both sides, and results used as operands. No step leaves the range of the promoted type.
template <typename A, typename Out>
void selfBody(const A a, const A b, Out out) {
	constexpr bool isInteger = std::is_integral_v<raw_t<A>>;
	A x = a;
	x += x;
	out(x);
	x = a;
	x -= x;
	out(x);
	x = a;
	x *= x;
	out(x);
	x = b; // not zero
	x /= x;
	out(x);
	if constexpr (isInteger) {
		x = b;
		x %= x;
		out(x);
		x = a;
		x &= x;
		out(x);
		x |= x;
		out(x);
		x ^= x;
		out(x);
	}

	// the reference that is returned is the operand
	x = a;
	((x += b) *= A(2)) -= b;
	out(x);
	x = a;
	A& same = (x -= b);
	same += A(1);
	out(x);
	if constexpr (isInteger) {
		x = a;
		(((x |= A(1)) ^= b) &= A(0x6F)) %= A(50);
		out(x);
		((x >>= A(1)) <<= A(2)) |= A(1);
		out(x);
	}

	// a right operand that is an assignment itself
	x = a;
	A y = b;
	x += y -= x;
	out(x);
	out(y);
	A z = x = y += b;
	out(x);
	out(y);
	out(z);
	// the operands stay unchanged
	z *= A(3);
	out(a);
	out(b);
	out(y);
}

// Literals of other types: the operation is done in the common type, and the result converted back.
template <typename A, typename Out>
void literalBody(const A a, Out out) {
	A x = a;
	x += 300;
	out(x);
	x = a;
	x += 5000000000LL;
	out(x);
	x = a;
	x -= 7U;
	out(x);
	x = a;
	x *= 3L;
	out(x);
	x = a;
	x /= 3U;
	out(x);
	x = a;
	x /= uint8_t {3};
	out(x);
	x = a;
	x += 'a';
	out(x);
	x = a;
	x += true;
	out(x);
	if constexpr (std::is_integral_v<raw_t<A>>) {
		x = a;
		x %= 7U;
		out(x);
		x = a;
		x %= int64_t {-7};
		out(x);
		x = a;
		x &= 0xF0F0F0F0F0ULL;
		out(x);
		x = a;
		x |= 0x181;
		out(x);
		x = a;
		x ^= -1;
		out(x);
		x = a;
		x ^= true;
		out(x);
		x = a;
		x >>= 3ULL;
		out(x);
	} else {
		x = a;
		x += 0.1;
		out(x);
		x = a;
		x *= 0.1f;
		out(x);
		x = a;
		x -= 1e-9;
		out(x);
		x = a;
		x /= 3.0;
		out(x);
	}
}

// An integer and a floating-point value: `x += 0.75` truncates the sum, not the operand.
template <typename A, typename B, typename Out>
void floatIntoIntegerBody(const A a, const B b, Out out) {
	A x = a;
	x += b;
	out(x);
	x = a;
	x -= b;
	out(x);
	x = a;
	x *= b;
	out(x);
	x = a;
	x /= b;
	out(x);
	x = a;
	x += 0.75;
	out(x);
	x = a;
	x *= 0.5f;
	out(x);
	x += x * b;
	out(x);
}

// Loop-carried variables, assigned in the arms of a branch.
template <typename A, typename Out>
void loopBody(const A a, const A n, Out out) {
	A sum = A(0);
	A product = A(1);
	A bits = a;
	for (A i = A(0); i < n; i += A(1)) {
		sum += i;
		if (i % A(3) == A(1)) {
			product *= A(3);
			bits ^= i;
		} else {
			product -= sum;
			bits <<= A(1);
			bits |= A(1);
		}
		product %= A(11);
		bits &= A(63);
	}
	out(sum);
	out(product);
	out(bits);
}

template <typename T>
void checkSelf(NautilusEngine& engine) {
	auto f = engine.registerFunction(+[](val<T> a, val<T> b, val<int64_t*> integers, val<double*> floats) {
		selfBody<val<T>>(a, b, Sink {integers, floats});
	});
	std::vector<std::pair<T, T>> values = {{T(0), T(1)}, {T(5), T(3)}, {T(100), T(7)}, {T(7), T(100)}};
	if constexpr (std::is_signed_v<T>) {
		values.insert(values.end(), {{T(-5), T(3)}, {T(-100), T(-7)}, {T(11), T(-1)}});
	}
	if constexpr (std::is_unsigned_v<T> || (std::is_integral_v<T> && sizeof(T) == 1)) {
		values.insert(values.end(), {{std::numeric_limits<T>::max(), std::numeric_limits<T>::max()},
		                             {std::numeric_limits<T>::max(), T(1)},
		                             {std::numeric_limits<T>::min(), std::numeric_limits<T>::max()}});
	}
	if constexpr (std::is_floating_point_v<T>) {
		values.insert(values.end(), {{T(0.1), T(0.3)},
		                             {T(-0.0), T(0.5)},
		                             {std::numeric_limits<T>::max(), T(2)},
		                             {std::numeric_limits<T>::denorm_min(), std::numeric_limits<T>::denorm_min()},
		                             {std::numeric_limits<T>::infinity(), T(1)},
		                             {T(1), std::numeric_limits<T>::infinity()},
		                             {std::numeric_limits<T>::quiet_NaN(), T(1)}});
	}
	for (const auto& [first, second] : values) {
		const T a = first, b = second;
		INFO(typeid(T).name() << " a = " << +a << ", b = " << +b);
		CHECK_KERNEL(selfBody<T>(a, b, out), f, a, b);
	}
}

template <typename T>
void checkLiterals(NautilusEngine& engine) {
	auto f = engine.registerFunction(+[](val<T> a, val<int64_t*> integers, val<double*> floats) {
		literalBody<val<T>>(a, Sink {integers, floats});
	});
	std::vector<T> values = {T(0), T(1), T(20), T(100), T(127)};
	if constexpr (std::is_signed_v<T>) {
		values.insert(values.end(), {T(-1), T(-100), T(-128)});
	}
	if constexpr (!std::is_signed_v<T> || sizeof(T) < sizeof(int)) {
		values.insert(values.end(), {std::numeric_limits<T>::max(), std::numeric_limits<T>::min()});
	}
	for (const T a : values) {
		INFO(typeid(T).name() << " a = " << +a);
		CHECK_KERNEL(literalBody<T>(a, out), f, a);
	}
}

template <typename L, typename R>
void checkFloatIntoInteger(NautilusEngine& engine) {
	auto f = engine.registerFunction(+[](val<L> a, val<R> b, val<int64_t*> integers, val<double*> floats) {
		floatIntoIntegerBody<val<L>, val<R>>(a, b, Sink {integers, floats});
	});
	// every result is in the range of L, also where L is int8_t
	std::vector<std::pair<L, R>> values = {{L(10), R(2.5)}, {L(10), R(0.999)}, {L(50), R(1.1)}, {L(3), R(0.3)},
	                                       {L(0), R(0)},    {L(1), R(1)},      {L(60), R(1)}};
	if constexpr (std::is_signed_v<L>) {
		values.insert(values.end(), {{L(-10), R(2.5)}, {L(-1), R(-0.5)}, {L(7), R(-3.75)}});
	}
	if constexpr (sizeof(L) >= 4) {
		values.insert(values.end(), {{L(16777217), R(1)}, {L(2000000), R(100.25)}});
	}
	for (const auto& [first, second] : values) {
		const L a = first;
		const R b = second;
		if (b == 0) {
			continue; // a / 0 is not an integer
		}
		INFO(typeid(L).name() << " a = " << +a << ", " << typeid(R).name() << " b = " << b);
		CHECK_KERNEL((floatIntoIntegerBody<L, R>(a, b, out)), f, a, b);
	}
}

template <typename T>
void checkLoop(NautilusEngine& engine) {
	auto f = engine.registerFunction(+[](val<T> a, val<T> n, val<int64_t*> integers, val<double*> floats) {
		loopBody<val<T>>(a, n, Sink {integers, floats});
	});
	for (const T n : {T(0), T(1), T(4), T(15)}) {
		INFO(typeid(T).name() << " n = " << +n);
		CHECK_KERNEL(loopBody<T>(T(21), n, out), f, T(21), n);
	}
}

} // namespace

TEST_CASE("Compound assignment: the operand itself, returned references and chains", "[compound]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkSelf<int8_t>(engine);
		checkSelf<uint8_t>(engine);
		checkSelf<int32_t>(engine);
		checkSelf<uint32_t>(engine);
		checkSelf<int64_t>(engine);
		checkSelf<uint64_t>(engine);
		checkSelf<float>(engine);
		checkSelf<double>(engine);
	});
}

TEST_CASE("Compound assignment: literals of another type", "[compound]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkLiterals<int8_t>(engine);
		checkLiterals<uint8_t>(engine);
		checkLiterals<int16_t>(engine);
		checkLiterals<uint16_t>(engine);
		checkLiterals<int32_t>(engine);
		checkLiterals<uint32_t>(engine);
		checkLiterals<int64_t>(engine);
		checkLiterals<uint64_t>(engine);
		checkLiterals<float>(engine);
		checkLiterals<double>(engine);
	});
}

TEST_CASE("Compound assignment: a floating-point value into an integer", "[compound]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkFloatIntoInteger<int8_t, double>(engine);
		checkFloatIntoInteger<uint16_t, float>(engine);
		checkFloatIntoInteger<int32_t, float>(engine);
		checkFloatIntoInteger<int32_t, double>(engine);
		checkFloatIntoInteger<uint32_t, double>(engine);
		checkFloatIntoInteger<int64_t, float>(engine);
		checkFloatIntoInteger<uint64_t, double>(engine);
	});
}

TEST_CASE("Compound assignment: loop-carried variables", "[compound]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkLoop<int16_t>(engine);
		checkLoop<int32_t>(engine);
		checkLoop<int64_t>(engine);
	});
}

} // namespace nautilus::engine
