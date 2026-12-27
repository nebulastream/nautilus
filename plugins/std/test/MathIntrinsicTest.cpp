#include "FunctionTable.hpp"
#include "ProgramTest.hpp"
#include "nautilus/std/plugin.hpp"
#include <climits>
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

// ============================================================================
// Every function of <cmath> for float and double, against the function of C++
// ============================================================================

namespace {

template <typename T>
constexpr T infinity = std::numeric_limits<T>::infinity();
template <typename T>
constexpr T notANumber = std::numeric_limits<T>::quiet_NaN();

template <typename T>
std::vector<std::tuple<T>> mathInputs() {
	using Limits = std::numeric_limits<T>;
	std::vector<std::tuple<T>> inputs {{T(0)}, {Limits::min()}, {Limits::denorm_min()}, {Limits::max()}, {infinity<T>}};
	// 0.5, 1.5 and 2.5 are halfway between two integers: the functions that round go to different ones. Adding 0.5 to
	// the largest value below 0.5 rounds up to 1, which is how a wrong round() fails.
	for (const double value : {0.3, 0.5, 1.0, 1.5, 2.0, 2.5, 2.75, 10.25, 90.0, 4194303.5}) {
		inputs.emplace_back(T(value));
	}
	inputs.emplace_back(std::nextafter(T(0.5), T(0)));
	const auto positive = inputs;
	for (const auto& [value] : positive) {
		inputs.emplace_back(-value);
	}
	inputs.emplace_back(notANumber<T>);
	return inputs;
}

template <typename T>
void checkUnaryMath(Stage& stage) {
	using R = T;
	std::vector<Row<R, T>> rows {
	    MATH_ROW(abs),           MATH_ROW(fabs),         MATH_ROW(ceil),         MATH_ROW(floor),
	    MATH_ROW(trunc),         MATH_ROW(round),        MATH_ROW(nearbyint),    MATH_ROW(rint),
	    MATH_ROW(logb),          MATH_ROW(sqrt),         APPROXIMATE_ROW(cbrt),  APPROXIMATE_ROW(sin),
	    APPROXIMATE_ROW(cos),    APPROXIMATE_ROW(tan),   APPROXIMATE_ROW(asin),  APPROXIMATE_ROW(acos),
	    APPROXIMATE_ROW(atan),   APPROXIMATE_ROW(sinh),  APPROXIMATE_ROW(cosh),  APPROXIMATE_ROW(tanh),
	    APPROXIMATE_ROW(asinh),  APPROXIMATE_ROW(acosh), APPROXIMATE_ROW(atanh), APPROXIMATE_ROW(exp),
	    APPROXIMATE_ROW(exp2),   APPROXIMATE_ROW(expm1), APPROXIMATE_ROW(log),   APPROXIMATE_ROW(log2),
	    APPROXIMATE_ROW(log10),  APPROXIMATE_ROW(log1p), APPROXIMATE_ROW(erf),   APPROXIMATE_ROW(erfc),
	    APPROXIMATE_ROW(tgamma), APPROXIMATE_ROW(lgamma)};
	if constexpr (std::is_same_v<T, float>) {
		rows.insert(rows.end(), {FLOAT_ROW(fabs),
		                         FLOAT_ROW(ceil),
		                         FLOAT_ROW(floor),
		                         FLOAT_ROW(trunc),
		                         FLOAT_ROW(round),
		                         FLOAT_ROW(nearbyint),
		                         FLOAT_ROW(rint),
		                         FLOAT_ROW(logb),
		                         FLOAT_ROW(sqrt),
		                         APPROXIMATE_FLOAT_ROW(cbrt),
		                         APPROXIMATE_FLOAT_ROW(sin),
		                         APPROXIMATE_FLOAT_ROW(cos),
		                         APPROXIMATE_FLOAT_ROW(tan),
		                         APPROXIMATE_FLOAT_ROW(asin),
		                         APPROXIMATE_FLOAT_ROW(acos),
		                         APPROXIMATE_FLOAT_ROW(atan),
		                         APPROXIMATE_FLOAT_ROW(sinh),
		                         APPROXIMATE_FLOAT_ROW(cosh),
		                         APPROXIMATE_FLOAT_ROW(tanh),
		                         APPROXIMATE_FLOAT_ROW(asinh),
		                         APPROXIMATE_FLOAT_ROW(acosh),
		                         APPROXIMATE_FLOAT_ROW(atanh),
		                         APPROXIMATE_FLOAT_ROW(exp),
		                         APPROXIMATE_FLOAT_ROW(exp2),
		                         APPROXIMATE_FLOAT_ROW(expm1),
		                         APPROXIMATE_FLOAT_ROW(log),
		                         APPROXIMATE_FLOAT_ROW(log10),
		                         APPROXIMATE_FLOAT_ROW(log1p),
		                         APPROXIMATE_FLOAT_ROW(erf),
		                         APPROXIMATE_FLOAT_ROW(erfc),
		                         APPROXIMATE_FLOAT_ROW(tgamma),
		                         APPROXIMATE_FLOAT_ROW(lgamma)});
	}
	checkRows(stage, rows, mathInputs<T>());
}

// `fmin` and `fmax` may return either zero for 0.0 and -0.0; adding 0.0 makes it the positive one.
#define MIN_MAX_ROW(traced, name)                                                                                      \
	{#traced, [](val<T> x, val<T> y) -> val<T> { return nautilus::traced(x, y) + T(0); },                              \
	 [](T x, T y) -> T { return std::name(x, y) + T(0); }}

template <typename T>
void checkBinaryMath(Stage& stage) {
	using R = T;
	std::vector<Row<R, T, T>> rows {MATH_ROW(fmod),          MATH_ROW(remainder),    MATH_ROW(fdim),
	                                MATH_ROW(copysign),      MATH_ROW(nextafter),    MATH_ROW(nexttoward),
	                                APPROXIMATE_ROW(pow),    APPROXIMATE_ROW(atan2), APPROXIMATE_ROW(hypot),
	                                MIN_MAX_ROW(fmin, fmin), MIN_MAX_ROW(fmax, fmax)};
	if constexpr (std::is_same_v<T, float>) {
		rows.insert(rows.end(),
		            {FLOAT_ROW(fmod), FLOAT_ROW(remainder), FLOAT_ROW(fdim), FLOAT_ROW(copysign), FLOAT_ROW(nextafter),
		             FLOAT_ROW(nexttoward), APPROXIMATE_FLOAT_ROW(pow), APPROXIMATE_FLOAT_ROW(atan2),
		             APPROXIMATE_FLOAT_ROW(hypot), MIN_MAX_ROW(fminf, fmin), MIN_MAX_ROW(fmaxf, fmax)});
	}
	checkRows(
	    stage, rows,
	    pairsOf<T>({T(0), T(-0.0), T(0.5), T(1), T(-1), T(-2.5), T(3), T(7.25), std::numeric_limits<T>::denorm_min(),
	                std::numeric_limits<T>::max(), infinity<T>, -infinity<T>, notANumber<T>}));
}

template <typename T>
void checkScaling(Stage& stage) {
	using R = T;
	std::vector<Row<R, T, int32_t>> rows {
	    MATH_ROW(ldexp),
	    MATH_ROW(scalbn),
	    {"scalbln", [](val<T> x, val<int32_t> exponent) { return scalbln(x, static_cast<val<long>>(exponent)); },
	     [](T x, int32_t exponent) { return std::scalbln(x, long {exponent}); }}};
	if constexpr (std::is_same_v<T, float>) {
		rows.insert(
		    rows.end(),
		    {FLOAT_ROW(ldexp),
		     FLOAT_ROW(scalbn),
		     {"scalblnf", [](val<T> x, val<int32_t> exponent) { return scalblnf(x, static_cast<val<long>>(exponent)); },
		      [](T x, int32_t exponent) { return std::scalbln(x, long {exponent}); }}});
	}
	std::vector<std::tuple<T, int32_t>> inputs;
	for (const T value : {T(0), T(-0.0), T(1), T(-1.5), T(0.3), infinity<T>, notANumber<T>}) {
		// the last four leave the range of the type, upwards and through the subnormal numbers to zero
		for (const int32_t exponent : {0, 1, -1, 10, std::numeric_limits<T>::max_exponent + 1,
		                               std::numeric_limits<T>::min_exponent - 3, INT_MAX, INT_MIN}) {
			inputs.emplace_back(value, exponent);
		}
	}
	checkRows(stage, rows, inputs);
}

template <typename T>
void checkRoundingToInteger(Stage& stage) {
	using R = int64_t;
	std::vector<std::tuple<T>> inputs;
	for (const auto& [value] : mathInputs<T>()) {
		// the result is unspecified for a value that no long represents
		if (std::abs(value) < T(1e18)) {
			inputs.emplace_back(value);
		}
	}
	inputs.emplace_back(T(-1e18));
	std::vector<Row<R, T>> rows {MATH_ROW(lround), MATH_ROW(llround), MATH_ROW(lrint), MATH_ROW(llrint)};
	// ... but ilogb has a result for each value, also for a zero, an infinity and a NaN
	std::vector<Row<R, T>> exponentRows {MATH_ROW(ilogb)};
	if constexpr (std::is_same_v<T, float>) {
		rows.insert(rows.end(), {FLOAT_ROW(lround), FLOAT_ROW(llround), FLOAT_ROW(lrint), FLOAT_ROW(llrint)});
		exponentRows.push_back(FLOAT_ROW(ilogb));
	}
	checkRows(stage, rows, inputs);
	checkRows(stage, exponentRows, mathInputs<T>());
}

template <typename T>
void checkTernaryMath(Stage& stage) {
	using R = T;
	// lerp is only exact at the ends
	std::vector<Row<R, T, T, T>> rows {MATH_ROW(fma), APPROXIMATE_ROW(lerp)};
	if constexpr (std::is_same_v<T, float>) {
		rows.push_back(FLOAT_ROW(fma));
	}
	// The square of 1 + epsilon is not representable: a product rounded before the addition makes the last sum 0.
	constexpr T epsilon = std::numeric_limits<T>::epsilon(), square = T(1) + epsilon;
	REQUIRE(std::fma(square, square, -(T(1) + 2 * epsilon)) == epsilon * epsilon);
	checkRows(stage, rows,
	          {{T(2), T(3), T(4)},
	           {T(2), T(3), T(0)},
	           {T(2), T(3), T(1)},
	           {T(2), T(3), T(0.25)},
	           {T(-1.5), T(0.1), T(7)},
	           {T(4), T(4), T(0.3)},
	           {infinity<T>, T(0), T(1)},
	           {notANumber<T>, T(1), T(1)},
	           {std::numeric_limits<T>::max(), T(2), -std::numeric_limits<T>::max()},
	           {square, square, -(T(1) + 2 * epsilon)}});
}

/// The functions with a second result, which they store.
template <typename T>
void twoResults(val<T> x, val<T> y, val<T*> results, val<int32_t*> integers) {
	results[0] = frexp(x, integers);
	results[1] = modf(x, results + 2);
	results[3] = remquo(x, y, integers + 1);
}

/// The same with their C names.
void twoResultsF(val<float> x, val<float> y, val<float*> results, val<int32_t*> integers) {
	results[0] = frexpf(x, integers);
	results[1] = modff(x, results + 2);
	results[3] = remquof(x, y, integers + 1);
}

template <typename T>
void checkTwoResults(Stage& stage, void (*function)(val<T>, val<T>, val<T*>, val<int32_t*>)) {
	const auto f = stage.registerFunction(function);
	for (const auto& [x] : mathInputs<T>()) {
		for (const T y : {T(1), T(-0.75), T(3)}) {
			std::array<T, 4> results {}, expected {};
			std::array<int32_t, 2> integers {}, expectedIntegers {};
			f(x, y, results.data(), integers.data());
			expected[0] = std::frexp(x, &expectedIntegers[0]);
			expected[1] = std::modf(x, &expected[2]);
			expected[3] = std::remquo(x, y, &expectedIntegers[1]);
			CAPTURE(x, y, results, expected, integers, expectedIntegers);
			for (size_t i = 0; i < results.size(); ++i) {
				CHECK(isResult(results[i], expected[i], Accuracy::Exact));
			}
			if (std::isfinite(x)) { // the integers are unspecified otherwise
				CHECK(integers == expectedIntegers);
			}
		}
	}
}

} // namespace

TEST_CASE("math: the functions of one value are those of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkUnaryMath<float>(stage);
		checkUnaryMath<double>(stage);
	});
}

TEST_CASE("math: the functions of two values are those of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkBinaryMath<float>(stage);
		checkBinaryMath<double>(stage);
		checkScaling<float>(stage);
		checkScaling<double>(stage);
	});
}

TEST_CASE("math: rounding to an integer is that of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkRoundingToInteger<float>(stage);
		checkRoundingToInteger<double>(stage);
	});
}

TEST_CASE("math: the functions of three values are those of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkTernaryMath<float>(stage);
		checkTernaryMath<double>(stage);
	});
}

TEST_CASE("math: frexp, modf and remquo store their second result", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkTwoResults<float>(stage, twoResults<float>);
		checkTwoResults<float>(stage, twoResultsF);
		checkTwoResults<double>(stage, twoResults<double>);
	});
}

TEST_CASE("math: abs of integers", "[std][math]") {
	forEachStage([](Stage& stage) {
		const auto check = [&]<typename R>(std::type_identity<R>) {
			const R max = std::numeric_limits<R>::max(), min = std::numeric_limits<R>::min();
			// C++ computes with int: the smallest int8_t has an absolute value there, the smallest int32_t has none
			checkRows(stage, std::vector<Row<R, R>> {MATH_ROW(abs)},
			          {{0}, {1}, {-1}, {max}, {static_cast<R>(-max)}, {sizeof(R) < sizeof(int) ? min : max}});
		};
		check(std::type_identity<int8_t> {});
		check(std::type_identity<int16_t> {});
		check(std::type_identity<int32_t> {});
		check(std::type_identity<int64_t> {});
	});
}

TEST_CASE("math: classification and comparison are those of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		using R = int32_t;
		checkRows(stage,
		          std::vector<Row<R, double>> {MATH_ROW(fpclassify), MATH_ROW(isfinite), MATH_ROW(isinf),
		                                       MATH_ROW(isnan), MATH_ROW(isnormal), MATH_ROW(signbit)},
		          mathInputs<double>());
		checkRows(stage,
		          std::vector<Row<R, double, double>> {MATH_ROW(isgreater), MATH_ROW(isgreaterequal), MATH_ROW(isless),
		                                               MATH_ROW(islessequal), MATH_ROW(islessgreater),
		                                               MATH_ROW(isunordered)},
		          pairsOf<double>({0.0, -0.0, 1.5, -1.5, infinity<double>, -infinity<double>, notANumber<double>}));
	});
}

namespace {
val<double> nanOf(val<const char*> tag) {
	return nautilus::nan(tag);
}
val<float> nanfOf(val<const char*> tag) {
	return nautilus::nanf(tag);
}
} // namespace

PROGRAM_TEST("math/nan", nanOf) {
	REQUIRE(std::bit_cast<uint64_t>(f("")) == std::bit_cast<uint64_t>(std::nan("")));
	REQUIRE(std::bit_cast<uint64_t>(f("42")) == std::bit_cast<uint64_t>(std::nan("42")));
}

PROGRAM_TEST("math/nanf", nanfOf) {
	REQUIRE(std::bit_cast<uint32_t>(f("")) == std::bit_cast<uint32_t>(std::nanf("")));
	REQUIRE(std::bit_cast<uint32_t>(f("42")) == std::bit_cast<uint32_t>(std::nanf("42")));
}

} // namespace nautilus::testing
