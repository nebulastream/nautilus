#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

// Constant offsets that the tbc lowering folds into loads and stores (LOAD_off/STORE_off), and constants that are both
// folded into an instruction and read from a register. TBCNirLoweringShapeTest.cpp pins the instructions; here the
// results are checked on every dispatch mode.
#ifdef ENABLE_TBC_BACKEND

namespace nautilus::engine {

namespace {

struct Record {
	int64_t a;
	int64_t b;
	int64_t c;
};

// Reads three fields at offsets 0, 8, 16. The address for `b` and `c` is a
// single-use `ptr + const` immediately feeding a LOAD — fusable into
// LOAD_off. The constant offsets are also small enough to exercise dead-MOV
// elimination once folded into the preceding ADD.
val<int64_t> tbcOffsetLoadSum(val<Record*> p) {
	val<int64_t> a = p.get(&Record::a);
	val<int64_t> b = p.get(&Record::b);
	val<int64_t> c = p.get(&Record::c);
	return a + b + c;
}

// Writes three fields at offsets 0, 8, 16 — exercises STORE_off.
void tbcOffsetStoreFields(val<Record*> p, val<int64_t> a, val<int64_t> b, val<int64_t> c) {
	p.set(&Record::a, a);
	p.set(&Record::b, b);
	p.set(&Record::c, c);
}

// The offset address is used by two separate loads: the add must survive as
// a plain ADD/ADD_imm feeding both, rather than being incorrectly fused into
// just one of them (which would leave the other reading a stale/reused
// register once the add is dropped).
val<int64_t> tbcOffsetAddressReused(val<int64_t*> p) {
	auto advanced = p + 1;
	val<int64_t> first = *advanced;
	val<int64_t> second = *advanced;
	return first + second * 10;
}

// Issue #522: the constant `one` is read from its register by the first add
// (constant on the left, not foldable) and then folded into an immediate by
// the pointer add, its last use. Its MOV_imm must survive the fold.
val<uint64_t> tbcFoldedConstLastUse(val<int8_t*> ptr, val<uint64_t> b) {
	const val<uint64_t> one {1};
	const auto sum = one + b;
	const auto next = ptr + one;
	*next = val<int8_t> {42};
	return sum;
}

// Same as above with the uses in the opposite order: the fold comes first.
val<uint64_t> tbcFoldedConstFirstUse(val<int8_t*> ptr, val<uint64_t> b) {
	const val<uint64_t> one {1};
	const auto next = ptr + one;
	*next = val<int8_t> {42};
	const auto sum = one + b;
	return sum;
}

// The same with an i32 constant, which folds into the i32 immediate forms.
val<int32_t> tbcFoldedConstLastUseI32(val<int32_t> a) {
	const val<int32_t> k {7};
	const auto s = k - a;
	const auto t = a + k;
	return s * 10 + t;
}

// The register read and the fold of the constant sit in different branch arms.
val<int64_t> tbcFoldedConstAcrossBlocks(val<int64_t> a) {
	const val<int64_t> k {5};
	val<int64_t> r = 0;
	if (a > 0) {
		r = k - a;
	} else {
		r = a + k;
	}
	return r + (a + k);
}

engine::NautilusEngine tbcEngine(const std::string& dispatch) {
	engine::Options options;
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", std::string("interp"));
	options.setOption("tbc.dispatch", dispatch);
	return engine::NautilusEngine(options);
}

} // namespace

TEST_CASE("TBC memory-offset superinstructions produce correct results") {
	auto reference = tbcEngine("switch");
	for (const std::string dispatch : {"goto", "tailcall", "auto"}) {
		DYNAMIC_SECTION(dispatch) {
			auto alt = tbcEngine(dispatch);

			auto cLoad = reference.registerFunction(tbcOffsetLoadSum);
			auto aLoad = alt.registerFunction(tbcOffsetLoadSum);
			auto cStore = reference.registerFunction(tbcOffsetStoreFields);
			auto aStore = alt.registerFunction(tbcOffsetStoreFields);
			auto cReused = reference.registerFunction(tbcOffsetAddressReused);
			auto aReused = alt.registerFunction(tbcOffsetAddressReused);

			for (int64_t base = -5; base <= 5; ++base) {
				Record refRecord {base, base * 2, base * 3};
				Record altRecord {base, base * 2, base * 3};
				REQUIRE(aLoad(&altRecord) == cLoad(&refRecord));

				cStore(&refRecord, base + 10, base + 20, base + 30);
				aStore(&altRecord, base + 10, base + 20, base + 30);
				REQUIRE(altRecord.a == refRecord.a);
				REQUIRE(altRecord.b == refRecord.b);
				REQUIRE(altRecord.c == refRecord.c);

				int64_t data[] = {base, base + 1, base + 2};
				int64_t altData[] = {base, base + 1, base + 2};
				REQUIRE(aReused(altData) == cReused(data));
			}
		}
	}
}

TEST_CASE("TBC keeps a folded constant's MOV_imm when an earlier use reads its register") {
	std::vector<std::string> modes = {"interp"};
#ifdef ENABLE_TBC_JIT
	// tbc.mode=jit is strict and throws where stitched code cannot run.
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		modes.emplace_back("jit");
	}
#endif
	for (const auto& mode : modes) {
		DYNAMIC_SECTION(mode) {
			engine::Options options;
			options.setOption("engine.backend", std::string("tbc"));
			options.setOption("tbc.mode", mode);
			NautilusEngine engine(options);
			auto lastUse = engine.registerFunction(tbcFoldedConstLastUse);
			auto firstUse = engine.registerFunction(tbcFoldedConstFirstUse);
			for (uint64_t b : {uint64_t {0}, uint64_t {7}, uint64_t {1000}}) {
				int8_t buffer[16] = {};
				REQUIRE(lastUse(buffer, b) == b + 1);
				REQUIRE(buffer[1] == 42);
				int8_t otherBuffer[16] = {};
				REQUIRE(firstUse(otherBuffer, b) == b + 1);
				REQUIRE(otherBuffer[1] == 42);
			}
			auto i32 = engine.registerFunction(tbcFoldedConstLastUseI32);
			auto acrossBlocks = engine.registerFunction(tbcFoldedConstAcrossBlocks);
			for (int32_t a = -4; a <= 4; ++a) {
				REQUIRE(i32(a) == (7 - a) * 10 + (a + 7));
				const int64_t r = a > 0 ? 5 - a : a + 5;
				REQUIRE(acrossBlocks(int64_t {a}) == r + a + 5);
			}
		}
	}
}

} // namespace nautilus::engine

#endif // ENABLE_TBC_BACKEND
