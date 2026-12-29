// The assumption pass on NIR text: what each kind of fact folds, and what it must not fold.
#include "AssumptionPass.hpp"
#include "ValueFacts.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include "nautilus/specialization/assume.hpp"
#include <algorithm>
#include <bit>
#include <catch2/catch_all.hpp>
#include <chrono>
#include <optional>
#include <random>
#include <string>
#include <vector>

using namespace nautilus;
using nir::Op;

namespace {

struct Outcome {
	nir::Module module;
	specialization::AssumptionReport report;
	std::string text;

	size_t count(Op op) const {
		return static_cast<size_t>(std::count_if(module.insts.begin(), module.insts.end(), [&](const nir::Inst& i) {
			return i.op == static_cast<uint16_t>(op);
		}));
	}
	bool has(const std::string& part) const {
		return text.find(part) != std::string::npos;
	}
};

void requireValid(const nir::Module& m) {
	std::string all;
	for (auto& d : nir::verify(m)) {
		all += d.str() + "\n";
	}
	INFO(all + nir::print(m));
	REQUIRE(all.empty());
}

/// A module with one function `f` of the given parameters, result and blocks; the hints are callees #c0 to #c4.
nir::Module parseWithHints(const std::string& function) {
	const std::string text = R"(nir 1.0
callee #c0 = intrinsic specialization.assume : (bool zext) -> void
callee #c1 = intrinsic specialization.assume_aligned : (ptr, i32 sext) -> void
callee #c2 = intrinsic specialization.assume_constant : (i64, i64) -> void
callee #c3 = intrinsic specialization.assume_range : (i64, i64, i64) -> void
callee #c4 = intrinsic specialization.assume_nonzero : (i64) -> void
)" + function;
	auto parsed = nir::parse(text);
	std::string errors = parsed.error ? parsed.error->str() : "";
	for (auto& d : parsed.verifierDiagnostics) {
		errors += "\n" + d.str();
	}
	INFO(errors);
	REQUIRE(parsed.ok());
	return std::move(*parsed.module);
}

/// The module after the pass.
Outcome run(const std::string& function, bool fold = true) {
	auto module = parseWithHints(function);
	engine::Options options;
	options.setOption("specialization.foldAssumptions", fold);
	Outcome outcome;
	auto result = specialization::consumeAssumptions(module, options, outcome.report);
	outcome.module = result ? std::move(*result) : std::move(module);
	requireValid(outcome.module);
	outcome.text = nir::print(outcome.module);
	return outcome;
}

} // namespace

TEST_CASE("an assumed equality folds the value and the branches on it", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  call #c2(%0, 7:i64)
  %2 = cmp.eq %0, 7:i64
  condbr %2, ^b1, ^b2
^b1:
  %4 = add %0, 3:i64
  ret %4
^b2:
  ret 1:i64
}
)");
	INFO(r.text);
	REQUIRE(r.module.blocks.size() == 1);
	REQUIRE(r.has("ret 10:i64"));
	REQUIRE(r.report.assumptions == 1);
	REQUIRE(r.report.foldedBranches == 1);
	REQUIRE(r.count(Op::Call) == 0);
}

TEST_CASE("without folding only the calls and what they computed go", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = cmp.gt.s %0, 3:i64
  call #c0(%1)
  %3 = cmp.gt.s %0, 3:i64
  %4 = select %3, %0, 0:i64
  ret %4
}
)",
	                   false);
	INFO(r.text);
	REQUIRE(r.count(Op::Call) == 0);
	REQUIRE(r.count(Op::Cmp) == 1);
	REQUIRE(r.count(Op::Select) == 1);
	REQUIRE(r.report.foldedValues == 0);
}

TEST_CASE("an assumed range decides comparisons and removes divisor checks", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  call #c3(%0, 0:i64, 100:i64)
  call #c3(%1, 1:i64, 8:i64)
  %4 = cmp.lt.s %0, 101:i64
  %5 = cast.zext %4 : i64
  %6 = div.s.checked %0, %1 unwind caller
  %7 = rem.s %6, 16:i64
  %8 = add %7, %5
  ret %8
}
)");
	INFO(r.text);
	REQUIRE(r.count(Op::Cmp) == 0);
	REQUIRE(r.report.uncheckedDivs == 1);
	REQUIRE(r.has("div.u %0, %1"));
	REQUIRE(r.has("band"));
	REQUIRE(r.count(Op::Rem) == 0);
}

TEST_CASE("a fact follows a chain of computations to its end", "[specialization][assume][pass]") {
	// every sum is derived from what is known of the one before, so the range of %0 reaches the comparison
	const int steps = 2000;
	std::string text = "func export @f : (i64) -> bool zext {\n^b0(%0: i64):\n  call #c3(%0, 0:i64, 10:i64)\n";
	for (int i = 0; i < steps; ++i) {
		text += "  %" + std::to_string(2 + i) + " = add %" + std::to_string(i == 0 ? 0 : 1 + i) + ", 1:i64\n";
	}
	const std::string last = "%" + std::to_string(1 + steps);
	text += "  %" + std::to_string(2 + steps) + " = cmp.lt.s " + last + ", " + std::to_string(steps + 11) +
	        ":i64\n  ret %" + std::to_string(2 + steps) + "\n}\n";
	const auto r = run(text);
	REQUIRE(r.count(Op::Cmp) == 0);
	INFO(r.text.substr(r.text.size() > 200 ? r.text.size() - 200 : 0));
	REQUIRE(r.has("ret true"));
}

TEST_CASE("the divisor check stays while an overflow is possible", "[specialization][assume][pass]") {
	const std::string body = R"(
func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  call #c4(%1)
  %3 = div.s.checked %0, %1 unwind caller
  ret %3
}
)";
	const auto r = run(body);
	INFO(r.text);
	REQUIRE(r.report.uncheckedDivs == 0); // INT64_MIN / -1
	REQUIRE(r.has("div.s.checked"));

	auto bounded = body;
	bounded.replace(bounded.find("  call"), 0, "  call #c3(%0, -5:i64, 5:i64)\n");
	bounded.replace(bounded.find("%3 = "), 5, "%4 = ");
	bounded.replace(bounded.find("ret %3"), 6, "ret %4");
	REQUIRE(run(bounded).report.uncheckedDivs == 1);
}

TEST_CASE("an unchecked division by minus one becomes a negation", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  call #c3(%0, -5:i64, 5:i64)
  call #c2(%1, -1:i64)
  %4 = div.s.checked %0, %1 unwind caller
  %5 = rem.s.checked %0, %1 unwind caller
  %6 = add %4, %5
  ret %6
}
)");
	INFO(r.text);
	REQUIRE(r.count(Op::Div) == 0);
	REQUIRE(r.count(Op::Rem) == 0);
	REQUIRE(r.has("sub 0:i64, %0"));
}

TEST_CASE("an assumed alignment folds the alignment test", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (ptr) -> i64 {
^b0(%0: ptr):
  call #c1(%0, 64:i32)
  %2 = cast.ptrtoint %0 : i64
  %3 = band %2, 15:i64
  %4 = cmp.eq %3, 0:i64
  condbr %4, ^b1, ^b2
^b1:
  %6 = band %2, 127:i64
  ret %6
^b2:
  ret 2:i64
}
)");
	INFO(r.text);
	REQUIRE(r.module.blocks.size() == 1);
	REQUIRE(r.has("127:i64")); // 128 bytes are not promised
}

TEST_CASE("a fact holds only where the assumption was made", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64, bool zext) -> i64 {
^b0(%0: i64, %1: bool):
  condbr %1, ^b1, ^b2
^b1:
  call #c2(%0, 7:i64)
  %4 = add %0, 1:i64
  br ^b3(%4)
^b2:
  %6 = add %0, 2:i64
  br ^b3(%6)
^b3(%8: i64):
  %9 = cmp.eq %0, 7:i64
  %10 = select %9, %8, 0:i64
  ret %10
}
)");
	INFO(r.text);
	REQUIRE(r.has("br ^b3(8:i64)"));
	REQUIRE(r.has("add %0, 2:i64"));
	REQUIRE(r.count(Op::Cmp) == 1);
	REQUIRE(r.count(Op::Select) == 1);
}

TEST_CASE("a code motion barrier: values before the assumption are still computed right", "[specialization][pass]") {
	// %2 is used before and after the assumption: only the use behind it may become the constant
	const auto r = run(R"(
func export @f : (i64, ptr) -> i64 {
^b0(%0: i64, %1: ptr):
  %2 = add %0, 1:i64
  store %1, %2
  call #c2(%2, 5:i64)
  %5 = add %2, 1:i64
  ret %5
}
)");
	INFO(r.text);
	REQUIRE(r.has("store %1, %2"));
	REQUIRE(r.has("ret 6:i64"));
}

TEST_CASE("facts of a loop header do not reach the entry of the loop", "[specialization][assume][pass]") {
	// the counter is assumed positive in the body only, so its test in the header stays
	const auto r = run(R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(%0, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = cmp.gt.s %2, 0:i64
  condbr %4, ^b2, ^b3
^b2:
  call #c3(%2, 1:i64, 1000:i64)
  %7 = cmp.gt.s %2, 0:i64
  %8 = cast.zext %7 : i64
  %9 = add %3, %8
  %10 = sub %2, 1:i64
  br ^b1(%10, %9)
^b3:
  ret %3
}
)");
	INFO(r.text);
	REQUIRE(r.count(Op::Cmp) == 1);
	REQUIRE(r.count(Op::CondBr) == 1);
	REQUIRE(r.has("add %3, 1:i64"));
}

TEST_CASE("an ordered float comparison has no negation", "[specialization][assume][pass]") {
	// !(x < y) does not say x >= y: one of them may be NaN
	const auto r = run(R"(
func export @f : (f64, f64) -> i64 {
^b0(%0: f64, %1: f64):
  %2 = cmp.lt.s %0, %1
  %3 = not %2
  call #c0(%3)
  %5 = cmp.ge.s %0, %1
  %6 = cmp.lt.s %0, %1
  %7 = select %5, 1:i64, 2:i64
  %8 = select %6, 10:i64, %7
  ret %8
}
)");
	INFO(r.text);
	REQUIRE(r.count(Op::Cmp) == 1);
	REQUIRE(r.has("cmp.ge"));
}

TEST_CASE("contradicting assumptions leave valid code", "[specialization][assume][pass]") {
	const auto r = run(R"(
func export @f : (i64) -> i64 {
^b0(%0: i64):
  call #c2(%0, 7:i64)
  call #c2(%0, 8:i64)
  call #c3(%0, 20:i64, 30:i64)
  %4 = cmp.eq %0, 8:i64
  condbr %4, ^b1, ^b2
^b1:
  ret 1:i64
^b2:
  ret 2:i64
}
)");
	REQUIRE(r.count(Op::Call) == 0);
}

TEST_CASE("landing pads see neither the facts behind their call nor calls that are gone", "[specialization][pass]") {
	const auto r = run(R"(
pointer #p0 = callee local 0x1234
pointer #p1 = thunk local 0x1238
callee #c5 = external #p0 : (i64) -> void
func export @f : (i64) -> i64 {
^b0(%0: i64):
  call #c5(%0) unwind ^b1 thunk #p1
  call #c2(%0, 7:i64)
  %3 = add %0, 1:i64
  ret %3
^b1 pad:
  call #c5(%0)
  resume
}
)");
	INFO(r.text);
	REQUIRE(r.module.blocks.size() == 2);
	REQUIRE(r.has("ret 8:i64"));
	REQUIRE(r.count(Op::Resume) == 1);
	REQUIRE_FALSE(r.has("#c5(7:i64)"));
}

TEST_CASE("a module without assumptions is not rewritten", "[specialization][assume][pass]") {
	auto parsed = nir::parse(R"(nir 1.0
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = add %0, 0:i64
  ret %1
}
)");
	REQUIRE(parsed.ok());
	specialization::AssumptionReport report;
	REQUIRE_FALSE(specialization::consumeAssumptions(*parsed.module, engine::Options {}, report).has_value());
}

// The interval arithmetic against pairs of i8 values, the bounds and some in between: the result of each operation lies
// in the fact that is derived for it.
TEST_CASE("a block argument that went makes the next one the same on all edges", "[specialization][assume][pass]") {
	// ^b2 goes, so %8 is %1; then %12 is, and then %14, which the loop only passes on to itself
	const auto r = run(R"(
func export @f : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  call #c2(%0, 7:i64)
  %3 = cmp.eq %0, 7:i64
  %4 = cmp.lt.s %1, 0:i64
  condbr %3, ^b1, ^b2
^b1:
  br ^b3(%1)
^b2:
  br ^b3(%0)
^b3(%8: i64):
  condbr %4, ^b4, ^b5
^b4:
  br ^b6(%8)
^b5:
  br ^b6(%1)
^b6(%12: i64):
  br ^b7(%12, 0:i64)
^b7(%14: i64, %15: i64):
  %16 = cmp.lt.s %15, %1
  condbr %16, ^b8, ^b9
^b8:
  %18 = add %15, 1:i64
  br ^b7(%14, %18)
^b9:
  %20 = add %14, %15
  ret %20
}
)");
	INFO(r.text);
	REQUIRE(r.report.foldedBranches == 1);
	REQUIRE(r.count(Op::BlockArg) == 3); // the two parameters and the counter of the loop
	REQUIRE(r.has("= add %1, %"));
}

TEST_CASE("a long chain of such block arguments is not swept once per link", "[specialization][assume][pass]") {
	// (the argument of a merge is the one of the merge before on one way and %1 on the other)
	const int merges = 20000;
	std::string text = "func export @f : (i64, i64) -> i64 {\n^b0(%0: i64, %1: i64):\n  call #c2(%0, 7:i64)\n"
	                   "  %3 = cmp.eq %0, 7:i64\n  %4 = cmp.lt.s %1, 0:i64\n  condbr %3, ^b1, ^b2\n^b1:\n"
	                   "  br ^b3(%1)\n^b2:\n  br ^b3(%0)\n^b3(%8: i64):\n";
	std::string last = "%8";
	for (int i = 0; i < merges; ++i) {
		const auto block = [&](int k) {
			return "^b" + std::to_string(4 + 3 * i + k);
		};
		const std::string argument = "%" + std::to_string(12 + 4 * i);
		text += "  condbr %4, " + block(0) + ", " + block(1) + "\n" + block(0) + ":\n  br " + block(2) + "(" + last +
		        ")\n" + block(1) + ":\n  br " + block(2) + "(%1)\n" + block(2) + "(" + argument + ": i64):\n";
		last = argument;
	}
	text += "  ret " + last + "\n}\n";
	auto module = parseWithHints(text);
	specialization::AssumptionReport report;
	const auto start = std::chrono::steady_clock::now();
	const auto result = specialization::consumeAssumptions(module, engine::Options {}, report);
	const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
	REQUIRE(result.has_value());
	// (a sweep per link takes far longer than this)
	REQUIRE(seconds.count() < 10.0);
	REQUIRE(std::count_if(result->insts.begin(), result->insts.end(),
	                      [](const nir::Inst& i) { return i.op == static_cast<uint16_t>(Op::BlockArg); }) == 2);
	requireValid(*result);
}

TEST_CASE("derived facts contain every result", "[specialization][assume][pass]") {
	using nir::TypeId;
	using specialization::Fact;
	const auto t = TypeId::I8;
	std::vector<Fact> facts;
	const int bounds[] = {-128, -127, -16, -1, 0, 1, 7, 8, 64, 127};
	for (int lo : bounds) {
		for (int hi : bounds) {
			if (lo <= hi) {
				facts.push_back(Fact::signedRange(lo, hi, t));
			}
		}
	}
	Fact aligned = Fact::any(t);
	aligned.trailingZeros = 3;
	facts.push_back(aligned.normalized(t));
	Fact nonZero = Fact::any(t);
	nonZero.nonZero = true;
	facts.push_back(nonZero.normalized(t));
	facts.push_back(Fact::unsignedRange(100, 200, t));
	facts.push_back(Fact::unsignedRange(250, 255, t));

	auto contains = [](const Fact& f, uint64_t bits, TypeId type) {
		const auto s = specialization::asSigned(bits, type);
		return !f.empty && s >= f.smin && s <= f.smax && bits >= f.umin && bits <= f.umax &&
		       (!f.nonZero || bits != 0) &&
		       (bits == 0 || static_cast<uint32_t>(std::countr_zero(bits)) >= f.trailingZeros);
	};
	std::vector<uint64_t> operands;
	for (uint64_t x = 0; x < 256; ++x) {
		if (x % 11 == 0 || x < 10 || x > 246 || (x > 125 && x < 131) || x == 16 || x == 64 || x == 240) {
			operands.push_back(x);
		}
	}
	size_t wrong = 0;
	auto expect = [&](bool ok, const std::string& what) {
		if (!ok && wrong++ < 5) {
			UNSCOPED_INFO(what);
		}
	};
	struct Case {
		Op op;
		uint8_t flags;
	};
	const Case cases[] = {{Op::Add, 0}, {Op::Sub, 0}, {Op::Mul, 0},  {Op::Div, 0}, {Op::Div, 1},
	                      {Op::Rem, 0}, {Op::Rem, 1}, {Op::BAnd, 0}, {Op::BOr, 0}, {Op::BXor, 0},
	                      {Op::Shl, 0}, {Op::Shr, 0}, {Op::Shr, 1}};
	for (const auto& a : facts) {
		for (const auto& b : facts) {
			for (const auto& c : cases) {
				const auto fact = specialization::binaryFact(c.op, c.flags, t, a, b);
				for (uint64_t x : operands) {
					if (!contains(a, x, t)) {
						continue;
					}
					for (uint64_t y : operands) {
						if (!contains(b, y, t)) {
							continue;
						}
						if (const auto bits = nir::semantics::evalBinary(c.op, c.flags, t, x, y)) {
							expect(contains(fact, *bits, t), "op " + std::to_string(int(c.op)) + "/" +
							                                     std::to_string(c.flags) + ": " + std::to_string(x) +
							                                     ", " + std::to_string(y));
						}
					}
				}
			}
		}
		for (uint64_t x = 0; x < 256; ++x) {
			if (!contains(a, x, t)) {
				continue;
			}
			for (auto kind : {nir::CastKind::Sext, nir::CastKind::Zext}) {
				const auto fact = specialization::castFact(kind, t, TypeId::I32, a);
				const auto bits = nir::semantics::evalCast(static_cast<uint8_t>(kind), x, t, TypeId::I32);
				expect(bits && contains(fact, *bits, TypeId::I32), "cast of " + std::to_string(x));
			}
		}
	}
	// truncation, from i16
	for (int lo = -700; lo <= 700; lo += 50) {
		for (int hi = lo; hi <= 700; hi += 50) {
			const auto from = Fact::signedRange(lo, hi, TypeId::I16);
			const auto fact = specialization::castFact(nir::CastKind::Trunc, TypeId::I16, t, from);
			for (int v = lo; v <= hi; ++v) {
				const auto bits = nir::semantics::canon(static_cast<uint64_t>(int64_t(v)), t);
				expect(contains(fact, bits, t), "trunc of " + std::to_string(v));
			}
		}
	}
	REQUIRE(wrong == 0);
}

namespace {

/// Runs the first function of a module of integer code. Nullopt if an assumption is violated or a division traps.
std::optional<uint64_t> evaluate(const nir::Module& m, const std::vector<uint64_t>& params) {
	const auto fn = nautilus::passes::decode(m, 0);
	const auto index = fn.blockIndex();
	std::vector<uint64_t> values(fn.nextUid, 0);
	auto get = [&](nir::Ref r) {
		return nir::isConstRef(r) ? m.consts.record(r).bits : values[r];
	};
	auto typeOf = [&](nir::Ref r) {
		if (nir::isConstRef(r)) {
			return static_cast<nir::TypeId>(m.consts.record(r).type);
		}
		for (const auto& block : fn.blocks) {
			for (const auto& mi : block.insts) {
				if (mi.uid == r) {
					return static_cast<nir::TypeId>(mi.inst.type);
				}
			}
		}
		return nir::TypeId::Void;
	};
	std::vector<uint64_t> incoming = params;
	uint32_t at = 0;
	for (;;) {
		uint32_t argument = 0;
		for (const auto& mi : fn.blocks[at].insts) {
			const auto& i = mi.inst;
			const auto type = static_cast<nir::TypeId>(i.type);
			auto jump = [&](uint32_t target, size_t first, uint32_t count) {
				incoming.clear();
				for (uint32_t k = 0; k < count; ++k) {
					incoming.push_back(get(mi.list[first + k]));
				}
				at = index[target];
			};
			switch (static_cast<Op>(i.op)) {
			case Op::BlockArg:
				values[mi.uid] = incoming.at(argument++);
				continue;
			case Op::Cmp:
				values[mi.uid] = nir::semantics::evalCompare(i.flags, get(i.a), get(i.b), typeOf(i.a));
				continue;
			case Op::Select:
				values[mi.uid] = (get(i.a) & 1) != 0 ? get(i.b) : get(i.c);
				continue;
			case Op::Not:
				values[mi.uid] = (get(i.a) & 1) ^ 1;
				continue;
			case Op::Cast:
				values[mi.uid] =
				    nir::semantics::evalCast(i.flags & nir::CAST_KIND_MASK, get(i.a), typeOf(i.a), type).value();
				continue;
			case Op::Call: {
				const auto a = get(mi.list[1]);
				const bool holds = i.a == 0   ? (a & 1) != 0
				                   : i.a == 2 ? a == get(mi.list[2])
				                   : i.a == 3 ? static_cast<int64_t>(a) >= static_cast<int64_t>(get(mi.list[2])) &&
				                                    static_cast<int64_t>(a) <= static_cast<int64_t>(get(mi.list[3]))
				                              : a != 0;
				if (!holds) {
					return std::nullopt;
				}
				continue;
			}
			case Op::Ret:
				return get(i.a);
			case Op::Br:
				jump(i.a, 1, mi.list[0]);
				break;
			case Op::CondBr:
				if ((get(i.a) & 1) != 0) {
					jump(i.b, 2, mi.list[1]);
				} else {
					jump(nir::condBrList(mi.list).falseBlock(), 4 + mi.list[1], nir::condBrList(mi.list).falseArgc());
				}
				break;
			default: {
				const auto bits = nir::semantics::evalBinary(static_cast<Op>(i.op), i.flags, type, get(i.a), get(i.b));
				if (!bits) {
					return std::nullopt;
				}
				values[mi.uid] = *bits;
				continue;
			}
			}
			break; // a jump
		}
	}
}

/// Random code over two `i8` parameters: arithmetic, assumptions and nested diamonds that meet in block arguments.
class ProgramGenerator {
public:
	explicit ProgramGenerator(uint32_t seed) : random_(seed) {
	}
	std::string generate() {
		out_ = "func export @f : (i8 sext, i8 sext) -> i8 sext {\n^b0(%0: i8, %1: i8):\n";
		bytes_ = {"%0", "%1"};
		body(14, 2);
		out_ += "  ret " + byte() + "\n}\n";
		numberBlocks();
		return out_;
	}

private:
	uint32_t below(uint32_t n) {
		return static_cast<uint32_t>(random_() % n);
	}
	std::string constant() {
		static const int values[] = {-128, -127, -8, -1, 0, 1, 2, 3, 4, 7, 8, 15, 16, 100, 127};
		return std::to_string(values[below(std::size(values))]) + ":i8";
	}
	std::string byte() {
		return below(4) == 0 ? constant() : bytes_[below(static_cast<uint32_t>(bytes_.size()))];
	}
	std::string emit(const std::string& text) {
		const auto name = "%" + std::to_string(next_++);
		out_ += "  " + name + " = " + text + "\n";
		return name;
	}
	std::string condition() {
		static const char* const compares[] = {"eq",   "ne",   "lt.s", "le.s", "gt.s",
		                                       "ge.s", "lt.u", "le.u", "gt.u", "ge.u"};
		const auto left = byte(), right = byte();
		auto c = emit(std::string("cmp.") + compares[below(std::size(compares))] + " " + left + ", " + right);
		if (below(4) == 0) {
			c = emit("not " + c);
		}
		if (below(4) == 0) {
			const auto other = condition();
			c = emit((below(2) == 0 ? "and " : "or ") + c + ", " + other);
		}
		return c;
	}
	/// The text form numbers blocks in the order they are defined in.
	void numberBlocks() {
		uint32_t number = 0;
		for (size_t line = 0; (line = out_.find("\n^@", line)) != std::string::npos;) {
			const auto label = out_.substr(line + 2, out_.find('@', line + 3) - line - 1);
			const auto name = "b" + std::to_string(++number);
			for (size_t use = 0; (use = out_.find(label, use)) != std::string::npos;) {
				out_.replace(use, label.size(), name);
			}
		}
	}
	void call(const std::string& text) {
		out_ += "  call " + text + "\n";
		++next_; // calls are numbered too
	}
	void body(int length, int depth) {
		static const char* const operations[] = {"add",   "sub",   "mul", "band",  "bor",   "bxor",  "div.s", "div.u",
		                                         "rem.s", "rem.u", "shl", "shr.s", "shr.u", "div.s", "rem.s"};
		for (int i = 0; i < length; ++i) {
			const auto kind = below(20);
			if (kind < 9) {
				std::string op = operations[below(std::size(operations))];
				if (op.starts_with("div") || op.starts_with("rem")) {
					const auto a = byte(), b = byte();
					bytes_.push_back(emit(op + ".checked " + a + ", " + b + " unwind caller"));
				} else {
					const auto a = byte(), b = byte();
					bytes_.push_back(emit(op + " " + a + ", " + b));
				}
			} else if (kind < 11) {
				const auto c = condition(), a = byte(), b = byte();
				bytes_.push_back(emit("select " + c + ", " + a + ", " + b));
			} else if (kind < 14) {
				call("#c0(" + condition() + ")");
			} else if (kind < 16) {
				const auto wide = emit("cast.sext " + bytes_[below(static_cast<uint32_t>(bytes_.size()))] + " : i64");
				const int lo = static_cast<int>(below(140)) - 128;
				const auto which = below(6);
				if (which == 0) {
					call("#c2(" + wide + ", " + std::to_string(lo) + ":i64)");
				} else if (which == 1) {
					call("#c4(" + wide + ")");
				} else {
					call("#c3(" + wide + ", " + std::to_string(lo) + ":i64, " +
					     std::to_string(lo + static_cast<int>(below(200))) + ":i64)");
				}
			} else if (kind == 16 && depth > 0) {
				const auto c = condition();
				const auto label = "@" + std::to_string(blocks_++);
				const auto one = label + "t@", two = label + "f@", join = label + "j@";
				out_ += "  condbr " + c + ", ^" + one + ", ^" + two + "\n";
				++next_;
				const auto outside = bytes_;
				for (const auto& side : {one, two}) {
					out_ += "^" + side + ":\n";
					body(4, depth - 1);
					out_ += "  br ^" + join + "(" + byte() + ")\n";
					++next_;
					bytes_ = outside;
				}
				const auto argument = "%" + std::to_string(next_++);
				out_ += "^" + join + "(" + argument + ": i8):\n";
				bytes_.push_back(argument);
			}
		}
	}

	std::mt19937 random_;
	std::string out_;
	std::vector<std::string> bytes_;
	uint32_t next_ = 2;
	uint32_t blocks_ = 0;
};

} // namespace

// Folding changes no result for an input that keeps every assumption.
TEST_CASE("folded random programs compute the same", "[specialization][assume][pass]") {
	const std::vector<uint64_t> inputs {0, 1, 2, 3, 7, 8, 16, 100, 126, 127, 128, 129, 200, 248, 254, 255};
	size_t compared = 0, folded = 0;
	for (uint32_t seed = 0; seed < 1500; ++seed) {
		const auto text = ProgramGenerator(seed).generate();
		INFO("seed " << seed << "\n" << text);
		const auto plain = parseWithHints(text);
		const auto r = run(text);
		folded += r.report.foldedValues + r.report.foldedBranches + r.report.reducedDivs + r.report.uncheckedDivs;
		INFO(r.text);
		for (const auto x : inputs) {
			for (const auto y : inputs) {
				if (const auto expected = evaluate(plain, {x, y})) {
					const auto actual = evaluate(r.module, {x, y});
					++compared;
					if (!actual || *actual != *expected) {
						INFO("f(" << x << ", " << y << ") is " << *expected << ", folded "
						          << (actual ? std::to_string(*actual) : "traps"));
						FAIL();
					}
				}
			}
		}
	}
	REQUIRE(compared > 10000);
	REQUIRE(folded > 1000);
}
