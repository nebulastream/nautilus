// The optional passes (docs/plans/nautilus-0.4/03-conversion-and-passes.md §5, plan M3.8): LICM, strength reduction and
// inlining as copy passes, and the pass manager that runs them.
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <chrono>
#include <map>

using namespace nautilus;
using nir::Module;
using nir::Op;

namespace {

Module parseOk(const std::string& text) {
	auto r = nir::parse(text);
	std::string all;
	if (r.error) {
		all += r.error->str() + "\n";
	}
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

void requireValid(const Module& m) {
	std::string all;
	for (auto& d : nir::verify(m)) {
		all += d.str() + "\n";
	}
	INFO(all + nir::print(m));
	REQUIRE(all.empty());
}

struct Outcome {
	bool changed = false;
	uint64_t changes = 0;
	Module module;
	std::vector<std::string> notes;
};

/// Runs `pass` on the module of `text`; the result must verify.
Outcome run(std::unique_ptr<passes::Pass> pass, const std::string& text, const passes::ImportView* imports = nullptr) {
	auto in = parseOk(text);
	engine::Options options;
	Outcome outcome;
	passes::PassContext context {options};
	context.imports = imports;
	context.notes = &outcome.notes;
	auto result = pass->run(in, context);
	outcome.changed = result.has_value();
	outcome.changes = context.changes;
	outcome.module = result ? std::move(*result) : std::move(in);
	requireValid(outcome.module);
	if (std::getenv("NIR_PASS_PRINT") != nullptr) { // NIR_PASS_PRINT=1 ctest -V -R <test>: the module after the pass
		WARN(nir::print(outcome.module));
	}
	return outcome;
}

uint32_t functionNamed(const Module& m, std::string_view name) {
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		if (m.name(m.functions[f].nameId) == name) {
			return f;
		}
	}
	FAIL("no function " << name);
	return nir::NONE;
}

/// The opcodes of a block of a function, in order.
std::vector<Op> ops(const Module& m, std::string_view function, uint32_t block) {
	const uint32_t f = functionNamed(m, function);
	const auto blocks = m.functionBlocks(f);
	std::vector<Op> result;
	for (uint32_t i = blocks[block].first; i < blocks[block].first + blocks[block].count; ++i) {
		result.push_back(static_cast<Op>(m.functionInsts(f)[i].op));
	}
	return result;
}

size_t count(const Module& m, std::string_view function, Op op) {
	const uint32_t f = functionNamed(m, function);
	size_t n = 0;
	for (const auto& inst : m.functionInsts(f)) {
		n += inst.op == static_cast<uint16_t>(op) ? 1 : 0;
	}
	return n;
}

bool contains(const std::vector<Op>& list, Op op) {
	return std::find(list.begin(), list.end(), op) != list.end();
}

const char* INVARIANT = R"(nir 1.0

func export @f : (i64, i64, i64) -> i64 {
^b0(%0: i64, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %0
  condbr %6, ^b2, ^b3(%5)
^b2:
  %8 = mul %1, %2
  %9 = add %8, %4
  %10 = add %5, %9
  %11 = add %4, 1:i64
  br ^b1(%11, %10)
^b3(%13: i64):
  ret %13
}
)";

} // namespace

TEST_CASE("LICM hoists an invariant product into the preheader that falls through", "[nir][passes][licm]") {
	auto r = run(passes::makeLicmPass(), INVARIANT);
	REQUIRE(r.changed);
	REQUIRE(r.changes == 1);
	// the preheader is ^b0, which ends in an unconditional branch; the body keeps the two adds and the increment
	REQUIRE(contains(ops(r.module, "f", 0), Op::Mul));
	REQUIRE_FALSE(contains(ops(r.module, "f", 2), Op::Mul));
	REQUIRE(r.module.functions[0].blockCount == 4);
	INFO(nir::print(r.module));
}

TEST_CASE("LICM leaves a module without an invariant alone", "[nir][passes][licm]") {
	auto r = run(passes::makeLicmPass(), R"(nir 1.0

func export @f : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(0:i64, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3(%3)
^b2:
  %6 = mul %2, %2
  %7 = add %3, %6
  %8 = add %2, 1:i64
  br ^b1(%8, %7)
^b3(%10: i64):
  ret %10
}
)");
	REQUIRE_FALSE(r.changed);
	REQUIRE(r.changes == 0);
}

TEST_CASE("LICM makes a preheader when the loop is entered through a branch", "[nir][passes][licm]") {
	auto r = run(passes::makeLicmPass(), R"(nir 1.0

func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = cmp.gt.s %0, 0:i64
  condbr %2, ^b1(0:i64, 0:i64), ^b2(-1:i64)
^b1(%4: i64, %5: i64):
  %6 = mul %1, 3:i64
  %7 = add %5, %6
  %8 = add %4, 1:i64
  %9 = cmp.lt.s %8, %0
  condbr %9, ^b1(%8, %7), ^b2(%7)
^b2(%11: i64):
  ret %11
}
)");
	REQUIRE(r.changed);
	// one block more: the preheader sits between the entry block and the loop and holds the product
	REQUIRE(r.module.functions[0].blockCount == 4);
	REQUIRE(ops(r.module, "f", 1).size() == 4); // two block arguments' worth: mul, br
	REQUIRE(contains(ops(r.module, "f", 1), Op::Mul));
	REQUIRE(ops(r.module, "f", 1).back() == Op::Br);
	REQUIRE_FALSE(contains(ops(r.module, "f", 2), Op::Mul));
}

TEST_CASE("LICM does not move loads, stores, checked divisions or calls with effects", "[nir][passes][licm]") {
	auto r = run(passes::makeLicmPass(), R"(nir 1.0
pointer #p0 = callee symbol "f"
pointer #p1 = callee symbol "g"
callee #c0 = external #p0 : (i64) -> i64 attrs(noUnwind)
callee #c1 = external #p1 : (i64) -> i64 attrs(noArgRead, noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn)

func export @f : (ptr, i64, i64) -> i64 {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %1
  condbr %6, ^b2, ^b3(%5)
^b2:
  %8 = load %0 : i64
  %9 = call #c0(%2)
  %10 = div.s.checked %1, %2 unwind caller
  %11 = call #c1(%2)
  %12 = add %5, %8
  %13 = add %12, %9
  %14 = add %13, %10
  %15 = add %14, %11
  %16 = add %4, 1:i64
  br ^b1(%16, %15)
^b3(%18: i64):
  ret %18
}
)");
	// only the call of the pure callee is hoisted
	REQUIRE(r.changed);
	REQUIRE(r.changes == 1);
	REQUIRE(count(r.module, "f", Op::Call) == 2);
	REQUIRE(contains(ops(r.module, "f", 0), Op::Call));
	REQUIRE(contains(ops(r.module, "f", 2), Op::Load));
	REQUIRE(contains(ops(r.module, "f", 2), Op::Div));
}

TEST_CASE("LICM hoists out of both loops of a nest", "[nir][passes][licm]") {
	auto r = run(passes::makeLicmPass(), R"(nir 1.0

func export @f : (i64, i64, i64) -> i64 {
^b0(%0: i64, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %0
  condbr %6, ^b2, ^b6(%5)
^b2:
  br ^b3(0:i64, %5)
^b3(%9: i64, %10: i64):
  %11 = cmp.lt.s %9, %1
  condbr %11, ^b4, ^b5
^b4:
  %13 = mul %2, %2
  %14 = add %10, %13
  %15 = add %14, %9
  %16 = add %9, 1:i64
  br ^b3(%16, %15)
^b5:
  %18 = add %4, 1:i64
  br ^b1(%18, %10)
^b6(%20: i64):
  ret %20
}
)");
	REQUIRE(r.changed);
	// the product depends on a parameter only: it ends in the entry block, outside both loops
	REQUIRE(contains(ops(r.module, "f", 0), Op::Mul));
	REQUIRE(count(r.module, "f", Op::Mul) == 1);
}

TEST_CASE("LICM leaves an instruction in the outermost loop it varies in", "[nir][passes][licm]") {
	// both loops are entered through branches, so that both preheaders are new blocks
	auto r = run(passes::makeLicmPass(), R"(nir 1.0

func export @f : (i64, i64, i64) -> i64 {
^b0(%0: i64, %1: i64, %2: i64):
  %3 = cmp.lt.s %0, %1
  condbr %3, ^b1(0:i64, 0:i64), ^b4(0:i64)
^b1(%5: i64, %6: i64):
  %7 = cmp.lt.s %5, %0
  condbr %7, ^b2(0:i64, %6), ^b4(%6)
^b2(%9: i64, %10: i64):
  %11 = mul %1, %2
  %12 = mul %11, %5
  %13 = mul %12, %9
  %14 = add %10, %13
  %15 = add %9, 1:i64
  %16 = cmp.lt.s %15, %1
  condbr %16, ^b2(%15, %14), ^b3
^b3:
  %18 = add %5, 1:i64
  br ^b1(%18, %14)
^b4(%20: i64):
  ret %20
}
)");
	REQUIRE(r.changed);
	REQUIRE(r.changes == 2);
	const auto blocks = r.module.functionBlocks(0);
	REQUIRE(blocks.size() == 7);
	// entry, the outer preheader, the outer header, the inner preheader, the inner loop
	REQUIRE(ops(r.module, "f", 1) == std::vector {Op::BlockArg, Op::BlockArg, Op::Mul, Op::Br});
	REQUIRE(ops(r.module, "f", 3) == std::vector {Op::BlockArg, Op::BlockArg, Op::Mul, Op::Br});
	REQUIRE(count(r.module, "f", Op::Mul) == 3);
}

TEST_CASE("strength reduction makes the element address a loop-carried pointer", "[nir][passes][strength]") {
	auto r = run(passes::makeStrengthReductionPass(), R"(nir 1.0

func export @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  br ^b1(0:i64, 0:i64)
^b1(%3: i64, %4: i64):
  %5 = cmp.lt.s %3, %1
  condbr %5, ^b2, ^b3(%4)
^b2:
  %7 = mul %3, 8:i64
  %8 = add %0, %7
  %9 = load %8 : i64
  %10 = add %4, %9
  %11 = add %3, 1:i64
  br ^b1(%11, %10)
^b3(%13: i64):
  ret %13
}
)");
	REQUIRE(r.changed);
	REQUIRE(r.changes == 1);
	// the multiplication left the loop body; the header has a pointer argument
	REQUIRE_FALSE(contains(ops(r.module, "f", 2), Op::Mul));
	REQUIRE(r.module.functionBlocks(0)[1].argCount == 3);
	INFO(nir::print(r.module));
}

TEST_CASE("strength reduction reduces the start of an inner loop in the loop around it", "[nir][passes][strength]") {
	// for (i) for (j = i; j < n; ++j) sum += p[j]: the inner pointer starts at p + i * 8, which the outer loop advances
	auto r = run(passes::makeStrengthReductionPass(), R"(nir 1.0

func export @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  br ^b1(0:i64, 0:i64)
^b1(%3: i64, %4: i64):
  %5 = cmp.lt.s %3, %1
  condbr %5, ^b2(%3, %4), ^b4(%4)
^b2(%7: i64, %8: i64):
  %9 = mul %7, 8:i64
  %10 = add %0, %9
  %11 = load %10 : i64
  %12 = add %8, %11
  %13 = add %7, 1:i64
  %14 = cmp.lt.s %13, %1
  condbr %14, ^b2(%13, %12), ^b3
^b3:
  %16 = add %3, 1:i64
  br ^b1(%16, %12)
^b4(%18: i64):
  ret %18
}
)");
	REQUIRE(r.changed);
	INFO(nir::print(r.module));
	// the inner preheader is new, so its counter is an argument of that block, which the outer loop does not follow
	REQUIRE(r.changes >= 1);
	REQUIRE_FALSE(contains(ops(r.module, "f", 3), Op::Mul));
}

TEST_CASE("the loop passes analyze a function once, not once per loop", "[nir][passes][licm][strength]") {
	// 3,000 loops in a row take a few milliseconds; an analysis per loop took more than a minute. The limit is far
	// from both, so that neither a sanitizer nor a busy machine reaches it.
	constexpr int loops = 3000;
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n";
	int value = 2;
	const auto fresh = [&] {
		return "%" + std::to_string(value++);
	};
	const auto block = [](int b) {
		return "^b" + std::to_string(b);
	};
	std::string sum = "0:i64";
	for (int l = 0; l < loops; ++l) {
		const int header = 1 + 2 * l;
		++value; // the br
		text += "  br " + block(header) + "(0:i64, " + sum + ")\n";
		const auto iv = fresh(), total = fresh(), invariant = fresh(), offset = fresh(), address = fresh(),
		           loaded = fresh(), scaled = fresh(), next = fresh(), index = fresh(), condition = fresh();
		text += block(header) + "(" + iv + ": i64, " + total + ": i64):\n";
		text += "  " + invariant + " = mul %1, " + std::to_string(l + 3) + ":i64\n";
		text += "  " + offset + " = mul " + iv + ", 8:i64\n";
		text += "  " + address + " = add %0, " + offset + "\n";
		text += "  " + loaded + " = load " + address + " : i64\n";
		text += "  " + scaled + " = mul " + loaded + ", " + invariant + "\n";
		text += "  " + next + " = add " + total + ", " + scaled + "\n";
		text += "  " + index + " = add " + iv + ", 1:i64\n";
		text += "  " + condition + " = cmp.lt.s " + index + ", %1\n";
		++value; // the condbr
		text += "  condbr " + condition + ", " + block(header) + "(" + index + ", " + next + "), " + block(header + 1) +
		        "\n" + block(header + 1) + ":\n";
		sum = next;
	}
	text += "  ret " + sum + "\n}\n";
	const auto in = parseOk(text);
	engine::Options options;
	for (const bool licm : {true, false}) {
		passes::PassContext context {options};
		const auto start = std::chrono::steady_clock::now();
		const auto pass = licm ? passes::makeLicmPass() : passes::makeStrengthReductionPass();
		const auto out = pass->run(in, context);
		const auto diagnostics = nir::verify(*out);
		const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
		CHECK(context.changes == loops);
		CHECK(diagnostics.empty());
		CHECK(elapsed.count() < 5);
	}
}

namespace {

/// A nest of `depth` loops, loop k in the body of loop k - 1. Every body has a product that no loop changes, and
/// loads the element of its own counter. Blocks: b0, per loop its header 2k - 1 and body 2k, the latches of the loops
/// from the innermost but one out, and the exit.
std::string nestOf(int depth) {
	const auto block = [](int b) {
		return "^b" + std::to_string(b);
	};
	const auto header = [&](int k) {
		return block(2 * k - 1);
	};
	const auto latch = [&](int k) {
		return block(3 * depth - k);
	};
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n";
	int value = 2;
	const auto fresh = [&] {
		return "%" + std::to_string(value++);
	};
	++value;
	text += "  br " + header(1) + "(0:i64, 0:i64)\n";
	std::vector<std::string> counters(depth + 1);
	for (int k = 1; k <= depth; ++k) {
		const auto iv = fresh(), total = fresh(), condition = fresh();
		counters[k] = iv;
		text += header(k) + "(" + iv + ": i64, " + total + ": i64):\n";
		text += "  " + condition + " = cmp.lt.s " + iv + ", %1\n";
		++value;
		text += "  condbr " + condition + ", " + block(2 * k) + ", " + (k == 1 ? block(3 * depth) : latch(k - 1)) +
		        "(" + total + ")\n";
		const auto invariant = fresh(), offset = fresh(), address = fresh(), loaded = fresh(), scaled = fresh(),
		           next = fresh();
		text += block(2 * k) + ":\n";
		text += "  " + invariant + " = mul %1, " + std::to_string(k + 3) + ":i64\n";
		text += "  " + offset + " = mul " + iv + ", 8:i64\n";
		text += "  " + address + " = add %0, " + offset + "\n";
		text += "  " + loaded + " = load " + address + " : i64\n";
		text += "  " + scaled + " = mul " + loaded + ", " + invariant + "\n";
		text += "  " + next + " = add " + total + ", " + scaled + "\n";
		if (k < depth) {
			++value;
			text += "  br " + header(k + 1) + "(0:i64, " + next + ")\n";
		} else {
			const auto index = fresh();
			text += "  " + index + " = add " + iv + ", 1:i64\n";
			++value;
			text += "  br " + header(k) + "(" + index + ", " + next + ")\n";
		}
	}
	for (int k = depth - 1; k >= 1; --k) {
		const auto total = fresh(), index = fresh();
		text += latch(k) + "(" + total + ": i64):\n";
		text += "  " + index + " = add " + counters[k] + ", 1:i64\n";
		++value;
		text += "  br " + header(k) + "(" + index + ", " + total + ")\n";
	}
	const auto result = fresh();
	return text + block(3 * depth) + "(" + result + ": i64):\n  ret " + result + "\n}\n";
}

} // namespace

TEST_CASE("the loop passes do not work once per loop around an instruction", "[nir][passes][licm][strength]") {
	// In a nest of 20,000 loops a pass that walks out of the nest for every instruction, or scans the blocks of every
	// loop, does 10^9 steps and more; one that does not takes a fraction of a second. The limit is far from both.
	constexpr int depth = 20000;
	const auto in = parseOk(nestOf(depth));
	engine::Options options;
	for (const bool licm : {true, false}) {
		passes::PassContext context {options};
		const auto pass = licm ? passes::makeLicmPass() : passes::makeStrengthReductionPass();
		const auto start = std::chrono::steady_clock::now();
		const auto out = pass->run(in, context);
		const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
		REQUIRE(out.has_value());
		CHECK(nir::verify(*out).empty());
		CHECK(context.changes == depth);
		CHECK(elapsed.count() < 5);
		if (licm) {
			// every product went all the way out, to the block ahead of the outermost loop
			CHECK(count(*out, "f", Op::Mul) == 3 * depth);
			const auto first = ops(*out, "f", 0);
			CHECK(std::count(first.begin(), first.end(), Op::Mul) == depth);
		} else {
			// every address is a pointer that its loop carries: only the products with the loaded values are left
			CHECK(count(*out, "f", Op::Mul) == 2 * depth);
			CHECK(out->functionBlocks(0)[1].argCount == 3);
		}
	}
	// and so does the layout, which places a loop where its header is
	auto fn = passes::decode(in, 0);
	const auto start = std::chrono::steady_clock::now();
	passes::layoutBlocks(fn);
	const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
	CHECK(elapsed.count() < 5);
	for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
		REQUIRE(fn.blocks[b].uid == b); // (it was in that order)
	}
}

TEST_CASE("the module a pass writes into finds what the tables already hold", "[nir][passes]") {
	auto in = parseOk(R"(nir 1.0
callee #c0 = internal @g : (i64) -> i64

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  ret %1
}

func @g : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}
)");
	auto out = passes::copyForRewrite(in);
	// (the interning tables are taken over, not made again)
	const auto names = out.names.size(), callees = out.callees.size(), signatures = out.signatures.size();
	REQUIRE(out.internName("f") == in.functions[0].nameId);
	REQUIRE(out.internCallee(in.callees[0]) == 0);
	const std::vector<nir::TypeWord> parameters {nir::makeTypeWord(nir::TypeId::I64)};
	REQUIRE(out.internSignature(nir::makeTypeWord(nir::TypeId::I64), parameters) == in.functions[0].signature);
	REQUIRE(out.names.size() == names);
	REQUIRE(out.callees.size() == callees);
	REQUIRE(out.signatures.size() == signatures);
	REQUIRE(out.internName("another") == names);
}

TEST_CASE("a small nest comes out of the loop passes as before", "[nir][passes][licm][strength]") {
	// the same nest, small enough to read: what the passes do to it does not depend on how they find it
	const auto text = nestOf(3);
	auto hoisted = run(passes::makeLicmPass(), text);
	REQUIRE(hoisted.changes == 3);
	REQUIRE(ops(hoisted.module, "f", 0) ==
	        std::vector<Op> {Op::BlockArg, Op::BlockArg, Op::Mul, Op::Mul, Op::Mul, Op::Br});
	auto reduced = run(passes::makeStrengthReductionPass(), text);
	REQUIRE(reduced.changes == 3);
	// the pointer of the outermost loop starts at the base; those of the loops in it start in the body around them
	const auto blocks = reduced.module.functionBlocks(0);
	REQUIRE(blocks[1].argCount == 3);
	REQUIRE(blocks[3].argCount == 3);
	REQUIRE(blocks[5].argCount == 3);
	REQUIRE(count(reduced.module, "f", Op::Mul) == 6);
}

TEST_CASE("the loops of a function: bodies, nesting and the search outwards", "[nir][passes][loops]") {
	const auto in = parseOk(nestOf(3));
	const auto fn = passes::decode(in, 0);
	const passes::Cfg cfg(fn);
	const passes::LoopNest nest(cfg);
	REQUIRE(nest.loops.size() == 3);
	// inner before outer
	const auto body = [&](uint32_t l) {
		std::vector<uint32_t> blocks(nest.loops[l].body.begin(), nest.loops[l].body.end());
		std::sort(blocks.begin(), blocks.end());
		return blocks;
	};
	CHECK(nest.loops[0].header == 5);
	CHECK(body(0) == std::vector<uint32_t> {5, 6});
	CHECK(nest.loops[1].header == 3);
	CHECK(body(1) == std::vector<uint32_t> {3, 4, 5, 6, 7});
	CHECK(nest.loops[2].header == 1);
	CHECK(body(2) == std::vector<uint32_t> {1, 2, 3, 4, 5, 6, 7, 8});
	// the blocks of a loop itself come first, in layout order
	CHECK(std::vector<uint32_t>(nest.loops[1].body.begin(), nest.loops[1].body.begin() + 3) ==
	      std::vector<uint32_t> {3, 4, 7});
	CHECK(nest.loops[2].parent == nir::NONE);
	CHECK(nest.contains(2, 6));
	CHECK_FALSE(nest.contains(0, 4));
	for (uint32_t from = 0; from < 3; ++from) {
		for (uint32_t wanted = from; wanted < 3; ++wanted) {
			uint32_t asked = 0;
			CHECK(nest.innermostAround(from, [&](uint32_t l) {
				++asked;
				return l >= wanted;
			}) == wanted);
			CHECK(asked <= 4);
		}
		CHECK(nest.innermostAround(from, [](uint32_t) { return false; }) == nir::NONE);
	}
	CHECK(nest.innermostAround(nir::NONE, [](uint32_t) { return true; }) == nir::NONE);
}

TEST_CASE("the search outwards asks a logarithmic number of loops", "[nir][passes][loops]") {
	constexpr uint32_t depth = 1000;
	const auto in = parseOk(nestOf(depth));
	const auto fn = passes::decode(in, 0);
	const passes::Cfg cfg(fn);
	const passes::LoopNest nest(cfg);
	REQUIRE(nest.loops.size() == depth);
	uint32_t most = 0;
	for (uint32_t wanted = 0; wanted <= depth; wanted += 37) {
		uint32_t asked = 0;
		const uint32_t found = nest.innermostAround(0, [&](uint32_t l) {
			++asked;
			return l >= wanted;
		});
		CHECK(found == (wanted == depth ? nir::NONE : wanted));
		most = std::max(most, asked);
	}
	CHECK(most <= 64);
}

TEST_CASE("strength reduction needs a counted 64-bit loop and a multiplication used once", "[nir][passes][strength]") {
	// the multiplication has a second use
	auto twice = run(passes::makeStrengthReductionPass(), R"(nir 1.0

func export @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  br ^b1(0:i64, 0:i64)
^b1(%3: i64, %4: i64):
  %5 = cmp.lt.s %3, %1
  condbr %5, ^b2, ^b3(%4)
^b2:
  %7 = mul %3, 8:i64
  %8 = add %0, %7
  %9 = load %8 : i64
  %10 = add %9, %7
  %11 = add %4, %10
  %12 = add %3, 1:i64
  br ^b1(%12, %11)
^b3(%14: i64):
  ret %14
}
)");
	REQUIRE_FALSE(twice.changed);
	// the induction variable is stepped by a value that is not a constant
	auto variable = run(passes::makeStrengthReductionPass(), R"(nir 1.0

func export @f : (ptr, i64, i64) -> i64 {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %1
  condbr %6, ^b2, ^b3(%5)
^b2:
  %8 = mul %4, 8:i64
  %9 = add %0, %8
  %10 = load %9 : i64
  %11 = add %5, %10
  %12 = add %4, %2
  br ^b1(%12, %11)
^b3(%14: i64):
  ret %14
}
)");
	REQUIRE_FALSE(variable.changed);
}

const char* LEAF = R"(nir 1.0
callee #c0 = internal @twice : (i64) -> i64

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = call #c0(%1)
  ret %2
}
func @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, %0
  ret %1
}
)";

TEST_CASE("a pass keeps the attributes of a loop with its header", "[nir][passes][licm][inline]") {
	const std::string program = R"(nir 1.0
callee #c0 = internal @sum : (i64, i64) -> i64

func @sum : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = cmp.gt.s %0, 0:i64
  condbr %2, ^b1(0:i64, 0:i64), ^b2(-1:i64)
^b1(%4: i64, %5: i64) loop(vectorize, nooverlap, unroll 4):
  %6 = mul %1, 3:i64
  %7 = add %5, %6
  %8 = add %4, 1:i64
  %9 = cmp.lt.s %8, %0
  condbr %9, ^b1(%8, %7), ^b2(%7)
^b2(%11: i64):
  ret %11
}

func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = call #c0(%0, %1)
  %3 = add %2, 1:i64
  ret %3
}
)";
	const std::string label = " loop(vectorize, nooverlap, unroll 4):";
	const auto labels = [&](const Module& m) {
		const auto text = nir::print(m);
		size_t n = 0;
		for (auto at = text.find(label); at != std::string::npos; at = text.find(label, at + 1)) {
			++n;
		}
		return n;
	};
	// the preheader that LICM makes is not the header
	auto hoisted = run(passes::makeLicmPass(), program);
	REQUIRE(hoisted.changed);
	REQUIRE(hoisted.module.functions[0].blockCount == 4);
	REQUIRE(labels(hoisted.module) == 1);
	REQUIRE(hoisted.module.functionBlocks(0)[1].loop == 0);
	REQUIRE(hoisted.module.functionBlocks(0)[2].loop != 0);
	// the copy of the loop in the caller has the attributes of the callee's
	auto inlined = run(passes::makeInlinePass({}), program);
	REQUIRE(inlined.changed);
	REQUIRE(inlined.module.functions.size() == 1);
	REQUIRE(labels(inlined.module) == 1);
	auto reduced = run(passes::makeStrengthReductionPass(), program);
	REQUIRE(labels(reduced.module) == 1);
}

TEST_CASE("inlining replaces a call of a leaf by its body and drops the callee", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), LEAF);
	REQUIRE(r.changed);
	REQUIRE(r.changes == 2);
	// one block, no call, and the function nothing refers to any more is gone
	REQUIRE(r.module.functions.size() == 1);
	REQUIRE(r.module.functions[0].blockCount == 1);
	REQUIRE(count(r.module, "f", Op::Call) == 0);
	REQUIRE(count(r.module, "f", Op::Add) == 2);
	REQUIRE(r.module.callees.empty());
}

TEST_CASE("inlining honors the size limit and leaves recursion alone", "[nir][passes][inline]") {
	passes::InlineConfig small;
	small.maxInsts = 2; // `twice` has three instructions
	auto tooLarge = run(passes::makeInlinePass(small), LEAF);
	REQUIRE_FALSE(tooLarge.changed);
	REQUIRE_FALSE(tooLarge.notes.empty());

	auto recursive = run(passes::makeInlinePass({}), R"(nir 1.0
callee #c0 = internal @sum : (i64) -> i64

func export @sum : (i64) -> i64 {
^b0(%0: i64):
  %1 = cmp.le.s %0, 0:i64
  condbr %1, ^b1, ^b2
^b1:
  ret 0:i64
^b2:
  %4 = sub %0, 1:i64
  %5 = call #c0(%4)
  %6 = add %5, %0
  ret %6
}
)");
	REQUIRE_FALSE(recursive.changed);
}

TEST_CASE("inlining a callee with several returns joins them in a block argument", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), R"(nir 1.0
callee #c0 = internal @abs : (i64) -> i64

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = add %1, 1:i64
  ret %2
}
func @abs : (i64) -> i64 {
^b0(%0: i64):
  %1 = cmp.lt.s %0, 0:i64
  condbr %1, ^b1, ^b2
^b1:
  %3 = sub 0:i64, %0
  ret %3
^b2:
  ret %0
}
)");
	REQUIRE(r.changed);
	REQUIRE(r.module.functions.size() == 1);
	REQUIRE(count(r.module, "f", Op::Call) == 0);
	// entry, the two arms and the continuation with the result as its argument
	REQUIRE(r.module.functions[0].blockCount == 4);
	REQUIRE(r.module.functionBlocks(0)[3].argCount == 1);
}

TEST_CASE("inlining keeps a callee that is exported or whose address is taken", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), R"(nir 1.0
callee #c0 = internal @twice : (i64) -> i64

func export @f : (i64) -> ptr {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = funcaddr #c0
  ret %2
}
func @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, %0
  ret %1
}
)");
	REQUIRE(r.changed);
	REQUIRE(r.module.functions.size() == 2);
	REQUIRE(count(r.module, "f", Op::Call) == 0);
	REQUIRE(count(r.module, "f", Op::FuncAddr) == 1);
}

namespace {
const char* PADS = R"(nir 1.0
pointer #p0 = callee symbol "rt_throw"
pointer #p1 = thunk symbol "rt_throw$thunk"
pointer #p2 = destructor symbol "rt_destroy"
callee #c0 = external #p0 : (i64) -> void
callee #c1 = external #p2 : (ptr) -> void attrs(noUnwind)
callee #c2 = internal @inner : (i64) -> void

func @inner : (i64) -> void {
  alloca 8 align 8
^b0(%0: i64):
  %1 = alloca 0
  store %1, 21:i64
  call #c0(%0) unwind ^b1 thunk #p1
  call #c1(%1)
  ret
^b1 pad:
  call #c1(%1)
  resume
}
func export @outer : (i64) -> void {
  alloca 8 align 8
^b0(%0: i64):
  %1 = alloca 0
  store %1, 7:i64
  call #c2(%0) unwind ^b1
  call #c1(%1)
  ret
^b1 pad:
  call #c1(%1)
  resume
}
)";
}

TEST_CASE("inlining a callee with a landing pad continues its unwinding in the caller's pad", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), PADS);
	REQUIRE(r.changed);
	REQUIRE(r.module.functions.size() == 1);
	// the caller's alloca and the callee's
	REQUIRE(r.module.functions[0].allocaCount == 2);
	// two pads: the callee's ends in a branch to the caller's, which resumes
	const auto blocks = r.module.functionBlocks(0);
	size_t pads = 0, resumes = 0;
	for (uint32_t b = 0; b < blocks.size(); ++b) {
		pads += (blocks[b].flags & nir::BLOCK_LANDING_PAD) ? 1 : 0;
	}
	for (const auto& inst : r.module.functionInsts(0)) {
		resumes += inst.op == static_cast<uint16_t>(Op::Resume) ? 1 : 0;
	}
	REQUIRE(pads == 2);
	REQUIRE(resumes == 1);
	INFO(nir::print(r.module));
}

TEST_CASE("inlining a throwing callee into a caller without a handler keeps the unwinding", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), R"(nir 1.0
pointer #p0 = callee symbol "rt_throw"
pointer #p1 = thunk symbol "rt_throw$thunk"
callee #c0 = external #p0 : (i64) -> void
callee #c1 = internal @thrower : (i64) -> void

func @thrower : (i64) -> void {
^b0(%0: i64):
  call #c0(%0) unwind caller thunk #p1
  ret
}
func export @outer : (i64) -> void {
^b0(%0: i64):
  call #c1(%0) unwind caller
  ret
}
)");
	REQUIRE(r.changed);
	REQUIRE(r.module.functions.size() == 1);
	REQUIRE(count(r.module, "outer", Op::Call) == 1);
}

TEST_CASE("inlining a chain of identities leaves the argument", "[nir][passes][inline]") {
	// each call is replaced by its argument, which is the call before it: a chain of replacements as long as the
	// function, which is followed once
	constexpr int calls = 1000;
	std::string text = "nir 1.0\ncallee #c0 = internal @id : (i64) -> i64\n\nfunc export @f : (i64) -> i64 {\n"
	                   "^b0(%0: i64):\n";
	for (int c = 1; c <= calls; ++c) {
		text += "  %" + std::to_string(c) + " = call #c0(%" + std::to_string(c - 1) + ")\n";
	}
	text += "  ret %" + std::to_string(calls) + "\n}\nfunc @id : (i64) -> i64 {\n^b0(%0: i64):\n  ret %0\n}\n";
	auto r = run(passes::makeInlinePass({}), text);
	REQUIRE(r.changes == calls);
	REQUIRE(r.module.functions.size() == 1);
	REQUIRE(ops(r.module, "f", 0) == std::vector<Op> {Op::BlockArg, Op::Ret});
	REQUIRE(r.module.functionInsts(0)[1].a == 0);
}

namespace {

/// An exporter whose module is a text, for the inlining across modules.
class FakeImports final : public passes::ImportView {
public:
	explicit FakeImports(std::shared_ptr<const Module> exporter, std::string name = "lib")
	    : module_(std::move(exporter)), name_(std::move(name)) {
	}
	Exporter exporter(const Module&, uint32_t) const override {
		return Exporter {module_, name_, std::nullopt};
	}

private:
	std::shared_ptr<const Module> module_;
	std::string name_;
};

const char* IMPORTER = R"(nir 1.0
import #i0 = "lib" :: "twice" : (i64) -> i64
callee #c0 = imported #i0 : (i64) -> i64

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = call #c0(%1)
  ret %2
}
)";

} // namespace

TEST_CASE("inlining copies the body of an imported callee, with what it calls, into the importer",
          "[nir][passes][inline]") {
	auto exporter = std::make_shared<Module>(parseOk(R"(nir 1.0 module "lib"
pointer #p0 = callee symbol "ext"
callee #c0 = internal @helper : (i64) -> i64
callee #c1 = external #p0 : (i64) -> i64 attrs(noUnwind)

func export @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = call #c1(%1)
  ret %2
}
func @helper : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, %0
  ret %1
}
)"));
	FakeImports imports(exporter);
	std::vector<passes::PassContext::InlinedImport> inlined;
	auto in = parseOk(IMPORTER);
	engine::Options options;
	passes::PassContext context {options};
	context.imports = &imports;
	context.inlinedImports = &inlined;
	auto pass = passes::makeInlinePass({});
	auto result = pass->run(in, context);
	REQUIRE(result.has_value());
	requireValid(*result);
	INFO(nir::print(*result));
	// the exporter's body is part of the importer now and no call goes through the import slot
	REQUIRE(count(*result, "f", Op::Call) == 2); // the external call of each copy
	REQUIRE(result->functions.size() == 1);
	REQUIRE(inlined.size() == 1);
	REQUIRE(inlined[0].module == "lib");
	REQUIRE(inlined[0].function == "twice");
}

TEST_CASE("inlining the bodies of many imports of one exporter", "[nir][passes][inline]") {
	// every import is looked up in the exporter by name
	constexpr int count = 300;
	std::string lib = "nir 1.0 module \"lib\"\n", text = "nir 1.0\n";
	for (int i = 0; i < count; ++i) {
		const auto n = std::to_string(i);
		lib += "\nfunc export @e" + n + " : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = add %0, " + n + ":i64\n  ret %1\n}\n";
		text += "import #i" + n + " = \"lib\" :: \"e" + n + "\" : (i64) -> i64\n";
	}
	for (int i = 0; i < count; ++i) {
		const auto n = std::to_string(i);
		text += "callee #c" + n + " = imported #i" + n + " : (i64) -> i64\n";
	}
	text += "\nfunc export @f : (i64) -> i64 {\n^b0(%0: i64):\n";
	for (int i = 0; i < count; ++i) {
		text += "  %" + std::to_string(i + 1) + " = call #c" + std::to_string(i) + "(%" + std::to_string(i) + ")\n";
	}
	text += "  ret %" + std::to_string(count) + "\n}\n";
	FakeImports imports(std::make_shared<Module>(parseOk(lib)));
	std::vector<passes::PassContext::InlinedImport> inlined;
	auto in = parseOk(text);
	engine::Options options;
	passes::PassContext context {options};
	context.imports = &imports;
	context.inlinedImports = &inlined;
	auto result = passes::makeInlinePass({})->run(in, context);
	REQUIRE(result.has_value());
	requireValid(*result);
	REQUIRE(inlined.size() == count);
	REQUIRE(count == static_cast<int>(::count(*result, "f", Op::Add)));
	REQUIRE(::count(*result, "f", Op::Call) == 0);
	REQUIRE(result->functions.size() == 1); // the copies are gone again
}

TEST_CASE("a function that uses bind.addr is not inlined across modules", "[nir][passes][inline]") {
	auto exporter = std::make_shared<Module>(parseOk(R"(nir 1.0 module "lib"
binding #b0 = "counter" : i64 size 8 align 8

func export @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = bind.addr #b0
  %2 = load %1 : i64
  %3 = add %2, %0
  ret %3
}
)"));
	FakeImports imports(exporter);
	auto r = run(passes::makeInlinePass({}), IMPORTER, &imports);
	REQUIRE_FALSE(r.changed);
	bool explained = false;
	for (const auto& n : r.notes) {
		explained = explained || n.find("bind.addr") != std::string::npos;
	}
	REQUIRE(explained);
}

TEST_CASE("the pass manager runs a group until nothing changes and reports every pass", "[nir][passes][manager]") {
	passes::PassManager manager;
	std::vector<std::unique_ptr<passes::Pass>> group;
	group.push_back(passes::makeInlinePass({}));
	group.push_back(passes::makeLicmPass());
	manager.addGroup(std::move(group), 4);
	auto in = parseOk(LEAF);
	engine::Options options;
	passes::PassContext context {options};
	passes::PipelineReport report;
	auto out = manager.run(in, context, report);
	REQUIRE(out.has_value());
	// round 1 changes the module, round 2 changes nothing
	REQUIRE(report.iterations == 2);
	REQUIRE(report.passes.size() == 2);
	REQUIRE(report.passes[0].name == "inline");
	REQUIRE(report.passes[0].runs == 2);
	REQUIRE(report.passes[0].changes == 2);
	REQUIRE(report.passes[1].name == "licm");
	REQUIRE(report.passes[1].runs == 2);
	REQUIRE(report.passes[1].changes == 0);
}

TEST_CASE("the optional passes of the options", "[nir][passes][options]") {
	engine::Options none;
	REQUIRE_FALSE(passes::optionalPassesOf(none).any());
	engine::Options options;
	options.setOption("ir.inline", true);
	options.setOption("ir.inline.maxInsts", 12);
	options.setOption("ir.enableLICM", true);
	auto which = passes::optionalPassesOf(options);
	REQUIRE(which.inlining);
	REQUIRE(which.licm);
	REQUIRE_FALSE(which.strengthReduction);
	REQUIRE(which.inlineConfig.maxInsts == 12);
	passes::PassManager manager;
	passes::addOptionalPasses(manager, which);
	auto m = parseOk("nir 1.0\n\nfunc export @f : (i64) -> i64 {\n^b0(%0: i64):\n  ret %0\n}\n");
	passes::PassContext context {options};
	passes::PipelineReport report;
	(void) manager.run(m, context, report);
	REQUIRE(report.passes.size() == 2);
	REQUIRE(report.passes[0].name == "inline");
	REQUIRE(report.passes[1].name == "licm");
}
