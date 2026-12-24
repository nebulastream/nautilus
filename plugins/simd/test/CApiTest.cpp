#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/simd.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace nautilus::capi::test {

TEST_CASE("simd C API: the width of a vector, and vectors as pointers", "[simd][c-api]") {
	const auto bytes = nautilus_simd_vector_bytes();
	CHECK((bytes == 16 || bytes == 32 || bytes == 64));
	const auto lanes = "_f64x" + std::to_string(bytes / 8);

	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		const Module module(nautilus_module_create());
		const auto f = addFunction(module, "sum", NAUTILUS_TYPE_F64, {NAUTILUS_TYPE_PTR});
		const auto call = [&](const std::string& name, std::vector<NautilusValue> arguments) {
			return nautilus_build_call_intrinsic(f, str((name + lanes).c_str()), arguments.data(), arguments.size());
		};
		const auto vector = call("simd.load", {nautilus_build_param(f, 0)});
		const auto twice = call("simd.add", {vector, vector});
		nautilus_build_return(f, call("simd.reduce_add", {twice}));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);

		double values[8] = {1, 2, 3, 4, 5, 6, 7, 8};
		double expected = 0;
		for (size_t i = 0; i < bytes / 8; i++) {
			expected += 2 * values[i];
		}
		const auto argument = nautilus_scalar_ptr(values);
		NautilusScalar result {};
		REQUIRE(nautilus_executable_call(executable.get(), str("sum"), &argument, 1, &result) == NAUTILUS_OK);
		CHECK(result.as.f64 == expected);
	}
}

// The slots of a front end and the indices of a program are aligned like their elements, not like a vector.
TEST_CASE("simd C API: operands and indices with the alignment of an element", "[simd][c-api]") {
	const size_t lanes = nautilus_simd_vector_bytes() / sizeof(float);
	const auto suffix = "_f32x" + std::to_string(lanes);
	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		const Module module(nautilus_module_create());
		const auto f = addFunction(module, "f", NAUTILUS_TYPE_F32,
		                           {NAUTILUS_TYPE_PTR, NAUTILUS_TYPE_PTR, NAUTILUS_TYPE_PTR, NAUTILUS_TYPE_PTR});
		const auto call = [&](const std::string& name, std::vector<NautilusValue> arguments) {
			return nautilus_build_call_intrinsic(f, str((name + suffix).c_str()), arguments.data(), arguments.size());
		};
		const auto a = nautilus_build_param(f, 0), b = nautilus_build_param(f, 1);
		const auto indices = nautilus_build_param(f, 2), out = nautilus_build_param(f, 3);
		// the parameters themselves are operands: nothing copies them into a slot of the plugin
		const auto sum = call("simd.add", {a, b});
		call("simd.scatter", {out, indices, call("simd.gather", {a, indices})});
		nautilus_build_return(f, call("simd.reduce_add", {sum}));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);

		for (size_t shift = 0; shift < 4; shift++) {
			alignas(64) float memoryA[24] = {}, memoryB[24] = {}, memoryOut[24] = {};
			alignas(64) int32_t memoryIndices[24] = {};
			float expected = 0;
			for (size_t i = 0; i < lanes; i++) {
				memoryA[shift + i] = static_cast<float>(i + 1);
				memoryB[shift + i] = static_cast<float>(10 * i);
				memoryIndices[shift + i] = static_cast<int32_t>(lanes - 1 - i);
				expected += static_cast<float>(i + 1 + 10 * i);
			}
			const NautilusScalar arguments[] = {
			    nautilus_scalar_ptr(memoryA + shift), nautilus_scalar_ptr(memoryB + shift),
			    nautilus_scalar_ptr(memoryIndices + shift), nautilus_scalar_ptr(memoryOut + shift)};
			NautilusScalar result {};
			REQUIRE(nautilus_executable_call(executable.get(), str("f"), arguments, 4, &result) == NAUTILUS_OK);
			CHECK(result.as.f32 == expected);
			for (size_t i = 0; i < lanes; i++) {
				CHECK(memoryOut[shift + i] == memoryA[shift + i]);
			}
		}
	}
}

} // namespace nautilus::capi::test
