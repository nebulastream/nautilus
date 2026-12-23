// The checks of the core's vector operations (13-nir-spec.md §5.12): one malformed instruction per rule.
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/VectorOps.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <catch2/catch_all.hpp>
#include <string>

using namespace nautilus;
using namespace nautilus::ext;

namespace {

/// What the verifier says about a function with vectors of each kind and `line`.
std::string problemsOf(const std::string& line) {
	std::string text = "nir 1.0\n";
	const auto& registry = ExtensionRegistry::instance();
	for (uint16_t k = 0; k < vec::OP_COUNT; ++k) {
		text += "extension \"" + registry.op(static_cast<uint16_t>(nir::FIRST_EXTENSION_OP + k))->name + "@1\"\n";
	}
	text += R"(
func export @f : (ptr, i64, i32, f32) -> void {
^b0(%0: ptr, %1: i64, %2: i32, %3: f32):
  %4 = core.vload %0 : !core.vec<i32,4>
  %5 = core.vload %0 : !core.vec<f32,4>
  %6 = core.vload %0 : !core.vec<i64,4>
  %7 = core.vcmp flags(2) %4, %4 : !core.mask<4>
  %8 = core.vload %0 : !core.vec<i32,8>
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

TEST_CASE("the ids of the vector types and operations are constants", "[verifier][vector]") {
	const auto& registry = ExtensionRegistry::instance();
	uint32_t types = 0;
	for (const uint32_t lanes : {2, 4, 8, 16, 32}) {
		for (const auto elem : {nir::TypeId::Bool, nir::TypeId::I8, nir::TypeId::I16, nir::TypeId::I32,
		                        nir::TypeId::I64, nir::TypeId::F32, nir::TypeId::F64}) {
			const auto type = vec::typeOf(elem, lanes);
			const bool exists = lanes <= vec::MAX_LANES && nir::sizeOf(elem) * lanes <= vec::MAX_BYTES;
			REQUIRE((type != nir::TypeId::Void) == exists);
			if (exists) {
				++types;
				REQUIRE(vec::shapeOf(type) == vec::Shape {elem, lanes});
				REQUIRE(registry.type(static_cast<uint8_t>(type)) != nullptr);
			}
		}
	}
	REQUIRE(types == vec::TYPE_COUNT);
	REQUIRE(registry.op(vec::opcodeOf(vec::VOp::Splat))->name == "core.vsplat");
	REQUIRE(registry.op(vec::opcodeOf(vec::VOp::End))->name == "core.vend");
}

TEST_CASE("well-formed vector operations verify", "[verifier][vector]") {
	for (const std::string line : {
	         "  %9 = core.vadd %4, %4 : !core.vec<i32,4>",
	         "  %9 = core.vsplat true:bool : !core.mask<4>",
	         "  %9 = core.vband %7, %7 : !core.mask<4>",
	         "  %9 = core.vcast flags(5) %5 : !core.vec<i64,4>",
	         "  %9 = core.vgather %0, %6, %7 : !core.vec<f32,4>",
	         "  %9 = core.vextract %7, 3 : bool",
	         "  core.vscatter flags(1) [%0, %6, %4, %7]",
	     }) {
		INFO(line);
		REQUIRE(problemsOf(line).empty());
	}
}

TEST_CASE("malformed vector operations are rejected", "[verifier][vector]") {
	const std::pair<std::string, std::string> cases[] = {
	    {"  %9 = core.vadd %4, %5 : !core.vec<i32,4>", "the same shape"},
	    {"  %9 = core.vadd %4, %4 : !core.vec<i32,8>", "the same shape"},
	    {"  %9 = core.vadd %7, %7 : !core.mask<4>", "the same shape"},
	    {"  %9 = core.vadd flags(1) %4, %4 : !core.vec<i32,4>", "reserved flag"},
	    {"  %9 = core.vdiv %4, %4 : !core.vec<i32,4>", "float vectors"},
	    {"  %9 = core.vband %5, %5 : !core.vec<f32,4>", "integer vectors or masks"},
	    {"  %9 = core.vshl %5, %5 : !core.vec<f32,4>", "integer vectors"},
	    {"  %9 = core.vfneg %4 : !core.vec<i32,4>", "floats"},
	    {"  %9 = core.vbnot %5 : !core.vec<f32,4>", "integer vector or a mask"},
	    {"  %9 = core.vsplat %1 : !core.vec<i32,4>", "the operand's type"},
	    {"  %9 = core.vstep %3, 1 : !core.vec<f32,4>", "integer type"},
	    {"  %9 = core.vcmp flags(2) %4, %4 : !core.mask<8>", "a mask of their lanes"},
	    {"  %9 = core.vcmp flags(2) %4, %5 : !core.mask<4>", "one shape"},
	    {"  %9 = core.vcmp flags(6) %4, %4 : !core.mask<4>", "invalid predicate"},
	    {"  %9 = core.vcmp flags(8) %4, %4 : !core.mask<4>", "invalid predicate"},
	    {"  %9 = core.vcmp flags(10) %5, %5 : !core.mask<4>", "invalid predicate"},
	    {"  %9 = core.vselect %7, %8, %8 : !core.vec<i32,8>", "a mask and two vectors"},
	    {"  %9 = core.vcast %4 : !core.vec<i64,8>", "the same number of lanes"},
	    {"  %9 = core.vcast flags(2) %4 : !core.vec<i64,4>", "invalid cast kind"},
	    {"  %9 = core.vcast flags(10) %4 : !core.vec<i64,4>", "invalid cast kind"},
	    {"  %9 = core.vload %1 : !core.vec<i32,4>", "from a ptr"},
	    {"  %9 = core.vload %0 : !core.mask<4>", "loads a vector"},
	    {"  %9 = core.vload_masked %0, %7 : !core.vec<i32,8>", "the lanes of the result"},
	    {"  core.vstore %0, %7", "stores a vector"},
	    {"  core.vstore_packed %0, %8, %7", "the lanes of the vector"},
	    {"  %9 = core.vgather %0, %4, %7 : !core.vec<i32,4>", "i64 offsets"},
	    {"  core.vscatter [%0, %4, %4, %7]", "i64 offsets"},
	    {"  %9 = core.vcount %4 : i64", "a mask"},
	    {"  %9 = core.vreduce %5 : f32", "an integer vector"},
	    {"  %9 = core.vreduce flags(5) %4 : i32", "an integer vector"},
	    {"  %9 = core.vextract %4, 4 : i32", "the lane"},
	    {"  %9 = core.vextract %4, 0 : i64", "the lane or the result type"},
	    {"  %9 = core.vinsert %4, %1, 0 : !core.vec<i32,4>", "an operand type"},
	    {"  %9 = core.vinsert %4, %2, 4 : !core.vec<i32,4>", "the lane"},
	};
	for (const auto& [line, message] : cases) {
		const auto problems = problemsOf(line);
		INFO(line << "\n" << problems);
		CHECK(problems.find(message) != std::string::npos);
	}
}
