// The checks of the plugin's vector operations (13-nir-spec.md §5.12): one malformed instruction per rule.
#include "common/VectorEval.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Bundle.hpp"
#include "nautilus/passes/Pass.hpp"
#include "nautilus/passes/Passes.hpp"
#include "vector/VectorOps.hpp"
#include "vector/VectorPasses.hpp"
#include <algorithm>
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
	         "  %9 = simd.gather %0, %4, %7 : !simd.vec<i64,4>",
	         "  %9 = simd.extract %7, 3 : bool",
	         "  %9 = simd.cast %7 : !simd.vec<i64,4>",
	         "  %9 = simd.fma %5, %5, %5 : !simd.vec<f32,4>",
	         "  %9 = simd.min %5, %5 : !simd.vec<f32,4>",
	         "  %9 = simd.max flags(1) %4, %4 : !simd.vec<i32,4>",
	         "  %9 = simd.shuffle %4, %4, [7, 0, 3, 3] : !simd.vec<i32,4>",
	         "  %9 = simd.reduce flags(2) %5 : f32",
	         "  simd.scatter [%0, %4, %5, %7]",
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
	    {"  %9 = simd.gather %0, %5, %7 : !simd.vec<i32,4>", "i64 offsets"},
	    {"  %9 = simd.gather %0, %8, %7 : !simd.vec<i32,4>", "i64 offsets"},
	    {"  simd.scatter [%0, %5, %4, %7]", "i64 offsets"},
	    {"  %9 = simd.cast %7 : !simd.vec<f32,4>", "vectors with the same number"},
	    {"  %9 = simd.cast flags(1) %7 : !simd.vec<i32,4>", "cast kind for a mask"},
	    {"  %9 = simd.cast %7 : !simd.vec<i32,8>", "the same number of lanes"},
	    {"  %9 = simd.fma %4, %4, %4 : !simd.vec<i32,4>", "float vectors"},
	    {"  %9 = simd.min flags(1) %5, %5 : !simd.vec<f32,4>", "no unsigned order"},
	    {"  %9 = simd.max %4, %8 : !simd.vec<i32,4>", "the same shape"},
	    {"  %9 = simd.shuffle %4, %4, [0, 1, 2] : !simd.vec<i32,4>", "for each lane of the result"},
	    {"  %9 = simd.shuffle %4, %4, [0, 1, 2, 8] : !simd.vec<i32,4>", "for each lane of the result"},
	    {"  %9 = simd.shuffle %4, %5, [0, 1, 2, 3] : !simd.vec<i32,4>", "the same shape"},
	    {"  %9 = simd.count %4 : i64", "a mask"},
	    {"  %9 = simd.reduce flags(3) %5 : f32", "no unsigned order"},
	    {"  %9 = simd.reduce flags(5) %4 : i32", "a vector to its element type"},
	    {"  %9 = simd.reduce %7 : bool", "a vector to its element type"},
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

TEST_CASE("the canonical form keeps no padding of vector constants", "[verifier][vector]") {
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

TEST_CASE("constants of vectors and masks keep their value in another module", "[vector][inline]") {
	// a mask and a vector of 8 bytes, which are not too big for the bits of a constant, but are not there either
	const auto exporter = nir::parse(R"(nir 1.0 module "lib"
func export @fill : (ptr, ptr) -> void {
^b0(%0: ptr, %1: ptr):
  store %0, x"00000001":!simd.mask<4>
  store %1, x"0100000002000000":!simd.vec<i32,2>
  store %1, x"01000000020000000300000004000000":!simd.vec<i32,4>
  ret
}
)");
	const auto importer = nir::parse(R"(nir 1.0
import #i0 = "lib" :: "fill" : (ptr, ptr) -> void
callee #c0 = imported #i0 : (ptr, ptr) -> void

func export @f : (ptr, ptr) -> void {
^b0(%0: ptr, %1: ptr):
  store %0, x"01010000":!simd.mask<4>
  call #c0(%0, %1)
  ret
}
)");
	INFO((exporter.error ? exporter.error->str() : "") << (importer.error ? importer.error->str() : ""));
	REQUIRE(exporter.ok());
	REQUIRE(importer.ok());
	const auto check = [](const nir::Module& module) {
		const auto text = nir::print(module);
		INFO(text);
		CHECK(nir::verify(module).empty());
		CHECK(text.find("x\"01010000\"") != std::string::npos);
		CHECK(text.find("x\"00000001\"") != std::string::npos);
		CHECK(text.find("x\"0100000002000000\"") != std::string::npos);
		CHECK(text.find("x\"01000000020000000300000004000000\"") != std::string::npos);
	};
	SECTION("the inliner") {
		struct Imports final : passes::ImportView {
			std::shared_ptr<const nir::Module> module;
			Exporter exporter(const nir::Module&, uint32_t) const override {
				return Exporter {module, "lib", std::nullopt};
			}
		} imports;
		imports.module = std::make_shared<nir::Module>(*exporter.module);
		const engine::Options options;
		passes::PassContext context {options};
		context.imports = &imports;
		const auto inlined = passes::makeInlinePass({})->run(*importer.module, context);
		REQUIRE(inlined.has_value());
		check(*inlined);
	}
	SECTION("a bundle") {
		passes::BundleExporter node;
		node.module = &*exporter.module;
		const std::vector<const passes::BundleExporter*> exporters {&node};
		check(passes::bundleImports(*importer.module, exporters));
	}
}

TEST_CASE("masks that are carried as integers become masks again", "[vector][legalize]") {
	// what `val<vec<float>>` writes for (a < b & a != c) ? a : b, and a mask that is loaded, which stays an integer
	std::string text = "nir 1.0\n";
	for (const std::string name : {"load", "cmp", "cast", "band", "splat", "select", "store"}) {
		text += "extension \"simd." + name + "@1\"\n";
	}
	text += R"(
func export @f : (ptr, ptr, ptr) -> void {
^b0(%0: ptr, %1: ptr, %2: ptr):
  %3 = simd.load %0 : !simd.vec<f32,8>
  %4 = simd.load %1 : !simd.vec<f32,8>
  %5 = simd.cmp flags(2) %3, %4 : !simd.mask<8>
  %6 = simd.cast %5 : !simd.vec<i32,8>
  %7 = simd.cast flags(9) %6 : !simd.vec<f32,8>
  %8 = simd.cmp flags(1) %3, %4 : !simd.mask<8>
  %9 = simd.cast %8 : !simd.vec<i32,8>
  %10 = simd.cast flags(9) %9 : !simd.vec<f32,8>
  %11 = simd.cast flags(9) %7 : !simd.vec<i32,8>
  %12 = simd.cast flags(9) %10 : !simd.vec<i32,8>
  %13 = simd.band %11, %12 : !simd.vec<i32,8>
  %14 = simd.splat 0:i32 : !simd.vec<i32,8>
  %15 = simd.cmp flags(1) %13, %14 : !simd.mask<8>
  %16 = simd.select %15, %3, %4 : !simd.vec<f32,8>
  simd.store %2, %16
  %18 = simd.load %2 : !simd.vec<i32,8>
  %19 = simd.cmp flags(1) %18, %14 : !simd.mask<8>
  %20 = simd.select %19, %3, %4 : !simd.vec<f32,8>
  simd.store %2, %20
  ret
}
)";
	const auto parsed = nir::parse(text);
	REQUIRE(parsed.ok());
	engine::Options options;
	passes::PassContext context {options};
	const simd::VectorTarget target {simd::VectorTarget::Isa::Llvm, 32, true};
	const auto out = simd::makeLegalizeVectorsPass(target)->run(*parsed.module, context);
	REQUIRE(out);
	REQUIRE(nir::verify(*out).empty());
	const auto count = [&](simd::VOp op) {
		return std::count_if(out->insts.begin(), out->insts.end(),
		                     [&](const nir::Inst& inst) { return inst.op == simd::opcodeOf(op); });
	};
	CHECK(count(simd::VOp::Cast) == 0);
	CHECK(count(simd::VOp::BAnd) == 1);
	CHECK(count(simd::VOp::Cmp) == 3);
	CHECK(context.changes == 1);
}
