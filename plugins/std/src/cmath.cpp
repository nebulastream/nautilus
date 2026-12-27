#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <cmath>
#include <cstdint>
#include <nautilus/function.hpp>
#include <nautilus/std/cmath.h>
#include <numbers>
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
// C++ computes the absolute value of a small integer as an int, which these convert back.
val<int8_t> abs(const val<int8_t>& x) noexcept {
	return invoke(+[](int8_t x) noexcept { return static_cast<int8_t>(std::abs(x)); }, x);
}
val<int16_t> abs(const val<int16_t>& x) noexcept {
	return invoke(+[](int16_t x) noexcept { return static_cast<int16_t>(std::abs(x)); }, x);
}
val<int32_t> abs(const val<int32_t>& x) noexcept {
	return invoke<int32_t, int32_t>(static_cast<int32_t (*)(int32_t)>(std::abs), x);
}
val<int64_t> abs(const val<int64_t>& x) noexcept {
	return invoke<int64_t, int64_t>(static_cast<int64_t (*)(int64_t)>(std::abs), x);
}

val<float> sin(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sin), x);
}

val<double> sin(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sin), x);
}
val<float> tan(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::tan), x);
}
val<double> tan(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tan), x);
}
val<float> asin(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::asin), x);
}
val<double> asin(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::asin), x);
}
val<float> cos(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::cos), x);
}
val<double> cos(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cos), x);
}

val<float> acos(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::acos), x);
}
val<double> acos(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::acos), x);
}

val<float> atan(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::atan), x);
}
val<double> atan(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::atan), x);
}
val<float> atan2(const val<float>& y, const val<float>& x) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::atan2), y, x);
}
val<double> atan2(const val<double>& y, const val<double>& x) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::atan2), y, x);
}

val<float> sinh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sinh), x);
}
val<double> sinh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sinh), x);
}

val<float> cosh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::cosh), x);
}
val<double> cosh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cosh), x);
}

val<float> tanh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::tanh), x);
}
val<double> tanh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tanh), x);
}

val<float> asinh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::asinh), x);
}
val<double> asinh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::asinh), x);
}
val<float> acosh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::acosh), x);
}
val<double> acosh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::acosh), x);
}

val<float> atanh(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::atanh), x);
}
val<double> atanh(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::atanh), x);
}

val<float> erf(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::erf), x);
}
val<double> erf(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::erf), x);
}

val<float> erfc(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::erfc), x);
}
val<double> erfc(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::erfc), x);
}

val<float> tgamma(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::tgamma), x);
}
val<double> tgamma(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::tgamma), x);
}

val<float> lgamma(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::lgamma), x);
}
val<double> lgamma(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::lgamma), x);
}

val<float> ceil(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::ceil), x);
}
val<double> ceil(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::ceil), x);
}

val<float> floor(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::floor), x);
}
val<double> floor(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::floor), x);
}

val<float> trunc(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::trunc), x);
}
val<double> trunc(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::trunc), x);
}

val<float> round(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::round), x);
}
val<double> round(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::round), x);
}

val<long> lround(const val<float>& x) noexcept {
	return invoke<long, float>(static_cast<long (*)(float)>(std::lround), x);
}
val<long> lround(const val<double>& x) noexcept {
	return invoke<long, double>(static_cast<long (*)(double)>(std::lround), x);
}

val<long long> llround(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(std::llround), x);
}
val<long long> llround(const val<double>& x) noexcept {
	return invoke<long long, double>(static_cast<long long (*)(double)>(std::llround), x);
}

val<float> nearbyint(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::nearbyint), x);
}
val<double> nearbyint(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::nearbyint), x);
}

val<float> rint(const val<float>& x) noexcept {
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

val<long long> llrint(const val<float>& x) noexcept {
	return invoke<long long, float>(static_cast<long long (*)(float)>(std::llrint), x);
}
val<long long> llrint(const val<double>& x) noexcept {
	return invoke<long long, double>(static_cast<long long (*)(double)>(std::llrint), x);
}

val<float> frexp(const val<float>& x, const val<int*>& exp) noexcept {
	return invoke<float, float, int*>(static_cast<float (*)(float, int*)>(std::frexp), x, exp);
}

val<double> frexp(const val<double>& x, const val<int*>& exp) noexcept {
	return invoke<double, double, int*>(static_cast<double (*)(double, int*)>(std::frexp), x, exp);
}

val<float> ldexp(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(std::ldexp), x, exp);
}

val<double> ldexp(const val<double>& x, const val<int>& exp) noexcept {
	return invoke<double, double, int>(static_cast<double (*)(double, int)>(std::ldexp), x, exp);
}

val<float> modf(const val<float>& x, const val<float*>& intpart) noexcept {
	return invoke<float, float, float*>(static_cast<float (*)(float, float*)>(std::modf), x, intpart);
}

val<double> modf(const val<double>& x, const val<double*>& intpart) noexcept {
	return invoke<double, double, double*>(static_cast<double (*)(double, double*)>(std::modf), x, intpart);
}

val<float> scalbn(const val<float>& x, const val<int>& exp) noexcept {
	return invoke<float, float, int>(static_cast<float (*)(float, int)>(std::scalbn), x, exp);
}
val<double> scalbn(const val<double>& x, const val<int>& exp) noexcept {
	return invoke<double, double, int>(static_cast<double (*)(double, int)>(std::scalbn), x, exp);
}

val<double> scalbln(const val<double>& x, const val<long>& exp) noexcept {
	return invoke<double, double, long>(static_cast<double (*)(double, long)>(std::scalbln), x, exp);
}

val<float> scalbln(const val<float>& x, const val<long>& exp) noexcept {
	return invoke<float, float, long>(static_cast<float (*)(float, long)>(std::scalbln), x, exp);
}

val<int> ilogb(const val<double>& x) noexcept {
	return invoke<int, double>(static_cast<int (*)(double)>(std::ilogb), x);
}
val<int> ilogb(const val<float>& x) noexcept {
	return invoke<int, float>(static_cast<int (*)(float)>(std::ilogb), x);
}

val<double> logb(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::logb), x);
}
val<float> logb(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::logb), x);
}

val<float> nextafter(const val<float>& from, const val<float>& to) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::nextafter), from, to);
}
val<double> nextafter(const val<double>& from, const val<double>& to) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::nextafter), from, to);
}

val<float> nexttoward(const val<float>& from, const val<float>& to) noexcept {
	// a val has no long double
	return invoke(
	    +[](float from, float to) noexcept -> float { return std::nexttoward(from, static_cast<long double>(to)); },
	    from, to);
}
val<double> nexttoward(const val<double>& from, const val<double>& to) noexcept {
	// a val has no long double
	return invoke(
	    +[](double from, double to) noexcept -> double { return std::nexttoward(from, static_cast<long double>(to)); },
	    from, to);
}

val<float> copysign(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::copysign), x, y);
}
val<double> copysign(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::copysign), x, y);
}

// Exponential and logarithmic functions
val<float> log(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log), x);
}
val<double> log(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log), x);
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

val<float> expm1(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::expm1), x);
}
val<double> expm1(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::expm1), x);
}

val<float> log1p(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::log1p), x);
}
val<double> log1p(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::log1p), x);
}

// Power functions
val<float> pow(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::pow), x, y);
}
val<double> pow(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::pow), x, y);
}

val<float> sqrt(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::sqrt), x);
}
val<double> sqrt(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::sqrt), x);
}

val<float> cbrt(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::cbrt), x);
}
val<double> cbrt(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::cbrt), x);
}

val<float> hypot(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::hypot), x, y);
}
val<double> hypot(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::hypot), x, y);
}

val<float> fmod(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmod), x, y);
}

val<double> remainder(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::remainder), x, y);
}

val<float> remainder(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::remainder), x, y);
}

val<double> remquo(const val<double>& x, const val<double>& y, const val<int*>& quo) noexcept {
	return invoke<double, double, double, int*>(static_cast<double (*)(double, double, int*)>(std::remquo), x, y, quo);
}

val<float> remquo(const val<float>& x, const val<float>& y, const val<int*>& quo) noexcept {
	return invoke<float, float, float, int*>(static_cast<float (*)(float, float, int*)>(std::remquof), x, y, quo);
}

val<double> fma(const val<double>& x, const val<double>& y, const val<double>& z) noexcept {
	return invoke<double, double, double, double>(static_cast<double (*)(double, double, double)>(std::fma), x, y, z);
}

val<float> fma(const val<float>& x, const val<float>& y, const val<float>& z) noexcept {
	return invoke<float, float, float, float>(static_cast<float (*)(float, float, float)>(std::fmaf), x, y, z);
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

val<float> lerp(const val<float>& a, const val<float>& b, const val<float>& c) noexcept {
	// by a call, as std::lerp of libc++ has overloads that a cast to a function pointer cannot choose from
	return invoke(+[](float a, float b, float c) noexcept { return std::lerp(a, b, c); }, a, b, c);
}
val<double> lerp(const val<double>& a, const val<double>& b, const val<double>& c) noexcept {
	return invoke(+[](double a, double b, double c) noexcept { return std::lerp(a, b, c); }, a, b, c);
}

val<double> fmax(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fmax), x, y);
}
val<float> fmax(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmax), x, y);
}

val<double> fmin(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fmin), x, y);
}

val<float> fmin(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fmin), x, y);
}

val<double> fdim(const val<double>& x, const val<double>& y) noexcept {
	return invoke<double, double, double>(static_cast<double (*)(double, double)>(std::fdim), x, y);
}

val<float> fdim(const val<float>& x, const val<float>& y) noexcept {
	return invoke<float, float, float>(static_cast<float (*)(float, float)>(std::fdim), x, y);
}

val<double> exp(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::exp), x);
}

val<float> exp(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::exp), x);
}
val<double> exp2(const val<double>& x) noexcept {
	return invoke<double, double>(static_cast<double (*)(double)>(std::exp2), x);
}
val<float> exp2(const val<float>& x) noexcept {
	return invoke<float, float>(static_cast<float (*)(float)>(std::exp2f), x);
}

// The names of C with the suffix `f`: the functions above, for a float.
#define NAUTILUS_MATH_F1(fn)                                                                                           \
	val<float> fn##f(const val<float>& x) noexcept {                                                                   \
		return fn(x);                                                                                                  \
	}
#define NAUTILUS_MATH_F2(fn)                                                                                           \
	val<float> fn##f(const val<float>& x, const val<float>& y) noexcept {                                              \
		return fn(x, y);                                                                                               \
	}
#define NAUTILUS_MATH_F_INT(fn, R)                                                                                     \
	val<R> fn##f(const val<float>& x) noexcept {                                                                       \
		return fn(x);                                                                                                  \
	}
#define NAUTILUS_MATH_F_WITH(fn, T)                                                                                    \
	val<float> fn##f(const val<float>& x, const val<T>& y) noexcept {                                                  \
		return fn(x, y);                                                                                               \
	}
NAUTILUS_MATH_F1(fabs)
NAUTILUS_MATH_F1(sqrt)
NAUTILUS_MATH_F1(cbrt)
NAUTILUS_MATH_F1(exp)
NAUTILUS_MATH_F1(exp2)
NAUTILUS_MATH_F1(expm1)
NAUTILUS_MATH_F1(log)
NAUTILUS_MATH_F1(log10)
NAUTILUS_MATH_F1(log1p)
NAUTILUS_MATH_F1(sin)
NAUTILUS_MATH_F1(cos)
NAUTILUS_MATH_F1(tan)
NAUTILUS_MATH_F1(asin)
NAUTILUS_MATH_F1(acos)
NAUTILUS_MATH_F1(atan)
NAUTILUS_MATH_F1(sinh)
NAUTILUS_MATH_F1(cosh)
NAUTILUS_MATH_F1(tanh)
NAUTILUS_MATH_F1(asinh)
NAUTILUS_MATH_F1(acosh)
NAUTILUS_MATH_F1(atanh)
NAUTILUS_MATH_F1(erf)
NAUTILUS_MATH_F1(erfc)
NAUTILUS_MATH_F1(tgamma)
NAUTILUS_MATH_F1(lgamma)
NAUTILUS_MATH_F1(ceil)
NAUTILUS_MATH_F1(floor)
NAUTILUS_MATH_F1(trunc)
NAUTILUS_MATH_F1(round)
NAUTILUS_MATH_F1(nearbyint)
NAUTILUS_MATH_F1(rint)
NAUTILUS_MATH_F1(logb)
NAUTILUS_MATH_F2(fmod)
NAUTILUS_MATH_F2(remainder)
NAUTILUS_MATH_F2(fmax)
NAUTILUS_MATH_F2(fmin)
NAUTILUS_MATH_F2(fdim)
NAUTILUS_MATH_F2(pow)
NAUTILUS_MATH_F2(hypot)
NAUTILUS_MATH_F2(atan2)
NAUTILUS_MATH_F2(copysign)
NAUTILUS_MATH_F2(nextafter)
NAUTILUS_MATH_F2(nexttoward)
NAUTILUS_MATH_F_INT(lround, long)
NAUTILUS_MATH_F_INT(llround, long long)
NAUTILUS_MATH_F_INT(lrint, long)
NAUTILUS_MATH_F_INT(llrint, long long)
NAUTILUS_MATH_F_INT(ilogb, int)
NAUTILUS_MATH_F_WITH(frexp, int*)
NAUTILUS_MATH_F_WITH(ldexp, int)
NAUTILUS_MATH_F_WITH(modf, float*)
NAUTILUS_MATH_F_WITH(scalbn, int)
NAUTILUS_MATH_F_WITH(scalbln, long)
#undef NAUTILUS_MATH_F_WITH
#undef NAUTILUS_MATH_F_INT
#undef NAUTILUS_MATH_F2
#undef NAUTILUS_MATH_F1
val<float> fmaf(const val<float>& x, const val<float>& y, const val<float>& z) noexcept {
	return fma(x, y, z);
}
val<float> remquof(const val<float>& x, const val<float>& y, const val<int*>& quo) noexcept {
	return remquo(x, y, quo);
}

// Mathematical special functions, which not every standard library has. That of GCC throws for some arguments
// outside of the domain, so these are not noexcept.
#ifdef __STDCPP_MATH_SPEC_FUNCS__
#define NAUTILUS_SPECIAL_MATH1(fn)                                                                                     \
	val<float> fn(const val<float>& x) {                                                                               \
		return invoke(static_cast<float (*)(float)>(std::fn), x);                                                      \
	}                                                                                                                  \
	val<double> fn(const val<double>& x) {                                                                             \
		return invoke(static_cast<double (*)(double)>(std::fn), x);                                                    \
	}                                                                                                                  \
	val<float> fn##f(const val<float>& x) {                                                                            \
		return fn(x);                                                                                                  \
	}
#define NAUTILUS_SPECIAL_MATH2(fn)                                                                                     \
	val<float> fn(const val<float>& x, const val<float>& y) {                                                          \
		return invoke(static_cast<float (*)(float, float)>(std::fn), x, y);                                            \
	}                                                                                                                  \
	val<double> fn(const val<double>& x, const val<double>& y) {                                                       \
		return invoke(static_cast<double (*)(double, double)>(std::fn), x, y);                                         \
	}                                                                                                                  \
	val<float> fn##f(const val<float>& x, const val<float>& y) {                                                       \
		return fn(x, y);                                                                                               \
	}
// a polynomial or function of a degree or order
#define NAUTILUS_SPECIAL_MATH_N(fn)                                                                                    \
	val<float> fn(const val<unsigned int>& n, const val<float>& x) {                                                   \
		return invoke(static_cast<float (*)(unsigned int, float)>(std::fn), n, x);                                     \
	}                                                                                                                  \
	val<double> fn(const val<unsigned int>& n, const val<double>& x) {                                                 \
		return invoke(static_cast<double (*)(unsigned int, double)>(std::fn), n, x);                                   \
	}                                                                                                                  \
	val<float> fn##f(const val<unsigned int>& n, const val<float>& x) {                                                \
		return fn(n, x);                                                                                               \
	}
// of a degree and an order, of the type I
#define NAUTILUS_SPECIAL_MATH_NM(fn, I)                                                                                \
	val<float> fn(const val<I>& n, const val<I>& m, const val<float>& x) {                                             \
		return invoke(+[](I n, I m, float x) -> float { return std::fn(n, m, x); }, n, m, x);                          \
	}                                                                                                                  \
	val<double> fn(const val<I>& n, const val<I>& m, const val<double>& x) {                                           \
		return invoke(+[](I n, I m, double x) -> double { return std::fn(n, m, x); }, n, m, x);                        \
	}                                                                                                                  \
	val<float> fn##f(const val<I>& n, const val<I>& m, const val<float>& x) {                                          \
		return fn(n, m, x);                                                                                            \
	}
NAUTILUS_SPECIAL_MATH1(comp_ellint_1)
NAUTILUS_SPECIAL_MATH1(comp_ellint_2)
NAUTILUS_SPECIAL_MATH1(expint)
NAUTILUS_SPECIAL_MATH1(riemann_zeta)
NAUTILUS_SPECIAL_MATH2(beta)
NAUTILUS_SPECIAL_MATH2(comp_ellint_3)
NAUTILUS_SPECIAL_MATH2(cyl_bessel_i)
NAUTILUS_SPECIAL_MATH2(cyl_bessel_j)
NAUTILUS_SPECIAL_MATH2(cyl_bessel_k)
NAUTILUS_SPECIAL_MATH2(cyl_neumann)
NAUTILUS_SPECIAL_MATH2(ellint_1)
NAUTILUS_SPECIAL_MATH2(ellint_2)
NAUTILUS_SPECIAL_MATH_N(hermite)
NAUTILUS_SPECIAL_MATH_N(laguerre)
NAUTILUS_SPECIAL_MATH_N(legendre)
NAUTILUS_SPECIAL_MATH_N(sph_bessel)
NAUTILUS_SPECIAL_MATH_N(sph_neumann)
NAUTILUS_SPECIAL_MATH_NM(assoc_laguerre, unsigned int)
NAUTILUS_SPECIAL_MATH_NM(assoc_legendre, uint8_t)
NAUTILUS_SPECIAL_MATH_NM(sph_legendre, unsigned int)
#undef NAUTILUS_SPECIAL_MATH_NM
#undef NAUTILUS_SPECIAL_MATH_N
#undef NAUTILUS_SPECIAL_MATH2
#undef NAUTILUS_SPECIAL_MATH1
val<float> ellint_3(const val<float>& k, const val<float>& nu, const val<float>& phi) {
	return invoke(static_cast<float (*)(float, float, float)>(std::ellint_3), k, nu, phi);
}
val<double> ellint_3(const val<double>& k, const val<double>& nu, const val<double>& phi) {
	return invoke(static_cast<double (*)(double, double, double)>(std::ellint_3), k, nu, phi);
}
val<float> ellint_3f(const val<float>& k, const val<float>& nu, const val<float>& phi) {
	return ellint_3(k, nu, phi);
}
#endif

// Classification functions
val<int> fpclassify(const val<double>& x) noexcept {
	return invoke<int, double>(static_cast<int (*)(double)>(std::fpclassify), x);
}

val<bool> isfinite(const val<double>& x) noexcept {
	return invoke<bool, double>(static_cast<bool (*)(double)>(std::isfinite), x);
}

val<bool> isinf(const val<double>& x) noexcept {
	return invoke<bool, double>(static_cast<bool (*)(double)>(std::isinf), x);
}

val<bool> isnan(const val<double>& x) noexcept {
	return invoke<bool, double>(static_cast<bool (*)(double)>(std::isnan), x);
}

val<bool> isnormal(const val<double>& x) noexcept {
	return invoke<bool, double>(static_cast<bool (*)(double)>(std::isnormal), x);
}

val<bool> signbit(const val<double>& x) noexcept {
	return invoke<bool, double>(static_cast<bool (*)(double)>(std::signbit), x);
}

// Comparison functions
val<bool> isgreater(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::isgreater), x, y);
}

val<bool> isgreaterequal(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::isgreaterequal), x, y);
}

val<bool> isless(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::isless), x, y);
}

val<bool> islessequal(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::islessequal), x, y);
}

val<bool> islessgreater(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::islessgreater), x, y);
}

val<bool> isunordered(const val<double>& x, const val<double>& y) noexcept {
	return invoke<bool, double, double>(static_cast<bool (*)(double, double)>(std::isunordered), x, y);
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
	registerIntrinsicFor("std." #fn "_f32", static_cast<float (*)(float)>(&std::fn), pure);                            \
	registerIntrinsicFor("std." #fn "_f64", static_cast<double (*)(double)>(&std::fn), pure)
#define NAUTILUS_REGISTER_MATH2(fn)                                                                                    \
	registerIntrinsicFor("std." #fn "_f32", static_cast<float (*)(float, float)>(&std::fn), pure);                     \
	registerIntrinsicFor("std." #fn "_f64", static_cast<double (*)(double, double)>(&std::fn), pure)
#define NAUTILUS_REGISTER_MATH_INT(fn, R)                                                                              \
	registerIntrinsicFor("std." #fn "_f32", static_cast<R (*)(float)>(&std::fn), pure);                                \
	registerIntrinsicFor("std." #fn "_f64", static_cast<R (*)(double)>(&std::fn), pure)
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
		registerIntrinsicFor("std.fma_f32", static_cast<float (*)(float, float, float)>(&std::fma), pure);
		registerIntrinsicFor("std.fma_f64", static_cast<double (*)(double, double, double)>(&std::fma), pure);
		NAUTILUS_REGISTER_MATH_INT(lround, long);
		NAUTILUS_REGISTER_MATH_INT(llround, long long);
		NAUTILUS_REGISTER_MATH_INT(lrint, long);
		NAUTILUS_REGISTER_MATH_INT(llrint, long long);
		registerIntrinsicFor("std.abs_i32", static_cast<int32_t (*)(int32_t)>(&std::abs), pure);
		registerIntrinsicFor("std.abs_i64", static_cast<int64_t (*)(int64_t)>(&std::abs), pure);
#undef NAUTILUS_REGISTER_MATH_INT
#undef NAUTILUS_REGISTER_MATH2
#undef NAUTILUS_REGISTER_MATH1
	}
};
const MathIntrinsicRegistrar mathRegistrar_;

} // namespace
