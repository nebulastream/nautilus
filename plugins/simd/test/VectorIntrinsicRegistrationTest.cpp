#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include <catch2/catch_test_macros.hpp>
#include <nautilus/vector.hpp>
#include <string>

using namespace nautilus;

TEST_CASE("the vector intrinsics are registered without a backend", "[simd][intrinsic]") {
	auto& registry = ext::ExtensionRegistry::instance();
	size_t found = 0;
	for (auto type : {"f32x4", "f32x8", "f32x16", "f64x2", "f64x4", "f64x8", "i32x4", "i32x8", "i32x16", "i64x2",
	                  "i64x4", "i64x8"}) {
		for (auto op : {"load", "store", "add", "div", "reduce_max", "blend", "gather", "compress_store", "shuffle"}) {
			auto name = std::string("simd.") + op + "_" + type;
			INFO(name);
			auto id = registry.findIntrinsic(name);
			REQUIRE(id.has_value());
			auto* info = registry.intrinsic(*id);
			// integer lanes throw ArithmeticException on a zero divisor (D10): a capture thunk, not noUnwind
			const bool integerDivision = std::string(op) == "div" && std::string(type)[0] == 'i';
			CHECK(((info->attrs & ext::AttrNoUnwind) != 0) == !integerDivision);
			CHECK((info->captureThunk != nullptr) == integerDivision);
			if (!integerDivision) {
				// the call that legalization makes of an operation: the vectors are in the slots its arguments point
				// to, and the attributes are those of the operation
				const auto opcode = registry.findOp(name);
				REQUIRE(opcode.has_value());
				const auto* operation = registry.op(*opcode);
				CHECK(operation->fallbackIntrinsic == *id);
				const bool readsMemory = std::string(op) == "load" || std::string(op) == "gather";
				const bool writesMemory = std::string(op) == "store" || std::string(op) == "compress_store";
				CHECK(((operation->traits & ext::TraitPure) != 0) == !writesMemory);
				CHECK(((info->attrs & ext::AttrNoOtherRead) != 0) == (!readsMemory && !writesMemory));
				CHECK(((info->attrs & ext::AttrNoOtherWrite) != 0) == !writesMemory);
			}
			CHECK(registry.findIntrinsicByFallback(info->fallback) == id);
			++found;
		}
	}
	CHECK(found == 108);
	for (auto type : {"f32,4", "f32,8", "f32,16", "f64,2", "f64,4", "f64,8", "i32,4", "i32,8", "i32,16", "i64,2",
	                  "i64,4", "i64,8"}) {
		const auto name = std::string("simd.vec<") + type + ">";
		INFO(name);
		REQUIRE(registry.findType(name).has_value());
		// every instance is registered, so an image names the same types everywhere; the ones this CPU has no registers
		// for are not available in signatures
		const auto* info = registry.type(*registry.findType(name));
		CHECK(info->align == info->size);
		CHECK(info->available == (info->size <= RuntimeSimdWidth()));
	}
	CHECK(registry.findIntrinsic("simd.fma_f64x4").has_value());
	CHECK(registry.findIntrinsic("simd.lshr_i64x2").has_value());
	CHECK_FALSE(registry.findIntrinsic("simd.fma_i32x4").has_value());
}

TEST_CASE("the canonical form keeps no padding of vector constants", "[simd][nir]") {
	// the parser aligns a constant to its type, so 48 bytes of padding follow the first one; they are not part of it,
	// or the hash of a module would depend on what built it
	const auto constant = [](const std::string& digits, size_t bytes) {
		std::string text = "x\"";
		for (size_t i = 0; i < bytes; ++i) {
			text += digits;
		}
		return text + "\"";
	};
	const auto parsed =
	    nir::parse("nir 1.0\n\nfunc export @f : (ptr) -> void {\n^b0(%0: ptr):\n  store %0, " + constant("01", 16) +
	               ":!simd.vec<i32,4>\n  store %0, " + constant("02", 64) + ":!simd.vec<i32,16>\n  ret\n}\n");
	INFO((parsed.error ? parsed.error->str() : ""));
	REQUIRE(parsed.ok());
	REQUIRE(parsed.module->consts.bytes().size() == 128);
	const auto canonical = nir::canonicalize(*parsed.module);
	CHECK(canonical.consts.bytes().size() == 80);
	CHECK(nir::print(canonical).find(constant("02", 64)) != std::string::npos);
}
