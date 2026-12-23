// The defined integer and float semantics of D10/D11 (docs/plans/nautilus-0.4/06-semantics.md §4, 05 §9), seen from the
// `val<T>` front end on every backend that compiles NIR: a checked division or remainder throws
// `nautilus::ArithmeticException` for a zero divisor and for `MIN / -1`, a shift amount is masked to the width of the
// promoted type, and a float to integer cast saturates (NaN gives 0). Each case is compared with a plain C++ oracle
// that computes the same definition without undefined behavior. The 0.3 pipeline (`legacy-*`) and the chain over it
// (`nir-tbc`) keep the 0.3 semantics, and the interpreter runs the C++ operators on the host, so they are left out.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace nautilus::engine { namespace {

#ifdef ENABLE_TRACING

// The backends that implement D10/D11: every one of the default pipeline.
std::vector<std::string> d10Backends() {
	std::vector<std::string> names;
	for (const auto& backend : nautilus::testing::availableBackends(true)) {
		if (backend.rfind("legacy-", 0) == 0 || backend.rfind("nir-", 0) == 0) {
			continue;
		}
		names.push_back(backend);
	}
	return names;
}

template <typename Body>
void forEachD10Backend(Body&& body) {
	for (const auto& backend : d10Backends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			body(engine);
		}
	}
}

template <typename T>
val<int64_t> divKernel(val<T> a, val<T> b) {
	return static_cast<val<int64_t>>(a / b);
}

template <typename T>
val<int64_t> remKernel(val<T> a, val<T> b) {
	return static_cast<val<int64_t>>(a % b);
}

template <typename T>
std::vector<T> edgeValues() {
	std::vector<T> values;
	for (long long v : {0LL, 1LL, -1LL, 2LL, 3LL, 7LL, -7LL, 100LL, 127LL, -128LL, 255LL}) {
		values.push_back(static_cast<T>(v));
	}
	values.push_back(std::numeric_limits<T>::min());
	values.push_back(std::numeric_limits<T>::max());
	values.push_back(static_cast<T>(std::numeric_limits<T>::min() + 1));
	values.push_back(static_cast<T>(std::numeric_limits<T>::max() - 1));
	return values;
}

// The divisions that D10 makes throw, in the type the operation is done in (C++'s promotion, which `val` follows).
template <typename T>
bool divisionThrows(T a, T b) {
	using P = decltype(a / b);
	const P pa = static_cast<P>(a);
	const P pb = static_cast<P>(b);
	if (pb == 0) {
		return true;
	}
	if constexpr (std::is_signed_v<P>) {
		return pa == std::numeric_limits<P>::min() && pb == static_cast<P>(-1);
	}
	return false;
}

template <typename T>
void checkDivision(NautilusEngine& engine) {
	auto div = engine.registerFunction(&divKernel<T>);
	auto rem = engine.registerFunction(&remKernel<T>);
	for (const T a : edgeValues<T>()) {
		for (const T b : edgeValues<T>()) {
			INFO("a = " << static_cast<long long>(a) << ", b = " << static_cast<long long>(b));
			if (divisionThrows(a, b)) {
				REQUIRE_THROWS_AS(div(a, b), ArithmeticException);
				REQUIRE_THROWS_AS(rem(a, b), ArithmeticException);
			} else {
				REQUIRE(div(a, b) == static_cast<int64_t>(a / b));
				REQUIRE(rem(a, b) == static_cast<int64_t>(a % b));
			}
		}
	}
}

TEST_CASE("Integer division and remainder are checked (D10)", "[arithmetic][d10]") {
	forEachD10Backend([](NautilusEngine& engine) {
		SECTION("int8_t") {
			checkDivision<int8_t>(engine);
		}
		SECTION("int16_t") {
			checkDivision<int16_t>(engine);
		}
		SECTION("int32_t") {
			checkDivision<int32_t>(engine);
		}
		SECTION("int64_t") {
			checkDivision<int64_t>(engine);
		}
		SECTION("uint8_t") {
			checkDivision<uint8_t>(engine);
		}
		SECTION("uint16_t") {
			checkDivision<uint16_t>(engine);
		}
		SECTION("uint32_t") {
			checkDivision<uint32_t>(engine);
		}
		SECTION("uint64_t") {
			checkDivision<uint64_t>(engine);
		}
	});
}

template <typename T>
val<int64_t> shlKernel(val<T> x, val<int32_t> amount) {
	return static_cast<val<int64_t>>(x << amount);
}

template <typename T>
val<int64_t> shrKernel(val<T> x, val<int32_t> amount) {
	return static_cast<val<int64_t>>(x >> amount);
}

template <typename T>
void checkShifts(NautilusEngine& engine) {
	using Promoted = decltype(+std::declval<T>());
	using UnsignedPromoted = std::make_unsigned_t<Promoted>;
	constexpr int bits = sizeof(Promoted) * 8;
	auto shl = engine.registerFunction(&shlKernel<T>);
	auto shr = engine.registerFunction(&shrKernel<T>);
	const std::vector<int32_t> amounts = {0,
	                                      1,
	                                      bits - 1,
	                                      bits,
	                                      bits + 1,
	                                      2 * bits,
	                                      2 * bits + 3,
	                                      100,
	                                      255,
	                                      256,
	                                      -1,
	                                      -bits,
	                                      -bits - 1,
	                                      std::numeric_limits<int32_t>::max(),
	                                      std::numeric_limits<int32_t>::min()};
	for (const T x : edgeValues<T>()) {
		for (const int32_t amount : amounts) {
			INFO("x = " << static_cast<long long>(x) << ", amount = " << amount);
			const int masked = amount & (bits - 1);
			const auto expectedShl =
			    static_cast<Promoted>(static_cast<UnsignedPromoted>(static_cast<Promoted>(x)) << masked);
			const auto expectedShr = static_cast<Promoted>(static_cast<Promoted>(x) >> masked);
			REQUIRE(shl(x, amount) == static_cast<int64_t>(expectedShl));
			REQUIRE(shr(x, amount) == static_cast<int64_t>(expectedShr));
		}
	}
}

// Functions that a caller inlines and that never return: with the check known to fail, nothing but the throw is left of
// them. MLIR's inliner took the end of such a function for its return and crashed on the results of the call.
val<int32_t> alwaysThrowsBody(val<int32_t> a) {
	return a / val<int32_t>(0);
}
auto alwaysThrows = NautilusFunction {"alwaysThrows", alwaysThrowsBody};

val<int32_t> usesAlwaysThrowsBody(val<int32_t> a) {
	return alwaysThrows(a) + a;
}
auto usesAlwaysThrows = NautilusFunction {"usesAlwaysThrows", usesAlwaysThrowsBody};

val<int32_t> throwsInCallee(val<int32_t> a) {
	val<int32_t> result = a;
	if (a > 10) {
		result = usesAlwaysThrows(a) * a;
	}
	return result;
}

void throwsInVoidCallee(val<int32_t*> out) {
	static auto store = NautilusFunction {"storeQuotient", std::function<void(val<int32_t*>)>([](val<int32_t*> p) {
		                                      *p = val<int32_t>(1) % val<int32_t>(0);
	                                      })};
	store(out);
	*out = 1;
}

TEST_CASE("A callee whose division always fails throws through its callers (D10)", "[arithmetic][d10]") {
	forEachD10Backend([](NautilusEngine& engine) {
		auto throws = engine.registerFunction(throwsInCallee);
		REQUIRE(throws(3) == 3);
		REQUIRE_THROWS_AS(throws(11), ArithmeticException);
		auto always = engine.registerFunction(usesAlwaysThrowsBody);
		REQUIRE_THROWS_AS(always(3), ArithmeticException);
		auto stores = engine.registerFunction(throwsInVoidCallee);
		int32_t out = 7;
		REQUIRE_THROWS_AS(stores(&out), ArithmeticException);
		REQUIRE(out == 7);
	});
}

TEST_CASE("A shift amount is masked to the width of the promoted type (D10)", "[arithmetic][d10]") {
	forEachD10Backend([](NautilusEngine& engine) {
		SECTION("int8_t") {
			checkShifts<int8_t>(engine);
		}
		SECTION("int16_t") {
			checkShifts<int16_t>(engine);
		}
		SECTION("int32_t") {
			checkShifts<int32_t>(engine);
		}
		SECTION("int64_t") {
			checkShifts<int64_t>(engine);
		}
		SECTION("uint8_t") {
			checkShifts<uint8_t>(engine);
		}
		SECTION("uint16_t") {
			checkShifts<uint16_t>(engine);
		}
		SECTION("uint32_t") {
			checkShifts<uint32_t>(engine);
		}
		SECTION("uint64_t") {
			checkShifts<uint64_t>(engine);
		}
	});
}

template <typename From, typename To>
val<To> floatToIntKernel(val<From> x) {
	return static_cast<val<To>>(x);
}

// D11: NaN gives 0, a value beyond the range of the target gives its minimum or maximum, anything else truncates.
template <typename To>
To saturate(double v) {
	constexpr int bits = sizeof(To) * 8;
	if (std::isnan(v)) {
		return 0;
	}
	const double low = std::is_signed_v<To> ? -std::ldexp(1.0, bits - 1) : 0.0;
	const double high = std::ldexp(1.0, std::is_signed_v<To> ? bits - 1 : bits);
	if (v <= low) {
		return std::numeric_limits<To>::min();
	}
	if (v >= high) {
		return std::numeric_limits<To>::max();
	}
	return static_cast<To>(v);
}

template <typename From, typename To>
void checkFloatToInt(NautilusEngine& engine) {
	auto f = engine.registerFunction(&floatToIntKernel<From, To>);
	const std::vector<double> inputs = {0.0,
	                                    -0.0,
	                                    0.5,
	                                    -0.5,
	                                    1.9,
	                                    -1.9,
	                                    127.0,
	                                    127.9,
	                                    128.0,
	                                    -128.0,
	                                    -128.9,
	                                    -129.0,
	                                    255.0,
	                                    255.9,
	                                    256.0,
	                                    32767.5,
	                                    32768.0,
	                                    -32769.0,
	                                    65535.5,
	                                    65536.0,
	                                    2147483647.0,
	                                    2147483648.0,
	                                    -2147483648.0,
	                                    -2147483649.0,
	                                    4294967295.0,
	                                    4294967296.0,
	                                    9.2e18,
	                                    9223372036854775808.0,
	                                    -9223372036854775808.0,
	                                    -9.3e18,
	                                    1.8446744073709552e19,
	                                    1e30,
	                                    -1e30,
	                                    std::numeric_limits<double>::infinity(),
	                                    -std::numeric_limits<double>::infinity(),
	                                    std::numeric_limits<double>::quiet_NaN(),
	                                    -std::numeric_limits<double>::quiet_NaN()};
	for (const double input : inputs) {
		const From x = static_cast<From>(input);
		INFO("x = " << static_cast<double>(x));
		REQUIRE(f(x) == saturate<To>(static_cast<double>(x)));
	}
}

template <typename From>
void checkFloatToAllInts(NautilusEngine& engine) {
	SECTION("to int8_t") {
		checkFloatToInt<From, int8_t>(engine);
	}
	SECTION("to int16_t") {
		checkFloatToInt<From, int16_t>(engine);
	}
	SECTION("to int32_t") {
		checkFloatToInt<From, int32_t>(engine);
	}
	SECTION("to int64_t") {
		checkFloatToInt<From, int64_t>(engine);
	}
	SECTION("to uint8_t") {
		checkFloatToInt<From, uint8_t>(engine);
	}
	SECTION("to uint16_t") {
		checkFloatToInt<From, uint16_t>(engine);
	}
	SECTION("to uint32_t") {
		checkFloatToInt<From, uint32_t>(engine);
	}
	SECTION("to uint64_t") {
		checkFloatToInt<From, uint64_t>(engine);
	}
}

TEST_CASE("A float to integer cast saturates and maps NaN to 0 (D11)", "[arithmetic][d11]") {
	forEachD10Backend([](NautilusEngine& engine) {
		SECTION("from float") {
			checkFloatToAllInts<float>(engine);
		}
		SECTION("from double") {
			checkFloatToAllInts<double>(engine);
		}
	});
}

#if defined(ENABLE_ASMJIT_BACKEND) && (defined(ENABLE_TBC_BACKEND) || defined(ENABLE_MLIR_BACKEND))
// A promoted module throws the same exceptions and computes the same results on both sides of the swap.
TEST_CASE("D10 holds on both sides of a tier promotion", "[arithmetic][d10][tiered]") {
	Options options;
	options.setOption("engine.tier0.backend", std::string("asmjit"));
#ifdef ENABLE_MLIR_BACKEND
	options.setOption("engine.tier1.backend", std::string("mlir"));
#else
	options.setOption("engine.tier1.backend", std::string("tbc"));
#endif
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("div", divKernel<int32_t>);
	auto compiled = module.compile();
	auto div = compiled.getFunction<int64_t(int32_t, int32_t)>("div");
	const auto check = [&] {
		REQUIRE(div(7, 2) == 3);
		REQUIRE(div(-7, 2) == -3);
		REQUIRE_THROWS_AS(div(7, 0), ArithmeticException);
		REQUIRE_THROWS_AS(div(std::numeric_limits<int32_t>::min(), -1), ArithmeticException);
	};
	check();
	engine.waitForPromotions();
	check();
}
#endif

#endif

}} // namespace nautilus::engine
