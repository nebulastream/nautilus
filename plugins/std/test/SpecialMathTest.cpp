#include "FunctionTable.hpp"
#include <nautilus/std/cmath.h>
#include <stdexcept>

#ifdef __STDCPP_MATH_SPEC_FUNCS__

namespace nautilus::testing {

namespace {

template <typename T>
void checkSpecialFunctions(Stage& stage) {
	using R = T;
	const T nan = std::numeric_limits<T>::quiet_NaN();

	std::vector<Row<R, T>> ofOne {APPROXIMATE_ROW(comp_ellint_1), APPROXIMATE_ROW(comp_ellint_2),
	                              APPROXIMATE_ROW(expint), APPROXIMATE_ROW(riemann_zeta)};
	std::vector<Row<R, T, T>> ofTwo {APPROXIMATE_ROW(beta),         APPROXIMATE_ROW(comp_ellint_3),
	                                 APPROXIMATE_ROW(cyl_bessel_i), APPROXIMATE_ROW(cyl_bessel_j),
	                                 APPROXIMATE_ROW(cyl_bessel_k), APPROXIMATE_ROW(cyl_neumann),
	                                 APPROXIMATE_ROW(ellint_1),     APPROXIMATE_ROW(ellint_2)};
	std::vector<Row<R, T, T, T>> ofThree {APPROXIMATE_ROW(ellint_3)};
	std::vector<Row<R, unsigned int, T>> ofDegree {APPROXIMATE_ROW(hermite), APPROXIMATE_ROW(laguerre),
	                                               APPROXIMATE_ROW(legendre), APPROXIMATE_ROW(sph_bessel),
	                                               APPROXIMATE_ROW(sph_neumann)};
	std::vector<Row<R, unsigned int, unsigned int, T>> ofDegreeAndOrder {APPROXIMATE_ROW(assoc_laguerre),
	                                                                     APPROXIMATE_ROW(sph_legendre)};
	std::vector<Row<R, uint8_t, uint8_t, T>> ofSmallDegreeAndOrder {APPROXIMATE_ROW(assoc_legendre)};
	if constexpr (std::is_same_v<T, float>) {
		ofOne.insert(ofOne.end(), {APPROXIMATE_FLOAT_ROW(comp_ellint_1), APPROXIMATE_FLOAT_ROW(comp_ellint_2),
		                           APPROXIMATE_FLOAT_ROW(expint), APPROXIMATE_FLOAT_ROW(riemann_zeta)});
		ofTwo.insert(ofTwo.end(), {APPROXIMATE_FLOAT_ROW(beta), APPROXIMATE_FLOAT_ROW(comp_ellint_3),
		                           APPROXIMATE_FLOAT_ROW(cyl_bessel_i), APPROXIMATE_FLOAT_ROW(cyl_bessel_j),
		                           APPROXIMATE_FLOAT_ROW(cyl_bessel_k), APPROXIMATE_FLOAT_ROW(cyl_neumann),
		                           APPROXIMATE_FLOAT_ROW(ellint_1), APPROXIMATE_FLOAT_ROW(ellint_2)});
		ofThree.push_back(APPROXIMATE_FLOAT_ROW(ellint_3));
		ofDegree.insert(ofDegree.end(), {APPROXIMATE_FLOAT_ROW(hermite), APPROXIMATE_FLOAT_ROW(laguerre),
		                                 APPROXIMATE_FLOAT_ROW(legendre), APPROXIMATE_FLOAT_ROW(sph_bessel),
		                                 APPROXIMATE_FLOAT_ROW(sph_neumann)});
		ofDegreeAndOrder.insert(ofDegreeAndOrder.end(),
		                        {APPROXIMATE_FLOAT_ROW(assoc_laguerre), APPROXIMATE_FLOAT_ROW(sph_legendre)});
		ofSmallDegreeAndOrder.push_back(APPROXIMATE_FLOAT_ROW(assoc_legendre));
	}

	// in the domain of every function of the table
	checkRows(stage, ofOne, {{T(0)}, {T(0.25)}, {T(-0.5)}, {T(0.9)}, {nan}});
	checkRows(stage, ofTwo, {{T(0.5), T(0.25)}, {T(0.25), T(0.75)}, {T(0.9), T(0.5)}, {nan, T(0.5)}, {T(0.5), nan}});
	checkRows(stage, ofThree, {{T(0.5), T(0.25), T(1)}, {T(-0.5), T(0), T(1.5)}, {T(0.25), T(0.5), T(-1)}});
	checkRows(stage, ofDegree, {{0, T(0.5)}, {1, T(0.5)}, {2, T(1)}, {3, T(0.25)}, {5, T(0.75)}, {2, T(0)}, {2, nan}});
	checkRows(stage, ofDegreeAndOrder, {{0, 0, T(0.5)}, {2, 1, T(0.5)}, {3, 0, T(1)}, {3, 3, T(0.25)}});
	checkRows(stage, ofSmallDegreeAndOrder, {{0, 0, T(0.5)}, {2, 1, T(0.5)}, {3, 0, T(1)}, {3, 3, T(-0.25)}});
}

val<double> ellipticIntegral(val<double> k, val<double> phi) {
	return ellint_1(k, phi);
}

} // namespace

TEST_CASE("math: the special functions are those of C++", "[std][math]") {
	forEachStage([](Stage& stage) {
		checkSpecialFunctions<float>(stage);
		checkSpecialFunctions<double>(stage);
	});
}

#ifdef __GLIBCXX__ // what happens outside of the domain is up to the library
PROGRAM_TEST("math/ellipticIntegral", ellipticIntegral) {
	REQUIRE(f(0.0, 0.5) == Catch::Approx(0.5));
	REQUIRE_THROWS_AS(f(2.0, 0.5), std::domain_error);
	REQUIRE(f(0.0, 0.25) == Catch::Approx(0.25));
}
#endif

} // namespace nautilus::testing

#endif
