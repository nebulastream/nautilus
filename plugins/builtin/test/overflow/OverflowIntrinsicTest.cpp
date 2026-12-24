#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace nautilus;

TEST_CASE("the overflow and int128 intrinsics are registered without a backend", "[builtin][intrinsic]") {
	auto& registry = ext::ExtensionRegistry::instance();
	for (auto op : {"add", "sub", "mul"}) {
		for (auto width : {"i32", "i64", "i128"}) {
			auto name = std::string("builtin.") + op + "_overflow_" + width;
			INFO(name);
			auto id = registry.findIntrinsic(name);
			REQUIRE(id.has_value());
			auto* info = registry.intrinsic(*id);
			// bool result, three parameters
			REQUIRE(info->signature.size() == 4);
			CHECK(nir::typeOf(info->signature[0]) == nir::TypeId::Bool);
			CHECK((info->attrs & ext::AttrNoUnwind) != 0);
			CHECK(registry.findIntrinsicByFallback(info->fallback) == id);
		}
	}
	for (auto name : {"make",          "add",           "sub", "mul",  "div",  "rem",  "and", "or",
	                  "xor",           "neg",           "not", "shl",  "shr",  "eq",   "lt",  "add_overflows",
	                  "sub_overflows", "mul_overflows", "low", "high", "load", "store"}) {
		auto full = std::string("builtin.i128_") + name;
		INFO(full);
		auto id = registry.findIntrinsic(full);
		REQUIRE(id.has_value());
		auto* info = registry.intrinsic(*id);
		// div and rem throw ArithmeticException (D10), which an operation must not: they are only intrinsics,
		// registered with a capture thunk and not as noUnwind
		const bool throws = std::string(name) == "div" || std::string(name) == "rem";
		CHECK(((info->attrs & ext::AttrNoUnwind) != 0) == !throws);
		CHECK((info->captureThunk != nullptr) == throws);
		CHECK(registry.findOp(full).has_value() == !throws);
	}
}

TEST_CASE("builtin.i128 is registered as a type of two parts", "[builtin][extension]") {
	auto& registry = ext::ExtensionRegistry::instance();
	const auto id = registry.findType("builtin.i128");
	REQUIRE(id.has_value());
	const auto* type = registry.type(*id);
	CHECK(type->size == 16);
	CHECK(type->align == 8);
	CHECK(type->parts == 2);
	CHECK(type->available);
}
