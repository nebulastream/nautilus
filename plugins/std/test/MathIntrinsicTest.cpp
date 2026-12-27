#include "ProgramTest.hpp"
#include "nautilus/std/plugin.hpp"
#include <nautilus/std/cmath.h>

namespace nautilus::testing {

namespace {

// ============================================================================
// Cmath Intrinsic Test Functions - Unary Operations
// ============================================================================

// Test function for sin intrinsic
val<float> sinFunction(val<float> x) {
	return sin(x);
}

// Test function for cos intrinsic
val<float> cosFunction(val<float> x) {
	return cos(x);
}

// Test function for sqrt intrinsic
val<float> sqrtFunction(val<float> x) {
	return sqrt(x);
}

// Test function for exp intrinsic
val<float> expFunction(val<float> x) {
	return exp(x);
}

// Test function for log intrinsic
val<float> logFunction(val<float> x) {
	return log(x);
}

// Test function for ceil intrinsic
val<float> ceilFunction(val<float> x) {
	return ceil(x);
}

// Test function for floor intrinsic
val<float> floorFunction(val<float> x) {
	return floor(x);
}

// Test function for fabs intrinsic
val<float> fabsFunction(val<float> x) {
	return fabs(x);
}

// Test function for tan intrinsic
val<float> tanFunction(val<float> x) {
	return tan(x);
}

// Test function for asin intrinsic
val<float> asinFunction(val<float> x) {
	return asin(x);
}

// Test function for acos intrinsic
val<float> acosFunction(val<float> x) {
	return acos(x);
}

// Test function for atan intrinsic
val<float> atanFunction(val<float> x) {
	return atan(x);
}

// ============================================================================
// Cmath Intrinsic Test Functions - Binary Operations
// ============================================================================

// Test function for pow intrinsic
val<float> powFunction(val<float> x, val<float> y) {
	return pow(x, y);
}

// Test function for atan2 intrinsic
val<float> atan2Function(val<float> y, val<float> x) {
	return atan2(y, x);
}

// Test function for fmin intrinsic
val<float> fminFunction(val<float> x, val<float> y) {
	return fmin(x, y);
}

// Test function for fmax intrinsic
val<float> fmaxFunction(val<float> x, val<float> y) {
	return fmax(x, y);
}

// Test function for fmod intrinsic
val<float> fmodFunction(val<float> x, val<float> y) {
	return fmod(x, y);
}

// Test function for copysign intrinsic
val<float> copysignFunction(val<float> x, val<float> y) {
	return copysign(x, y);
}

// ============================================================================
// Cmath Intrinsic Test Functions - Ternary Operations
// ============================================================================

// Test function for fma intrinsic
val<float> fmaFunction(val<float> x, val<float> y, val<float> z) {
	return fma(x, y, z);
}

const std::vector<std::tuple<float>> anyFloats {-2.5f, -1.0f, -0.0f, 0.0f, 0.3f, 1.0f, 2.75f};
const std::vector<std::tuple<float>> positive {0.1f, 1.0f, 2.0f, 100.0f};
const std::vector<std::tuple<float>> unit {-1.0f, -0.5f, 0.0f, 0.25f, 1.0f};
const std::vector<std::tuple<float, float>> floatPairs {{2.0f, 3.0f}, {5.5f, -2.0f}, {0.5f, 0.25f}, {7.0f, 7.5f}};

} // namespace

PROGRAM_TEST("math/sin", sinFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/cos", cosFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/sqrt", sqrtFunction) {
	f.matchesInterpreter(positive);
}
PROGRAM_TEST("math/exp", expFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/log", logFunction) {
	f.matchesInterpreter(positive);
}
PROGRAM_TEST("math/ceil", ceilFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/floor", floorFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/fabs", fabsFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/tan", tanFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/asin", asinFunction) {
	f.matchesInterpreter(unit);
}
PROGRAM_TEST("math/acos", acosFunction) {
	f.matchesInterpreter(unit);
}
PROGRAM_TEST("math/atan", atanFunction) {
	f.matchesInterpreter(anyFloats);
}
PROGRAM_TEST("math/pow", powFunction) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/atan2", atan2Function) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/fmin", fminFunction) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/fmax", fmaxFunction) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/fmod", fmodFunction) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/copysign", copysignFunction) {
	f.matchesInterpreter(floatPairs);
}
PROGRAM_TEST("math/fma", fmaFunction) {
	f.matchesInterpreter({{2.0f, 3.0f, 4.0f}, {-1.5f, 0.1f, 7.0f}});
}

} // namespace nautilus::testing
