// The wrappers of <cmath> at the edges of the floating-point types: signed zeros, infinities, NaN, denormals and the
// limits. Every wrapper is a call of the C function (or an intrinsic of a backend that must compute the same), so the
// kernels are instantiated with vals and with the plain types, which gives the expected values; MathIntrinsicTest has
// the values in the middle of the domains.

#include "KernelResults.hpp"
#include "ProgramTest.hpp"
#include "nautilus/std/cmath.h"
#include <array>
#include <cmath>
#include <limits>
#include <vector>

// The kernels are outside of the namespace of Nautilus: with a plain type, a call must find the function of the C++
// library alone (a double converts to a val<float> and to a val<double>), and with a val, the wrapper by its argument.
namespace cmath_edge {

template <typename A, typename Out>
void trigonometricBody(const A x, Out out) {
	using namespace std;
	out(sin(x));
	out(cos(x));
	out(tan(x));
	out(asin(x));
	out(acos(x));
	out(atan(x));
	out(sinh(x));
	out(cosh(x));
	out(tanh(x));
	out(asinh(x));
	out(acosh(x));
	out(atanh(x));
}

template <typename A, typename Out>
void exponentialBody(const A x, Out out) {
	using namespace std;
	out(exp(x));
	out(exp2(x));
	out(expm1(x));
	out(log(x));
	out(log2(x));
	out(log10(x));
	out(log1p(x));
	out(logb(x));
	out(sqrt(x));
	out(cbrt(x));
	out(erf(x));
	out(erfc(x));
	out(tgamma(x));
	out(lgamma(x));
}

template <typename A, typename Out>
void roundingBody(const A x, Out out) {
	using namespace std;
	out(ceil(x));
	out(floor(x));
	out(trunc(x));
	out(round(x));
	out(rint(x));
	out(nearbyint(x));
	out(fabs(x));
	out(abs(x));
}

template <typename A, typename Out>
void classificationBody(const A x, const A y, Out out) {
	using namespace std;
	out(isnan(x));
	out(isinf(x));
	out(isfinite(x));
	out(isnormal(x));
	out(signbit(x));
	out(fpclassify(x));
	out(isgreater(x, y));
	out(isgreaterequal(x, y));
	out(isless(x, y));
	out(islessequal(x, y));
	out(islessgreater(x, y));
	out(isunordered(x, y));
}

template <typename A, typename Out>
void pairBody(const A x, const A y, Out out) {
	using namespace std;
	out(atan2(x, y));
	out(copysign(x, y));
	out(fdim(x, y));
	out(fmod(x, y));
	out(remainder(x, y));
	out(hypot(x, y));
	out(pow(x, y));
	out(nextafter(x, y));
	out(fma(x, y, x));
	out(fma(x, x, y));
}

// fmax and fmin of a NaN and a number are the number; of two zeros of different signs either is allowed, and the
// backends that inline them do not agree with the C library, so the zeros are compared without their sign.
template <typename A, typename Out>
void extremumBody(const A x, const A y, Out out) {
	using namespace std;
	using T = nautilus::testing::raw_t<A>;
	out(fmax(x, y) + T(0));
	out(fmin(x, y) + T(0));
	out(isnan(fmax(x, y)));
	out(isnan(fmin(x, y)));
}

template <typename A, typename Out>
void integerResultBody(const A x, Out out) {
	using namespace std;
	out(lround(x));
	out(llround(x));
	out(lrint(x));
	out(llrint(x));
	out(ilogb(x));
}

template <typename A, typename I, typename Out>
void exponentBody(const A x, const I exponent, Out out) {
	using namespace std;
	out(ldexp(x, exponent));
	out(scalbn(x, exponent));
}

} // namespace cmath_edge

namespace nautilus::engine {

namespace {

using nautilus::testing::raw_t;
using nautilus::testing::Sink;

using namespace cmath_edge;

template <typename T>
std::vector<T> edgeValues() {
	using Limits = std::numeric_limits<T>;
	return {T(0),
	        T(-0.0),
	        T(1),
	        T(-1),
	        T(0.5),
	        T(-0.5),
	        T(2.5),
	        T(-2.5),
	        T(3.5),
	        T(100.25),
	        Limits::denorm_min(),
	        -Limits::min(),
	        Limits::max(),
	        Limits::lowest(),
	        Limits::infinity(),
	        -Limits::infinity(),
	        Limits::quiet_NaN()};
}

// Finite values that fit every integer type: the conversions to an integer are unspecified beyond them.
template <typename T>
std::vector<T> roundingValues() {
	return {T(0), T(-0.0), T(0.5), T(-0.5), T(1.5), T(-1.5), T(2.5), T(-2.5), T(0.49999997), T(1e6), T(-123456.75)};
}

template <typename T>
void checkMath(testing::Stage& stage) {
	auto trigonometric = stage.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		trigonometricBody<val<T>>(x, Sink {integers, floats});
	});
	auto exponential = stage.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		exponentialBody<val<T>>(x, Sink {integers, floats});
	});
	auto rounding = stage.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		roundingBody<val<T>>(x, Sink {integers, floats});
	});
	auto integerResult = stage.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		integerResultBody<val<T>>(x, Sink {integers, floats});
	});
	auto exponent = stage.registerFunction(+[](val<T> x, val<int> e, val<int64_t*> integers, val<double*> floats) {
		exponentBody<val<T>, val<int>>(x, e, Sink {integers, floats});
	});
	auto pair = stage.registerFunction(+[](val<T> x, val<T> y, val<int64_t*> integers, val<double*> floats) {
		pairBody<val<T>>(x, y, Sink {integers, floats});
	});
	auto extremum = stage.registerFunction(+[](val<T> x, val<T> y, val<int64_t*> integers, val<double*> floats) {
		extremumBody<val<T>>(x, y, Sink {integers, floats});
	});
	for (const T x : edgeValues<T>()) {
		INFO("x = " << x);
		CHECK_KERNEL(trigonometricBody<T>(x, out), trigonometric, x);
		CHECK_KERNEL(exponentialBody<T>(x, out), exponential, x);
		CHECK_KERNEL(roundingBody<T>(x, out), rounding, x);
		for (const int e :
		     {0, 1, -1, 10, 2000, -2000, std::numeric_limits<int>::max(), std::numeric_limits<int>::min()}) {
			INFO("exponent = " << e);
			CHECK_KERNEL((exponentBody<T, int>(x, e, out)), exponent, x, e);
		}
		for (const T y : edgeValues<T>()) {
			INFO("y = " << y);
			CHECK_KERNEL(pairBody<T>(x, y, out), pair, x, y);
			CHECK_KERNEL(extremumBody<T>(x, y, out), extremum, x, y);
		}
	}
	for (const T x : roundingValues<T>()) {
		INFO("x = " << x);
		CHECK_KERNEL(integerResultBody<T>(x, out), integerResult, x);
		CHECK_KERNEL(roundingBody<T>(x, out), rounding, x);
	}
}

// The classification functions take a double.
void checkClassification(testing::Stage& stage) {
	auto classification =
	    stage.registerFunction(+[](val<double> x, val<double> y, val<int64_t*> integers, val<double*> floats) {
		    classificationBody<val<double>>(x, y, Sink {integers, floats});
	    });
	for (const double x : edgeValues<double>()) {
		for (const double y : edgeValues<double>()) {
			INFO("x = " << x << ", y = " << y);
			CHECK_KERNEL(classificationBody<double>(x, y, out), classification, x, y);
		}
	}
}

template <typename T>
void checkParts(testing::Stage& stage) {
	auto fraction = stage.registerFunction(+[](val<T> x, val<int*> exponent) -> val<T> { return frexp(x, exponent); });
	auto fractional = stage.registerFunction(+[](val<T> x, val<T*> whole) -> val<T> { return modf(x, whole); });
	auto quotient =
	    stage.registerFunction(+[](val<T> x, val<T> y, val<int*> bits) -> val<T> { return remquo(x, y, bits); });
	const auto same = [](T a, T b) {
		return (std::isnan(a) && std::isnan(b)) || (a == b && std::signbit(a) == std::signbit(b));
	};
	for (const T x : edgeValues<T>()) {
		INFO("x = " << x);
		// the exponent of a zero is 0; of an infinity or a NaN it is unspecified
		int exponent = -77, expectedExponent = -77;
		CHECK(same(fraction(x, &exponent), std::frexp(x, &expectedExponent)));
		if (std::isfinite(x)) {
			CHECK(exponent == expectedExponent);
		}
		// the whole part of an infinity is the infinity and the fractional part a zero of its sign
		T whole = T(-77), expectedWhole = T(-77);
		CHECK(same(fractional(x, &whole), std::modf(x, &expectedWhole)));
		CHECK(same(whole, expectedWhole));
		for (const T y : {T(1), T(-1), T(0.75), T(3), std::numeric_limits<T>::infinity(), T(0)}) {
			INFO("y = " << y);
			int bits = -77, expectedBits = -77;
			const T expected = std::remquo(x, y, &expectedBits);
			CHECK(same(quotient(x, y, &bits), expected));
			if (!std::isnan(expected)) { // the quotient is unspecified with the NaN of a domain error
				CHECK(bits == expectedBits);
			}
		}
	}
}

} // namespace

TEST_CASE("cmath at the edges of float and double") {
	testing::forEachStage([](testing::Stage& stage) {
		checkMath<double>(stage);
		checkMath<float>(stage);
	});
}

TEST_CASE("cmath classification and comparison of special values") {
	testing::forEachStage([](testing::Stage& stage) { checkClassification(stage); });
}

TEST_CASE("cmath functions with a second result") {
	testing::forEachStage([](testing::Stage& stage) {
		checkParts<double>(stage);
		checkParts<float>(stage);
	});
}

// The functions with the suffix of the float type are the same functions.
TEST_CASE("cmath functions with the f suffix") {
	testing::forEachStage([](testing::Stage& stage) {
		auto suffixed = stage.registerFunction(+[](val<float> x, val<float> y, val<double*> out) {
			int i = 0;
			out[i++] = static_cast<val<double>>(sinf(x) - sin(x));
			out[i++] = static_cast<val<double>>(cosf(x) - cos(x));
			out[i++] = static_cast<val<double>>(tanf(x) - tan(x));
			out[i++] = static_cast<val<double>>(asinf(x) - asin(x));
			out[i++] = static_cast<val<double>>(acosf(x) - acos(x));
			out[i++] = static_cast<val<double>>(atanf(x) - atan(x));
			out[i++] = static_cast<val<double>>(sinhf(x) - sinh(x));
			out[i++] = static_cast<val<double>>(coshf(x) - cosh(x));
			out[i++] = static_cast<val<double>>(tanhf(x) - tanh(x));
			out[i++] = static_cast<val<double>>(asinhf(x) - asinh(x));
			out[i++] = static_cast<val<double>>(acoshf(y) - acosh(y));
			out[i++] = static_cast<val<double>>(atanhf(x) - atanh(x));
			out[i++] = static_cast<val<double>>(expf(x) - exp(x));
			out[i++] = static_cast<val<double>>(exp2f(x) - exp2(x));
			out[i++] = static_cast<val<double>>(expm1f(x) - expm1(x));
			out[i++] = static_cast<val<double>>(logf(y) - log(y));
			out[i++] = static_cast<val<double>>(log1pf(y) - log1p(y));
			out[i++] = static_cast<val<double>>(logbf(y) - logb(y));
			out[i++] = static_cast<val<double>>(sqrtf(y) - sqrt(y));
			out[i++] = static_cast<val<double>>(cbrtf(x) - cbrt(x));
			out[i++] = static_cast<val<double>>(erff(x) - erf(x));
			out[i++] = static_cast<val<double>>(erfcf(x) - erfc(x));
			out[i++] = static_cast<val<double>>(tgammaf(y) - tgamma(y));
			out[i++] = static_cast<val<double>>(lgammaf(y) - lgamma(y));
			out[i++] = static_cast<val<double>>(ceilf(x) - ceil(x));
			out[i++] = static_cast<val<double>>(floorf(x) - floor(x));
			out[i++] = static_cast<val<double>>(truncf(x) - trunc(x));
			out[i++] = static_cast<val<double>>(roundf(x) - round(x));
			out[i++] = static_cast<val<double>>(rintf(x) - rint(x));
			out[i++] = static_cast<val<double>>(nearbyintf(x) - nearbyint(x));
			out[i++] = static_cast<val<double>>(fabsf(x) - fabs(x));
			out[i++] = static_cast<val<double>>(atan2f(x, y) - atan2(x, y));
			out[i++] = static_cast<val<double>>(copysignf(x, y) - copysign(x, y));
			out[i++] = static_cast<val<double>>(fdimf(x, y) - fdim(x, y));
			out[i++] = static_cast<val<double>>(fmaxf(x, y) - fmax(x, y));
			out[i++] = static_cast<val<double>>(fminf(x, y) - fmin(x, y));
			out[i++] = static_cast<val<double>>(fmodf(x, y) - fmod(x, y));
			out[i++] = static_cast<val<double>>(hypotf(x, y) - hypot(x, y));
			out[i++] = static_cast<val<double>>(powf(y, x) - pow(y, x));
			out[i++] = static_cast<val<double>>(remainderf(x, y) - remainder(x, y));
			out[i++] = static_cast<val<double>>(nextafterf(x, y) - nextafter(x, y));
			out[i++] = static_cast<val<double>>(fmaf(x, y, x) - fma(x, y, x));
			out[i++] = static_cast<val<double>>(ldexpf(x, val<int>(3)) - ldexp(x, val<int>(3)));
			out[i++] = static_cast<val<double>>(scalbnf(x, val<int>(3)) - scalbn(x, val<int>(3)));
			out[i++] = static_cast<val<double>>(lroundf(x) - lround(x));
			out[i++] = static_cast<val<double>>(llroundf(x) - llround(x));
			out[i++] = static_cast<val<double>>(lrintf(x) - lrint(x));
			out[i++] = static_cast<val<double>>(llrintf(x) - llrint(x));
			out[i++] = static_cast<val<double>>(ilogbf(y) - ilogb(y));
		});
		for (const float x : {0.0f, 0.25f, -0.75f, 0.999f}) {
			for (const float y : {1.0f, 1.5f, 20.25f}) { // within the range of every function as a float
				INFO("x = " << x << ", y = " << y);
				std::array<double, 64> out;
				out.fill(1.0);
				suffixed(x, y, out.data());
				for (int i = 0; i < 49; ++i) {
					INFO("function " << i);
					CHECK(out[i] == 0.0);
				}
			}
		}
	});
}

} // namespace nautilus::engine
