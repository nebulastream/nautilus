// The LLVM IR of the vector operations (data/llvm-ir), as the vector instructions of MLIR and as calls of the scalar
// fallbacks. A binary of its own, as the vector width is that of the process.
#include "LlvmIr.hpp"
#include "VectorFunctions.hpp"
#include "nautilus/simd/plugin.hpp"
#include <catch2/catch_all.hpp>

namespace nautilus::engine {

namespace {

/// The IR of @p name, and where there is a reference for it the one without the intrinsics.
void checkVectorIr(const std::string& name, const auto& function) {
	DYNAMIC_SECTION(name) {
		// the width of AVX-512, whatever the host has: the reference files are written with it
		SetSimdWidth(64);
		const std::filesystem::path reference = std::filesystem::path(NAUTILUS_PROGRAM_DATA) / "llvm-ir" / name;
		testing::checkLlvmIr(reference.string() + ".ll", function);
		if (const auto calls = reference.string() + ".no-intrinsics.ll"; std::filesystem::exists(calls)) {
			testing::checkLlvmIr(calls, function, false);
		}
	}
}

} // namespace

#define CHECK_VECTOR_IR(FUNCTION) checkVectorIr(#FUNCTION, FUNCTION)

TEST_CASE("the LLVM IR of the vector operations", "[simd][llvm-ir]") {
	CHECK_VECTOR_IR(vectorAddFloat);
	CHECK_VECTOR_IR(vectorSubFloat);
	CHECK_VECTOR_IR(vectorMulFloat);
	CHECK_VECTOR_IR(vectorDivFloat);
	CHECK_VECTOR_IR(vectorNegFloat);
	CHECK_VECTOR_IR(vectorAbsFloat);
	CHECK_VECTOR_IR(vectorMinFloat);
	CHECK_VECTOR_IR(vectorMaxFloat);
	CHECK_VECTOR_IR(vectorFmaFloat);
	CHECK_VECTOR_IR(vectorReduceAddFloat);
	CHECK_VECTOR_IR(vectorReduceMinFloat);
	CHECK_VECTOR_IR(vectorReduceMaxFloat);
	CHECK_VECTOR_IR(vectorLtFloat);
	CHECK_VECTOR_IR(vectorGeFloat);
	CHECK_VECTOR_IR(vectorEqFloat);
	CHECK_VECTOR_IR(vectorEqInt);
	CHECK_VECTOR_IR(vectorLtInt);
	CHECK_VECTOR_IR(vectorBlendFloat);
	CHECK_VECTOR_IR(vectorBlendInt);
	CHECK_VECTOR_IR(vectorAndInt);
	CHECK_VECTOR_IR(vectorOrInt);
	CHECK_VECTOR_IR(vectorXorInt);
	CHECK_VECTOR_IR(vectorAddInt);
	CHECK_VECTOR_IR(vectorMulInt);
	CHECK_VECTOR_IR(vectorReduceAddInt);
	CHECK_VECTOR_IR(vectorAddDouble);
	CHECK_VECTOR_IR(vectorDotProductFloat);
	CHECK_VECTOR_IR(vectorDotProductInt);
	CHECK_VECTOR_IR(vectorSquaredNormFloat);
	CHECK_VECTOR_IR(vectorSaxpyFloat);
	CHECK_VECTOR_IR(vectorClampFloat);
	CHECK_VECTOR_IR(vectorDistanceSquaredFloat);
	CHECK_VECTOR_IR(vectorPolyEvalFloat);
	CHECK_VECTOR_IR(vectorSadFloat);
	CHECK_VECTOR_IR(vectorLerpFloat);
	CHECK_VECTOR_IR(vectorReluFloat);
	CHECK_VECTOR_IR(vectorMulAccFloat);
	CHECK_VECTOR_IR(vectorCmpBlendFloat);
}

} // namespace nautilus::engine
