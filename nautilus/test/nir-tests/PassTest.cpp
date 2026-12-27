// The optional passes (docs/plans/nautilus-0.4/03-conversion-and-passes.md §5, plan M3.8): LICM, strength reduction and
// inlining as copy passes, and the pass manager that runs them.
#include "../common/NirEval.hpp"
#include "TestModules.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <array>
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

TEST_CASE("the inlined body of an imported callee refers to what the exporter referred to", "[nir][passes][inline]") {
	FakeImports imports(std::make_shared<Module>(parseOk(nir::test::exporterWithReferences)));
	auto r = run(passes::makeInlinePass({}), nir::test::importerWithReferences, &imports);
	REQUIRE(r.changed);
	CHECK(nir::test::references(r.module) == "data 1\n"
	                                         "ptr own\n"
	                                         "call intrinsic core.memcpy@1 thunk none\n"
	                                         "call may_throw thunk may_throw$thunk\n"
	                                         "funcaddr @lib::helper\n"
	                                         "call.indirect thunk indirect$thunk\n"
	                                         "data 42\n"
	                                         "ptr table\n"
	                                         "call intrinsic core.memmove@1 thunk none\n");
}

TEST_CASE("the first name of an exporter is translated like the others", "[nir][passes][inline]") {
	// the exporter has no name of its own, so its name 0 is the one of the pointer
	FakeImports imports(std::make_shared<Module>(parseOk(R"(nir 1.0
pointer #p0 = address symbol "table"
func export @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = ptr.const #p0
  %2 = load %1 : i64
  ret %2
}
)")));
	const auto r = run(passes::makeInlinePass({}), IMPORTER, &imports);
	REQUIRE(r.changed);
	CHECK(nir::test::references(r.module) == "ptr table\nptr table\n");
}

TEST_CASE("inlining a body with an address of this process makes the importer process-local", "[nir][passes][inline]") {
	const auto inlined = [](const std::string& exporter) {
		FakeImports imports(std::make_shared<Module>(parseOk("nir 1.0 module \"lib\"\n" + exporter)));
		auto r = run(passes::makeInlinePass({}), IMPORTER, &imports); // (verifies the result)
		REQUIRE(r.changed);
		return r.module.module.processToken;
	};
	const std::string twice = "func export @twice : (i64) -> i64 {\n^b0(%0: i64):\n";
	CHECK(inlined("pointer #p0 = callee local 0x1000\ncallee #c0 = external #p0 : (i64) -> i64 attrs(noUnwind)\n" +
	              twice + "  %1 = call #c0(%0)\n  ret %1\n}\n") == nir::currentProcessToken());
	CHECK(inlined(twice + "  %1 = add %0, 4096:i64[raw]\n  ret %1\n}\n") == nir::currentProcessToken());
	// an address that only another function of the exporter uses stays behind
	CHECK(inlined("pointer #p0 = address local 0x1000 raw\n" + twice +
	              "  %1 = add %0, 4096:i64\n  ret %1\n}\n"
	              "func export @other : () -> ptr {\n^b0:\n  %0 = ptr.const #p0\n  ret %0\n}\n") == 0);
}

TEST_CASE("the copy of an imported function takes a name that is free", "[nir][passes][inline]") {
	// `twice` is recursive, so it is copied and stays a function
	FakeImports imports(std::make_shared<Module>(parseOk(R"(nir 1.0 module "lib"
callee #c0 = internal @twice : (i64) -> i64
func export @twice : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  ret %1
}
)")));
	auto r = run(passes::makeInlinePass({}), R"(nir 1.0
import #i0 = "lib" :: "twice" : (i64) -> i64
callee #c0 = imported #i0 : (i64) -> i64
func export @"lib::twice" : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  ret %1
}
)",
	             &imports);
	REQUIRE(r.module.functions.size() == 2);
	CHECK(r.module.name(r.module.functions[1].nameId) == "lib::twice#1");
}

TEST_CASE("inlining says why an import stays a call", "[nir][passes][inline]") {
	const std::string body = "^b0(%0: i64):\n  ret %0\n}\n";
	const std::string sig = " : (i64) -> i64 {\n";
	const std::string calls = "^b0(%0: i64):\n  %1 = call #c0(%0)\n  ret %1\n}\n";
	// a chain of 17 functions
	std::string chainCallees, chainFunctions = "func export @twice" + sig + calls;
	for (int i = 1; i <= 16; ++i) {
		const auto callee = "#c" + std::to_string(i - 1);
		const auto name = "@h" + std::to_string(i);
		chainCallees += "callee " + callee + " = internal " + name + " : (i64) -> i64\n";
		chainFunctions +=
		    "func " + name + sig +
		    (i == 16 ? body : "^b0(%0: i64):\n  %1 = call #c" + std::to_string(i) + "(%0)\n  ret %1\n}\n");
	}
	// a small function in front of a long one
	std::string longBody = "^b0(%0: i64):\n";
	for (int i = 1; i <= 40; ++i) {
		longBody += "  %" + std::to_string(i) + " = add %" + std::to_string(i - 1) + ", %0\n";
	}
	longBody += "  ret %40\n}\n";
	struct Kept {
		std::string exporter;
		std::string why;
	};
	const std::vector<Kept> cases = {
	    {"func @twice" + sig + body, "the exporter has no such export"},
	    {chainCallees + chainFunctions, "the callee reaches too many functions of its module"},
	    {"func export @twice" + sig + "  attr \"test.target\" = \"x\"\n" + body,
	     "a function of its closure has function attributes"},
	    {"import #i0 = \"other\" :: \"g\" : (i64) -> i64\ncallee #c0 = imported #i0 : (i64) -> i64\nfunc export "
	     "@twice" +
	         sig + calls,
	     "its body calls an import of its own module"},
	    {"func export @twice" + sig + longBody, "too large (42 instructions, ir.inline.maxInsts 8)"},
	    {"callee #c0 = internal @h : (i64) -> i64\nfunc export @twice" + sig + calls + "func @h" + sig + longBody,
	     "the callee and the functions it reaches are too large"},
	};
	passes::InlineConfig config;
	config.maxInsts = 8;
	for (const auto& [exporter, why] : cases) {
		CAPTURE(exporter);
		FakeImports imports(std::make_shared<Module>(parseOk("nir 1.0 module \"lib\"\n" + exporter)));
		// (with the default limit, the chain is not too large)
		auto r =
		    run(passes::makeInlinePass(why.find("too many") != std::string::npos ? passes::InlineConfig {} : config),
		        IMPORTER, &imports);
		CHECK_FALSE(r.changed);
		CHECK(r.notes == std::vector<std::string> {"not inlined: import lib.twice: " + why});
	}
	FakeImports noNir(nullptr);
	CHECK(run(passes::makeInlinePass({}), IMPORTER, &noNir).notes ==
	      std::vector<std::string> {"not inlined: import lib.twice: the exporting module keeps no NIR"});
}

TEST_CASE("inlining keeps a callee with attributes, and a caller within its limit", "[nir][passes][inline]") {
	const auto text = [](const std::string& attribute) {
		return "nir 1.0\ncallee #c0 = internal @h : (i64) -> i64\n"
		       "func export @f : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = call #c0(%0)\n  %2 = call #c0(%1)\n  ret %2\n}\n"
		       "func @h : (i64) -> i64 {\n" +
		       attribute + "^b0(%0: i64):\n  %1 = add %0, 1:i64\n  ret %1\n}\n";
	};
	const auto noted = [](const Outcome& r, const std::string& why) {
		return std::any_of(r.notes.begin(), r.notes.end(),
		                   [&](const std::string& note) { return note.find(why) != std::string::npos; });
	};
	auto attributed = run(passes::makeInlinePass({}), text("  attr \"test.target\" = \"x\"\n"));
	CHECK_FALSE(attributed.changed);
	CHECK(noted(attributed, "the callee has function attributes"));

	passes::InlineConfig config;
	config.maxCallerInsts = 8;
	auto limited = run(passes::makeInlinePass(config), text(""));
	CHECK(noted(limited, "the caller would grow beyond 8 instructions"));
	CHECK(count(limited.module, "f", Op::Call) == 1);
}

TEST_CASE("a callee whose entry block is a loop header is inlined behind a jump", "[nir][passes][inline]") {
	auto r = run(passes::makeInlinePass({}), R"(nir 1.0
callee #c0 = internal @halve : (i64) -> i64
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 1:i64
  %2 = call #c0(%1)
  ret %2
}
func @halve : (i64) -> i64 {
^b0(%0: i64):
  %1 = cmp.gt.s %0, 10:i64
  condbr %1, ^b1, ^b2
^b1:
  %3 = shr.s %0, 1:i64
  br ^b0(%3)
^b2:
  ret %0
}
)");
	REQUIRE(r.changed);
	CHECK(count(r.module, "f", Op::Call) == 0);
	nir::test::Evaluator eval(r.module);
	for (uint64_t x : {0ull, 9ull, 10ull, 99ull}) {
		uint64_t expected = x + 1;
		while (expected > 10) {
			expected /= 2;
		}
		CHECK(eval.call("f", std::array {x}) == expected);
	}
}

TEST_CASE("the passes keep the debug data of the instructions they move", "[nir][passes][debug]") {
	auto in = parseOk(INVARIANT);
	in.debugNames = in.names;
	in.debugNameBytes = in.nameBytes;
	const auto line = [](uint32_t inst) {
		return 100 + inst;
	};
	for (uint32_t i = 0; i < in.insts.size(); ++i) {
		in.debugLocations.push_back({0, line(i), 1});
		in.debugInstLocations.push_back(i);
	}
	const auto multiplication = [](const Module& m) {
		for (uint32_t i = 0; i < m.insts.size(); ++i) {
			if (m.insts[i].op == static_cast<uint16_t>(Op::Mul)) {
				return i;
			}
		}
		return nir::NONE;
	};
	const auto before = multiplication(in);
	engine::Options options;
	passes::PassContext context {options};
	const auto out = passes::makeLicmPass()->run(in, context);
	REQUIRE(out.has_value());
	const auto after = multiplication(*out);
	REQUIRE(after < before); // it moved in front of the loop
	REQUIRE(out->debugInstLocations.size() == out->insts.size());
	const auto location = out->debugInstLocations[after];
	REQUIRE(location < out->debugLocations.size());
	CHECK(out->debugLocations[location].line == line(before));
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
