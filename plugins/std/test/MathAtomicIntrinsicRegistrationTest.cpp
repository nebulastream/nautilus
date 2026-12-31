#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <cmath>
#include <nautilus/Engine.hpp>
#include <nautilus/config.hpp>
#include <nautilus/link/ModuleRegistry.hpp>
#include <nautilus/nir/Module.hpp>
#include <nautilus/std/cmath.h>
#include <string>
#include <vector>

using namespace nautilus;

TEST_CASE("the math intrinsics are registered without a backend", "[std][intrinsic]") {
	auto& registry = ext::ExtensionRegistry::instance();
	for (auto name : {"sin", "cos", "sqrt", "floor", "fabs", "exp2", "log10", "nearbyint"}) {
		for (auto suffix : {"_f32", "_f64"}) {
			auto full = std::string("std.") + name + suffix;
			INFO(full);
			auto id = registry.findIntrinsic(full);
			REQUIRE(id.has_value());
			auto* info = registry.intrinsic(*id);
			REQUIRE(info->signature.size() == 2);
			CHECK(nir::typeOf(info->signature[0]) ==
			      (std::string(suffix) == "_f32" ? nir::TypeId::F32 : nir::TypeId::F64));
			CHECK((info->attrs & ext::AttrNoArgWrite) != 0);
			CHECK((info->attrs & ext::AttrNoUnwind) != 0);
		}
	}
	for (auto name :
	     {"std.pow_f64", "std.atan2_f32", "std.copysign_f64", "std.fmod_f32", "std.fmin_f64", "std.fmax_f32"}) {
		auto id = registry.findIntrinsic(name);
		REQUIRE(id.has_value());
		CHECK(registry.intrinsic(*id)->signature.size() == 3);
	}
	auto fma = registry.findIntrinsic("std.fma_f64");
	REQUIRE(fma.has_value());
	CHECK(registry.intrinsic(*fma)->signature.size() == 4);
	auto lround = registry.findIntrinsic("std.lround_f64");
	REQUIRE(lround.has_value());
	CHECK(nir::typeOf(registry.intrinsic(*lround)->signature[0]) == nir::TypeId::I64);
	CHECK(registry.findIntrinsic("std.abs_i32").has_value());
	CHECK(registry.findIntrinsic("std.abs_i64").has_value());
}

// without tracing a function is interpreted and has no NIR whose callees could be looked at
#ifdef ENABLE_TRACING
namespace {

/// The names of the registered intrinsics whose fallback `function`, compiled alone, calls.
template <class Function>
std::vector<std::string> intrinsicsCalledBy(Function function) {
	static int counter = 0;
	const auto name = "std.test.math" + std::to_string(counter++);
	engine::NautilusEngine engine;
	auto module = engine.createModule(name);
	module.registerFunction("f", function);
	auto compiled = module.compile();
	const auto nir = engine.moduleRegistry()->find(name)->module();
	const auto& registry = ext::ExtensionRegistry::instance();
	std::vector<std::string> names;
	for (const auto& pointer : nir->pointers) {
		if (const auto id = registry.findIntrinsicByFallback(reinterpret_cast<const void*>(pointer.address))) {
			names.push_back(registry.intrinsic(*id)->name);
		}
	}
	return names;
}

} // namespace

// A backend finds the lowering of a call by the address of the callee, and the optimizer its attributes. A wrapper that
// invokes another function than the one the intrinsic is registered with (`std::fmaf` and
// `std::fma(float, float, float)` are two functions with libstdc++) is therefore an ordinary call of the C library.
TEST_CASE("the float wrappers of the registered math functions call the registered fallback", "[std][intrinsic]") {
	using Catch::Matchers::VectorContains;
	CHECK_THAT(intrinsicsCalledBy(+[](val<float> x, val<float> y, val<float> z) { return fma(x, y, z); }),
	           VectorContains(std::string("std.fma_f32")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<double> x, val<double> y, val<double> z) { return fma(x, y, z); }),
	           VectorContains(std::string("std.fma_f64")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<float> x) { return exp2(x); }), VectorContains(std::string("std.exp2_f32")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<double> x) { return exp2(x); }), VectorContains(std::string("std.exp2_f64")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<float> x) { return rint(x); }), VectorContains(std::string("std.rint_f32")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<float> x) { return rintf(x); }), VectorContains(std::string("std.rint_f32")));
	CHECK_THAT(intrinsicsCalledBy(+[](val<float> x) { return sin(x); }), VectorContains(std::string("std.sin_f32")));
}

#endif

TEST_CASE("the atomic intrinsics are registered and conservative", "[std][intrinsic]") {
	auto& registry = ext::ExtensionRegistry::instance();
	size_t found = 0;
	for (auto type : {"int32_t", "int64_t", "uint32_t", "uint64_t"}) {
		for (auto op : {"load_%_seqcst", "load_%_acquire", "store_%_release", "exchange_%_relaxed",
		                "fetch_add_%_seqcst", "fetch_xor_%_relaxed", "cmpxchg_strong_%_seqcst"}) {
			std::string name = std::string("std.atomic_") + op;
			name.replace(name.find('%'), 1, type);
			INFO(name);
			auto id = registry.findIntrinsic(name);
			REQUIRE(id.has_value());
			auto* info = registry.intrinsic(*id);
			CHECK((info->attrs & ext::AttrNoUnwind) != 0);
			// an atomic touches memory: it must not claim to be pure
			CHECK((info->attrs & ext::AttrNoArgWrite) == 0);
			CHECK((info->attrs & ext::AttrNoArgRead) == 0);
			CHECK(nir::typeOf(info->signature[1]) == nir::TypeId::Ptr);
			++found;
		}
	}
	CHECK(found == 28);
}
