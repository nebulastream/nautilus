// The conversion from pre-SSA to SSA NIR (docs/plans/nautilus-0.4/03-conversion-and-passes.md §3).
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <fstream>
#include <sstream>

using namespace nautilus::nir;
using nautilus::conversion::ConversionStatistics;
using nautilus::conversion::convert;

namespace {

Module parseOk(const std::string& text) {
	auto r = parse(text);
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

/// Converts and requires the result to verify; returns its text.
std::string converted(const std::string& text, ConversionStatistics* stats = nullptr) {
	auto pre = parseOk(text);
	auto ssa = convert(pre, {}, stats);
	auto diagnostics = verify(ssa);
	std::string all;
	for (auto& d : diagnostics) {
		all += d.str() + "\n";
	}
	INFO(all + print(ssa));
	REQUIRE(diagnostics.empty());
	return print(ssa);
}

} // namespace

TEST_CASE("a straight-line function converts without block parameters", "[nir][conversion]") {
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 1:i64
  %2 = add %0, %1
  [3] ret %2
}
)");
	CHECK(text.find("func export @f : (i64) -> i64") != std::string::npos);
	CHECK(text.find("add %0, 1:i64") != std::string::npos);
	CHECK(text.find("ret") != std::string::npos);
}

TEST_CASE("a variable assigned in both arms becomes a block parameter of the merge", "[nir][conversion]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = cmp.gt.s %0, 0:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  [4] assign %1, %0
  [5] br ^b3
^b2:
  %6 = var 5:i64
  [7] assign %1, %6
  [8] br ^b3
^b3:
  [9] ret %1
}
)",
	                      &stats);
	CHECK(stats.phis == 1);
	CHECK(stats.functions == 1);
	CHECK(text.find("^b3(") != std::string::npos);
}

TEST_CASE("a loop-carried variable gets a header parameter and the layout keeps the loop contiguous",
          "[nir][conversion]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @sum : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = var 0:i64
  [3] br ^b1
^b1:
  %4 = cmp.lt.s %2, %0
  [5] condbr %4, ^b2, ^b3
^b2:
  %6 = add %1, %2
  [7] assign %1, %6
  %8 = add %2, 1:i64
  [9] assign %2, %8
  [10] br ^b1
^b3:
  [11] ret %1
}
)",
	                      &stats);
	CHECK(stats.loops == 1);
	CHECK(stats.phis == 2);
	CHECK(stats.irreducibleRegions == 0);
}

TEST_CASE("a copy is a copy: assigning the source later does not change it", "[nir][conversion]") {
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var %0
  %2 = var %1
  %3 = add %1, 1:i64
  [4] assign %1, %3
  %5 = add %2, %1
  [6] ret %5
}
)");
	// %2 keeps the parameter, %1 became %0 + 1
	CHECK(text.find("add %0, 1:i64") != std::string::npos);
	CHECK(text.find("add %0, %1") != std::string::npos);
}

TEST_CASE("a trivial header parameter is folded away", "[nir][conversion]") {
	ConversionStatistics stats;
	converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var %0
  [2] br ^b1
^b1:
  %3 = cmp.lt.s %1, 10:i64
  [4] condbr %3, ^b2, ^b3
^b2:
  [5] assign %1, %0
  [6] br ^b1
^b3:
  [7] ret %1
}
)",
	          &stats);
	CHECK(stats.phis == 0);
	CHECK(stats.removedPhis >= 1);
}

TEST_CASE("cleanup lists become landing pads that equal lists share", "[nir][conversion]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0
pointer #p0 = destructor symbol "~T"
pointer #p1 = callee symbol "g"
pointer #p2 = thunk symbol "g$thunk"
callee #c0 = external #p0 : (ptr) -> void attrs(noUnwind)
callee #c1 = external #p1 : (ptr) -> void

func export pressa @f : (ptr) -> void {
^b0(%0: ptr):
  [1] call #c1(%0) cleanup [(#c0, %0)] thunk #p2
  [2] call #c1(%0) cleanup [(#c0, %0)] thunk #p2
  [3] call #c1(%0) cleanup [] thunk #p2
  [4] ret
}
)",
	                      &stats);
	CHECK(stats.landingPads == 1);
	CHECK(text.find("resume") != std::string::npos);
}

TEST_CASE("an irreducible region keeps its blocks in reverse postorder", "[nir][conversion]") {
	ConversionStatistics stats;
	converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = cmp.gt.s %0, 0:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  %4 = add %1, 1:i64
  [5] assign %1, %4
  %6 = cmp.lt.s %1, 100:i64
  [7] condbr %6, ^b2, ^b3
^b2:
  %8 = add %1, 2:i64
  [9] assign %1, %8
  %10 = cmp.lt.s %1, 100:i64
  [11] condbr %10, ^b1, ^b3
^b3:
  [12] ret %1
}
)",
	          &stats);
	CHECK(stats.irreducibleRegions >= 1);
}

TEST_CASE("a loop entered around an empty block in front of its header has one entry", "[nir][conversion]") {
	// as the tracer records `if (n > 5) r = 1; while (r < n) r = r + 2;`: the back edge and one arm go through ^b3
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = cmp.gt.s %0, 5:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  [4] assign %1, 1:i64
  [5] br ^b3
^b2:
  [6] assign %1, 0:i64
  [7] br ^b4
^b3:
  [8] br ^b4
^b4:
  %9 = cmp.lt.s %1, %0
  [10] condbr %9, ^b5, ^b6
^b5:
  %11 = add %1, 2:i64
  [12] assign %1, %11
  [13] br ^b3
^b6:
  [14] ret %1
}
)",
	                      &stats);
	INFO(text);
	CHECK(stats.irreducibleRegions == 0);
	CHECK(stats.loops == 1);
	CHECK(stats.mergedLoopHeaders == 1);
	CHECK(stats.phis == 1);
}

TEST_CASE("the back edges of a loop share the empty block in front of its header", "[nir][conversion]") {
	// `while (r < n) { if (r > 7) { r = r + 1; continue; } r = r + 2; }`: ^b1 is a loop around the loop of ^b2
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] br ^b1
^b1:
  [3] br ^b2
^b2:
  %4 = cmp.lt.s %1, %0
  [5] condbr %4, ^b3, ^b6
^b3:
  %6 = cmp.gt.s %1, 7:i64
  [7] condbr %6, ^b4, ^b5
^b4:
  %8 = add %1, 1:i64
  [9] assign %1, %8
  [10] br ^b1
^b5:
  %11 = add %1, 2:i64
  [12] assign %1, %11
  [13] br ^b2
^b6:
  [14] ret %1
}
)",
	                      &stats);
	INFO(text);
	CHECK(stats.loops == 1);
	CHECK(stats.mergedLoopHeaders == 1);
	// the header's and the one of the shared block
	CHECK(stats.phis == 2);
}

TEST_CASE("an empty block in front of another in front of a loop leaves the loop one header", "[nir][conversion]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var %0
  %2 = cmp.gt.s %0, 100:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  [4] br ^b3
^b2:
  %5 = add %0, 1:i64
  [6] assign %1, %5
  [7] br ^b3
^b3:
  %8 = cmp.gt.s %1, 0:i64
  [9] condbr %8, ^b4, ^b5
^b4:
  %10 = sub %1, 3:i64
  [11] assign %1, %10
  [12] br ^b6
^b5:
  [13] ret %1
^b6:
  %14 = cmp.eq %1, 50:i64
  [15] condbr %14, ^b7, ^b8
^b7:
  [16] br ^b8
^b8:
  [17] br ^b3
}
)",
	                      &stats);
	CHECK(stats.loops == 1);
	CHECK(stats.irreducibleRegions == 0);
}

TEST_CASE("an endless loop of empty blocks converts", "[nir][conversion]") {
	// `for (;;) {}` entered in two places
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (bool zext) -> void {
^b0(%0: bool):
  [1] condbr %0, ^b1, ^b3
^b1:
  [2] br ^b2
^b2:
  [3] br ^b1
^b3:
  [4] condbr %0, ^b2, ^b4
^b4:
  [5] ret
}
)",
	                      &stats);
	INFO(text);
	CHECK(text.find("ret") != std::string::npos);
	CHECK(std::count(text.begin(), text.end(), '^') >= 5);
}

TEST_CASE("an empty block in front of a loop that only the entries take stays", "[nir][conversion]") {
	ConversionStatistics stats;
	converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = cmp.gt.s %0, 5:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  [4] assign %1, 1:i64
  [5] br ^b3
^b2:
  [6] assign %1, 0:i64
  [7] br ^b3
^b3:
  [8] br ^b4
^b4:
  %9 = cmp.lt.s %1, %0
  [10] condbr %9, ^b5, ^b6
^b5:
  %11 = add %1, 2:i64
  [12] assign %1, %11
  [13] br ^b4
^b6:
  [14] ret %1
}
)",
	          &stats);
	CHECK(stats.loops == 1);
	CHECK(stats.mergedLoopHeaders == 0);
}

TEST_CASE("a long chain of blocks converts without deep recursion", "[nir][conversion]") {
	// 40000 single-predecessor blocks, the variable defined in the first: reading it in the last walks the chain
	std::string text =
	    "nir 1.0\n\nfunc export pressa @chain : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = var %0\n  [2] br ^b1\n";
	const int blocks = 40000;
	int id = 3;
	for (int b = 1; b <= blocks; ++b) {
		text += "^b" + std::to_string(b) + ":\n";
		if (b < blocks) {
			text += "  [" + std::to_string(id) + "] br ^b" + std::to_string(b + 1) + "\n";
		} else {
			text += "  [" + std::to_string(id) + "] ret %1\n";
		}
		++id;
	}
	text += "}\n";
	converted(text);
}

// ---- optimization during emission (03 §3 steps 2 and 4, §3.3) -------------------------------------------------------

TEST_CASE("constants fold and identities simplify on emission", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = add 2:i64, 3:i64
  %2 = add %0, 0:i64
  %3 = mul %2, 1:i64
  %4 = band %3, -1:i64
  %5 = add %4, %1
  [6] ret %5
}
)",
	                      &stats);
	CHECK(stats.folded == 4);
	// only the addition of the parameter and 5 is left
	CHECK(text.find("add %0, 5:i64") != std::string::npos);
	CHECK(text.find("mul") == std::string::npos);
	CHECK(stats.instructions == 2);
}

TEST_CASE("a division by a safe constant needs no check and no landing pad", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0
pointer #p0 = destructor symbol "~T"
callee #c0 = external #p0 : (ptr) -> void attrs(noUnwind)

func export pressa @f : (i64, ptr) -> i64 {
^b0(%0: i64, %1: ptr):
  %2 = div.s.checked %0, 4:i64 cleanup [(#c0, %1)]
  %3 = div.s.checked %0, -1:i64 cleanup [(#c0, %1)]
  %4 = add %2, %3
  [5] ret %4
}
)",
	                      &stats);
	CHECK(stats.uncheckedDivisions == 1);
	// the division by -1 can still throw (the minimum divided by -1), so its pad stays
	CHECK(stats.landingPads == 1);
	CHECK(text.find("div.s %0, 4:i64") != std::string::npos);
}

TEST_CASE("a division by zero is never folded", "[nir][conversion][fold]") {
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = div.s.checked 7:i64, 0:i64 cleanup []
  [2] ret %1
}
)");
	CHECK(text.find("div.s.checked") != std::string::npos);
}

// ---- the edge cases of D10 (06 §4, M6.1): one test per rule ------------------------------------------------------

TEST_CASE("a division by 1 is the dividend and a remainder by 1 is 0", "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64, i32) -> i64 {
^b0(%0: i64, %1: i32):
  %2 = div.s.checked %0, 1:i64 cleanup []
  %3 = rem.u.checked %1, 1:i32 cleanup []
  %4 = cast.zext %3 : i64
  %5 = add %2, %4
  [6] ret %5
}
)",
	                      &stats);
	CHECK(text.find("div") == std::string::npos);
	CHECK(text.find("rem") == std::string::npos);
	CHECK(stats.instructions <= 1);
}

TEST_CASE("a division by zero throws whatever the dividend is, and no longer keeps the dividend",
          "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = mul %0, %1
  %3 = div.u.checked %2, 0:i64 cleanup []
  [4] ret %3
}
)",
	                      &stats);
	CHECK(stats.throwingDivisions == 1);
	CHECK(text.find("div.u.checked 0:i64, 0:i64") != std::string::npos);
	CHECK(text.find("mul") == std::string::npos); // the dividend was only there to be divided
}

TEST_CASE("the minimum divided by -1 is a division by zero in the same form", "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : () -> i32 {
^b0:
  %0 = rem.s.checked -2147483648:i32, -1:i32 cleanup []
  [1] ret %0
}
)",
	                      &stats);
	CHECK(stats.throwingDivisions == 1);
	CHECK(text.find("rem.s.checked 0:i32, 0:i32") != std::string::npos);
}

TEST_CASE("a division that throws keeps its operands where the module may hold device code",
          "[nir][conversion][fold][d10]") {
	// a kernel cannot throw: the GPU partition gives these divisions the values of D19, which depend on the operands
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0
callee #c0 = internal @kernel : (i32) -> i32

func export pressa @f : (ptr) -> void {
^b0(%0: ptr):
  %1 = funcaddr #c0
  [2] store %1, %0
  [3] ret
}

func pressa @kernel : (i32) -> i32 {
^b0(%0: i32):
  %1 = rem.s.checked %0, 0:i32 cleanup []
  %2 = div.s.checked -2147483648:i32, -1:i32 cleanup []
  %3 = add %1, %2
  [4] ret %3
}
)",
	                      &stats);
	CHECK(stats.throwingDivisions == 0);
	CHECK(text.find("rem.s.checked %0, 0:i32") != std::string::npos);
	CHECK(text.find("div.s.checked -2147483648:i32, -1:i32") != std::string::npos);
}

TEST_CASE("a divisor that a range proof keeps from 0 needs no check", "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64, i8 zext) -> i64 {
^b0(%0: i64, %1: i8):
  %2 = cast.zext %1 : i64
  %3 = bor %2, 1:i64
  %4 = div.s.checked %0, %3 cleanup []
  %5 = add %2, 100:i64
  %6 = rem.u.checked %0, %5 cleanup []
  %7 = add %4, %6
  [8] ret %7
}
)",
	                      &stats);
	// `x | 1` is at least 1 and at most 255, and `x + 100` is at least 100
	CHECK(stats.provenDivisions == 2);
	CHECK(stats.uncheckedDivisions == 2);
	CHECK(text.find("checked") == std::string::npos);
}

TEST_CASE("a signed division by a divisor that may be -1 is safe when the dividend cannot be the minimum",
          "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i32, i32) -> i32 {
^b0(%0: i32, %1: i32):
  %2 = shr.u %0, 1:i32
  %3 = bor %1, 1:i32
  %4 = div.s.checked %2, %3 cleanup []
  [5] ret %4
}
)",
	                      &stats);
	// the divisor is odd, so not 0, and may be -1; the dividend is below 2^31, so it is not the minimum
	CHECK(stats.provenDivisions == 1);
	CHECK(text.find("checked") == std::string::npos);

	// the same divisor and a dividend that can be the minimum: the division by -1 throws, so the check stays
	ConversionStatistics unbounded;
	auto kept = converted(R"(nir 1.0

func export pressa @f : (i32, i32) -> i32 {
^b0(%0: i32, %1: i32):
  %2 = bor %1, 1:i32
  %3 = div.s.checked %0, %2 cleanup []
  [4] ret %3
}
)",
	                      &unbounded);
	CHECK(unbounded.provenDivisions == 0);
	CHECK(kept.find("div.s.checked") != std::string::npos);

	ConversionStatistics second;
	auto text2 = converted(R"(nir 1.0

func export pressa @f : (i32, i8 sext) -> i32 {
^b0(%0: i32, %1: i8):
  %2 = shr.u %0, 1:i32
  %3 = cast.zext %1 : i32
  %4 = add %3, 1:i32
  %5 = rem.s.checked %2, %4 cleanup []
  [6] ret %5
}
)",
	                       &second);
	// the divisor is in 1..256 (it cannot be -1), and the dividend is below 2^31 anyway
	CHECK(second.provenDivisions == 1);
	CHECK(text2.find("checked") == std::string::npos);
}

TEST_CASE("a divisor the analysis cannot bound keeps its check", "[nir][conversion][fold][d10]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = div.s.checked %0, %1 cleanup []
  %3 = add %1, 1:i64
  %4 = div.u.checked %0, %3 cleanup []
  %5 = add %2, %4
  [6] ret %5
}
)",
	                      &stats);
	// `x + 1` wraps to 0 for x = -1
	CHECK(stats.provenDivisions == 0);
	CHECK(stats.uncheckedDivisions == 0);
}

TEST_CASE("the range of a divisor follows the operations that computed it", "[nir][conversion][fold][d10]") {
	struct Divisor {
		const char* why;
		const char* definition; ///< from %0 and %1, any i32; %3 is in 1..16; the last instruction is the divisor
		bool mayBeZero;
	};
	const auto& [why, definition, mayBeZero] = GENERATE(values<Divisor>({
	    {"1..256", "  %4 = mul %3, %3\n", false},
	    {"16 * 2^28 wraps to 0", "  %4 = mul %3, 268435456:i32\n", true},
	    {"4..64", "  %4 = shl %3, 2:i32\n", false},
	    {"16 << 28 wraps to 0", "  %4 = shl %3, 28:i32\n", true},
	    {"2 << 31 is 0", "  %4 = shl %3, %0\n", true},
	    {"1 >> 1 is 0", "  %4 = shr.u %3, 1:i32\n", true},
	    {"1..17", "  %4 = div.u.checked %3, 3:i32 cleanup []\n  %5 = add %4, 1:i32\n", false},
	    {"-10 / 10 is -1", "  %4 = div.s.checked %1, 10:i32 cleanup []\n  %5 = add %4, 1:i32\n", true},
	    {"1..10", "  %4 = rem.u.checked %1, 10:i32 cleanup []\n  %5 = add %4, 1:i32\n", false},
	    {"1..16, by a divisor that is no constant", "  %4 = rem.u.checked %1, %3 cleanup []\n  %5 = add %4, 1:i32\n",
	     false},
	    {"-1 % 10 is -1", "  %4 = rem.s.checked %1, 10:i32 cleanup []\n  %5 = add %4, 1:i32\n", true},
	    {"0xffffffff % 0 throws, and % 0xffffffff is up to 2^32 - 2",
	     "  %4 = rem.u.checked %0, %1 cleanup []\n  %5 = add %4, 1:i32\n", false},
	    {"1..16 fits an i8, and is not negative in it", "  %4 = cast.trunc %3 : i8\n  %5 = cast.sext %4 : i32\n",
	     false},
	    {"256 is 0 as an i8", "  %4 = bor %1, 256:i32\n  %5 = cast.trunc %4 : i8\n  %6 = cast.zext %5 : i32\n", true},
	    {"0.0 is 0", "  %4 = cast.uitofp %2 : f32\n  %5 = cast.fptoui %4 : i32\n", true},
	    {"a sum may be 0", "  %4 = add %3, %1\n", true},
	    {"5 or 1..16", "  %4 = cmp.eq %1, 0:i32\n  %5 = select %4, %3, 5:i32\n", false},
	    {"0 or 1..16", "  %4 = cmp.eq %1, 0:i32\n  %5 = select %4, %3, 0:i32\n", true},
	}));
	CAPTURE(why);
	const std::string lines = definition;
	const auto last = lines[lines.rfind("  %") + 3] - '0';
	const auto text =
	    converted("nir 1.0\n\n"
	              "func export pressa @f : (i32, i32) -> i32 {\n"
	              "^b0(%0: i32, %1: i32):\n"
	              "  %2 = band %1, 15:i32\n"
	              "  %3 = add %2, 1:i32\n" +
	              lines + "  %" + std::to_string(last + 1) + " = div.u.checked %0, %" + std::to_string(last) +
	              " cleanup []\n  [" + std::to_string(last + 2) + "] ret %" + std::to_string(last + 1) + "\n}\n");
	INFO(text);
	const auto division = text.rfind(" = div.u");
	REQUIRE(division != std::string::npos);
	CHECK((text.compare(division, 16, " = div.u.checked") == 0) == mayBeZero);
}

TEST_CASE("a load from constant data is folded inside the object and at the alignment of the type",
          "[nir][conversion][fold]") {
	const auto load = [](int64_t offset, const std::string& type, const std::string& result = "") {
		return converted("nir 1.0\n"
		                 "data #d0 align 4 = x\"0102030405060708\"\n\n"
		                 "func export pressa @f : () -> " +
		                 (result.empty() ? type : result) +
		                 " {\n"
		                 "^b0:\n"
		                 "  %0 = data.addr #d0\n"
		                 "  %1 = add %0, " +
		                 std::to_string(offset) + ":i64\n  %2 = load %1 : " + type + "\n  [3] ret %2\n}\n");
	};
	CHECK(load(4, "i32").find("ret 134678021:i32") != std::string::npos); // 0x08070605
	CHECK(load(7, "i8", "i8 sext").find("ret 8:i8") != std::string::npos);
	// past the end, before the start, across the end, not aligned, and more aligned than the object: left as it is
	CHECK(load(8, "i32").find("load") != std::string::npos);
	CHECK(load(-4, "i32").find("load") != std::string::npos);
	CHECK(load(4, "i64").find("load") != std::string::npos);
	CHECK(load(2, "i32").find("load") != std::string::npos);
	CHECK(load(0, "i64").find("load") != std::string::npos);
}

TEST_CASE("a function that the verifier would reject is an error, not a crash", "[nir][conversion]") {
	struct Malformed {
		const char* text;
		const char* error;
	};
	// (exported, as the analysis of internal functions trusts that pre-SSA functions are well-formed)
	const auto& [text, error] = GENERATE(values<Malformed>({
	    {"func export @f : () -> void {\n^b0:\n  ret\n}", "it is not a pre-SSA function"},
	    {"func @f : () -> void {\n^b0:\n  ret\n}", "it is not a pre-SSA function"},
	    {"func export pressa @f : () -> void {\n^b0:\n  [0] br ^b1\n^b1:\n}", "an empty block"},
	    {"func export pressa @f : () -> void {\n^b0:\n  %0 = add 1:i64, 2:i64\n}",
	     "a block does not end in a terminator"},
	    {"func export pressa @f : (bool) -> void {\n^b0(%0: bool):\n  [1] condbr %0, ^b0, ^b1\n^b1:\n  [2] ret\n}",
	     "the entry block has a predecessor"},
	    {"func export pressa @f : () -> i64 {\n^b0:\n  [0] ret %1\n^b1:\n  %1 = add 1:i64, 2:i64\n  [2] ret %1\n}",
	     "%1 is used before it is defined"},
	    {"func export pressa @f : () -> i64 {\n^b0:\n  [0] ret %1\n^b1:\n  %1 = var 2:i64\n  [2] assign %1, 3:i64\n"
	     "  [3] ret %1\n}",
	     "%1 is read before it is defined"},
	}));
	CAPTURE(text);
	ParseOptions unverified;
	unverified.verify = false;
	auto parsed = parse(std::string("nir 1.0\n") + text, unverified);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	REQUIRE(parsed.ok());
	CHECK_THROWS_WITH(convert(*parsed.module), std::string("conversion of function #0: ") + error);
}

TEST_CASE("references that no text can have are errors of the conversion too", "[nir][conversion]") {
	const auto pre = parseOk("nir 1.0\nfunc pressa @f : (i64) -> i64 {\n^b0(%0: i64):\n  [1] br ^b1\n^b1:\n"
	                         "  %2 = bnot %0\n  [3] ret %2\n}\n");
	auto noBlock = pre;
	noBlock.insts[1].a = 7;
	CHECK_THROWS_WITH(convert(noBlock), "conversion of function #0: a branch to a block that does not exist");
	auto noOperand = pre;
	noOperand.insts[2].a = 7;
	CHECK_THROWS_WITH(convert(noOperand), "conversion of function #0: an operand that is not an instruction");
	auto noOperation = pre;
	noOperation.insts[2].op = 65000;
	CHECK_THROWS_WITH(convert(noOperation),
	                  "conversion of function #0: the extension operation 65000, which is not registered");
	// the converter of the thread is usable after an error
	CHECK(verify(convert(pre)).empty());
}

TEST_CASE("a branch that only sets a bool is the condition", "[nir][conversion][fold]") {
	const auto source = [](const std::string& onTrue, const std::string& onFalse) {
		return R"(nir 1.0

func export pressa @f : (i64, bool zext) -> bool zext {
^b0(%0: i64, %1: bool):
  %2 = cmp.lt.s %0, 5:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  %4 = var )" + onTrue +
		       R"(:bool
  [5] br ^b3
^b2:
  [6] assign %4, )" +
		       onFalse + R"(:bool
  [7] br ^b3
^b3:
  %8 = and %4, %1
  [9] ret %8
}
)";
	};
	ConversionStatistics stats;
	SECTION("the condition itself, and the block after it continues the one before") {
		auto text = converted(source("true", "false"), &stats);
		CHECK(stats.boolDiamonds == 1);
		CHECK(stats.blocks == 1);
		CHECK(text.find("not") == std::string::npos);
	}
	SECTION("its negation") {
		auto text = converted(source("false", "true"), &stats);
		CHECK(stats.boolDiamonds == 1);
		CHECK(stats.blocks == 1);
		CHECK(text.find("= not %") != std::string::npos);
	}
	SECTION("a side that makes a variable of the constant first") {
		auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> bool zext {
^b0(%0: i64):
  %1 = cmp.lt.s %0, 5:i64
  [2] condbr %1, ^b1, ^b2
^b1:
  %3 = var true:bool
  [4] br ^b3
^b2:
  %5 = var false:bool
  [6] assign %3, %5
  [7] br ^b3
^b3:
  [8] ret %3
}
)",
		                      &stats);
		CHECK(stats.boolDiamonds == 1);
		CHECK(stats.blocks == 1);
	}
	SECTION("the same value on both sides is not a diamond") {
		converted(source("true", "true"), &stats);
		CHECK(stats.boolDiamonds == 0);
	}
}

TEST_CASE("a bool that a branch sets in a loop is a parameter of the loop", "[nir][conversion][fold]") {
	// (the header reads a bool that nothing in the loop but the diamond assigns)
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64, bool zext) -> bool zext {
^b0(%0: i64, %1: bool):
  %2 = var false:bool
  [3] br ^b1
^b1:
  [4] condbr %2, ^b5, ^b2
^b2:
  %5 = cmp.lt.s %0, 5:i64
  [6] condbr %5, ^b3, ^b4
^b3:
  [7] assign %2, true:bool
  [8] br ^b1
^b4:
  [9] assign %2, false:bool
  [10] br ^b1
^b5:
  [11] ret %2
}
)",
	                      &stats);
	CHECK(stats.boolDiamonds == 1);
	CHECK(stats.phis == 1);
	CHECK(text.find("^b1(%3: bool)") != std::string::npos);
}

TEST_CASE("a branch that a dominating branch decided keeps only the taken edge", "[nir][conversion][fold]") {
	// `inner` ends ^b1, which only the true edge of the entry reaches, and ^b5 is behind the join
	const auto source = [](std::string_view inner) {
		return R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = cmp.lt.s %0, 2:i64
  [3] condbr %2, ^b1, ^b4
^b1:
  %4 = cmp.lt.s %0, 2:i64
  %5 = not %4
  [6] condbr )" +
		       std::string(inner) +
		       R"(, ^b2, ^b3
^b2:
  %7 = add %0, 10:i64
  [8] assign %1, %7
  [9] br ^b5
^b3:
  %10 = add %0, 20:i64
  [11] assign %1, %10
  [12] br ^b5
^b4:
  [13] assign %1, 7:i64
  [14] br ^b5
^b5:
  [15] condbr %2, ^b6, ^b7
^b6:
  [16] ret %1
^b7:
  [17] ret 5:i64
}
)";
	};
	ConversionStatistics stats;
	auto text = converted(source("%4"), &stats);
	CHECK(stats.foldedBranches == 1); // not the one behind the join
	CHECK(text.find("10:i64") != std::string::npos);
	CHECK(text.find("20:i64") == std::string::npos);
	stats = {};
	text = converted(source("%5"), &stats);
	CHECK(stats.foldedBranches == 1);
	CHECK(text.find("10:i64") == std::string::npos);
	CHECK(text.find("20:i64") != std::string::npos);
}

TEST_CASE("the condition of a loop is not known in its header", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var %0
  [2] br ^b1
^b1:
  %3 = cmp.lt.s %1, 100:i64
  [4] condbr %3, ^b2, ^b3
^b2:
  %5 = add %1, 3:i64
  [6] assign %1, %5
  [7] br ^b1
^b3:
  [8] ret %1
}
)",
	          &stats);
	CHECK(stats.foldedBranches == 0);
}

TEST_CASE("a constant branch keeps only the taken edge and the dead block disappears", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 1:i64
  %2 = cmp.lt.s 1:i64, 2:i64
  [3] condbr %2, ^b1, ^b2
^b1:
  %4 = add %1, %0
  [5] assign %1, %4
  [6] br ^b3
^b2:
  [7] assign %1, 99:i64
  [8] br ^b3
^b3:
  [9] ret %1
}
)",
	                      &stats);
	CHECK(stats.foldedBranches == 1);
	CHECK(stats.deadBlocks == 1);
	// no merge parameter is left: only one edge enters the merge block
	CHECK(stats.phis == 0);
	CHECK(text.find("99") == std::string::npos);
}

TEST_CASE("a loop behind a dead branch is dropped with its header", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] condbr false:bool, ^b1, ^b4
^b1:
  [3] br ^b2
^b2:
  %4 = cmp.lt.s %1, %0
  [5] condbr %4, ^b3, ^b4
^b3:
  %6 = add %1, 1:i64
  [7] assign %1, %6
  [8] br ^b2
^b4:
  [9] ret %1
}
)",
	          &stats);
	CHECK(stats.deadBlocks == 3);
	CHECK(stats.loops == 1);
}

TEST_CASE("the dead-value sweep removes a loop-carried variable nobody reads", "[nir][conversion][fold]") {
	ConversionStatistics stats;
	auto text = converted(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = var 0:i64
  [3] br ^b1
^b1:
  %4 = cmp.lt.s %1, %0
  [5] condbr %4, ^b2, ^b3
^b2:
  %6 = add %1, 1:i64
  [7] assign %1, %6
  %8 = add %2, 2:i64
  [9] assign %2, %8
  [10] br ^b1
^b3:
  [11] ret %1
}
)",
	                      &stats);
	// %2 is assigned in the loop and never read after it: its phi and its additions go
	CHECK(stats.phis == 1);
	CHECK(text.find("2:i64") == std::string::npos);
	CHECK(stats.deadValues >= 2);
}

TEST_CASE("an unoptimized conversion keeps everything the trace recorded", "[nir][conversion][fold]") {
	auto pre = parseOk(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = add 2:i64, 3:i64
  %2 = add %0, %1
  [3] ret %2
}
)");
	ConversionStatistics folded, plain;
	convert(pre, {}, &folded);
	convert(pre, {.optimize = false}, &plain);
	CHECK(folded.instructions == 2);
	CHECK(plain.instructions == 3);
	CHECK(plain.folded == 0);
}

// ---- the attribute pre-pass (03 §3.5) ----------------------------------------------------------------------------

namespace {

constexpr uint32_t kNoRead = AttrNoArgRead | AttrNoOtherRead;
constexpr uint32_t kNoWrite = AttrNoArgWrite | AttrNoOtherWrite;
constexpr uint32_t kPure = kNoRead | kNoWrite | AttrNoUnwind | AttrWillReturn;

/// The guarantee bits of the function named `name` after conversion, which every callee record naming it must repeat.
uint32_t inferred(const Module& ssa, std::string_view name) {
	for (uint32_t f = 0; f < ssa.functions.size(); ++f) {
		if (ssa.name(ssa.functions[f].nameId) == name) {
			for (auto& c : ssa.callees) {
				if (c.kind == static_cast<uint8_t>(CalleeKind::Internal) && c.target == f) {
					CHECK((c.attrs & GUARANTEE_MASK) == (ssa.functions[f].attrs & GUARANTEE_MASK));
				}
			}
			return ssa.functions[f].attrs & GUARANTEE_MASK;
		}
	}
	FAIL("no function " << name);
	return 0;
}

Module convertedModule(const std::string& text, ConversionStatistics* stats = nullptr) {
	auto pre = parseOk(text);
	auto ssa = convert(pre, {}, stats);
	auto diagnostics = verify(ssa);
	std::string all;
	for (auto& d : diagnostics) {
		all += d.str() + "\n";
	}
	INFO(all + print(ssa));
	REQUIRE(diagnostics.empty());
	return ssa;
}

} // namespace

TEST_CASE("a function without memory access, loops or throwing calls gets every guarantee",
          "[nir][conversion][attrs]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
callee #c0 = internal @pure : (i64) -> i64

func pressa @pure : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 1:i64
  [2] ret %1
}

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  [2] ret %1
}
)",
	                           &stats);
	CHECK(inferred(ssa, "pure") == kPure);
	CHECK(stats.inferredFunctions == 1);
	CHECK(stats.inferredNoUnwind == 1);
	CHECK(stats.inferredWillReturn == 1);
}

TEST_CASE("loads and stores take away the no-read and no-write guarantees and callers inherit that",
          "[nir][conversion][attrs]") {
	auto ssa = convertedModule(R"(nir 1.0
callee #c0 = internal @reader : (ptr) -> i64
callee #c1 = internal @writer : (ptr) -> void
callee #c2 = internal @viaReader : (ptr) -> i64

func pressa @reader : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = load %0 : i64
  [2] ret %1
}

func pressa @writer : (ptr) -> void {
^b0(%0: ptr):
  [1] store %0, 1:i64
  [2] ret
}

func pressa @viaReader : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = call #c0(%0)
  [2] ret %1
}

func export pressa @f : (ptr) -> i64 {
^b0(%0: ptr):
  [1] call #c1(%0)
  %2 = call #c2(%0)
  [3] ret %2
}
)");
	CHECK(inferred(ssa, "reader") == (kNoWrite | AttrNoUnwind | AttrWillReturn));
	CHECK(inferred(ssa, "writer") == (kNoRead | AttrNoUnwind | AttrWillReturn));
	CHECK(inferred(ssa, "viaReader") == (kNoWrite | AttrNoUnwind | AttrWillReturn));
}

TEST_CASE("a loop is not willReturn, and a cycle in the call graph gets nothing", "[nir][conversion][attrs]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
callee #c0 = internal @spin : (i64) -> i64
callee #c1 = internal @ping : (i64) -> i64
callee #c2 = internal @pong : (i64) -> i64

func pressa @spin : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] br ^b1
^b1:
  %3 = cmp.lt.s %1, %0
  [4] condbr %3, ^b2, ^b3
^b2:
  %5 = add %1, 1:i64
  [6] assign %1, %5
  [7] br ^b1
^b3:
  [8] ret %1
}

func pressa @ping : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c2(%0)
  [2] ret %1
}

func pressa @pong : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c1(%0)
  [2] ret %1
}

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = call #c0(%0)
  %2 = call #c1(%1)
  [3] ret %2
}
)",
	                           &stats);
	CHECK(inferred(ssa, "spin") == (kNoRead | kNoWrite | AttrNoUnwind));
	CHECK(inferred(ssa, "ping") == 0);
	CHECK(inferred(ssa, "pong") == 0);
	CHECK(stats.cyclicFunctions == 2);
}

TEST_CASE("a checked division makes a function may-throw unless the divisor is a safe constant",
          "[nir][conversion][attrs]") {
	auto ssa = convertedModule(R"(nir 1.0
callee #c0 = internal @byVariable : (i64, i64) -> i64
callee #c1 = internal @byConstant : (i64) -> i64
callee #c2 = internal @byConstantVariable : (i64) -> i64
callee #c3 = internal @byMinusOne : (i64) -> i64

func pressa @byVariable : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = div.s.checked %0, %1 cleanup []
  [3] ret %2
}

func pressa @byConstant : (i64) -> i64 {
^b0(%0: i64):
  %1 = div.s.checked %0, 4:i64 cleanup []
  [2] ret %1
}

func pressa @byConstantVariable : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 8:i64
  %2 = div.u.checked %0, %1 cleanup []
  [3] ret %2
}

func pressa @byMinusOne : (i64) -> i64 {
^b0(%0: i64):
  %1 = div.s.checked %0, -1:i64 cleanup []
  [2] ret %1
}

func export pressa @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = call #c0(%0, %1)
  %3 = call #c1(%2)
  %4 = call #c2(%3)
  %5 = call #c3(%4)
  [6] ret %5
}
)");
	CHECK(inferred(ssa, "byVariable") == (kNoRead | kNoWrite | AttrWillReturn));
	CHECK(inferred(ssa, "byConstant") == kPure);
	CHECK(inferred(ssa, "byConstantVariable") == kPure);
	// the minimum divided by -1 still throws
	CHECK(inferred(ssa, "byMinusOne") == (kNoRead | kNoWrite | AttrWillReturn));
}

TEST_CASE("an exported function keeps what the trace recorded", "[nir][conversion][attrs]") {
	auto pre = parseOk(R"(nir 1.0

func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 1:i64
  [2] ret %1
}
)");
	auto before = pre.functions[0].attrs;
	auto ssa = convert(pre);
	CHECK(ssa.functions[0].attrs == before);
}

TEST_CASE("a call to a callee that cannot throw loses its unwind entry and its landing pad",
          "[nir][conversion][attrs]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
pointer #p0 = destructor symbol "~T"
callee #c0 = external #p0 : (ptr) -> void attrs(noUnwind)
callee #c1 = internal @quiet : (ptr) -> void

func pressa @quiet : (ptr) -> void {
^b0(%0: ptr):
  [1] ret
}

func export pressa @f : (ptr) -> void {
^b0(%0: ptr):
  [1] call #c1(%0) cleanup [(#c0, %0)]
  [2] ret
}
)",
	                           &stats);
	CHECK(stats.droppedUnwinds == 1);
	CHECK(stats.landingPads == 0);
}

// ---- common subexpressions (03 §3.4) -----------------------------------------------------------------------------

namespace {

uint32_t countOps(const Module& ssa, Op op) {
	uint32_t n = 0;
	for (auto& inst : ssa.insts) {
		n += inst.op == static_cast<uint16_t>(op);
	}
	return n;
}

} // namespace

TEST_CASE("equal pure values and loads in a block, and in its single-predecessor successors, are shared",
          "[nir][conversion][cse]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (ptr, i64, i64) -> i64 {
^b0(%0: ptr, %1: i64, %2: i64):
  %3 = add %1, %2
  %4 = add %2, %1
  %5 = load %0 : i64
  %6 = load %0 : i64
  %7 = cmp.lt.s %3, %1
  [8] condbr %7, ^b1, ^b2
^b1:
  %9 = add %1, %2
  %10 = load %0 : i64
  %11 = mul %9, %10
  %12 = add %11, %5
  [13] ret %12
^b2:
  %14 = add %3, %6
  [15] ret %14
}
)",
	                           &stats);
	CHECK(countOps(ssa, Op::Load) == 1);
	CHECK(stats.cse >= 4);
}

TEST_CASE("a store between two loads keeps both, and a join does not reuse a load across an arm that stored",
          "[nir][conversion][cse]") {
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (ptr, i64, ptr) -> i64 {
^b0(%0: ptr, %1: i64, %2: ptr):
  %3 = load %0 : i64
  %4 = load %0 : i64
  [5] store %2, 7:i64
  %6 = load %0 : i64
  %7 = cmp.lt.s %1, 5:i64
  [8] condbr %7, ^b1, ^b2
^b1:
  [9] store %2, 9:i64
  [10] br ^b3
^b2:
  [11] br ^b3
^b3:
  %12 = load %0 : i64
  %13 = add %3, %4
  %14 = add %13, %6
  %15 = add %14, %12
  [16] ret %15
}
)");
	// before the store (shared), after it (the pointers may be equal), and at the join
	CHECK(countOps(ssa, Op::Load) == 3);
}

TEST_CASE("a load of what was stored is the stored value, until memory may change", "[nir][conversion][cse]") {
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (ptr, i64, i32) -> i64 {
^b0(%0: ptr, %1: i64, %2: i32):
  [3] store %0, %1
  %4 = load %0 : i64
  %5 = load %0 : i32
  [6] store %0, %2
  %7 = load %0 : i64
  %8 = load %0 : i32
  %9 = cast.sext %5 : i64
  %10 = cast.sext %8 : i64
  %11 = add %4, %7
  %12 = add %9, %10
  %13 = add %11, %12
  [14] ret %13
}
)");
	// left are the load with another type than what was stored, and the one of the value that was partly overwritten
	CHECK(countOps(ssa, Op::Load) == 2);
	CHECK(countOps(ssa, Op::Store) == 2);
}

TEST_CASE("a join reuses what its dominator computed, and its loads if no arm writes", "[nir][conversion][cse]") {
	const auto text = [](const std::string& inArm) { // `inArm` is instruction 9
		return std::string(R"(nir 1.0
pointer #p0 = callee symbol "touch"
callee #c0 = external #p0 : (ptr) -> void

func export pressa @f : (ptr, i64, ptr) -> i64 {
^b0(%0: ptr, %1: i64, %2: ptr):
  %3 = load %0 : i64
  %4 = mul %1, %3
  %5 = var 0:i64
  %6 = cmp.lt.s %1, 5:i64
  [7] condbr %6, ^b1, ^b2
^b1:
  %8 = sub %1, %3
)") + inArm +
		       R"(
  [10] assign %5, %8
  [11] br ^b3
^b2:
  [12] br ^b3
^b3:
  %13 = load %0 : i64
  %14 = mul %1, %3
  %15 = sub %1, %3
  %16 = add %13, %14
  %17 = add %16, %15
  %18 = add %17, %5
  %19 = add %18, %4
  [20] ret %19
}
)";
	};
	const auto pure = convertedModule(text("  %9 = add %1, 3:i64"));
	CHECK(countOps(pure, Op::Load) == 1);
	CHECK(countOps(pure, Op::Mul) == 1);
	CHECK(countOps(pure, Op::Sub) == 2); // the arm does not dominate the join
	for (const auto* write : {"  [9] store %2, 1:i64", "  [9] call #c0(%2)"}) {
		const auto ssa = convertedModule(text(write));
		CHECK(countOps(ssa, Op::Load) == 2);
		CHECK(countOps(ssa, Op::Mul) == 1);
	}
}

TEST_CASE("a loop that does not write reuses the loads from before it", "[nir][conversion][cse]") {
	// two loops, one in the other; the inner one or the block behind it may write
	const auto text = [](const std::string& inInner, const std::string& behindInner) {
		return std::string(R"(nir 1.0
func export pressa @f : (ptr, i64, ptr) -> i64 {
^b0(%0: ptr, %1: i64, %2: ptr):
  %3 = load %0 : i64
  %4 = var 0:i64
  %5 = var %3
  %6 = var 0:i64
  [7] br ^b1
^b1:
  %8 = load %0 : i64
  %9 = cmp.lt.s %4, %8
  [10] condbr %9, ^b2, ^b5
^b2:
  [11] assign %6, 0:i64
  [12] br ^b3
^b3:
  %13 = load %0 : i64
  %14 = add %5, %13
  [15] assign %5, %14
  %16 = add %6, 1:i64
  [17] assign %6, %16
)") + inInner + R"(
  %19 = cmp.lt.s %16, %1
  [20] condbr %19, ^b3, ^b4
^b4:
)" + behindInner +
		       R"(
  %22 = add %4, 1:i64
  [23] assign %4, %22
  [24] br ^b1
^b5:
  [25] ret %5
}
)";
	};
	const std::string nothing = "  %18 = add %1, 1:i64", nothingBehind = "  %21 = add %1, 2:i64";
	CHECK(countOps(convertedModule(text(nothing, nothingBehind)), Op::Load) == 1);
	// a write in the inner loop reaches both headers
	CHECK(countOps(convertedModule(text("  [18] store %2, 1:i64", nothingBehind)), Op::Load) == 3);
	// one behind the inner loop reaches the outer header only: the inner loop reuses the load of the outer one
	CHECK(countOps(convertedModule(text(nothing, "  [21] store %2, 1:i64")), Op::Load) == 2);
}

TEST_CASE("constants of consecutive operations are combined", "[nir][conversion]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (ptr, i32) -> ptr {
^b0(%0: ptr, %1: i32):
  %2 = add %0, 8:i64
  %3 = add %2, 16:i64
  %4 = add %3, -24:i64
  %5 = sub %1, 3:i32
  %6 = add 5:i32, %5
  %7 = mul %6, 3:i32
  %8 = mul %7, 5:i32
  %9 = band %8, 255:i32
  %10 = band %9, 15:i32
  %11 = sub 7:i32, %10
  %12 = add %11, 1:i32
  [13] store %4, %12
  [14] ret %4
}
)",
	                           &stats);
	INFO(print(ssa));
	// the pointer came back to where it was; `7 - x` has its constant on the wrong side
	CHECK(countOps(ssa, Op::Add) == 2);
	CHECK(countOps(ssa, Op::Sub) == 1);
	CHECK(countOps(ssa, Op::Mul) == 1);
	CHECK(countOps(ssa, Op::BAnd) == 1);
	CHECK(ssa.functionInsts(0).back().a == 0);
}

TEST_CASE("a block that only a jump enters is appended to the block before", "[nir][conversion]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 1:i64
  [2] br ^b1
^b1:
  %3 = add %0, %1
  [4] br ^b2
^b2:
  %5 = mul %3, %0
  [6] condbr true:bool, ^b3, ^b4
^b3:
  [7] assign %1, %5
  [8] br ^b5
^b4:
  [9] assign %1, 2:i64
  [10] br ^b5
^b5:
  [11] ret %1
}
)",
	                           &stats);
	INFO(print(ssa));
	CHECK(ssa.blocks.size() == 1);
	CHECK(stats.mergedBlocks == 4);
	CHECK(ssa.insts.size() == 4);
}

TEST_CASE("merging blocks keeps the blocks that a folded branch moved apart", "[nir][conversion]") {
	// The static order puts one of the arms between ^b1 and its other successor; without the folded edge the two
	// that merge are neighbors, and the instructions of the arm still lie between theirs.
	for (const bool swapped : {false, true}) {
		CAPTURE(swapped);
		const std::string branch = swapped ? "condbr false:bool, ^b3, ^b2" : "condbr true:bool, ^b2, ^b3";
		ConversionStatistics stats;
		auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = cmp.eq %0, 0:i64
  [2] condbr %1, ^b1, ^b3
^b1:
  %3 = add %0, 1:i64
  [4] )" + branch + R"(
^b2:
  %5 = mul %3, 3:i64
  %6 = bxor %5, %0
  %7 = mul %6, %3
  %8 = add %7, %5
  [9] ret %8
^b3:
  %10 = add %0, 7:i64
  %11 = mul %10, %0
  [12] ret %11
}
)",
		                           &stats);
		INFO(print(ssa));
		CHECK(ssa.blocks.size() == 3);
		CHECK(stats.mergedBlocks == 1);
		CHECK(countOps(ssa, Op::Ret) == 2);
		CHECK(countOps(ssa, Op::Mul) == 3);
		CHECK(countOps(ssa, Op::BXor) == 1);
	}
}

TEST_CASE("a load in a loop header is not replaced by one before the loop that the body overwrites",
          "[nir][conversion][cse]") {
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = load %0 : i64
  %3 = var 0:i64
  [4] br ^b1
^b1:
  %5 = load %0 : i64
  %6 = cmp.lt.s %3, %1
  [7] condbr %6, ^b2, ^b3
^b2:
  [8] store %0, %3
  %9 = add %3, 1:i64
  [10] assign %3, %9
  [11] br ^b1
^b3:
  %12 = add %2, %5
  [13] ret %12
}
)");
	CHECK(countOps(ssa, Op::Load) == 2);
}

TEST_CASE("a read-only callee is called once until memory may change", "[nir][conversion][cse]") {
	auto ssa = convertedModule(R"(nir 1.0
callee #c0 = internal @peek : (ptr) -> i64
callee #c1 = internal @poke : (ptr) -> void

func pressa @peek : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = load %0 : i64
  [2] ret %1
}

func pressa @poke : (ptr) -> void {
^b0(%0: ptr):
  [1] store %0, 1:i64
  [2] ret
}

func export pressa @f : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = call #c0(%0)
  %2 = call #c0(%0)
  [3] call #c1(%0)
  %4 = call #c0(%0)
  %5 = add %1, %2
  %6 = add %5, %4
  [7] ret %6
}
)");
	uint32_t peeks = 0;
	for (auto& inst : ssa.insts) {
		if (inst.op == static_cast<uint16_t>(Op::Call) &&
		    ssa.callees[inst.a].kind == static_cast<uint8_t>(CalleeKind::Internal) &&
		    ssa.name(ssa.functions[ssa.callees[inst.a].target].nameId) == "peek") {
			++peeks;
		}
	}
	CHECK(peeks == 2);
}

TEST_CASE("a loop header gets no phi for a variable the loop never assigns", "[nir][conversion][loops]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = var 0:i64
  %3 = var 0:i64
  %4 = var 0:i64
  [5] assign %4, %1
  [6] assign %4, %0
  [7] br ^b1
^b1:
  %8 = cmp.lt.s %2, %0
  [9] condbr %8, ^b2, ^b3
^b2:
  %10 = add %3, %4
  [11] assign %3, %10
  %12 = add %2, 1:i64
  [13] assign %2, %12
  [14] br ^b1
^b3:
  [15] ret %3
}
)",
	                           &stats);
	// %2 and %3 are assigned in the loop; %4 is not
	CHECK(stats.invariantHeaderReads >= 1);
	uint32_t blockArgs = 0;
	for (auto& inst : ssa.insts) {
		blockArgs += inst.op == static_cast<uint16_t>(Op::BlockArg);
	}
	CHECK(blockArgs == 2 /* function parameters */ + 2 /* the two loop-carried variables */);
}

TEST_CASE("a join that no path below its dominator assigns the variable on makes no phi", "[nir][conversion][loops]") {
	// %1 is assigned before the diamonds and in the loop only, and read behind all of them
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  %2 = var 0:i64
  %3 = var 0:i64
  [4] assign %1, %0
  %5 = cmp.lt.s %0, 5:i64
  [6] condbr %5, ^b1, ^b2
^b1:
  [7] assign %2, 1:i64
  [8] br ^b3
^b2:
  [9] br ^b3
^b3:
  %10 = cmp.lt.s %0, 6:i64
  [11] condbr %10, ^b4, ^b5
^b4:
  [12] assign %2, 2:i64
  [13] br ^b6
^b5:
  [14] br ^b6
^b6:
  %15 = add %1, %2
  [16] br ^b7
^b7:
  %17 = cmp.lt.s %3, %0
  [18] condbr %17, ^b8, ^b9
^b8:
  %19 = add %1, 3:i64
  [20] assign %1, %19
  %21 = add %3, 1:i64
  [22] assign %3, %21
  [23] br ^b7
^b9:
  %24 = add %1, %15
  %25 = add %24, %2
  [26] ret %25
}
)",
	                           &stats);
	CHECK(stats.removedPhis == 0);
	CHECK(stats.phis == 4 /* %2 at both joins, %1 and %3 at the header */);
}

TEST_CASE("a loop with two latches is one loop, whose blocks are contiguous", "[nir][conversion][loops]") {
	// the loop of each back edge alone would leave out the other latch, which lies between
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] br ^b1
^b1:
  %3 = add %1, 1:i64
  [4] assign %1, %3
  %5 = band %3, 1:i64
  %6 = cmp.eq.s %5, 0:i64
  [7] condbr %6, ^b2, ^b3
^b2:
  %8 = cmp.lt.s %3, %0
  [9] condbr %8, ^b1, ^b4
^b3:
  %10 = cmp.lt.s %3, 100:i64
  [11] condbr %10, ^b1, ^b4
^b4:
  [12] ret %1
}
)");
	CHECK(verify(ssa).empty());
}

TEST_CASE("the phis the conversion makes and removes grow with the code, not with the variables", "[nir][conversion]") {
	// many variables, each assigned behind some of many branches, all read at the end
	constexpr int Variables = 40, Branches = 200;
	std::string text = "nir 1.0\nfunc export pressa @f : (i64) -> i64 {\n^b0(%0: i64):\n";
	int id = 1;
	const auto next = [&id] {
		return std::to_string(id++);
	};
	for (int v = 0; v < Variables; ++v) {
		text += "  %" + next() + " = var " + std::to_string(v) + ":i64\n";
	}
	for (int n = 0; n < Branches; ++n) {
		const auto variable = std::to_string(1 + n % Variables);
		const auto condition = next();
		text += "  %" + condition + " = cmp.lt.s %0, " + std::to_string(n) + ":i64\n";
		text += "  [" + next() + "] condbr %" + condition + ", ^b" + std::to_string(2 * n + 1) + ", ^b" +
		        std::to_string(2 * n + 2) + "\n^b" + std::to_string(2 * n + 1) + ":\n";
		const auto sum = next();
		text += "  %" + sum + " = add %" + variable + ", %0\n";
		text += "  [" + next() + "] assign %" + variable + ", %" + sum + "\n";
		text += "  [" + next() + "] br ^b" + std::to_string(2 * n + 2) + "\n^b" + std::to_string(2 * n + 2) + ":\n";
	}
	std::string sum = "1";
	for (int v = 1; v < Variables; ++v) {
		const auto s = next();
		text += "  %" + s + " = add %" + sum + ", %" + std::to_string(1 + v) + "\n";
		sum = s;
	}
	text += "  [" + next() + "] ret %" + sum + "\n}\n";
	ConversionStatistics stats;
	convertedModule(text, &stats);
	CHECK(stats.phis == Branches);
	CHECK(stats.removedPhis == 0);
}

TEST_CASE("an instruction that a phi removed at the loop's sealing made foldable is folded afterwards",
          "[nir][conversion][loops]") {
	ConversionStatistics stats;
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] br ^b1
^b1:
  %3 = add %1, 1:i64
  %4 = cmp.lt.s %3, %0
  [5] condbr %4, ^b2, ^b3
^b2:
  [6] assign %1, %1
  [7] br ^b1
^b3:
  [8] ret %3
}
)",
	                           &stats);
	// %1 only ever holds 0, so %3 is 1 and the compare is against the parameter
	CHECK(stats.refoldedInsts >= 1);
	CHECK(countOps(ssa, Op::Add) == 0);
}

TEST_CASE("a block that a folded branch cut off from the latch leaves the range of its loop",
          "[nir][conversion][loops]") {
	// ^b3 is on a path to the latch in the graph the trace recorded, but its branch folds to the exit: after the
	// conversion it does not belong to the loop, and the loop's blocks must still be contiguous (13 §6.3)
	auto ssa = convertedModule(R"(nir 1.0
func export pressa @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = var 0:i64
  [2] br ^b1
^b1:
  %3 = cmp.lt.s %1, %0
  [4] condbr %3, ^b2, ^b6
^b2:
  %5 = cmp.eq %0, 7:i64
  [6] condbr %5, ^b3, ^b4
^b3:
  [7] condbr false:bool, ^b5, ^b6
^b4:
  %8 = add %1, 1:i64
  [9] assign %1, %8
  [10] br ^b5
^b5:
  [11] br ^b1
^b6:
  [12] ret %1
}
)");
	CHECK(print(ssa).find("func export @f") != std::string::npos);
}

// ---- declared effects (06 §3.3, M6.2) -----------------------------------------------------------------------------

namespace {

/// Two calls of one external callee with the same argument, the callee carrying `attrs` (`cleanup []` after a callee
/// that may throw, which the pre-SSA module requires of such a call).
std::string twoCallsOf(const std::string& attrs, bool mayThrow) {
	const std::string cleanup = mayThrow ? " cleanup [] thunk #p1" : "";
	return "nir 1.0\npointer #p0 = callee symbol \"lookup\"\npointer #p1 = thunk symbol \"lookup$thunk\"\ncallee #c0 = "
	       "external #p0 : (i64) -> i64 attrs(" +
	       attrs + ")\n\nfunc export pressa @f : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = call #c0(%0)" + cleanup +
	       "\n  %2 = call #c0(%0)" + cleanup + "\n  %3 = add %1, %2\n  [4] ret %3\n}\n";
}

constexpr const char* kPureBits = "noArgRead, noArgWrite, noOtherRead, noOtherWrite, willReturn, declared";

} // namespace

TEST_CASE("an external callee declared pure and nothrow is merged, a pure one without nothrow is not",
          "[nir][conversion][attrs][declared]") {
	auto both = convertedModule(twoCallsOf(std::string(kPureBits) + ", noUnwind", false));
	CHECK(countOps(both, Op::Call) == 1);
	// pure implies willReturn, but not noUnwind: the call may throw, so merging it would drop a throw
	auto pureOnly = convertedModule(twoCallsOf(kPureBits, true));
	CHECK(countOps(pureOnly, Op::Call) == 2);
	// nothrow alone says nothing about memory
	auto nothrowOnly = convertedModule(twoCallsOf("noUnwind, declared", false));
	CHECK(countOps(nothrowOnly, Op::Call) == 2);
}

TEST_CASE("an external callee declared readonly and nothrow is merged until memory may change",
          "[nir][conversion][attrs][declared]") {
	auto ssa = convertedModule(R"(nir 1.0
pointer #p0 = callee symbol "size"
pointer #p1 = callee symbol "poke"
callee #c0 = external #p0 : (ptr) -> i64 attrs(noArgWrite, noOtherWrite, willReturn, noUnwind, declared)
callee #c1 = external #p1 : (ptr) -> void attrs(noUnwind)

func export pressa @f : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = call #c0(%0)
  %2 = call #c0(%0)
  [3] call #c1(%0)
  %4 = call #c0(%0)
  %5 = add %1, %2
  %6 = add %5, %4
  [7] ret %6
}
)");
	CHECK(countOps(ssa, Op::Call) == 3); // one size() before the write, one after, and the write
}

TEST_CASE("the exception census counts call sites, calls that may unwind, cleanup and thunks",
          "[nir][conversion][census]") {
	auto pre = parseOk(R"(nir 1.0
pointer #p0 = destructor symbol "~T"
pointer #p1 = callee symbol "may"
pointer #p2 = callee symbol "never"
pointer #p3 = thunk symbol "may$thunk"
callee #c0 = external #p0 : (ptr) -> void attrs(noUnwind)
callee #c1 = external #p1 : (i64) -> i64
callee #c2 = external #p2 : (i64) -> i64 attrs(noUnwind)
callee #c3 = internal @quiet : (i64) -> i64

func pressa @quiet : (i64) -> i64 {
^b0(%0: i64):
  [1] ret %0
}

func export pressa @f : (i64, ptr) -> i64 {
^b0(%0: i64, %1: ptr):
  %2 = call #c1(%0) cleanup [(#c0, %1)] thunk #p3
  %3 = call #c1(%2) cleanup [] thunk #p3
  %4 = call #c2(%3)
  %5 = call #c3(%4) cleanup [(#c0, %1)]
  %6 = div.s.checked %5, %0 cleanup [(#c0, %1)]
  [7] ret %6
}
)");
	ConversionStatistics stats;
	auto ssa = convert(pre, {.countExceptionHandling = true}, &stats);
	// what the trace recorded, which is what 0.3 emitted: three calls may unwind, two through a capture thunk
	CHECK(stats.mayUnwindCallSites + stats.droppedUnwinds == 3);
	CHECK(stats.captureThunks + stats.droppedCaptureThunks == 2);
	// after the conversion the call of `quiet` cannot throw; the destructor in the landing pad is no call site
	CHECK(stats.callSites == 4);
	CHECK(stats.mayUnwindCallSites == 2);
	CHECK(stats.cleanupCallSites == 1); // the first call keeps its pad
	CHECK(stats.captureThunks == 2);
	CHECK(stats.mlirThunks == 0);
	CHECK(stats.checkedDivisions == 1);
}

TEST_CASE("the declaration of an internal function takes precedence over what its body shows",
          "[nir][conversion][attrs][declared]") {
	// `peek` stores through its argument, which inference would turn into "writes memory"; the declaration says it
	// is pure, so its two calls are merged. Without the declaration they are not.
	const std::string body = R"(nir 1.0
callee #c0 = internal @peek : (ptr) -> i64 ATTRS

func pressa @peek : (ptr) -> i64 ATTRS {
^b0(%0: ptr):
  [1] store %0, 1:i64
  [2] ret 7:i64
}

func export pressa @f : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = call #c0(%0)
  %2 = call #c0(%0)
  %3 = add %1, %2
  [4] ret %3
}
)";
	auto with = [&](const std::string& attrs) {
		auto text = body;
		text.replace(text.find("ATTRS"), 5, attrs);
		text.replace(text.find("ATTRS"), 5, attrs);
		return text;
	};
	ConversionStatistics declaredStats, inferredStats;
	auto declared =
	    convertedModule(with("attrs(noArgRead, noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn, declared)"),
	                    &declaredStats);
	CHECK(countOps(declared, Op::Call) == 1);
	CHECK(declaredStats.declaredFunctions == 1);
	CHECK(inferred(declared, "peek") == kPure);
	auto undeclared = convertedModule(with(""), &inferredStats);
	CHECK(countOps(undeclared, Op::Call) == 2);
	CHECK(inferredStats.declaredFunctions == 0);
	CHECK(inferred(undeclared, "peek") == (kNoRead | AttrNoUnwind | AttrWillReturn));
}

namespace {

/// Three operations of an extension: `convert.pack [a, immediate, b]` is pure, `convert.read a` reads memory and
/// `convert.write a, b, immediate` writes it.
/// They are registered before main, like those of a plugin: the first parse of a test freezes the registry.
[[maybe_unused]] const bool testOperations = [] {
	using namespace nautilus::ext;
	auto& registry = ExtensionRegistry::instance();
	ExtOpInfo pack;
	pack.name = "convert.pack";
	pack.shape.c = FieldKind::List;
	pack.shape.prefix = {WordKind::Value, WordKind::Imm, WordKind::Value};
	pack.sig.operands = 2;
	pack.sig.result = TypeId::I64;
	pack.traits = TraitPure;
	pack.targets = 1;
	registry.registerOp(pack, Owner::Plugin);
	ExtOpInfo read;
	read.name = "convert.read";
	read.shape.a = FieldKind::Value;
	read.sig.operands = 1;
	read.sig.result = TypeId::I64;
	read.effects = EffectClass::Read;
	read.traits = TraitPure; // (it only reads: may be shared and dropped)
	read.targets = 1;
	registry.registerOp(read, Owner::Plugin);
	ExtOpInfo write;
	write.name = "convert.write";
	write.shape.a = FieldKind::Value;
	write.shape.b = FieldKind::Value;
	write.shape.c = FieldKind::Imm;
	write.sig.operands = 2;
	write.effects = EffectClass::Write;
	write.targets = 1;
	registry.registerOp(write, Owner::Plugin);
	return true;
}();

const std::string EXTENSIONS = R"(nir 1.0
extension "convert.pack@1"
extension "convert.read@1"
extension "convert.write@1"
)";

size_t occurrences(const std::string& text, const std::string& what) {
	size_t count = 0;
	for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
		++count;
	}
	return count;
}

} // namespace

TEST_CASE("the operands of an extension operation are renamed through its shape", "[nir][conversion][extension]") {
	const auto text = converted(EXTENSIONS + R"(
func export pressa @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = var %1
  %3 = var 0:i64
  [4] br ^b1
^b1:
  %5 = cmp.lt.s %3, %1
  [6] condbr %5, ^b2, ^b3
^b2:
  %7 = convert.pack [%2, 3, %3] : i64
  [8] assign %2, %7
  %9 = add %3, 1:i64
  [10] assign %3, %9
  [11] br ^b1
^b3:
  [12] convert.write %0, %2, 7
  [13] ret %2
}
)");
	// both variables are parameters of the loop header, and the 3 is still the immediate
	CHECK(text.find("^b1(%3: i64, %4: i64)") != std::string::npos);
	CHECK((text.find("convert.pack [%3, 3, %4]") != std::string::npos ||
	       text.find("convert.pack [%4, 3, %3]") != std::string::npos));
	CHECK(occurrences(text, "convert.write %0, %") == 1);
}

TEST_CASE("the conversion shares and drops extension operations by their traits and effects",
          "[nir][conversion][extension]") {
	const auto text = converted(EXTENSIONS + R"(
func export pressa @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = convert.pack [%1, 1, %1] : i64
  %3 = convert.pack [%1, 1, %1] : i64
  %4 = convert.pack [%1, 2, %1] : i64
  %5 = convert.read %0 : i64
  %6 = convert.read %0 : i64
  %7 = load %0 : i64
  [8] convert.write %0, %1, 0
  %9 = convert.read %0 : i64
  %10 = load %0 : i64
  %11 = convert.pack [%1, 5, %1] : i64
  %12 = convert.read %0 : i64
  %13 = add %2, %3
  %14 = add %4, %5
  %15 = add %6, %7
  %16 = add %9, %10
  %17 = add %13, %14
  %18 = add %15, %16
  %19 = add %17, %18
  [20] ret %19
}
)");
	CHECK(occurrences(text, "convert.pack [") == 2); // two are equal, one is not read
	CHECK(occurrences(text, "= convert.read") == 2); // one before the write and one after it
	CHECK(occurrences(text, "= load") == 2);
	CHECK(occurrences(text, "  convert.write") == 1);
}

TEST_CASE("extension operations take away the guarantees that their effects break",
          "[nir][conversion][attrs][extension]") {
	const auto ssa = convertedModule(EXTENSIONS + R"(callee #c0 = internal @pure : (ptr, i64) -> i64
callee #c1 = internal @reader : (ptr, i64) -> i64
callee #c2 = internal @writer : (ptr, i64) -> void

func pressa @pure : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = convert.pack [%1, 1, %1] : i64
  [3] ret %2
}

func pressa @reader : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  %2 = convert.read %0 : i64
  [3] ret %2
}

func pressa @writer : (ptr, i64) -> void {
^b0(%0: ptr, %1: i64):
  [2] convert.write %0, %1, 0
  [3] ret
}

func export pressa @f : (ptr, i64) -> i64 {
^b0(%0: ptr, %1: i64):
  [2] call #c2(%0, %1)
  %3 = call #c0(%0, %1)
  %4 = call #c1(%0, %3)
  [5] ret %4
}
)");
	CHECK(inferred(ssa, "pure") == kPure);
	CHECK(inferred(ssa, "reader") == (kNoWrite | AttrNoUnwind | AttrWillReturn));
	CHECK(inferred(ssa, "writer") == (kNoRead | AttrNoUnwind | AttrWillReturn));
}
