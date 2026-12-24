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

} // namespace nautilus::capi::test
