#include "ProgramTest.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstring>
#include <fstream>
#include <iterator>
#include <nautilus/Engine.hpp>
#include <nautilus/builtin/int128/int128.hpp>
#include <nautilus/builtin/plugin.hpp>
#include <nautilus/static.hpp>
#include <utility>
#include <vector>

namespace {
using I128 = nautilus::val<nautilus::detail::int128_t>;
using nautilus::val;
using nautilus::testing::Stage;

val<uint64_t> multiplyHigh(val<uint64_t> x) {
	I128 wide(x);
	return (wide * I128(val<uint64_t>(0), val<int64_t>(1))).high();
}
val<int64_t> signedArithmetic(val<int64_t> x) {
	I128 wide(x);
	return static_cast<val<int64_t>>((wide * I128(7)) / I128(3));
}
val<uint64_t> arithmetic(val<uint64_t> a, val<uint64_t> b) {
	I128 value = (((I128(a) + I128(b)) - I128(9)) * I128(3)) / I128(2);
	return value.low() ^ static_cast<val<uint64_t>>(value.high());
}
val<uint64_t> bitwise(val<uint64_t> a, val<uint32_t> shift) {
	I128 x(a);
	auto value = ~(-(((x << shift) | I128(0x55)) ^ (x >> shift)));
	return value.low() ^ static_cast<val<uint64_t>>(value.high());
}
val<bool> comparisons(val<int64_t> a, val<int64_t> b) {
	I128 x(a);
	I128 y(b);
	return (x < y) && (x != y) && (y > x) && (x <= y) && (y >= x);
}
val<int32_t> casts(val<int32_t> input) {
	return static_cast<val<int32_t>>(I128(input));
}
val<bool> boolCast(val<uint64_t> low, val<int64_t> high) {
	return static_cast<val<bool>>(I128(low, high));
}
val<uint64_t> memoryRoundTrip(val<void*> output, val<const void*> input) {
	auto value = I128::Load(input) + I128(1);
	value.Store(output);
	return value.high();
}
val<uint64_t> notOnly(val<uint64_t> a) {
	I128 v = ~I128(a);
	return v.low() ^ static_cast<val<uint64_t>>(v.high());
}
val<uint64_t> negOnly(val<uint64_t> a) {
	I128 v = -I128(a);
	return v.low() ^ static_cast<val<uint64_t>>(v.high());
}
val<uint64_t> constMath(val<uint64_t> a) {
	I128 c(UINT64_C(0xfedcba9876543210), INT64_C(0x123456789abcdef0));
	I128 v = (c + I128(a)) * I128(2);
	return v.low() ^ static_cast<val<uint64_t>>(v.high());
}
val<uint64_t> unsignedCtor(val<uint64_t> a) {
	nautilus::detail::uint128_t c =
	    (nautilus::detail::uint128_t) UINT64_C(0x8000000000000000) << 64 | UINT64_C(0x123456789abcdef0);
	I128 v(c);
	I128 sum = v + I128(a);
	return sum.low() ^ sum.high();
}

// D10: a zero divisor and the minimum divided by -1 throw nautilus::ArithmeticException, on every backend
val<int64_t> divide(val<int64_t> a, val<int64_t> b) {
	return static_cast<val<int64_t>>(I128(a) / I128(b));
}
val<int64_t> remainder(val<int64_t> a, val<int64_t> b) {
	return static_cast<val<int64_t>>(I128(a) % I128(b));
}
val<uint64_t> minimumDividedBy(val<int64_t> b) {
	I128 minimum(val<uint64_t>(0), val<int64_t>(INT64_MIN));
	return (minimum / I128(b)).low();
}

void exerciseDivision(Stage& stage) {
	using Catch::Matchers::ContainsSubstring;
	auto divideFn = stage.registerFunction(divide);
	auto remainderFn = stage.registerFunction(remainder);
	auto minimumFn = stage.registerFunction(minimumDividedBy);
	REQUIRE(divideFn(100, 7) == 14);
	REQUIRE(divideFn(-100, 7) == -14);
	REQUIRE(remainderFn(-100, 7) == -2);
	REQUIRE_THROWS_WITH(divideFn(1, 0), ContainsSubstring("division"));
	REQUIRE_THROWS_WITH(remainderFn(1, 0), ContainsSubstring("division"));
	REQUIRE(minimumFn(1) == 0);
	REQUIRE(minimumFn(2) == 0);
	REQUIRE_THROWS_WITH(minimumFn(-1), ContainsSubstring("division"));
	// the function is usable after a throw
	REQUIRE(divideFn(9, 3) == 3);
}

void exercise(Stage& stage) {
	auto arithmeticFn = stage.registerFunction(arithmetic);
	auto multiplyHighFn = stage.registerFunction(multiplyHigh);
	auto signedArithmeticFn = stage.registerFunction(signedArithmetic);
	auto bitwiseFn = stage.registerFunction(bitwise);
	auto comparisonsFn = stage.registerFunction(comparisons);
	auto castsFn = stage.registerFunction(casts);
	auto boolCastFn = stage.registerFunction(boolCast);
	auto memoryFn = stage.registerFunction(memoryRoundTrip);
	auto notOnlyFn = stage.registerFunction(notOnly);
	auto negOnlyFn = stage.registerFunction(negOnly);
	auto constMathFn = stage.registerFunction(constMath);
	auto unsignedCtorFn = stage.registerFunction(unsignedCtor);

	__extension__ typedef unsigned __int128 uint128;
	const uint64_t a = UINT64_C(0xfedcba9876543210);
	const uint64_t b = UINT64_C(0x123456789abcdef0);

	REQUIRE(multiplyHighFn(0x123456789ULL) == 0x123456789ULL);
	REQUIRE(signedArithmeticFn(-30) == -70);

	uint128 expectedArithmetic = ((uint128(a) + b - 9) * 3) / 2;
	REQUIRE(arithmeticFn(a, b) == (uint64_t(expectedArithmetic) ^ uint64_t(expectedArithmetic >> 64)));

	uint128 shifted = uint128(a) << 73;
	uint128 expectedBits = ~(-((shifted | 0x55) ^ (uint128(a) >> 73)));
	REQUIRE(bitwiseFn(a, 73) == (uint64_t(expectedBits) ^ uint64_t(expectedBits >> 64)));

	REQUIRE(comparisonsFn(-100, 42));
	REQUIRE_FALSE(comparisonsFn(42, -100));

	__extension__ typedef unsigned __int128 uint128;
	uint128 negA = ~(uint128) a;
	REQUIRE(notOnlyFn((uint64_t) a) == (uint64_t(negA) ^ uint64_t(negA >> 64)));
	uint128 posA = (uint128) a;
	REQUIRE(negOnlyFn((uint64_t) a) == (uint64_t(-posA) ^ uint64_t((-posA) >> 64)));

	uint128 c = ((uint128) (int64_t) INT64_C(0x123456789abcdef0) << 64) | UINT64_C(0xfedcba9876543210);
	uint128 cm = (c + posA) * 2;
	REQUIRE(constMathFn((uint64_t) a) == (uint64_t(cm) ^ uint64_t(cm >> 64)));

	nautilus::detail::uint128_t uc =
	    (nautilus::detail::uint128_t) UINT64_C(0x8000000000000000) << 64 | UINT64_C(0x123456789abcdef0);
	uint128 um = uc + posA;
	REQUIRE(unsignedCtorFn((uint64_t) a) == (uint64_t(um) ^ uint64_t(um >> 64)));

	for (int32_t value = -4096; value <= 4096; value += 127) {
		CAPTURE(value);
		REQUIRE(castsFn(value) == value);
		auto widened = static_cast<uint64_t>(static_cast<uint32_t>(value));
		REQUIRE(multiplyHighFn(widened) == widened);
	}

	alignas(16) nautilus::builtin::detail::int128_data input {UINT64_MAX, 4};
	alignas(16) nautilus::builtin::detail::int128_data output {};
	REQUIRE(memoryFn(&output, &input) == 5);
	REQUIRE(output.low == 0);
	REQUIRE(output.high == 5);

	std::array<std::byte, sizeof(input) + 2> unalignedInput {};
	std::array<std::byte, sizeof(output) + 2> unalignedOutput {};
	std::memcpy(unalignedInput.data() + 1, &input, sizeof(input));
	REQUIRE(memoryFn(unalignedOutput.data() + 1, unalignedInput.data() + 1) == 5);
	std::memcpy(&output, unalignedOutput.data() + 1, sizeof(output));
	REQUIRE(output.low == 0);
	REQUIRE(output.high == 5);
}

__extension__ typedef __int128 native;
__extension__ typedef unsigned __int128 unsignedNative;

constexpr size_t operationCount = 15;

/// Every operation, its result at `out`.
val<int32_t> everyOperation(val<const char*> in, val<uint32_t> amount, val<char*> out) {
	const auto a = I128::Load(static_cast<val<const void*>>(in));
	const auto b = I128::Load(static_cast<val<const void*>>(in + val<int64_t>(16)));
	int64_t next = 0;
	auto put = [&](const I128& value) {
		value.Store(static_cast<val<void*>>(out + val<int64_t>(16 * next++)));
	};
	put(a + b);
	put(a - b);
	put(a * b);
	put(a & b);
	put(a | b);
	put(a ^ b);
	put(~a);
	put(-a);
	put(a << amount);
	put(a >> amount);
	put(a / (b | I128(1)));
	put(a % (b | I128(1)));
	put(a);
	// with a constant operand: the algebraic simplifications
	put(((a + I128(0)) ^ I128(0)) - (b - b));
	put(I128(3) * I128(5) + (I128(7) << val<uint32_t>(65)));
	val<int32_t> flags = 0;
	if (a < b) {
		flags = flags + 1;
	}
	if (a == b) {
		flags = flags + 2;
	}
	if (a <= I128(17)) {
		flags = flags + 4;
	}
	return flags;
}

void exerciseEveryOperation(Stage& stage) {
	auto fn = stage.registerFunction(everyOperation);
	const native maximum = static_cast<native>((static_cast<unsignedNative>(1) << 127) - 1);
	const native values[] = {0,       1,           -1,          17, -1234567, static_cast<native>(UINT64_MAX),
	                         maximum, maximum / 7, -maximum - 1};
	for (const native a : values) {
		for (const native b : values) {
			for (const uint32_t amount : {0u, 1u, 63u, 64u, 65u, 127u, 128u, 200u}) {
				const native divisor = b | 1;
				if (a == -maximum - 1 && divisor == -1) {
					continue; // throws
				}
				const auto x = static_cast<unsignedNative>(a), y = static_cast<unsignedNative>(b);
				const unsignedNative expected[operationCount] = {x + y,
				                                                 x - y,
				                                                 x * y,
				                                                 x & y,
				                                                 x | y,
				                                                 x ^ y,
				                                                 ~x,
				                                                 -x,
				                                                 x << (amount & 127),
				                                                 static_cast<unsignedNative>(a >> (amount & 127)),
				                                                 static_cast<unsignedNative>(a / divisor),
				                                                 static_cast<unsignedNative>(a % divisor),
				                                                 x,
				                                                 x,
				                                                 15 + (static_cast<unsignedNative>(7) << 65)};
				alignas(16) native in[2] = {a, b};
				alignas(16) unsignedNative out[operationCount] = {};
				const auto flags =
				    fn(reinterpret_cast<const char*>(in), amount, reinterpret_cast<char*>(static_cast<void*>(out)));
				CAPTURE(static_cast<int64_t>(a >> 64), static_cast<uint64_t>(a), static_cast<int64_t>(b >> 64),
				        static_cast<uint64_t>(b), amount);
				for (size_t i = 0; i < operationCount; ++i) {
					CAPTURE(i);
					REQUIRE(std::memcmp(&out[i], &expected[i], 16) == 0);
				}
				REQUIRE(flags == (a < b ? 1 : 0) + (a == b ? 2 : 0) + (a <= 17 ? 4 : 0));
			}
		}
	}
}

/// More values alive at once than the buffer of the 0.3 helpers had (64), used in the opposite order.
val<uint64_t> manyLiveValues(val<uint64_t> x, val<int64_t> rounds) {
	std::vector<I128> live;
	I128 value(x);
	for (nautilus::static_val<int> i = 0; i < 200; ++i) {
		live.push_back(value * I128(static_cast<int64_t>(i) + 1));
	}
	const I128 copy = value;
	for (val<int64_t> i = 0; i < rounds; i = i + 1) {
		I128 swap = live[0];
		live[0] = live[199];
		live[199] = swap;
		value = value + live[0];
	}
	I128 result = copy;
	for (nautilus::static_val<int> i = 199; i >= 0; --i) {
		result = result * I128(31) + live[static_cast<size_t>(static_cast<int>(i))];
	}
	result = result ^ value;
	return result.low() ^ static_cast<val<uint64_t>>(result.high());
}

void exerciseLifetime(Stage& stage) {
	auto fn = stage.registerFunction(manyLiveValues);
	const uint64_t x = UINT64_C(0xfedcba9876543210);
	for (const int64_t rounds : {0, 1, 2, 5}) {
		std::vector<unsignedNative> live;
		unsignedNative value = x;
		for (unsigned i = 0; i < 200; ++i) {
			live.push_back(value * (i + 1));
		}
		for (int64_t i = 0; i < rounds; ++i) {
			std::swap(live[0], live[199]);
			value += live[0];
		}
		unsignedNative result = x;
		for (size_t i = live.size(); i-- > 0;) {
			result = result * 31 + live[i];
		}
		result ^= value;
		REQUIRE(fn(x, rounds) == (static_cast<uint64_t>(result) ^ static_cast<uint64_t>(result >> 64)));
	}
}

/// The evaluator does not know the operations of builtin.i128.
const nautilus::testing::ProgramOptions onBackends {.evaluator = false};

/// By the calls of the fallbacks alone, with every operation kept as it was recorded.
const nautilus::testing::ProgramOptions throughFallbacks {
    .interpreter = false, .evaluator = false, .tweak = [](nautilus::engine::Options& options) {
	    options.setOption("mlir.enableIntrinsics", false);
	    options.setOption("ir.expandExtensions", false);
	    options.setOption("ir.extensionTraits", false);
    }};
} // namespace

TEST_CASE("int128: every backend", "[int128]") {
	nautilus::testing::forEachStage(exercise, onBackends);
}

TEST_CASE("int128: division by zero and the minimum divided by -1 throw", "[int128][d10]") {
	nautilus::testing::forEachStage(exerciseDivision, onBackends);
}

TEST_CASE("int128: a moved or copied value is independent of its source", "[int128][aliasing]") {
	nautilus::testing::forEachStage(
	    [](Stage& stage) {
		    auto swapped = stage.registerFunction(+[](val<uint64_t> a, val<uint64_t> b) {
			    I128 x(a);
			    I128 y(b);
			    std::swap(x, y);
			    return x.low() * 10 + y.low();
		    });
		    REQUIRE(swapped(2, 7) == 72);
		    auto moved = stage.registerFunction(+[](val<uint64_t> a, val<uint64_t> b) {
			    I128 x(a);
			    I128 y = std::move(x);
			    x = I128(b);
			    return y.low() * 10 + x.low();
		    });
		    REQUIRE(moved(2, 7) == 27);
		    auto fromValue = stage.registerFunction(+[](val<uint64_t> a, val<uint64_t> b) {
			    I128 x(a);
			    I128 y(x.value());
			    x = I128(b);
			    return y.low() * 10 + x.low();
		    });
		    REQUIRE(fromValue(2, 7) == 27);
	    },
	    onBackends);
}

/// Operations on constants, which the compiler evaluates or drops, and a value in memory.
TEST_CASE("int128: constants and boxes", "[int128]") {
	nautilus::testing::forEachStage(
	    [](Stage& stage) {
		    auto constants = stage.registerFunction(+[](val<uint64_t> a, val<int32_t> which) {
			    const I128 c(UINT64_C(0xfedcba9876543210), INT64_C(-5));
			    if (which == 0) {
				    return (-c).low();
			    }
			    if (which == 1) {
				    return static_cast<val<uint64_t>>((-c).high());
			    }
			    if (which == 2) {
				    return static_cast<val<uint64_t>>((~c).high());
			    }
			    if (which == 3) {
				    return (c << val<uint32_t>(0)).low();
			    }
			    if (which == 4) {
				    return static_cast<val<uint64_t>>((c >> val<uint32_t>(66)).high());
			    }
			    return (I128(a) << val<uint32_t>(128)).low(); // the amount is taken modulo 128
		    });
		    const auto c = static_cast<native>((static_cast<unsignedNative>(static_cast<uint64_t>(-5)) << 64) |
		                                       UINT64_C(0xfedcba9876543210));
		    REQUIRE(constants(9, 0) == static_cast<uint64_t>(-c));
		    REQUIRE(constants(9, 1) == static_cast<uint64_t>(static_cast<unsignedNative>(-c) >> 64));
		    REQUIRE(constants(9, 2) == 4);
		    REQUIRE(constants(9, 3) == UINT64_C(0xfedcba9876543210));
		    REQUIRE(constants(9, 4) == UINT64_MAX);
		    REQUIRE(constants(9, 5) == 9);

		    using nautilus::builtin::detail::int128_data;
		    auto boxed = stage.registerFunction(+[](val<int128_data*> box) {
			    I128 value(box);
			    value = value + I128(1);
			    const val<int128_data*> copy = value.data();
			    // the box keeps its value
			    return static_cast<val<int64_t>>((I128(copy) - I128(box)).low()) * 100 + I128(copy).high();
		    });
		    alignas(16) int128_data box {UINT64_MAX, 6};
		    REQUIRE(boxed(&box) == 107);
		    REQUIRE(box.low == UINT64_MAX);
		    REQUIRE(box.high == 6);
	    },
	    onBackends);
}

TEST_CASE("int128: every operation agrees with the native type", "[int128][equivalence]") {
	nautilus::testing::forEachStage(exerciseEveryOperation, onBackends);
}
#ifdef ENABLE_MLIR_BACKEND
// LLVM aligns an i128 to 16 bytes, but a slot of builtin.i128 is aligned to 8. An access that did not say so became an
// aligned vector load, which faults or not depending on where the slot is in the frame.
TEST_CASE("int128: accesses to a slot state its alignment", "[int128][mlir]") {
	nautilus::engine::Options options;
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("mlir.eager_compilation", true);
	options.setOption("dump.before_llvm_optimization", true);
	const nautilus::engine::NautilusEngine engine(options);
	auto function = engine.registerFunction(divide); // a division is a call, which gets the addresses of slots
	REQUIRE(function(100, 7) == 14);
	std::ifstream file {std::string(function.getExecutable()->getGeneratedFile("before_llvm_optimization"))};
	const std::string ir {std::istreambuf_iterator<char>(file), {}};
	REQUIRE(ir.find("store i128") != std::string::npos);
	REQUIRE(ir.find("load i128") != std::string::npos);
	size_t accesses = 0;
	for (size_t at = ir.find("align "); at != std::string::npos; at = ir.find("align ", at + 1)) {
		const auto begin = ir.rfind('\n', at) + 1;
		const auto line = ir.substr(begin, ir.find('\n', at) - begin);
		if (line.find("i128") != std::string::npos) {
			INFO(line);
			++accesses;
			CHECK(line.find("align 16") == std::string::npos);
		}
	}
	REQUIRE(accesses >= 3);
}
#endif
TEST_CASE("int128: the fallbacks agree with the native type", "[int128][equivalence]") {
	nautilus::testing::forEachStage(
	    [](Stage& stage) {
		    exerciseEveryOperation(stage);
		    exercise(stage);
		    exerciseDivision(stage);
	    },
	    throughFallbacks);
}
TEST_CASE("int128: any number of values is alive at once", "[int128][lifetime]") {
	nautilus::testing::forEachStage(exerciseLifetime, onBackends);
}
TEST_CASE("int128: any number of values is alive at once, through the fallbacks", "[int128][lifetime]") {
	nautilus::testing::forEachStage(exerciseLifetime, throughFallbacks);
}
