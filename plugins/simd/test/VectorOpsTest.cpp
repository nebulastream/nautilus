// The checks of the plugin's vector operations (13-nir-spec.md §5.12): one malformed instruction per rule.
#include "common/VectorEval.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "vector/VectorOps.hpp"
#include <catch2/catch_all.hpp>
#include <string>

using namespace nautilus;
using namespace nautilus::ext;

namespace {

/// What the verifier says about a function with vectors of each kind and `line`.
std::string problemsOf(const std::string& line) {
	std::string text = "nir 1.0\n";
	const auto& registry = ExtensionRegistry::instance();
	for (uint16_t k = 0; k < simd::OP_COUNT; ++k) {
		text += "extension \"" + registry.op(simd::opcodeOf(static_cast<simd::VOp>(k)))->name + "@1\"\n";
	}
	text += R"(
func export @f : (ptr, i64, i32, f32) -> void {
^b0(%0: ptr, %1: i64, %2: i32, %3: f32):
  %4 = simd.load %0 : !simd.vec<i32,4>
  %5 = simd.load %0 : !simd.vec<f32,4>
  %6 = simd.load %0 : !simd.vec<i64,4>
  %7 = simd.cmp flags(2) %4, %4 : !simd.mask<4>
  %8 = simd.load %0 : !simd.vec<i32,8>
)" + line + "\n  ret\n}\n";
	const auto parsed = nir::parse(text, {.verify = false});
	INFO(text);
	if (parsed.error) {
		UNSCOPED_INFO(parsed.error->message);
	}
	REQUIRE(parsed.ok());
	std::string all;
	for (const auto& d : nir::verify(*parsed.module)) {
		all += d.str() + "\n";
	}
	return all;
}

} // namespace

TEST_CASE("the ids of the vector types and operations follow from their shape and kind", "[verifier][vector]") {
	const auto& registry = ExtensionRegistry::instance();
	uint32_t types = 0;
	for (const uint32_t lanes : {2, 4, 8, 16, 32}) {
		for (const auto elem : {nir::TypeId::Bool, nir::TypeId::I8, nir::TypeId::I16, nir::TypeId::I32,
		                        nir::TypeId::I64, nir::TypeId::F32, nir::TypeId::F64}) {
			const auto type = simd::typeOf(elem, lanes);
			const bool exists = lanes <= simd::MAX_LANES && nir::sizeOf(elem) * lanes <= simd::MAX_BYTES;
			REQUIRE((type != nir::TypeId::Void) == exists);
			if (exists) {
				++types;
				REQUIRE(simd::shapeOf(type) == simd::Shape {elem, lanes});
				REQUIRE(registry.type(static_cast<uint8_t>(type)) != nullptr);
			}
		}
	}
	REQUIRE(types == simd::TYPE_COUNT);
	REQUIRE(registry.op(simd::opcodeOf(simd::VOp::Splat))->name == "simd.splat");
	REQUIRE(registry.op(simd::opcodeOf(simd::VOp::End))->name == "simd.end");
}

TEST_CASE("well-formed vector operations verify", "[verifier][vector]") {
	for (const std::string line : {
	         "  %9 = simd.add %4, %4 : !simd.vec<i32,4>",
	         "  %9 = simd.splat true:bool : !simd.mask<4>",
	         "  %9 = simd.band %7, %7 : !simd.mask<4>",
	         "  %9 = simd.cast flags(5) %5 : !simd.vec<i64,4>",
	         "  %9 = simd.gather %0, %6, %7 : !simd.vec<f32,4>",
	         "  %9 = simd.extract %7, 3 : bool",
	         "  simd.scatter flags(1) [%0, %6, %4, %7]",
	     }) {
		INFO(line);
		REQUIRE(problemsOf(line).empty());
	}
}

TEST_CASE("malformed vector operations are rejected", "[verifier][vector]") {
	const std::pair<std::string, std::string> cases[] = {
	    {"  %9 = simd.add %4, %5 : !simd.vec<i32,4>", "the same shape"},
	    {"  %9 = simd.add %4, %4 : !simd.vec<i32,8>", "the same shape"},
	    {"  %9 = simd.add %7, %7 : !simd.mask<4>", "the same shape"},
	    {"  %9 = simd.add flags(1) %4, %4 : !simd.vec<i32,4>", "reserved flag"},
	    {"  %9 = simd.div %4, %4 : !simd.vec<i32,4>", "float vectors"},
	    {"  %9 = simd.band %5, %5 : !simd.vec<f32,4>", "integer vectors or masks"},
	    {"  %9 = simd.shl %5, %5 : !simd.vec<f32,4>", "integer vectors"},
	    {"  %9 = simd.fneg %4 : !simd.vec<i32,4>", "floats"},
	    {"  %9 = simd.bnot %5 : !simd.vec<f32,4>", "integer vector or a mask"},
	    {"  %9 = simd.splat %1 : !simd.vec<i32,4>", "the operand's type"},
	    {"  %9 = simd.step %3, 1 : !simd.vec<f32,4>", "integer type"},
	    {"  %9 = simd.cmp flags(2) %4, %4 : !simd.mask<8>", "a mask of their lanes"},
	    {"  %9 = simd.cmp flags(2) %4, %5 : !simd.mask<4>", "one shape"},
	    {"  %9 = simd.cmp flags(6) %4, %4 : !simd.mask<4>", "invalid predicate"},
	    {"  %9 = simd.cmp flags(8) %4, %4 : !simd.mask<4>", "invalid predicate"},
	    {"  %9 = simd.cmp flags(10) %5, %5 : !simd.mask<4>", "invalid predicate"},
	    {"  %9 = simd.select %7, %8, %8 : !simd.vec<i32,8>", "a mask and two vectors"},
	    {"  %9 = simd.cast %4 : !simd.vec<i64,8>", "the same number of lanes"},
	    {"  %9 = simd.cast flags(2) %4 : !simd.vec<i64,4>", "invalid cast kind"},
	    {"  %9 = simd.cast flags(10) %4 : !simd.vec<i64,4>", "invalid cast kind"},
	    {"  %9 = simd.load %1 : !simd.vec<i32,4>", "from a ptr"},
	    {"  %9 = simd.load %0 : !simd.mask<4>", "loads a vector"},
	    {"  %9 = simd.load_masked %0, %7 : !simd.vec<i32,8>", "the lanes of the result"},
	    {"  simd.store %0, %7", "stores a vector"},
	    {"  simd.store_packed %0, %8, %7", "the lanes of the vector"},
	    {"  %9 = simd.gather %0, %4, %7 : !simd.vec<i32,4>", "i64 offsets"},
	    {"  simd.scatter [%0, %4, %4, %7]", "i64 offsets"},
	    {"  %9 = simd.count %4 : i64", "a mask"},
	    {"  %9 = simd.reduce %5 : f32", "an integer vector"},
	    {"  %9 = simd.reduce flags(5) %4 : i32", "an integer vector"},
	    {"  %9 = simd.extract %4, 4 : i32", "the lane"},
	    {"  %9 = simd.extract %4, 0 : i64", "the lane or the result type"},
	    {"  %9 = simd.insert %4, %1, 0 : !simd.vec<i32,4>", "an operand type"},
	    {"  %9 = simd.insert %4, %2, 4 : !simd.vec<i32,4>", "the lane"},
	};
	for (const auto& [line, message] : cases) {
		const auto problems = problemsOf(line);
		INFO(line << "\n" << problems);
		CHECK(problems.find(message) != std::string::npos);
	}
}
