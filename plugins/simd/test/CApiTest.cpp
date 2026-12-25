#include "CApiTestUtil.hpp"
#include "VectorFallbacks.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/ir.h"
#include "nautilus/c/simd.h"
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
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
	CHECK(nautilus_has_extension(str("simd.add_f64x2@1")));
	CHECK_FALSE(nautilus_has_extension(str("simd.add_f64x2@2")));
	CHECK_FALSE(nautilus_has_intrinsic(str("simd.add_f64x2")));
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

namespace {
template <typename T, size_t N>
struct Lanes {
	using Element = T;
	static constexpr size_t count = N;
};
} // namespace

/// One function calls them all, and stores each result behind the one before.
TEMPLATE_TEST_CASE("simd C API: every operation by its name", "[simd][c-api]", (Lanes<float, 4>), (Lanes<float, 8>),
                   (Lanes<float, 16>), (Lanes<double, 2>), (Lanes<double, 4>), (Lanes<double, 8>), (Lanes<int32_t, 4>),
                   (Lanes<int32_t, 8>), (Lanes<int32_t, 16>), (Lanes<int64_t, 2>), (Lanes<int64_t, 4>),
                   (Lanes<int64_t, 8>) ) {
	using T = typename TestType::Element;
	constexpr size_t N = TestType::count;
	using F = simd::Fallbacks<T, N>;
	using V = typename F::V;
	using Index = std::conditional_t<sizeof(T) == 4, int32_t, int64_t>;
	constexpr bool isFloat = std::is_floating_point_v<T>;
	const auto name = (isFloat ? "f" : "i") + std::to_string(sizeof(T) * 8);
	const auto shape = name + "x" + std::to_string(N);
	const auto element = isFloat ? (sizeof(T) == 4 ? NAUTILUS_TYPE_F32 : NAUTILUS_TYPE_F64)
	                             : (sizeof(T) == 4 ? NAUTILUS_TYPE_I32 : NAUTILUS_TYPE_I64);
	const auto typeOf = [](const std::string& elem) {
		return nautilus_ir_extension_type(str(("simd.vec<" + elem + "," + std::to_string(N) + ">").c_str()));
	};
	const auto vector = typeOf(name), integers = typeOf("i" + std::to_string(sizeof(T) * 8));
	constexpr auto PTR = NAUTILUS_TYPE_PTR, I32 = NAUTILUS_TYPE_I32, VOID = NAUTILUS_TYPE_VOID;

	alignas(64) V a, b, c, divisor;
	int32_t indices[N], lanes[N];
	Index wideLanes[N];
	for (size_t k = 0; k < N; ++k) {
		a.data[k] = static_cast<T>(static_cast<int>(k * 7 % 11) - 5);
		b.data[k] = static_cast<T>(static_cast<int>(k * 5 % 7) - 2);
		c.data[k] = static_cast<T>(k % 3 + 1);
		divisor.data[k] = static_cast<T>(k % 2 == 0 ? 3 : -2);
		indices[k] = static_cast<int32_t>((k * 3 + 1) % N);
		lanes[k] = static_cast<int32_t>((k * 5 + 3) % (2 * N));
		wideLanes[k] = static_cast<Index>(lanes[k]) + static_cast<Index>(k % 2 * 2 * N); // modulo twice the lanes
	}

	// what the fallbacks compute, which is what val<vec<T>> does
	std::vector<T> expected;
	const auto expect = [&](const V& v) {
		expected.insert(expected.end(), v.data, v.data + N);
	};
	const auto expectScalar = [&](T value) {
		V v {};
		v.data[0] = value;
		expect(v);
	};
	using Binary = void (*)(V*, const V*, const V*);
	std::vector<std::pair<const char*, Binary>> binaries = {
	    {"add", &F::add},    {"sub", &F::sub},  {"mul", &F::mul}, {"min", &F::min},   {"max", &F::max},
	    {"and", &F::bitAnd}, {"or", &F::bitOr}, {"eq", &F::eq},   {"ne", &F::ne},     {"lt", &F::lt},
	    {"le", &F::le},      {"gt", &F::gt},    {"ge", &F::ge},   {"xor", &F::bitXor}};
	if constexpr (!isFloat) {
		binaries.insert(binaries.end(), {{"shl", &F::shl}, {"shr", &F::shr}, {"lshr", &F::lshr}});
	}
	V v, mask;
	for (const auto& [_, fallback] : binaries) {
		fallback(&v, &a, &b);
		expect(v);
	}
	F::div(&v, &a, &divisor);
	expect(v);
	F::abs(&v, &a);
	expect(v);
	F::neg(&v, &a);
	expect(v);
	F::broadcast(&v, a.data[1]);
	expect(v);
	F::lt(&mask, &a, &b);
	F::blend(&v, &mask, &a, &b);
	expect(v);
	if constexpr (isFloat) {
		F::fma(&v, &a, &b, &c);
		expect(v);
	}
	F::gather(&v, a.data, indices);
	expect(v);
	F::shuffle(&v, &a, &b, lanes);
	expect(v); // with constant lanes
	expect(v); // with lanes from memory
	F::insert(&v, &a, b.data[0], 1);
	expect(v);
	v = {};
	F::scatter(v.data, indices, &a);
	expect(v);
	v = {};
	const auto stored = F::compressStore(v.data, &mask, &a);
	expect(v);
	expectScalar(F::reduceAdd(&a));
	expectScalar(F::reduceMin(&a));
	expectScalar(F::reduceMax(&a));
	expectScalar(a.data[N - 1]);

	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		const Module module(nautilus_module_create());
		const auto f = addFunction(module, "f", I32, {PTR, PTR, PTR, PTR, PTR, PTR, I32, PTR});
		const auto call = [&](const std::string& operation, NautilusType result, std::vector<NautilusValue> operands) {
			const auto full = "simd." + operation + "_" + shape;
			REQUIRE(nautilus_has_extension(str(full.c_str())));
			REQUIRE_FALSE(nautilus_has_intrinsic(str(full.c_str())));
			return nautilus_build_extension(f, str(full.c_str()), result, operands.data(), operands.size());
		};
		size_t results = 0;
		const auto next = [&] {
			return nautilus_build_offset(
			    f, nautilus_build_param(f, 7),
			    nautilus_build_int(f, NAUTILUS_TYPE_I64, static_cast<int64_t>(results++ * N * sizeof(T))));
		};
		const auto store = [&](NautilusValue value) {
			call("store", VOID, {next(), value});
		};
		const auto pa = nautilus_build_param(f, 0), pi = nautilus_build_param(f, 4), last = nautilus_build_param(f, 6);
		const auto va = call("load", vector, {pa}), vb = call("load", vector, {nautilus_build_param(f, 1)}),
		           vc = call("load", vector, {nautilus_build_param(f, 2)}),
		           vd = call("load", vector, {nautilus_build_param(f, 3)});
		for (const auto& [operation, _] : binaries) {
			store(call(operation, vector, {va, vb}));
		}
		if constexpr (isFloat) {
			store(call("div", vector, {va, vd}));
		} else {
			const NautilusValue operands[] = {va, vd};
			const auto full = "simd.div_" + shape;
			REQUIRE(nautilus_has_intrinsic(str(full.c_str())));
			REQUIRE_FALSE(nautilus_has_extension(str(full.c_str())));
			store(nautilus_build_call_intrinsic(f, str(full.c_str()), operands, 2));
		}
		store(call("abs", vector, {va}));
		store(call("neg", vector, {va}));
		const auto one = nautilus_build_int(f, I32, 1);
		store(call("broadcast", vector, {call("extract", element, {va, one})}));
		const auto selected = call("lt", vector, {va, vb});
		store(call("blend", vector, {selected, va, vb}));
		if constexpr (isFloat) {
			store(call("fma", vector, {va, vb, vc}));
		}
		store(call("gather", vector, {pa, pi}));
		store(call("shuffle", vector, {va, vb, nautilus_build_bytes(f, integers, wideLanes, sizeof(wideLanes))}));
		const auto integerLoad = "simd.load_i" + std::to_string(sizeof(T) * 8) + "x" + std::to_string(N);
		const auto pl = nautilus_build_param(f, 5);
		store(
		    call("shuffle", vector, {va, vb, nautilus_build_extension(f, str(integerLoad.c_str()), integers, &pl, 1)}));
		// (the index is taken modulo the lanes)
		store(call("insert", vector,
		           {va, call("extract", element, {vb, nautilus_build_int(f, I32, 0)}),
		            nautilus_build_int(f, I32, static_cast<int64_t>(N + 1))}));
		call("scatter", VOID, {next(), pi, va});
		const auto number = call("compress_store", I32, {next(), selected, va});
		for (const auto* reduction : {"reduce_add", "reduce_min", "reduce_max"}) {
			nautilus_build_store(f, next(), call(reduction, element, {va}));
		}
		nautilus_build_store(f, next(), call("extract", element, {va, last}));
		nautilus_build_return(f, number);
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);

		REQUIRE(results * N == expected.size());
		std::vector<T> out(expected.size());
		NautilusScalar index {};
		index.type = I32;
		index.as.i32 = static_cast<int32_t>(N - 1);
		const NautilusScalar arguments[] = {nautilus_scalar_ptr(&a),
		                                    nautilus_scalar_ptr(&b),
		                                    nautilus_scalar_ptr(&c),
		                                    nautilus_scalar_ptr(&divisor),
		                                    nautilus_scalar_ptr(indices),
		                                    nautilus_scalar_ptr(wideLanes),
		                                    index,
		                                    nautilus_scalar_ptr(out.data())};
		NautilusScalar result {};
		REQUIRE(nautilus_executable_call(executable.get(), str("f"), arguments, 8, &result) == NAUTILUS_OK);
		CHECK(result.as.i32 == stored);
		for (size_t k = 0; k < expected.size(); ++k) {
			INFO("result " << k / N << ", lane " << k % N);
			CHECK(std::memcmp(&out[k], &expected[k], sizeof(T)) == 0);
		}
	}
}

} // namespace nautilus::capi::test
