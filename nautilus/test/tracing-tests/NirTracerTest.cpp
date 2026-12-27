// The direct NIR tracer (tracing/nir/NirTracer): golden pre-SSA dumps of a small corpus, calls, extension
// operations and debug sections.
#include "Golden.hpp"
#include "NirTracerCorpus.hpp"
#include "nautilus/region.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <set>

using namespace nautilus;
using namespace nautilus::testing;
using namespace nautilus::testing::nirtracer;

// Its operations have no lowering: every other whole trace is compared by a PROGRAM_TEST
// (program-tests/TracerTest.cpp).
TEST_CASE("the trace of an extension operation is the reference dump", "[nir-tracer][ext]") {
	common::Arena arena;
	const auto module = traceToNir(engine::details::createFunctionWrapper(extensionOperation), arena);
	REQUIRE(nirProblems(module) == "");
	REQUIRE(nirProblems(conversion::convert(module)) == "");
	checkGolden(std::string(TEST_DATA_FOLDER) + "/nir-trace/extensionOperation.nir", nir::print(module));
}

namespace {

/// The number of arguments of every call of @p module, in order.
std::vector<uint32_t> callsOf(const nir::Module& module) {
	std::vector<uint32_t> counts;
	for (const auto& inst : module.insts) {
		if (inst.op == static_cast<uint16_t>(nir::Op::Call)) {
			counts.push_back(module.extra[inst.c]);
		}
	}
	return counts;
}

/// Every call of @p module has the first parameter of its function as its only argument.
void checkCallArguments(const nir::Module& module) {
	for (const auto& inst : module.insts) {
		if (inst.op == static_cast<uint16_t>(nir::Op::Call)) {
			CHECK(module.extra[inst.c + 1] == 0);
		}
	}
}

} // namespace

TEST_CASE("runtime calls share their callee, signature and pointer entries", "[nir-tracer][calls]") {
	// five calls of two functions: the callee cache of the tracer must hand out the ids interning would
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(runtimeCalls), arena);
	REQUIRE(nirProblems(module) == "");
	REQUIRE(module.callees.size() == 2);
	REQUIRE(module.pointers.size() == 2);
	REQUIRE(module.signatures.size() == 3); // the two callees and the function itself
	REQUIRE(callsOf(conversion::convert(module)) == std::vector<uint32_t> {2, 2, 1, 2, 1});
}

TEST_CASE("a function that needs a hoisted declaration keeps the arguments of its calls", "[nir-tracer][calls]") {
	// the tracer writes the blocks in one pass and starts over, hoisting, when a declaration comes after a use; the
	// calls renumbered by the first attempt must be back as they were
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(guardedCalls), arena);
	REQUIRE(nirProblems(module) == "");
	const auto ssa = conversion::convert(module);
	INFO(nir::print(ssa));
	REQUIRE(callsOf(ssa) == std::vector<uint32_t> {1, 1});
	checkCallArguments(ssa);
}

TEST_CASE("the declaration of a pointer constant is hoisted too", "[nir-tracer][calls]") {
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(guardedPointer), arena);
	INFO(nir::print(module));
	REQUIRE(nirProblems(module) == "");
	const auto ssa = conversion::convert(module);
	INFO(nir::print(ssa));
	REQUIRE(nirProblems(ssa) == "");
	REQUIRE(callsOf(ssa) == std::vector<uint32_t> {1});
	checkCallArguments(ssa);
}

// ---- extension operations (04 §3.4)

namespace {

/// A type of an extension and three operations on it: one that makes a value of the type, one with an immediate, flags
/// and a list of values and immediates, and one without a result.
struct VectorLikeExtension {
	nir::TypeId type;
	uint16_t make, combine, write;

	static const VectorLikeExtension& get() {
		static const VectorLikeExtension extension = [] {
			using namespace nautilus::ext;
			auto& registry = ExtensionRegistry::instance();
			VectorLikeExtension e {};
			TypeInfo type;
			type.name = "trace.pair";
			type.size = 16;
			type.align = 8;
			type.regClass = RegClass::Vector;
			e.type = static_cast<nir::TypeId>(registry.registerType(type, Owner::Plugin));
			ExtOpInfo make;
			make.name = "trace.make";
			make.shape.a = FieldKind::Value;
			make.shape.b = FieldKind::Imm;
			make.sig.operands = 1;
			make.sig.result = e.type;
			make.traits = TraitPure;
			make.targets = 1;
			e.make = registry.registerOp(make, Owner::Plugin);
			ExtOpInfo combine;
			combine.name = "trace.combine";
			combine.shape.c = FieldKind::List;
			combine.shape.prefix = {WordKind::Value, WordKind::Imm, WordKind::Value};
			combine.sig.operands = 2;
			combine.sig.result = e.type;
			combine.traits = TraitPure;
			combine.targets = 1;
			e.combine = registry.registerOp(combine, Owner::Plugin);
			ExtOpInfo write;
			write.name = "trace.write";
			write.shape.a = FieldKind::Value;
			write.shape.b = FieldKind::Value;
			write.sig.operands = 2;
			write.effects = EffectClass::Write;
			write.targets = 1;
			e.write = registry.registerOp(write, Owner::Plugin);
			return e;
		}();
		return extension;
	}
};

/// A value of the extension type is a variable like any other: assigned in a loop, it becomes a block argument.
void pairs(val<int64_t*> out, val<int64_t> n) {
	const auto& e = VectorLikeExtension::get();
	const auto pair = static_cast<uint8_t>(e.type);
	tracing::TypedValueRefHolder x = tracing::traceExtOp(e.make, pair, {n.state}, {7});
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		tracing::traceAssignment(x, tracing::traceExtOp(e.combine, pair, {x, x}, {5}, 2), static_cast<Type>(pair));
	}
	tracing::traceExtOp(e.write, static_cast<uint8_t>(nir::TypeId::Void), {out.state, x});
}

} // namespace

TEST_CASE("extension operations take immediates, flags, lists and values of extension types", "[nir-tracer][ext]") {
	VectorLikeExtension::get();
	common::Arena arena;
	const auto module = traceToNir(engine::details::createFunctionWrapper(pairs), arena);
	INFO(nir::print(module));
	REQUIRE(nirProblems(module) == "");
	const auto ssa = conversion::convert(module);
	const auto converted = nir::print(ssa);
	INFO(converted);
	REQUIRE(nirProblems(ssa) == "");
	CHECK(converted.find("trace.make %1, 7 : !trace.pair") != std::string::npos);
	CHECK(converted.find(": !trace.pair)") != std::string::npos); // the loop carries it
	CHECK(converted.find("trace.combine") != std::string::npos);
	CHECK(converted.find("trace.write %0, %") != std::string::npos);
}

TEST_CASE("an extension operation with too few or too many operands is an error", "[nir-tracer][ext]") {
	const auto& e = VectorLikeExtension::get();
	const auto pair = static_cast<uint8_t>(e.type);
	const auto traced = [](auto&& body) {
		common::Arena arena;
		traceToNir(engine::details::createFunctionWrapper(std::function<void(val<int64_t>)>(body)), arena);
	};
	CHECK_THROWS_WITH(traced([&](val<int64_t> n) { tracing::traceExtOp(e.make, pair, {n.state}); }),
	                  Catch::Matchers::ContainsSubstring("missing an immediate"));
	CHECK_THROWS_WITH(traced([&](val<int64_t>) { tracing::traceExtOp(e.make, pair, {}, {1}); }),
	                  Catch::Matchers::ContainsSubstring("missing operands"));
	CHECK_THROWS_WITH(traced([&](val<int64_t> n) { tracing::traceExtOp(e.make, pair, {n.state, n.state}, {1}); }),
	                  Catch::Matchers::ContainsSubstring("more operands than its shape has"));
}

TEST_CASE("extension operations and constants of what the registry does not know are errors", "[nir-tracer][ext]") {
	using Catch::Matchers::ContainsSubstring;
	const auto& e = VectorLikeExtension::get();
	const auto pair = static_cast<uint8_t>(e.type);
	const auto traced = [](auto&& body) {
		common::Arena arena;
		traceToNir(engine::details::createFunctionWrapper(std::function<void(val<int64_t>)>(body)), arena);
	};
	CHECK_THROWS_WITH(traced([&](val<int64_t>) { tracing::traceExtOp(65000, pair, {}); }),
	                  ContainsSubstring("extension operation 65000 is not registered"));
	CHECK_THROWS_WITH(traced([&](val<int64_t> n) { tracing::traceExtOp(e.make, 250, {n.state}, {1}); }),
	                  ContainsSubstring("the result type of 'trace.make' is not registered"));
	// between the types of the core and those of the extensions, which start at 16
	CHECK_THROWS_WITH(traced([&](val<int64_t> n) { tracing::traceExtOp(e.make, 12, {n.state}, {1}); }),
	                  ContainsSubstring("'trace.make' has no result type 12"));
	const std::array<std::byte, 8> half {};
	CHECK_THROWS_WITH(traced([&](val<int64_t>) { tracing::extensionConstant(pair, half); }),
	                  ContainsSubstring("8 bytes are not a constant of the type"));
}

TEST_CASE("what only a trace can record is an error outside of one", "[nir-tracer]") {
	using Catch::Matchers::ContainsSubstring;
	const std::array<std::byte, 8> bytes {};
	CHECK_THROWS_WITH(tracing::traceExtOp(65000, 0, {}), ContainsSubstring("traceExtOp outside of a trace"));
	CHECK_THROWS_WITH(tracing::extensionConstant(0, bytes), ContainsSubstring("extensionConstant outside of a trace"));
	CHECK_THROWS_WITH(tracing::traceData(bytes, 8), ContainsSubstring("traceData outside of a trace"));
	CHECK_THROWS_WITH(tracing::traceBinding("state", 8, 8), ContainsSubstring("traceBinding outside of a trace"));
}

// ---- debug sections (D14, 13 §4.9)
// -----------------------------------------------------------------------------------

namespace {

val<int32_t> nestedRegions(val<int32_t> n) {
	val<int32_t> acc = 0;
	region("outer", [&]() {
		for (val<int32_t> i = 0; i < n; i = i + 1) {
			region("inner", [&]() { acc = acc + i; });
		}
	});
	return acc;
}

val<int32_t> pointerInRegion(val<int32_t> x, val<int32_t*> values) {
	val<int32_t> r = 0;
	region("pick", [&]() { r = guardedPointer(x, values); });
	return r;
}

nir::Module traceWith(const engine::Options& options, common::Arena& arena,
                      std::function<void()> wrapper = engine::details::createFunctionWrapper(nestedRegions)) {
	return traceToNir(std::move(wrapper), arena, options);
}

std::string regionName(const nir::Module& m, uint32_t region) {
	return region == nir::NONE || m.debugRegions[region].nameId == nir::NONE
	           ? std::string()
	           : std::string(m.debugName(m.debugRegions[region].nameId));
}

} // namespace

TEST_CASE("a trace records no debug data unless a debug option asks for it", "[nir-tracer][debug]") {
	common::Arena arena;
	const auto module = traceWith(engine::Options {}, arena);
	CHECK_FALSE(module.hasDebugData());
	CHECK(module.debugRegions.empty());
	CHECK(module.debugInstRegions.empty());
	CHECK(module.debugFunctions.empty());
}

TEST_CASE("the instructions of a hoisted pointer constant keep their region", "[nir-tracer][debug]") {
	engine::Options options;
	options.setOption("debug", true);
	common::Arena arena;
	const auto module = traceWith(options, arena, engine::details::createFunctionWrapper(pointerInRegion));
	INFO(nir::print(module));
	REQUIRE(nirProblems(module) == "");
	const auto isOp = [&](size_t i, nir::Op op) {
		return module.insts[i].op == static_cast<uint16_t>(op);
	};
	size_t constants = 0;
	for (size_t i = 0; i + 1 < module.insts.size(); ++i) {
		if (isOp(i, nir::Op::PtrConst) && module.insts[i].a != nir::NONE) {
			++constants;
			CHECK(isOp(i + 1, nir::Op::Assign));
			CHECK(regionName(module, module.debugInstRegions[i]) == "pick");
			CHECK(regionName(module, module.debugInstRegions[i + 1]) == "pick");
		}
	}
	CHECK(constants == 2);
}

TEST_CASE("the regions of a trace reach the SSA module", "[nir-tracer][debug]") {
	for (const auto* option : {"debug", "perf", "perf.sample"}) {
		DYNAMIC_SECTION(option) {
			engine::Options options;
			options.setOption(option, true);
			common::Arena arena;
			const auto pre = traceWith(options, arena);
			REQUIRE(nirProblems(pre) == "");

			// the region table: two regions, the inner one nested in the outer one, and the function
			REQUIRE(pre.debugRegions.size() == 2);
			REQUIRE(pre.debugFunctions.size() == 1);
			REQUIRE(pre.debugInstRegions.size() == pre.insts.size());
			REQUIRE(pre.debugInstLocations.size() == pre.insts.size());
			uint32_t outer = nir::NONE, inner = nir::NONE;
			for (uint32_t r = 0; r < pre.debugRegions.size(); ++r) {
				(regionName(pre, r) == "outer" ? outer : inner) = r;
			}
			REQUIRE(outer != nir::NONE);
			REQUIRE(regionName(pre, inner) == "inner");
			CHECK(pre.debugRegions[outer].parent == nir::NONE);
			CHECK(pre.debugRegions[inner].parent == outer);
			// the call sites are in this file
			REQUIRE(pre.debugRegions[inner].location != nir::NONE);
			const auto file = pre.debugName(pre.debugLocations[pre.debugRegions[inner].location].file);
			CHECK(std::string(file).find("NirTracerTest") != std::string::npos);

			// the conversion writes its own per-instruction sections, parallel to its instructions
			const auto ssa = conversion::convert(pre);
			REQUIRE(nirProblems(ssa) == "");
			REQUIRE(ssa.debugInstRegions.size() == ssa.insts.size());
			REQUIRE(ssa.debugInstLocations.size() == ssa.insts.size());
			std::set<std::string> seen;
			for (uint32_t id = 0; id < ssa.functions[0].instCount; ++id) {
				seen.insert(regionName(ssa, ssa.regionOf(0, id)));
			}
			CHECK(seen.contains("")); // the code outside the regions
			CHECK(seen.contains("outer"));
			CHECK(seen.contains("inner"));

			// the printer says where every instruction is in the text
			nir::PrintLines lines;
			const auto text = nir::print(ssa, lines);
			CHECK(text == nir::print(ssa));
			REQUIRE(lines.instruction.size() == ssa.insts.size());
			const auto textLines = static_cast<uint32_t>(std::count(text.begin(), text.end(), '\n'));
			for (uint32_t id = 0; id < ssa.insts.size(); ++id) {
				CHECK(lines.instruction[id] >= 1);
				CHECK(lines.instruction[id] <= textLines);
			}
			CHECK(lines.function[0] < lines.block[0]);
			CHECK(lines.block[0] <= lines.instruction[ssa.blocks[0].first + ssa.blocks[0].argCount]);
		}
	}
}
