#include "ProgramTest.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <limits>
#include <nautilus/Engine.hpp>
#include <nautilus/builtin/overflow/overflow.hpp>
#include <nautilus/builtin/plugin.hpp>

namespace {
using nautilus::val;
using nautilus::testing::Stage;
namespace builtin = nautilus::builtin;

// Each kernel returns the wrapped result (written through `slot`) and writes the overflow flag to `flag`.
template <class T, val<bool> (*OP)(val<T>, val<T>, val<T*>)>
val<T> checked(val<T> a, val<T> b, val<T*> slot, val<bool*> flag) {
	val<bool> o = OP(a, b, slot);
	*flag = o;
	return *slot;
}

template <val<bool> (*OP)(val<const void*>, val<const void*>, val<void*>)>
val<bool> checkedWide(val<const void*> a, val<const void*> b, val<void*> out) {
	return OP(a, b, out);
}

// The runtime helpers called by name, as code written for the intrinsics does. MLIR replaces the calls.
template <class T, bool (*FN)(T, T, T*) noexcept>
val<bool> callOf(val<T> a, val<T> b, val<T*> slot) {
	return nautilus::invoke(FN, a, b, slot);
}
template <bool (*FN)(const void*, const void*, void*) noexcept>
val<bool> wideCallOf(val<const void*> a, val<const void*> b, val<void*> out) {
	return nautilus::invoke(FN, a, b, out);
}

// The flag feeding control flow (what kernels do: count overflowing rows).
val<int64_t> countOverflows(val<int64_t*> xs, val<int64_t> n, val<int64_t> factor, val<int64_t*> slot) {
	val<int64_t> overflows(0);
	for (val<int64_t> i(0); i < n; i = i + val<int64_t>(1)) {
		if (builtin::mul_overflow(*(xs + i), factor, slot)) {
			overflows = overflows + val<int64_t>(1);
		}
	}
	return overflows;
}

template <class T, class F, class R>
void expectScalar(F& fn, T a, T b, R reference) {
	T expected;
	bool expectedOverflow = reference(a, b, &expected);
	bool flag = false;
	T slot = 0;
	T got = fn(a, b, &slot, &flag);
	REQUIRE(flag == expectedOverflow);
	REQUIRE(got == expected);
}

template <class T, val<bool> (*ADD)(val<T>, val<T>, val<T*>) = builtin::add_overflow,
          val<bool> (*SUB)(val<T>, val<T>, val<T*>) = builtin::sub_overflow,
          val<bool> (*MUL)(val<T>, val<T>, val<T*>) = builtin::mul_overflow>
void exerciseScalar(Stage& stage) {
	auto add = stage.registerFunction(checked<T, ADD>);
	auto sub = stage.registerFunction(checked<T, SUB>);
	auto mul = stage.registerFunction(checked<T, MUL>);
	constexpr T MAX = std::numeric_limits<T>::max();
	constexpr T MIN = std::numeric_limits<T>::min();
	// around the square roots of the limits, where products start to overflow
	constexpr T ROOT = sizeof(T) == 8 ? T(3037000500LL) : T(46341);
	const T values[] = {0, 1, -1, 2, 7, -9, MAX, MIN, MAX / 2, MIN / 2, ROOT, T(-ROOT), T(ROOT - 1)};
	for (T a : values) {
		for (T b : values) {
			expectScalar(add, a, b, [](T x, T y, T* r) { return __builtin_add_overflow(x, y, r); });
			expectScalar(sub, a, b, [](T x, T y, T* r) { return __builtin_sub_overflow(x, y, r); });
			expectScalar(mul, a, b, [](T x, T y, T* r) { return __builtin_mul_overflow(x, y, r); });
		}
	}
}

__extension__ typedef __int128 i128;
__extension__ typedef unsigned __int128 u128;

using WideOperation = val<bool> (*)(val<const void*>, val<const void*>, val<void*>);
template <WideOperation ADD = builtin::add_overflow_i128, WideOperation SUB = builtin::sub_overflow_i128,
          WideOperation MUL = builtin::mul_overflow_i128>
void exerciseWide(Stage& stage) {
	auto add = stage.registerFunction(checkedWide<ADD>);
	auto sub = stage.registerFunction(checkedWide<SUB>);
	auto mul = stage.registerFunction(checkedWide<MUL>);
	const i128 MAX = static_cast<i128>((static_cast<u128>(1) << 127) - 1);
	const i128 MIN = -MAX - 1;
	const i128 values[] = {
	    0, 1, -1, 10, -77, MAX, MIN, MAX / 3, static_cast<i128>(1) << 64, -(static_cast<i128>(1) << 63)};
	for (i128 a : values) {
		for (i128 b : values) {
			// unaligned operands and result
			alignas(16) char buf[64];
			std::memcpy(buf + 1, &a, 16);
			std::memcpy(buf + 19, &b, 16);
			auto check = [&](auto& fn, auto reference) {
				i128 expected;
				bool expectedOverflow = reference(a, b, &expected);
				bool flag = fn((const void*) (buf + 1), (const void*) (buf + 19), (void*) (buf + 37));
				i128 got;
				std::memcpy(&got, buf + 37, 16);
				REQUIRE(flag == expectedOverflow);
				REQUIRE(got == expected);
			};
			check(add, [](i128 x, i128 y, i128* r) { return __builtin_add_overflow(x, y, r); });
			check(sub, [](i128 x, i128 y, i128* r) { return __builtin_sub_overflow(x, y, r); });
			check(mul, [](i128 x, i128 y, i128* r) { return __builtin_mul_overflow(x, y, r); });
		}
	}
}

void exercise(Stage& stage) {
	exerciseScalar<int32_t>(stage);
	exerciseScalar<int64_t>(stage);
	exerciseWide<>(stage);
	auto count = stage.registerFunction(countOverflows);
	int64_t xs[] = {1, 1LL << 40, -(1LL << 40), 3, INT64_MAX, 0};
	int64_t slot = 0;
	REQUIRE(count(xs, (int64_t) 6, (int64_t) (1LL << 30), &slot) == 3);
}
} // namespace

TEST_CASE("overflow: every backend", "[overflow]") {
	// the evaluator does not know the operations of the plugin
	nautilus::testing::forEachStage(exercise, {.evaluator = false});
}

TEST_CASE("overflow: through the fallbacks, and with every operation kept", "[overflow]") {
	nautilus::testing::forEachStage(exercise, {.interpreter = false, .evaluator = false, .tweak = [](auto& options) {
		                                           options.setOption("mlir.enableIntrinsics", false);
		                                           options.setOption("ir.expandExtensions", false);
		                                           options.setOption("ir.extensionTraits", false);
	                                           }});
}

TEST_CASE("overflow: calls of the runtime helpers", "[overflow]") {
	namespace impl = builtin::detail;
	nautilus::testing::forEachStage([](Stage& stage) {
		exerciseScalar<int32_t, callOf<int32_t, impl::add_overflow_i32_impl>,
		               callOf<int32_t, impl::sub_overflow_i32_impl>, callOf<int32_t, impl::mul_overflow_i32_impl>>(
		    stage);
		exerciseScalar<int64_t, callOf<int64_t, impl::add_overflow_i64_impl>,
		               callOf<int64_t, impl::sub_overflow_i64_impl>, callOf<int64_t, impl::mul_overflow_i64_impl>>(
		    stage);
		exerciseWide<wideCallOf<impl::add_overflow_i128_impl>, wideCallOf<impl::sub_overflow_i128_impl>,
		             wideCallOf<impl::mul_overflow_i128_impl>>(stage);
	});
}
