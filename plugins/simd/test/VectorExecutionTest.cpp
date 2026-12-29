#include "ExecutionTest.hpp"
#include "VectorFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/simd/plugin.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

namespace nautilus::engine {

// Lane counts are now determined at runtime via CPU feature detection.
// Use max_lanes for stack array sizing (safe upper bound).
static const size_t FL = vec<float>::Lanes();
static const size_t IL = vec<int32_t>::Lanes();
static const size_t DL = vec<double>::Lanes();
static constexpr size_t FL_MAX = vec<float>::max_lanes;
static constexpr size_t IL_MAX = vec<int32_t>::max_lanes;
static constexpr size_t DL_MAX = vec<double>::max_lanes;

void vectorTests(engine::NautilusEngine& engine) {

	// ================================================================
	// Float arithmetic
	// ================================================================

	SECTION("add float") {
		auto f = engine.registerFunction(vectorAddFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 5);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] + b[i]);
	}

	SECTION("scalar selects between vector operations") {
		auto f = engine.registerFunction(selectsBetweenVectors);
		alignas(64) float a[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
		}
		for (double x : {1.0, 2.0, 5.0}) {
			for (int32_t k : {2, 3}) {
				const double r = ((x < 2.0 ? x : 6.0) + (k > 2 ? 2.0 : 0.0)) * (k > 2 ? 2.0 : 1.0);
				REQUIRE(f(a, c, x, 2.0, k) == r + (k > 2 ? 1.5 : r));
			}
		}
		for (size_t i = 0; i < FL; i++) {
			REQUIRE(c[i] == 2 * a[i]);
		}
	}

	SECTION("sub float") {
		auto f = engine.registerFunction(vectorSubFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>((i + 1) * 10);
			b[i] = static_cast<float>(i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] - b[i]);
	}

	SECTION("mul float") {
		auto f = engine.registerFunction(vectorMulFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 2);
			b[i] = 10.0f;
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] * b[i]);
	}

	SECTION("div float") {
		auto f = engine.registerFunction(vectorDivFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>((i + 1) * 10);
			b[i] = static_cast<float>(i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == 10.0f);
	}

	SECTION("neg float") {
		auto f = engine.registerFunction(vectorNegFloat);
		alignas(64) float a[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i + 1) * ((i % 2 == 0) ? 1.0f : -1.0f);
		f(a, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == -a[i]);
	}

	SECTION("abs float") {
		auto f = engine.registerFunction(vectorAbsFloat);
		alignas(64) float a[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i + 1) * ((i % 2 == 0) ? 1.0f : -1.0f);
		f(a, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::abs(a[i]));
	}

	SECTION("min float") {
		auto f = engine.registerFunction(vectorMinFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL - 1 - i);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::min(a[i], b[i]));
	}

	SECTION("max float") {
		auto f = engine.registerFunction(vectorMaxFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL - 1 - i);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::max(a[i], b[i]));
	}

	SECTION("fma float") {
		auto f = engine.registerFunction(vectorFmaFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX], d[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 5);
			c[i] = 10.0f;
		}
		f(a, b, c, d);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(d[i] == std::fma(a[i], b[i], c[i]));
	}

	SECTION("chained a*b - c float") {
		auto f = engine.registerFunction(vectorMulSubFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX], d[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 2);
			b[i] = 3.0f;
			c[i] = 1.0f;
		}
		f(a, b, c, d);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(d[i] == a[i] * b[i] - c[i]);
	}

	// ================================================================
	// Compound assignment
	// ================================================================

	SECTION("compound += float") {
		auto f = engine.registerFunction(vectorCompoundAddFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 5);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] + b[i]);
	}

	SECTION("compound *= float") {
		auto f = engine.registerFunction(vectorCompoundMulFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 2);
			b[i] = 10.0f;
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] * b[i]);
	}

	// ================================================================
	// Float reductions
	// ================================================================

	SECTION("reduce_add float") {
		auto f = engine.registerFunction(vectorReduceAddFloat);
		alignas(64) float a[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			expected += a[i];
		}
		REQUIRE(f(a) == expected);
	}

	SECTION("reduce_min float") {
		auto f = engine.registerFunction(vectorReduceMinFloat);
		alignas(64) float a[FL_MAX];
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(FL - i);
		a[FL / 2] = -42.0f;
		REQUIRE(f(a) == -42.0f);
	}

	SECTION("reduce_max float") {
		auto f = engine.registerFunction(vectorReduceMaxFloat);
		alignas(64) float a[FL_MAX];
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i);
		a[FL / 2] = 999.0f;
		REQUIRE(f(a) == 999.0f);
	}

	// ================================================================
	// Comparisons
	// ================================================================

	SECTION("lt float (operator<)") {
		auto f = engine.registerFunction(vectorLtFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] < b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("ge float (operator>=)") {
		auto f = engine.registerFunction(vectorGeFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] >= b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("eq float (operator==)") {
		auto f = engine.registerFunction(vectorEqFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(i % 2 == 0 ? i : i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] == b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("ne float (operator!=)") {
		auto f = engine.registerFunction(vectorNeFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(i % 2 == 0 ? i : i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] != b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("le float (operator<=)") {
		auto f = engine.registerFunction(vectorLeFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] <= b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("gt float (operator>)") {
		auto f = engine.registerFunction(vectorGtFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == ((a[i] > b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("eq int32 (operator==)") {
		auto f = engine.registerFunction(vectorEqInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i);
			b[i] = static_cast<int32_t>(i % 2 == 0 ? i : i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(int32_t));
			REQUIRE(ci == ((a[i] == b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("ne int32 (operator!=)") {
		auto f = engine.registerFunction(vectorNeInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i);
			b[i] = static_cast<int32_t>(i % 2 == 0 ? i : i + 1);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(int32_t));
			REQUIRE(ci == ((a[i] != b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("lt int32 (operator<)") {
		auto f = engine.registerFunction(vectorLtInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i);
			b[i] = static_cast<int32_t>(IL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(int32_t));
			REQUIRE(ci == ((a[i] < b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	SECTION("gt int32 (operator>)") {
		auto f = engine.registerFunction(vectorGtInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i);
			b[i] = static_cast<int32_t>(IL / 2);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(int32_t));
			REQUIRE(ci == ((a[i] > b[i]) ? 0xFFFFFFFF : 0x00000000));
		}
	}

	// ================================================================
	// Blend — float and int
	// ================================================================

	SECTION("blend float") {
		auto f = engine.registerFunction(vectorBlendFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], mask[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = 10.0f;
			b[i] = 20.0f;
			uint32_t m = (i % 2 == 1) ? 0xFFFFFFFF : 0x00000000;
			std::memcpy(&mask[i], &m, sizeof(float));
		}
		f(a, b, mask, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == ((i % 2 == 1) ? 10.0f : 20.0f));
	}

	SECTION("blend int32") {
		auto f = engine.registerFunction(vectorBlendInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], mask[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = 100;
			b[i] = 200;
			mask[i] = (i % 2 == 0) ? (int32_t) 0xFFFFFFFF : 0;
		}
		f(a, b, mask, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == ((i % 2 == 0) ? 100 : 200));
	}

	// ================================================================
	// Bitwise — int and float
	// ================================================================

	SECTION("and int32 (operator&)") {
		auto f = engine.registerFunction(vectorAndInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = (int32_t) 0xFF00FF00;
			b[i] = (int32_t) 0xFFFF0000;
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == (int32_t) (0xFF00FF00 & 0xFFFF0000));
	}

	SECTION("or int32 (operator|)") {
		auto f = engine.registerFunction(vectorOrInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = (int32_t) 0x0F0F0000;
			b[i] = (int32_t) 0x00F0F0F0;
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == (int32_t) (0x0F0F0000 | 0x00F0F0F0));
	}

	SECTION("xor int32 (operator^)") {
		auto f = engine.registerFunction(vectorXorInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = (int32_t) 0xFF00FF00;
			b[i] = (int32_t) 0xFFFF0000;
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == (int32_t) (0xFF00FF00 ^ 0xFFFF0000));
	}

	SECTION("and float (operator&)") {
		auto f = engine.registerFunction(vectorAndFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			uint32_t ai = 0xFF00FF00, bi = 0xFFFF0000;
			std::memcpy(&a[i], &ai, sizeof(float));
			std::memcpy(&b[i], &bi, sizeof(float));
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == (0xFF00FF00u & 0xFFFF0000u));
		}
	}

	SECTION("or float (operator|)") {
		auto f = engine.registerFunction(vectorOrFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			uint32_t ai = 0x0F0F0000, bi = 0x00F0F0F0;
			std::memcpy(&a[i], &ai, sizeof(float));
			std::memcpy(&b[i], &bi, sizeof(float));
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			uint32_t ci;
			std::memcpy(&ci, &c[i], sizeof(float));
			REQUIRE(ci == (0x0F0F0000u | 0x00F0F0F0u));
		}
	}

	// ================================================================
	// Compare → Blend chain (realistic SIMD pattern)
	// ================================================================

	SECTION("compare-then-blend float (vector max via cmp+blend)") {
		auto f = engine.registerFunction(vectorCmpBlendFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i);
			b[i] = static_cast<float>(FL - 1 - i);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::max(a[i], b[i]));
	}

	// ================================================================
	// Integer arithmetic + reductions
	// ================================================================

	SECTION("add int32") {
		auto f = engine.registerFunction(vectorAddInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			b[i] = static_cast<int32_t>((i + 1) * 10);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == a[i] + b[i]);
	}

	SECTION("mul int32") {
		auto f = engine.registerFunction(vectorMulInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 2);
			b[i] = 10;
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == a[i] * b[i]);
	}

	SECTION("reduce_add int32") {
		auto f = engine.registerFunction(vectorReduceAddInt);
		alignas(64) int32_t a[IL_MAX];
		int32_t expected = 0;
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			expected += a[i];
		}
		REQUIRE(f(a) == expected);
	}

	SECTION("reduce_min int32") {
		auto f = engine.registerFunction(vectorReduceMinInt);
		alignas(64) int32_t a[IL_MAX];
		for (size_t i = 0; i < IL; i++)
			a[i] = static_cast<int32_t>(100 - i);
		a[0] = -5;
		REQUIRE(f(a) == -5);
	}

	SECTION("reduce_max int32") {
		auto f = engine.registerFunction(vectorReduceMaxInt);
		alignas(64) int32_t a[IL_MAX];
		for (size_t i = 0; i < IL; i++)
			a[i] = static_cast<int32_t>(i);
		a[IL - 1] = 500;
		REQUIRE(f(a) == 500);
	}

	// ================================================================
	// Double
	// ================================================================

	SECTION("add double") {
		auto f = engine.registerFunction(vectorAddDouble);
		alignas(64) double a[DL_MAX], b[DL_MAX], c[DL_MAX] = {};
		for (size_t i = 0; i < DL; i++) {
			a[i] = static_cast<double>(i) + 1.5;
			b[i] = static_cast<double>(i) + 3.5;
		}
		f(a, b, c);
		for (size_t i = 0; i < DL; i++)
			REQUIRE(c[i] == a[i] + b[i]);
	}

	// ================================================================
	// Realistic composite use cases
	// ================================================================

	SECTION("dot product float") {
		auto f = engine.registerFunction(vectorDotProductFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 2);
			expected += a[i] * b[i];
		}
		REQUIRE(f(a, b) == expected);
	}

	SECTION("dot product int32") {
		auto f = engine.registerFunction(vectorDotProductInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX];
		int32_t expected = 0;
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			b[i] = static_cast<int32_t>(i + 2);
			expected += a[i] * b[i];
		}
		REQUIRE(f(a, b) == expected);
	}

	SECTION("squared norm float") {
		auto f = engine.registerFunction(vectorSquaredNormFloat);
		alignas(64) float a[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			expected += a[i] * a[i];
		}
		REQUIRE(f(a) == expected);
	}

	SECTION("saxpy float (FMA-based)") {
		auto f = engine.registerFunction(vectorSaxpyFloat);
		alignas(64) float x[FL_MAX], y[FL_MAX], alpha_vec[FL_MAX];
		float alpha = 2.5f;
		for (size_t i = 0; i < FL; i++) {
			x[i] = static_cast<float>(i + 1);
			y[i] = static_cast<float>(i * 10);
			alpha_vec[i] = alpha;
		}
		float expected[FL_MAX];
		for (size_t i = 0; i < FL; i++)
			expected[i] = std::fma(alpha, x[i], y[i]);
		f(x, y, alpha_vec);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(y[i] == expected[i]);
	}

	SECTION("clamp float") {
		auto f = engine.registerFunction(vectorClampFloat);
		alignas(64) float a[FL_MAX], lo[FL_MAX], hi[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i) * 3.0f - 5.0f;
			lo[i] = 0.0f;
			hi[i] = 10.0f;
		}
		f(a, lo, hi, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::max(0.0f, std::min(a[i], 10.0f)));
	}

	SECTION("distance squared float") {
		auto f = engine.registerFunction(vectorDistanceSquaredFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>((i + 1) * 2);
			float d = a[i] - b[i];
			expected += d * d;
		}
		REQUIRE(f(a, b) == expected);
	}

	SECTION("polynomial evaluation (Horner)") {
		auto f = engine.registerFunction(vectorPolyEvalFloat);
		alignas(64) float x[FL_MAX], c0[FL_MAX], c1[FL_MAX], c2[FL_MAX], c3[FL_MAX], out[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			x[i] = static_cast<float>(i) * 0.5f;
			c0[i] = 1.0f;
			c1[i] = 2.0f;
			c2[i] = 3.0f;
			c3[i] = 4.0f;
		}
		f(x, c0, c1, c2, c3, out);
		for (size_t i = 0; i < FL; i++) {
			float xi = x[i];
			float expected = std::fma(std::fma(std::fma(4.0f, xi, 3.0f), xi, 2.0f), xi, 1.0f);
			REQUIRE(out[i] == expected);
		}
	}

	SECTION("conditional negate float") {
		auto f = engine.registerFunction(vectorConditionalNegateFloat);
		alignas(64) float a[FL_MAX], mask[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			uint32_t m = (i % 2 == 0) ? 0xFFFFFFFF : 0x00000000;
			std::memcpy(&mask[i], &m, sizeof(float));
		}
		f(a, mask, c);
		for (size_t i = 0; i < FL; i++) {
			float expected = (i % 2 == 0) ? -a[i] : a[i];
			REQUIRE(c[i] == expected);
		}
	}

	SECTION("sum of absolute differences float") {
		auto f = engine.registerFunction(vectorSadFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>((i + 1) * 2);
			expected += std::abs(a[i] - b[i]);
		}
		REQUIRE(f(a, b) == expected);
	}

	SECTION("weighted sum parts") {
		auto f = engine.registerFunction(vectorWeightedSumParts);
		alignas(64) float a[FL_MAX], w[FL_MAX];
		float numer = 0.0f, denom = 0.0f;
		float numer_out = 0.0f, denom_out = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			w[i] = static_cast<float>(FL - i);
			numer += a[i] * w[i];
			denom += w[i];
		}
		f(a, w, &numer_out, &denom_out);
		REQUIRE(numer_out == numer);
		REQUIRE(denom_out == denom);
	}

	SECTION("lerp float") {
		auto f = engine.registerFunction(vectorLerpFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], t[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = 0.0f;
			b[i] = static_cast<float>((i + 1) * 10);
			t[i] = 0.25f;
		}
		f(a, b, t, c);
		for (size_t i = 0; i < FL; i++) {
			float expected = std::fma(0.25f, b[i] - a[i], a[i]);
			REQUIRE(c[i] == expected);
		}
	}

	SECTION("range float (max - min)") {
		auto f = engine.registerFunction(vectorRangeFloat);
		alignas(64) float a[FL_MAX];
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i * 3);
		float expected = a[FL - 1] - a[0];
		REQUIRE(f(a) == expected);
	}

	SECTION("relu float") {
		auto f = engine.registerFunction(vectorReluFloat);
		alignas(64) float a[FL_MAX], zeros[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i) - static_cast<float>(FL) / 2.0f;
			zeros[i] = 0.0f;
		}
		f(a, zeros, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == std::max(0.0f, a[i]));
	}

	SECTION("multi-accumulate a*b + c*d") {
		auto f = engine.registerFunction(vectorMulAccFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX], d[FL_MAX], out[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = 2.0f;
			c[i] = static_cast<float>(i + 1);
			d[i] = 3.0f;
		}
		f(a, b, c, d, out);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(out[i] == a[i] * b[i] + c[i] * d[i]);
	}

	SECTION("saturate float [0, max]") {
		auto f = engine.registerFunction(vectorSaturateFloat);
		alignas(64) float a[FL_MAX], max_arr[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i) * 5.0f - 10.0f;
			max_arr[i] = 8.0f;
		}
		f(a, max_arr, c);
		for (size_t i = 0; i < FL; i++) {
			float expected = std::min(std::max(0.0f, a[i]), 8.0f);
			REQUIRE(c[i] == expected);
		}
	}

	// ================================================================
	// Broadcast — scalar to all lanes
	// ================================================================

	SECTION("broadcast float") {
		auto f = engine.registerFunction(vectorBroadcastFloat);
		alignas(64) float out[FL_MAX] = {};
		float scalar = 42.5f;
		f(scalar, out);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(out[i] == 42.5f);
	}

	SECTION("broadcast int32") {
		auto f = engine.registerFunction(vectorBroadcastInt);
		alignas(64) int32_t out[IL_MAX] = {};
		int32_t scalar = 7;
		f(scalar, out);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(out[i] == 7);
	}

	SECTION("broadcast double") {
		auto f = engine.registerFunction(vectorBroadcastDouble);
		alignas(64) double out[DL_MAX] = {};
		double scalar = 3.14;
		f(scalar, out);
		for (size_t i = 0; i < DL; i++)
			REQUIRE(out[i] == 3.14);
	}

	SECTION("broadcast + multiply float") {
		auto f = engine.registerFunction(vectorBroadcastMulFloat);
		alignas(64) float a[FL_MAX], out[FL_MAX] = {};
		float scalar = 3.0f;
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i + 1);
		f(a, scalar, out);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(out[i] == a[i] * scalar);
	}

	// ================================================================
	// Gather — indexed load
	// ================================================================

	SECTION("gather float") {
		auto f = engine.registerFunction(vectorGatherFloat);
		float base[] = {10.0f, 20.0f,  30.0f,  40.0f,  50.0f,  60.0f,  70.0f,  80.0f,
		                90.0f, 100.0f, 110.0f, 120.0f, 130.0f, 140.0f, 150.0f, 160.0f};
		alignas(64) int32_t indices[FL_MAX];
		alignas(64) float out[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++)
			indices[i] = static_cast<int32_t>(FL - 1 - i); // reverse order
		f(base, indices, out);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(out[i] == base[FL - 1 - i]);
	}

	SECTION("gather int32") {
		auto f = engine.registerFunction(vectorGatherInt);
		int32_t base[] = {100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100, 1200, 1300, 1400, 1500, 1600};
		alignas(64) int32_t indices[IL_MAX];
		alignas(64) int32_t out[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++)
			indices[i] = static_cast<int32_t>(i * 2 % IL); // stride-2 access
		f(base, indices, out);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(out[i] == base[i * 2 % IL]);
	}

	SECTION("shuffle int32") {
		// interleave the two sources' low halves, then their high halves reversed
		for (size_t i = 0; i < IL; i++) {
			shuffleIdx[i] = static_cast<int32_t>(i % 2 == 0 ? i / 2 : IL + (IL - 1 - i / 2));
		}
		auto f = engine.registerFunction(vectorShuffleInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], out[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(100 + i);
			b[i] = static_cast<int32_t>(200 + i);
		}
		f(a, b, out);
		for (size_t i = 0; i < IL; i++) {
			const int32_t k = shuffleIdx[i];
			REQUIRE(out[i] == (k < static_cast<int32_t>(IL) ? a[k] : b[k - IL]));
		}
	}

	SECTION("shuffle float") {
		for (size_t i = 0; i < FL; i++) {
			shuffleIdx[i] = static_cast<int32_t>((i * 3 + 1) % (2 * FL));
		}
		auto f = engine.registerFunction(vectorShuffleFloat);
		alignas(64) float a[FL_MAX], b[FL_MAX], out[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i) + 0.5f;
			b[i] = -static_cast<float>(i) - 0.25f;
		}
		f(a, b, out);
		for (size_t i = 0; i < FL; i++) {
			const int32_t k = shuffleIdx[i];
			REQUIRE(out[i] == (k < static_cast<int32_t>(FL) ? a[k] : b[k - FL]));
		}
	}

	SECTION("logical shift right int32") {
		auto f = engine.registerFunction(vectorShrLogicalInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], out[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = i % 2 == 0 ? -static_cast<int32_t>(i + 1) * 1000 : static_cast<int32_t>(i) * 977;
			b[i] = static_cast<int32_t>(i % 32);
		}
		f(a, b, out);
		for (size_t i = 0; i < IL; i++) {
			REQUIRE(out[i] == static_cast<int32_t>(static_cast<uint32_t>(a[i]) >> b[i]));
		}
	}

	SECTION("loop-invariant vectors used in a loop") {
		auto f = engine.registerFunction(vectorLoopInvariantInt);
		// 4 iterations x 3 vector values: within the scalar fallback's 32-value lifetime
		const size_t n = 4 * IL;
		alignas(64) int32_t in[4 * IL_MAX], out[4 * IL_MAX] = {};
		for (size_t i = 0; i < n; i++) {
			in[i] = static_cast<int32_t>(i) - 20;
		}
		f(in, out, static_cast<int64_t>(n));
		for (size_t i = 0; i < n; i++) {
			REQUIRE(out[i] == in[i] * 3 + 7);
		}
	}

	SECTION("gather + reduce float") {
		auto f = engine.registerFunction(vectorGatherReduceFloat);
		float base[] = {10.0f, 20.0f,  30.0f,  40.0f,  50.0f,  60.0f,  70.0f,  80.0f,
		                90.0f, 100.0f, 110.0f, 120.0f, 130.0f, 140.0f, 150.0f, 160.0f};
		alignas(64) int32_t indices[FL_MAX];
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			indices[i] = static_cast<int32_t>(i);
			expected += base[i];
		}
		REQUIRE(f(base, indices) == expected);
	}

	// ================================================================
	// Scatter — indexed store
	// ================================================================

	SECTION("scatter float") {
		auto f = engine.registerFunction(vectorScatterFloat);
		alignas(64) float src[FL_MAX];
		float base[16] = {};
		alignas(64) int32_t indices[FL_MAX];
		for (size_t i = 0; i < FL; i++) {
			src[i] = static_cast<float>((i + 1) * 10);
			indices[i] = static_cast<int32_t>(FL - 1 - i); // reverse order
		}
		f(src, base, indices);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(base[FL - 1 - i] == src[i]);
	}

	SECTION("scatter int32") {
		auto f = engine.registerFunction(vectorScatterInt);
		alignas(64) int32_t src[IL_MAX];
		int32_t base[16] = {};
		alignas(64) int32_t indices[IL_MAX];
		for (size_t i = 0; i < IL; i++) {
			src[i] = static_cast<int32_t>((i + 1) * 100);
			indices[i] = static_cast<int32_t>(IL - 1 - i);
		}
		f(src, base, indices);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(base[IL - 1 - i] == src[i]);
	}

	// ================================================================
	// Compress-store — packed masked store (stream compaction)
	// ================================================================

	SECTION("compress-store float (even lanes)") {
		auto f = engine.registerFunction(vectorCompressStoreFloat);
		alignas(64) float data[FL_MAX], mask[FL_MAX], out[FL_MAX];
		size_t expected_count = 0;
		for (size_t i = 0; i < FL; i++) {
			data[i] = static_cast<float>((i + 1) * 10);
			out[i] = -1.0f;
			uint32_t m = (i % 2 == 0) ? 0xFFFFFFFF : 0x00000000;
			std::memcpy(&mask[i], &m, sizeof(float));
			if (i % 2 == 0)
				expected_count++;
		}
		int32_t count = f(data, mask, out);
		REQUIRE(count == static_cast<int32_t>(expected_count));
		size_t k = 0;
		for (size_t i = 0; i < FL; i++)
			if (i % 2 == 0)
				REQUIRE(out[k++] == data[i]);
	}

	SECTION("compress-store int32 (manual mask)") {
		auto f = engine.registerFunction(vectorCompressStoreInt);
		alignas(64) int32_t data[IL_MAX], mask[IL_MAX], out[IL_MAX];
		size_t expected_count = 0;
		for (size_t i = 0; i < IL; i++) {
			data[i] = static_cast<int32_t>((i + 1) * 100);
			out[i] = -1;
			mask[i] = (i % 3 == 0) ? (int32_t) 0xFFFFFFFF : 0;
			if (i % 3 == 0)
				expected_count++;
		}
		int32_t count = f(data, mask, out);
		REQUIRE(count == static_cast<int32_t>(expected_count));
		size_t k = 0;
		for (size_t i = 0; i < IL; i++)
			if (i % 3 == 0)
				REQUIRE(out[k++] == data[i]);
	}

	SECTION("compress-store int32 filter > threshold (cmp + compress)") {
		auto f = engine.registerFunction(vectorFilterGtInt);
		alignas(64) int32_t data[IL_MAX], thresh[IL_MAX], out[IL_MAX];
		int32_t t = static_cast<int32_t>(IL / 2);
		size_t expected_count = 0;
		for (size_t i = 0; i < IL; i++) {
			data[i] = static_cast<int32_t>(i);
			thresh[i] = t;
			out[i] = -1;
			if (static_cast<int32_t>(i) > t)
				expected_count++;
		}
		int32_t count = f(data, thresh, out);
		REQUIRE(count == static_cast<int32_t>(expected_count));
		size_t k = 0;
		for (size_t i = 0; i < IL; i++)
			if (static_cast<int32_t>(i) > t)
				REQUIRE(out[k++] == data[i]);
	}

	SECTION("padded compress-store compacts an array") {
		// the elements of each type are random, so the stores see every combination of set lanes; the padded store
		// may write the Lanes() elements past the kept ones, and nothing behind them
		const auto check = [&]<typename T>(T) {
			const size_t lanes = vec<T>::Lanes(), n = 64 * lanes;
			std::vector<T> data(n), out(n + 2 * lanes, T(-7));
			std::mt19937_64 random(42);
			for (auto& x : data) {
				x = static_cast<T>(random() % 1000);
			}
			auto f = engine.registerFunction(vectorCompactGtPadded<T>);
			const int32_t kept = f(data.data(), static_cast<int32_t>(n), T(500), out.data());
			std::vector<T> expected;
			for (auto x : data) {
				if (x > T(500)) {
					expected.push_back(x);
				}
			}
			REQUIRE(kept == static_cast<int32_t>(expected.size()));
			REQUIRE(std::equal(expected.begin(), expected.end(), out.begin()));
			for (size_t i = expected.size() + lanes; i < out.size(); ++i) {
				REQUIRE(out[i] == T(-7));
			}
		};
		check(int32_t {});
		check(int64_t {});
		check(float {});
		check(double {});
	}

	// ================================================================
	// Extract — get single lane
	// ================================================================

	SECTION("extract float") {
		auto f = engine.registerFunction(vectorExtractFloat);
		alignas(64) float a[FL_MAX];
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>((i + 1) * 11);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(f(a, static_cast<int32_t>(i)) == a[i]);
	}

	SECTION("extract int32") {
		auto f = engine.registerFunction(vectorExtractInt);
		alignas(64) int32_t a[IL_MAX];
		for (size_t i = 0; i < IL; i++)
			a[i] = static_cast<int32_t>((i + 1) * 7);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(f(a, static_cast<int32_t>(i)) == a[i]);
	}

	// ================================================================
	// Insert — replace single lane
	// ================================================================

	SECTION("insert float") {
		auto f = engine.registerFunction(vectorInsertFloat);
		alignas(64) float a[FL_MAX], out[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i + 1);
		int32_t idx = 1;
		float value = 999.0f;
		f(a, value, idx, out);
		for (size_t i = 0; i < FL; i++) {
			if (i == 1)
				REQUIRE(out[i] == 999.0f);
			else
				REQUIRE(out[i] == a[i]);
		}
	}

	SECTION("insert int32") {
		auto f = engine.registerFunction(vectorInsertInt);
		alignas(64) int32_t a[IL_MAX], out[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++)
			a[i] = static_cast<int32_t>(i + 1);
		int32_t idx = 0;
		int32_t value = -42;
		f(a, value, idx, out);
		for (size_t i = 0; i < IL; i++) {
			if (i == 0)
				REQUIRE(out[i] == -42);
			else
				REQUIRE(out[i] == a[i]);
		}
	}

	// ================================================================
	// Shifts — integer left/right shift
	// ================================================================

	SECTION("shl int32") {
		auto f = engine.registerFunction(vectorShlInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			b[i] = 2; // shift left by 2 = multiply by 4
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == (a[i] << 2));
	}

	SECTION("shr int32") {
		auto f = engine.registerFunction(vectorShrInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>((i + 1) * 16);
			b[i] = 3; // shift right by 3 = divide by 8
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == (a[i] >> 3));
	}

	SECTION("shl int64") {
		auto f = engine.registerFunction(vectorShlInt64);
		const size_t I64L = vec<int64_t>::Lanes();
		static constexpr size_t I64L_MAX = vec<int64_t>::max_lanes;
		alignas(64) int64_t a[I64L_MAX], b[I64L_MAX], c[I64L_MAX] = {};
		for (size_t i = 0; i < I64L; i++) {
			a[i] = static_cast<int64_t>(i + 1);
			b[i] = 4;
		}
		f(a, b, c);
		for (size_t i = 0; i < I64L; i++)
			REQUIRE(c[i] == (a[i] << 4));
	}

	// D10 (06 §4): the shift amount of a lane is masked to the lane width, as for the scalar shifts
	SECTION("shift amounts are masked to the lane width") {
		auto shl = engine.registerFunction(vectorShlInt);
		auto shr = engine.registerFunction(vectorShrInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], left[IL_MAX] = {}, right[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>((i + 1) * 64) * (i % 2 == 0 ? 1 : -1);
			b[i] = 32 + 3; // 35 & 31 = 3
		}
		shl(a, b, left);
		shr(a, b, right);
		for (size_t i = 0; i < IL; i++) {
			REQUIRE(left[i] == static_cast<int32_t>(static_cast<uint32_t>(a[i]) << 3));
			REQUIRE(right[i] == (a[i] >> 3));
		}
		auto shl64 = engine.registerFunction(vectorShlInt64);
		const size_t I64L = vec<int64_t>::Lanes();
		static constexpr size_t I64L_MAX = vec<int64_t>::max_lanes;
		alignas(64) int64_t x[I64L_MAX], y[I64L_MAX], z[I64L_MAX] = {};
		for (size_t i = 0; i < I64L; i++) {
			x[i] = static_cast<int64_t>(i + 1);
			y[i] = 64 + 5; // 69 & 63 = 5
		}
		shl64(x, y, z);
		for (size_t i = 0; i < I64L; i++)
			REQUIRE(z[i] == (x[i] << 5));
	}

	// D10: an integer lane division by zero, and the minimum divided by -1, throw ArithmeticException
	SECTION("integer division throws for a zero divisor and the minimum divided by -1") {
		auto f = engine.registerFunction(vectorDivInt);
		alignas(64) int32_t a[IL_MAX], b[IL_MAX], c[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(100 + i);
			b[i] = 7;
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(c[i] == a[i] / 7);
		b[IL - 1] = 0;
		REQUIRE_THROWS_WITH(f(a, b, c), Catch::Matchers::ContainsSubstring("division"));
		a[0] = std::numeric_limits<int32_t>::min();
		b[0] = -1;
		b[IL - 1] = 7;
		REQUIRE_THROWS_WITH(f(a, b, c), Catch::Matchers::ContainsSubstring("division"));
		// the function is usable after a throw
		a[0] = 14;
		b[0] = 7;
		f(a, b, c);
		REQUIRE(c[0] == 2);
	}

	SECTION("compound shift int32 (shl then shr)") {
		auto f = engine.registerFunction(vectorCompoundShiftInt);
		alignas(64) int32_t a[IL_MAX], out[IL_MAX] = {};
		for (size_t i = 0; i < IL; i++)
			a[i] = static_cast<int32_t>(i + 1);
		f(a, out);
		for (size_t i = 0; i < IL; i++)
			REQUIRE(out[i] == ((a[i] << 4) >> 4));
	}

	// ================================================================
	// Vector<T> alias Load / Store
	// ================================================================

	SECTION("Vector<T> Load/Store round-trip") {
		auto f = engine.registerFunction(vectorAliasLoadStore);
		alignas(64) float a[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++)
			a[i] = static_cast<float>(i * 3 + 7);
		f(a, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i]);
	}

	// ================================================================
	// vector_load<T> convenience function
	// ================================================================

	SECTION("vector_load convenience") {
		auto f = engine.registerFunction(vectorConvenienceLoad);
		alignas(64) float a[FL_MAX], b[FL_MAX], c[FL_MAX] = {};
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 5);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++)
			REQUIRE(c[i] == a[i] + b[i]);
	}
}

// ============================================================================
// Unaligned-buffer tests
//
// Regression tests for the MLIR vector intrinsic alignment bug: the load/store
// intrinsics must use element-level alignment (not natural vector alignment)
// so the generated code works with buffers that are not aligned to the full
// SIMD register width. std::vector::data() and malloc'd memory typically only
// guarantee alignof(T), not 64-byte alignment required by AVX-512.
//
// These tests deliberately offset the data pointer by one element so the
// buffers are guaranteed to be misaligned w.r.t. any vector width > sizeof(T).
// ============================================================================

void unalignedVectorTests(engine::NautilusEngine& engine) {

	// Float: load from unaligned pointer, add, store to unaligned pointer.
	SECTION("unaligned add float") {
		auto f = engine.registerFunction(vectorAddFloat);
		// Allocate extra element so we can offset by 1 to force misalignment.
		alignas(64) float a_aligned[FL_MAX + 1], b_aligned[FL_MAX + 1], c_aligned[FL_MAX + 1];
		float* a = a_aligned + 1; // misaligned by sizeof(float) = 4 bytes
		float* b = b_aligned + 1;
		float* c = c_aligned + 1;
		std::memset(c, 0, FL * sizeof(float));
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = static_cast<float>(i + 5);
		}
		f(a, b, c);
		for (size_t i = 0; i < FL; i++) {
			REQUIRE(c[i] == a[i] + b[i]);
		}
	}

	// Int32: load from unaligned pointer, add, store to unaligned pointer.
	SECTION("unaligned add int") {
		auto f = engine.registerFunction(vectorAddInt);
		alignas(64) int32_t a_aligned[IL_MAX + 1], b_aligned[IL_MAX + 1], c_aligned[IL_MAX + 1];
		int32_t* a = a_aligned + 1;
		int32_t* b = b_aligned + 1;
		int32_t* c = c_aligned + 1;
		std::memset(c, 0, IL * sizeof(int32_t));
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			b[i] = static_cast<int32_t>(i + 10);
		}
		f(a, b, c);
		for (size_t i = 0; i < IL; i++) {
			REQUIRE(c[i] == a[i] + b[i]);
		}
	}

	// Float: mul + sub chain with unaligned pointers.
	SECTION("unaligned mul-sub float") {
		auto f = engine.registerFunction(vectorMulSubFloat);
		alignas(64) float a_al[FL_MAX + 1], b_al[FL_MAX + 1], c_al[FL_MAX + 1], d_al[FL_MAX + 1];
		float* a = a_al + 1;
		float* b = b_al + 1;
		float* c = c_al + 1;
		float* d = d_al + 1;
		std::memset(d, 0, FL * sizeof(float));
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			b[i] = 2.0f;
			c[i] = static_cast<float>(i);
		}
		f(a, b, c, d);
		for (size_t i = 0; i < FL; i++) {
			REQUIRE(d[i] == a[i] * b[i] - c[i]);
		}
	}

	// Float: reduce-add from unaligned pointer.
	SECTION("unaligned reduce-add float") {
		auto f = engine.registerFunction(vectorReduceAddFloat);
		alignas(64) float a_aligned[FL_MAX + 1];
		float* a = a_aligned + 1;
		float expected = 0.0f;
		for (size_t i = 0; i < FL; i++) {
			a[i] = static_cast<float>(i + 1);
			expected += a[i];
		}
		REQUIRE(f(a) == expected);
	}

	// Double: add with unaligned pointers.
	SECTION("unaligned add double") {
		auto f = engine.registerFunction(vectorAddDouble);
		alignas(64) double a_aligned[DL_MAX + 1], b_aligned[DL_MAX + 1], c_aligned[DL_MAX + 1];
		double* a = a_aligned + 1;
		double* b = b_aligned + 1;
		double* c = c_aligned + 1;
		std::memset(c, 0, DL * sizeof(double));
		for (size_t i = 0; i < DL; i++) {
			a[i] = static_cast<double>(i + 1);
			b[i] = static_cast<double>(i + 100);
		}
		f(a, b, c);
		for (size_t i = 0; i < DL; i++) {
			REQUIRE(c[i] == a[i] + b[i]);
		}
	}

	// Int32: dot product from unaligned pointers (mul + reduce-add chain).
	SECTION("unaligned dot-product int") {
		auto f = engine.registerFunction(vectorDotProductInt);
		alignas(64) int32_t a_aligned[IL_MAX + 1], b_aligned[IL_MAX + 1];
		int32_t* a = a_aligned + 1;
		int32_t* b = b_aligned + 1;
		int32_t expected = 0;
		for (size_t i = 0; i < IL; i++) {
			a[i] = static_cast<int32_t>(i + 1);
			b[i] = 2;
			expected += a[i] * b[i];
		}
		REQUIRE(f(a, b) == expected);
	}
}

TEST_CASE("Vector Interpreter Test") {
	auto engine = nautilus::testing::makeEngine("interpreter");
	vectorTests(engine);
}

#ifdef ENABLE_TRACING
TEST_CASE("Vector Compiler Test") {
	for (const auto& backend : nautilus::testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			vectorTests(engine);
		}
	}
}

// Regression test for the MLIR vector intrinsic alignment bug.  Only runs on
// the MLIR backend with intrinsics enabled, because without the intrinsic
// plugin, vector ops fall back to scalar invoke() calls where alignment is
// irrelevant. Plugin registration is handled by nautilus/simd/plugin.hpp.
#ifdef ENABLE_MLIR_BACKEND
TEST_CASE("Vector Unaligned Buffer Test") {
	auto engine = nautilus::testing::makeEngine(
	    "mlir", [](engine::Options& options) { options.setOption("mlir.enableIntrinsics", true); });
	unalignedVectorTests(engine);
}
#endif // ENABLE_MLIR_BACKEND
#endif // ENABLE_TRACING

} // namespace nautilus::engine
