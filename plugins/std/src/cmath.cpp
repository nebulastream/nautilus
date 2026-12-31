#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "rt/StdRuntime.hpp"
#include <cmath>
#include <cstdint>
#include <nautilus/function.hpp>
#include <nautilus/std/cmath.h>
#include <numbers>
// A `float` overload of libstdc++ is an inline function, which code that is compiled ahead of time cannot refer to. The
// functions below that no backend has code for are therefore those of C (`erff`).
namespace nautilus {

val<float> abs(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::fabs), x);
}
val<double> abs(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::fabs), x);
}
val<float> fabs(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::fabs), x);
}
val<double> fabs(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::fabs), x);
}
val<int32_t> abs(const val<int32_t>& x) noexcept {
	return invoke<int32_t, int32_t>(static_cast<int32_t (*)(int32_t)>(std::abs), x);
}
val<int64_t> abs(const val<int64_t>& x) noexcept {
	return invoke<int64_t, int64_t>(static_cast<int64_t (*)(int64_t)>(std::abs), x);
}
val<float> fabsf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::fabsf), x);
}

val<float> sin(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sin), x);
}

val<double> sin(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sin), x);
}
val<float> sinf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::sinf), x);
}
val<float> tan(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::tan), x);
}
val<double> tan(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tan), x);
}
val<float> tanf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::tanf), x);
}
val<float> asin(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::asin), x);
}
val<double> asin(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::asin), x);
}
val<float> asinf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::asinf), x);
}
val<float> cos(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::cos), x);
}
val<double> cos(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cos), x);
}

val<float> cosf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::cosf), x);
}
val<float> acos(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::acos), x);
}
val<double> acos(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::acos), x);
}

val<float> acosf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::acosf), x);
}
val<float> atan(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::atan), x);
}
val<double> atan(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::atan), x);
}
val<float> atanf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::atanf), x);
}
val<float> atan2(const val<float>& y, const val<float>& x) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::atan2), y, x);
}
val<double> atan2(const val<double>& y, const val<double>& x) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::atan2), y, x);
}

val<float> atan2f(const val<float>& y, const val<float>& x) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::atan2f), y, x);
}
val<float> sinh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sinh), x);
}
val<double> sinh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sinh), x);
}

val<float> sinhf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::sinhf), x);
}
val<float> cosh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::cosh), x);
}
val<double> cosh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cosh), x);
}

val<float> coshf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::coshf), x);
}

val<float> tanh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::tanh), x);
}
val<double> tanh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tanh), x);
}

val<float> tanhf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::tanhf), x);
}
val<float> asinh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::asinhf), x);
}
val<double> asinh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::asinh), x);
}
val<float> asinhf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::asinhf), x);
}
val<float> acosh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::acoshf), x);
}
val<double> acosh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::acosh), x);
}

val<float> acoshf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::acoshf), x);
}

val<float> atanh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::atanhf), x);
}
val<double> atanh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::atanh), x);
}

val<float> atanhf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::atanhf), x);
}

val<float> erf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::erff), x);
}
val<double> erf(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::erf), x);
}

val<float> erff(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::erff), x);
}
val<float> erfc(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::erfcf), x);
}
val<double> erfc(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::erfc), x);
}

val<float> erfcf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::erfcf), x);
}
val<float> tgamma(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::tgammaf), x);
}
val<double> tgamma(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tgamma), x);
}

val<float> tgammaf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::tgammaf), x);
}
val<float> lgamma(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::lgammaf), x);
}
val<double> lgamma(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::lgamma), x);
}

val<float> lgammaf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::lgammaf), x);
}
val<float> ceil(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::ceil), x);
}
val<double> ceil(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::ceil), x);
}

val<float> ceilf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::ceilf), x);
}
val<float> floor(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::floor), x);
}
val<double> floor(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::floor), x);
}

val<float> floorf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::floorf), x);
}
val<float> trunc(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::trunc), x);
}
val<double> trunc(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::trunc), x);
}

val<float> truncf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::truncf), x);
}
val<float> round(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::round), x);
}
val<double> round(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::round), x);
}

val<float> roundf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::roundf), x);
}
val<long> lround(const val<float>& x) noexcept {
	return invoke<long, float>(static_cast<long (*)(float)>(std::lround), x);
}
val<long> lround(const val<double>& x) noexcept {
	return invoke<long, double>(static_cast<long (*)(double)>(std::lround), x);
}

val<long> lroundf(const val<float>& x) noexcept {
	return invoke<long, float>(static_cast<long (*)(float)>(::lroundf), x);
}
val<long long> llround(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(std::llround), x);
}
val<long long> llround(const val<double>& x) noexcept {
	return invoke<long long, double>(static_cast<long long (*)(double)>(std::llround), x);
}

val<long long> llroundf(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(::llroundf), x);
}
val<float> nearbyint(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::nearbyint), x);
}
val<double> nearbyint(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::nearbyint), x);
}

val<float> nearbyintf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::nearbyintf), x);
}
val<float> rint(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::rint), x);
}
val<float> rintf(const val<float>& x) noexcept {
	// the overload that the intrinsic is registered with, like `rint`: `std::rintf` is another function
	return invoke<float, float>(static_cast<float (*)(float)>(std::rint), x);
}
val<double> rint(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::rint), x);
}

val<long> lrint(const val<float>& x) noexcept {
	return invoke<long, float>(static_cast<long (*)(float)>(std::lrint), x);
}
val<long> lrint(const val<double>& x) noexcept {
	return invoke<long, double>(static_cast<long (*)(double)>(std::lrint), x);
}

val<long> lrintf(const val<float>& x) noexcept {
	return invoke<long, float>(static_cast<long (*)(float)>(::lrintf), x);
}
val<long long> llrint(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(std::llrint), x);
}
val<long long> llrint(const val<double>& x) noexcept {
	return invoke<long long, double>(static_cast<long long (*)(double)>(std::llrint), x);
}

val<long long> llrintf(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(::llrintf), x);
}
val<float> frexp(const val<float>& x, const val<int*>& exp) noexcept {
	return invoke<float, float, int*>(static_cast<float (*)(float, int*)>(::frexpf), x, exp);
}

val<float> frexpf(const val<float>& x, const val<int*>& exp) noexcept {
	return invoke<float, float, int*>(static_cast<float (*)(float, int*)>(::frexpf), x, exp);
}
val<double> frexp(const val<double>& x, const val<int*>& exp) noexcept {
	return invoke<double, double, int*>(static_cast<double (*)(double, int*)>(std::frexp), x, exp);
}

val<float> ldexp(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(::ldexpf), x, exp);
}

val<float> ldexpf(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(::ldexpf), x, exp);
}
val<double> ldexp(const val<double>& x, const val<int>& exp) noexcept {
	return invoke<double, double, int>(static_cast<double (*)(double, int)>(std::ldexp), x, exp);
}

val<float> modf(const val<float>& x, const val<float*>& intpart) noexcept {
	return invoke<float, float, float*>(static_cast<float (*)(float, float*)>(::modff), x, intpart);
}

val<float> modff(const val<float>& x, const val<float*>& intpart) noexcept {
	return invoke<float, float, float*>(static_cast<float (*)(float, float*)>(::modff), x, intpart);
}
val<double> modf(const val<double>& x, const val<double*>& intpart) noexcept {
	return invoke<double, double, double*>(static_cast<double (*)(double, double*)>(std::modf), x, intpart);
}

val<float> scalbn(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(::scalbnf), x, exp);
}
val<float> scalbnf(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(::scalbnf), x, exp);
}
val<double> scalbn(const val<double>& x, const val<int>& exp) noexcept {
	return invoke<double, double, int>(static_cast<double (*)(double, int)>(std::scalbn), x, exp);
}

val<double> scalbln(const val<double>& x, const val<long>& exp) noexcept {
	return invoke<double, double, long>(static_cast<double (*)(double, long)>(std::scalbln), x, exp);
}

val<float> scalblnf(const val<float>& x, const val<long>& exp) noexcept {
	return invoke<float, float, long>(static_cast<float (*)(float, long)>(::scalblnf), x, exp);
}
val<float> scalbln(const val<float>& x, const val<long>& exp) noexcept {
	return invoke<float, float, long>(static_cast<float (*)(float, long)>(::scalblnf), x, exp);
}

val<int> ilogb(const val<double>& x) noexcept {
	return invoke<int, double>(static_cast<int (*)(double)>(std::ilogb), x);
}
val<int> ilogbf(const val<float>& x) noexcept {
	return invoke<int, float>(static_cast<int (*)(float)>(::ilogbf), x);
}
val<int> ilogb(const val<float>& x) noexcept {
	return invoke<int, float>(static_cast<int (*)(float)>(::ilogbf), x);
}

val<double> logb(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::logb), x);
}
val<float> logbf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::logbf), x);
}
val<float> logb(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::logbf), x);
}

val<float> nextafter(const val<float>& from, const val<float>& to) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::nextafterf), from, to);
}
val<double> nextafter(const val<double>& from, const val<double>& to) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::nextafter), from, to);
}

val<float> nextafterf(const val<float>& from, const val<float>& to) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::nextafterf), from, to);
}
val<float> nexttoward(const val<float>& from, const val<long double>& to) noexcept {
	return invoke<float, float, long double>(static_cast<float (*)(float, long double)>(::nexttowardf), from, to);
}
val<double> nexttoward(const val<double>& from, const val<long double>& to) noexcept {
	return invoke<double, double, long double>(static_cast<double (*)(double, long double)>(std::nexttoward), from, to);
}

#if defined(_LIBCPP_VERSION)
val<float> nexttowardf(const val<float>& from, const val<long double>& to) noexcept {
	return invoke<float, float, long double>(static_cast<float (*)(float, long double)>(std::nexttowardf), from, to);
}
#endif

val<float> copysign(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::copysign), x, y);
}
val<double> copysign(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::copysign), x, y);
}

val<float> copysignf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::copysignf), x, y);
}

// Exponential and logarithmic functions
val<float> log(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log), x);
}
val<double> log(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log), x);
}

val<float> logf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::logf), x);
}

val<float> log10(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log10), x);
}
val<double> log10(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log10), x);
}

val<float> log2(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log2), x);
}
val<double> log2(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log2), x);
}

val<float> log10f(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::log10f), x);
}

val<float> expm1(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::expm1f), x);
}
val<double> expm1(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::expm1), x);
}

val<float> expm1f(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::expm1f), x);
}

val<float> log1p(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::log1pf), x);
}
val<double> log1p(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log1p), x);
}
val<float> log1pf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log1pf), x);
}

// Power functions
val<float> pow(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::pow), x, y);
}
val<double> pow(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::pow), x, y);
}

val<float> powf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::powf), x, y);
}

val<float> sqrt(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sqrt), x);
}
val<double> sqrt(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sqrt), x);
}

val<float> sqrtf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::sqrtf), x);
}

val<float> cbrt(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::cbrtf), x);
}
val<double> cbrt(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cbrt), x);
}

val<float> cbrtf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::cbrtf), x);
}

val<float> hypot(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::hypotf), x, y);
}
val<double> hypot(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::hypot), x, y);
}
val<float> hypotf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::hypotf), x, y);
}

val<float> fmod(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmod), x, y);
}

val<float> fmodf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::fmodf), x, y);
}

val<double> remainder(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::remainder), x, y);
}

val<float> remainder(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::remainderf), x, y);
}
val<float> remainderf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::remainderf), x, y);
}

val<double> remquo(const val<double>& x, const val<double>& y, const val<int*>& quo) noexcept {
	return invoke<double, double, double, int*>(static_cast<double (*)(double, double, int*)>(std::remquo), x, y, quo);
}

val<float> remquo(const val<float>& x, const val<float>& y, const val<int*>& quo) noexcept {
	return invoke<float, float, float, int*>(static_cast<float (*)(float, float, int*)>(std::remquof), x, y, quo);
}

val<float> remquof(const val<float>& x, const val<float>& y, const val<int*>& quo) noexcept {
	return invoke<float, float, float, int*>(static_cast<float (*)(float, float, int*)>(::remquof), x, y, quo);
}

val<double> fma(const val<double>& x, const val<double>& y, const val<double>& z) noexcept {
	return invoke<double, double, double, double>(static_cast<double (*)(double, double, double)>(std::fma), x, y, z);
}

val<float> fma(const val<float>& x, const val<float>& y, const val<float>& z) noexcept {
	return invoke<float, float, float, float>(static_cast<float (*)(float, float, float)>(std::fma), x, y, z);
}
val<float> fmaf(const val<float>& x, const val<float>& y, const val<float>& z) noexcept {
	return invoke<float, float, float, float>(static_cast<float (*)(float, float, float)>(::fmaf), x, y, z);
}

val<double> fmod(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fmod), x, y);
}

val<double> nan(const val<const char*>& tagp) noexcept {
	return invoke<double, const char*>(static_cast<double (*)(const char*)>(std::nan), tagp);
}
val<float> nanf(const val<const char*>& tagp) noexcept {
	return invoke<float, const char*>(static_cast<float (*)(const char*)>(std::nanf), tagp);
}

val<double> fmax(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fmax), x, y);
}

val<float> fmax(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmax), x, y);
}
val<float> fmaxf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::fmaxf), x, y);
}

val<double> fmin(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fmin), x, y);
}

val<float> fmin(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmin), x, y);
}
val<float> fminf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::fminf), x, y);
}

val<double> fdim(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fdim), x, y);
}

val<float> fdim(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::fdimf), x, y);
}
val<float> fdimf(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(::fdimf), x, y);
}

val<double> exp(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::exp), x);
}

val<float> exp(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::exp), x);
}
val<float> expf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::expf), x);
}
val<double> exp2(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::exp2), x);
}
val<float> exp2(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::exp2), x);
}
val<float> exp2f(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(::exp2f), x);
}
// Classification functions
val<int> fpclassify(const val<double>& x) noexcept {
	return invoke<int, double>(&nautilus_std_rt_fpclassify, x);
}

val<bool> isfinite(const val<double>& x) noexcept {
	return invoke<bool, double>(&nautilus_std_rt_isfinite, x);
}

val<bool> isinf(const val<double>& x) noexcept {
	return invoke<bool, double>(&nautilus_std_rt_isinf, x);
}

val<bool> isnan(const val<double>& x) noexcept {
	return invoke<bool, double>(&nautilus_std_rt_isnan, x);
}

val<bool> isnormal(const val<double>& x) noexcept {
	return invoke<bool, double>(&nautilus_std_rt_isnormal, x);
}

val<bool> signbit(const val<double>& x) noexcept {
	return invoke<bool, double>(&nautilus_std_rt_signbit, x);
}

// Comparison functions
val<bool> isgreater(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_isgreater, x, y);
}

val<bool> isgreaterequal(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_isgreaterequal, x, y);
}

val<bool> isless(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_isless, x, y);
}

val<bool> islessequal(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_islessequal, x, y);
}

val<bool> islessgreater(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_islessgreater, x, y);
}

val<bool> isunordered(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(&nautilus_std_rt_isunordered, x, y);
}

} // namespace nautilus

// The backend-neutral registration (04 §3.5): the floating-point functions are pure functions of their arguments
// (errno is not modelled), so the optimizer may fold and hoist them and a backend may lower them natively.
namespace {

struct MathIntrinsicRegistrar {
	MathIntrinsicRegistrar() {
		using namespace nautilus::ext;
		constexpr uint32_t pure =
		    AttrNoArgRead | AttrNoArgWrite | AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
#define NAUTILUS_REGISTER_MATH1(fn)                                                                                    \
	registerIntrinsicFor("std." #fn "_f32", static_cast<float (*)(float)>(&std::fn), pure, Owner::Plugin, #fn "f");    \
	registerIntrinsicFor("std." #fn "_f64", static_cast<double (*)(double)>(&std::fn), pure, Owner::Plugin, #fn)
#define NAUTILUS_REGISTER_MATH2(fn)                                                                                    \
	registerIntrinsicFor("std." #fn "_f32", static_cast<float (*)(float, float)>(&std::fn), pure, Owner::Plugin,       \
	                     #fn "f");                                                                                     \
	registerIntrinsicFor("std." #fn "_f64", static_cast<double (*)(double, double)>(&std::fn), pure, Owner::Plugin, #fn)
#define NAUTILUS_REGISTER_MATH_INT(fn, R)                                                                              \
	registerIntrinsicFor("std." #fn "_f32", static_cast<R (*)(float)>(&std::fn), pure, Owner::Plugin, #fn "f");        \
	registerIntrinsicFor("std." #fn "_f64", static_cast<R (*)(double)>(&std::fn), pure, Owner::Plugin, #fn)
		NAUTILUS_REGISTER_MATH1(fabs);
		NAUTILUS_REGISTER_MATH1(sin);
		NAUTILUS_REGISTER_MATH1(cos);
		NAUTILUS_REGISTER_MATH1(tan);
		NAUTILUS_REGISTER_MATH1(asin);
		NAUTILUS_REGISTER_MATH1(acos);
		NAUTILUS_REGISTER_MATH1(atan);
		NAUTILUS_REGISTER_MATH1(sinh);
		NAUTILUS_REGISTER_MATH1(cosh);
		NAUTILUS_REGISTER_MATH1(tanh);
		NAUTILUS_REGISTER_MATH1(exp);
		NAUTILUS_REGISTER_MATH1(exp2);
		NAUTILUS_REGISTER_MATH1(log);
		NAUTILUS_REGISTER_MATH1(log2);
		NAUTILUS_REGISTER_MATH1(log10);
		NAUTILUS_REGISTER_MATH1(sqrt);
		NAUTILUS_REGISTER_MATH1(ceil);
		NAUTILUS_REGISTER_MATH1(floor);
		NAUTILUS_REGISTER_MATH1(trunc);
		NAUTILUS_REGISTER_MATH1(round);
		NAUTILUS_REGISTER_MATH1(rint);
		NAUTILUS_REGISTER_MATH1(nearbyint);
		NAUTILUS_REGISTER_MATH2(atan2);
		NAUTILUS_REGISTER_MATH2(pow);
		NAUTILUS_REGISTER_MATH2(copysign);
		NAUTILUS_REGISTER_MATH2(fmod);
		NAUTILUS_REGISTER_MATH2(fmin);
		NAUTILUS_REGISTER_MATH2(fmax);
		registerIntrinsicFor("std.fma_f32", static_cast<float (*)(float, float, float)>(&std::fma), pure, Owner::Plugin,
		                     "fmaf");
		registerIntrinsicFor("std.fma_f64", static_cast<double (*)(double, double, double)>(&std::fma), pure,
		                     Owner::Plugin, "fma");
		NAUTILUS_REGISTER_MATH_INT(lround, long);
		NAUTILUS_REGISTER_MATH_INT(llround, long long);
		NAUTILUS_REGISTER_MATH_INT(lrint, long);
		NAUTILUS_REGISTER_MATH_INT(llrint, long long);
		registerIntrinsicFor("std.abs_i32", static_cast<int32_t (*)(int32_t)>(&std::abs), pure, Owner::Plugin, "abs");
		registerIntrinsicFor("std.abs_i64", static_cast<int64_t (*)(int64_t)>(&std::abs), pure, Owner::Plugin,
		                     sizeof(long) == sizeof(int64_t) ? "labs" : "llabs");
#undef NAUTILUS_REGISTER_MATH_INT
#undef NAUTILUS_REGISTER_MATH2
#undef NAUTILUS_REGISTER_MATH1
	}
};
const MathIntrinsicRegistrar mathRegistrar_;

} // namespace
