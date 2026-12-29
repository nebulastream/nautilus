#include "nautilus/rt/runtime.h"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include <cmath>

// nautilus-rt (docs/plans/nautilus-0.4/21-aot.md §4.5). Nothing here may use the engine, the tracer, NIR or a
// backend: a program that links code compiled ahead of time links this library and not `nautilus`.

extern "C" {

const unsigned char nautilus_rt_abi_1 = NAUTILUS_RT_ABI;

void nautilus_rt_throw_arith(void) {
	throw nautilus::ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
}

float nautilus_rt_fmod_f32(float a, float b) {
	return std::fmod(a, b);
}

double nautilus_rt_fmod_f64(double a, double b) {
	return std::fmod(a, b);
}

} // extern "C"
