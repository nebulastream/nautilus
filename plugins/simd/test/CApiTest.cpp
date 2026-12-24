#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/ir.h"
#include "nautilus/c/simd.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace nautilus::capi::test {

TEST_CASE("simd C API: the width of a vector", "[simd][c-api]") {
	const auto bytes = nautilus_simd_vector_bytes();
	CHECK((bytes == 16 || bytes == 32 || bytes == 64));
}

/// A sum of dot products, whose vectors are values: in a variable, across more than 32 others, selected, and constant.
/// The pointers are aligned as the elements are.
TEST_CASE("simd C API: vectors are values of a plugin's type", "[simd][c-api]") {
	const size_t lanes = nautilus_simd_vector_bytes() / sizeof(float);
	const auto shape = std::to_string(lanes);
	const auto vector = nautilus_ir_extension_type(str(("simd.vec<f32," + shape + ">").c_str()));
	REQUIRE(vector != NAUTILUS_TYPE_VOID);
	REQUIRE(nautilus_has_extension(str(("simd.fma_f32x" + shape).c_str())));
	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		const Module module(nautilus_module_create());
		constexpr auto PTR = NAUTILUS_TYPE_PTR, I64 = NAUTILUS_TYPE_I64;
		const auto f = addFunction(module, "f", NAUTILUS_TYPE_F32, {PTR, PTR, I64, PTR, PTR});
		const auto call = [&](const std::string& name, NautilusType result, std::vector<NautilusValue> operands) {
			const auto full = "simd." + name + "_f32x" + shape;
			return nautilus_build_extension(f, str(full.c_str()), result, operands.data(), operands.size());
		};
		const std::vector<float> zeros(lanes);
		const auto zero = nautilus_build_bytes(f, vector, zeros.data(), lanes * sizeof(float));
		const auto sum = nautilus_build_variable(f, zero);
		const auto begin = nautilus_build_int(f, I64, 0);
		const auto step = nautilus_build_int(f, I64, static_cast<int64_t>(lanes));
		const auto i = nautilus_begin_for(f, begin, nautilus_build_param(f, 2), step);
		const auto offset = nautilus_build_binary(f, NAUTILUS_OP_MUL, i, nautilus_build_int(f, I64, sizeof(float)));
		const auto a = call("load", vector, {nautilus_build_offset(f, nautilus_build_param(f, 0), offset)});
		const auto b = call("load", vector, {nautilus_build_offset(f, nautilus_build_param(f, 1), offset)});
		auto other = b;
		for (int count = 0; count < 40; ++count) {
			other = call("add", vector, {other, b});
		}
		// both arms are the same number
		const auto small = nautilus_build_compare(f, NAUTILUS_CMP_LT, i, step);
		const auto product = call("fma", vector, {a, b, sum});
		const auto same = call("add", vector, {call("mul", vector, {a, b}), sum});
		nautilus_build_assign(f, sum, nautilus_build_select(f, small, product, same));
		call("store", NAUTILUS_TYPE_VOID, {nautilus_build_param(f, 4), other});
		nautilus_end_for(f);
		const auto indices = nautilus_build_param(f, 3), out = nautilus_build_param(f, 4);
		call("scatter", NAUTILUS_TYPE_VOID,
		     {out, indices, call("gather", vector, {nautilus_build_param(f, 0), indices})});
		nautilus_build_return(f, call("reduce_add", NAUTILUS_TYPE_F32, {sum}));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);

		for (size_t shift = 0; shift < 4; shift++) {
			alignas(64) float memoryA[40] = {}, memoryB[40] = {}, memoryOut[40] = {};
			alignas(64) int32_t memoryIndices[24] = {};
			float expected = 0;
			for (size_t lane = 0; lane < 2 * lanes; lane++) {
				memoryA[shift + lane] = static_cast<float>(lane + 1);
				memoryB[shift + lane] = static_cast<float>(lane % 3);
				expected += memoryA[shift + lane] * memoryB[shift + lane];
			}
			for (size_t lane = 0; lane < lanes; lane++) {
				memoryIndices[shift + lane] = static_cast<int32_t>(lanes - 1 - lane);
			}
			NautilusScalar count {};
			count.type = I64;
			count.as.i64 = static_cast<int64_t>(2 * lanes);
			const NautilusScalar arguments[] = {
			    nautilus_scalar_ptr(memoryA + shift), nautilus_scalar_ptr(memoryB + shift), count,
			    nautilus_scalar_ptr(memoryIndices + shift), nautilus_scalar_ptr(memoryOut + shift)};
			NautilusScalar result {};
			REQUIRE(nautilus_executable_call(executable.get(), str("f"), arguments, 5, &result) == NAUTILUS_OK);
			CHECK(result.as.f32 == expected);
			for (size_t lane = 0; lane < lanes; lane++) {
				CHECK(memoryOut[shift + lane] == memoryA[shift + lane]);
			}
		}
	}
}

TEST_CASE("simd C API: what a vector is not", "[simd][c-api]") {
	const auto shape = std::to_string(nautilus_simd_vector_bytes() / sizeof(double));
	const auto vector = nautilus_ir_extension_type(str(("simd.vec<f64," + shape + ">").c_str()));
	const Module module(nautilus_module_create());
	const auto rejects = [&](const char* name, auto&& build, const char* message, NautilusStatus code) {
		INFO(name);
		const auto f = addFunction(module, name, NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_F64});
		const auto x = nautilus_build_param(f, 0);
		const auto broadcast = "simd.broadcast_f64x" + shape;
		const auto v = nautilus_build_extension(f, str(broadcast.c_str()), vector, &x, 1);
		REQUIRE(nautilus_value_type(f, v) == vector);
		build(f, x, v);
		CHECK(nautilus_function_finish(f) == code);
		INFO(lastError());
		CHECK(lastError().find(message) != std::string::npos);
	};
	const auto extension = [&](NautilusFunctionRef f, const char* name, NautilusType result,
	                           std::vector<NautilusValue> operands) {
		const auto full = name + shape;
		nautilus_build_extension(f, str(full.c_str()), result, operands.data(), operands.size());
	};
	constexpr auto TYPES = NAUTILUS_ERROR_TYPE_MISMATCH, ARGUMENT = NAUTILUS_ERROR_INVALID_ARGUMENT;
	rejects(
	    "add", [](auto f, auto, auto v) { nautilus_build_binary(f, NAUTILUS_OP_ADD, v, v); }, "simd.vec<f64,", TYPES);
	rejects("compare", [](auto f, auto, auto v) { nautilus_build_compare(f, NAUTILUS_CMP_EQ, v, v); }, "plugin", TYPES);
	rejects("cast", [](auto f, auto, auto v) { nautilus_build_cast(f, v, NAUTILUS_TYPE_F64); }, "simd.vec<f64,", TYPES);
	rejects(
	    "pass", [](auto f, auto, auto v) { nautilus_build_call_symbol(f, str("function"), NAUTILUS_TYPE_VOID, &v, 1); },
	    "pass its address", TYPES);
	rejects(
	    "mix", [](auto f, auto x, auto v) { nautilus_build_assign(f, nautilus_build_variable(f, x), v); },
	    "different types", TYPES);
	rejects(
	    "operand", [&](auto f, auto x, auto v) { extension(f, "simd.add_f64x", vector, {v, x}); },
	    "operand 1 must be a simd.vec<f64,", TYPES);
	rejects(
	    "result", [&](auto f, auto, auto v) { extension(f, "simd.reduce_add_f64x", vector, {v}); },
	    "the result is a f64", TYPES);
	rejects(
	    "count", [&](auto f, auto, auto v) { extension(f, "simd.add_f64x", vector, {v}); }, "number of operands",
	    ARGUMENT);
	rejects("bytes", [&](auto f, auto, auto) { nautilus_build_bytes(f, vector, "1234", 4); }, "size", ARGUMENT);
	CHECK(addFunction(module, "parameter", NAUTILUS_TYPE_VOID, {vector}) == nullptr);
	CHECK_FALSE(nautilus_has_extension(str("simd.nothing")));
}

/// The division of integers may throw, so it is an intrinsic and no operation.
TEST_CASE("simd C API: a call with vectors that throws", "[simd][c-api]") {
	const auto shape = std::to_string(nautilus_simd_vector_bytes() / sizeof(int32_t));
	const auto vector = nautilus_ir_extension_type(str(("simd.vec<i32," + shape + ">").c_str()));
	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		const Module module(nautilus_module_create());
		const auto f = addFunction(module, "divide", NAUTILUS_TYPE_I32, {NAUTILUS_TYPE_I32, NAUTILUS_TYPE_I32});
		NautilusValue operands[2];
		for (uint32_t i = 0; i < 2; ++i) {
			const auto parameter = nautilus_build_param(f, i);
			operands[i] =
			    nautilus_build_extension(f, str(("simd.broadcast_i32x" + shape).c_str()), vector, &parameter, 1);
		}
		const auto quotient = nautilus_build_call_intrinsic(f, str(("simd.div_i32x" + shape).c_str()), operands, 2);
		CHECK(nautilus_value_type(f, quotient) == vector);
		nautilus_build_return(f, nautilus_build_extension(f, str(("simd.reduce_max_i32x" + shape).c_str()),
		                                                  NAUTILUS_TYPE_I32, &quotient, 1));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);
		NautilusScalar arguments[2] = {}, result {};
		arguments[0].type = arguments[1].type = NAUTILUS_TYPE_I32;
		arguments[0].as.i32 = 42;
		arguments[1].as.i32 = 5;
		REQUIRE(nautilus_executable_call(executable.get(), str("divide"), arguments, 2, &result) == NAUTILUS_OK);
		CHECK(result.as.i32 == 8);
		arguments[1].as.i32 = 0;
		CHECK(nautilus_executable_call(executable.get(), str("divide"), arguments, 2, &result) ==
		      NAUTILUS_ERROR_EXCEPTION);
	}
}

} // namespace nautilus::capi::test
