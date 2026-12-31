/**
 * @file runtime.h
 * @brief The functions that compiled code calls by name (docs/plans/nautilus-0.4/21-aot.md §4.5).
 *
 * They are the library `nautilus-rt`, which depends on the C++ runtime and on nothing else of Nautilus: `nautilus`
 * links it, and so does a program that links code compiled ahead of time and no engine. The header is C, since the
 * objects that refer to these symbols are not C++.
 */
#ifndef NAUTILUS_RT_RUNTIME_H
#define NAUTILUS_RT_RUNTIME_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The version of this interface. It changes when a function below changes its signature or its meaning, never
 * otherwise; a new function does not change it.
 */
#define NAUTILUS_RT_ABI 1

/**
 * Defined by the runtime of interface version 1 and referred to by every object compiled against it, so that linking
 * an object with a runtime of another version fails with this name, not at a call.
 */
extern const unsigned char nautilus_rt_abi_1;

/**
 * Throws `nautilus::ArithmeticException` (nautilus/exceptions/ArithmeticException.hpp): the cold path of a checked
 * integer `div` or `rem` whose divisor is 0, or whose dividend is the minimum and whose divisor is -1. Never returns.
 */
void nautilus_rt_throw_arith(void);

/** Float `rem`: `fmod` of the C library. */
float nautilus_rt_fmod_f32(float a, float b);
double nautilus_rt_fmod_f64(double a, double b);

#ifdef __cplusplus
}
#endif

#endif
