// The loop vectorizer and the legalizer of vector operations against the reference evaluator: the vectorized module
// must leave the same bytes in memory and return the same value as the original, for inputs whose ranges overlap too.
#include "common/VectorEval.hpp"
#include "common/VectorKernels.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "vector/VectorPasses.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <numeric>

using namespace nautilus;
using namespace nautilus::nir;
using simd::VectorTarget;
using testing::KernelInput;
using testing::VectorKernel;

namespace {

Module parseOk(std::string text) {
	const auto address = std::to_string(reinterpret_cast<uintptr_t>(&testing::mixBits));
	if (const auto at = text.find(" MIX"); at != std::string::npos) {
		text.replace(at + 1, 3, address);
	}
	text = testing::numbered(text);
	auto r = parse(text);
	std::string all = r.error ? r.error->str() + "\n" : "";
	for (auto& d : r.verifierDiagnostics) {
		all += d.str() + "\n";
	}
	INFO(text << all);
	REQUIRE(r.ok());
	return std::move(*r.module);
}

/// Runs one pass and requires a valid result that survives the text form.
std::optional<Module> apply(std::unique_ptr<passes::Pass> pass, const Module& in, std::string* notes = nullptr) {
	engine::Options options;
	passes::PassContext context {options};
	std::vector<std::string> lines;
	context.notes = &lines;
	auto out = pass->run(in, context);
	if (notes != nullptr) {
		for (const auto& l : lines) {
			*notes += l + "\n";
		}
	}
	if (out) {
		std::string all;
		for (auto& d : verify(*out)) {
			all += d.str() + "\n";
		}
		INFO(all << print(*out));
		REQUIRE(all.empty());
		auto again = parse(print(*out));
		REQUIRE(again.ok());
		REQUIRE(print(*again.module) == print(*out));
	}
	return out;
}

VectorTarget target(VectorTarget::Isa isa) {
	VectorTarget t;
	t.isa = isa;
	switch (isa) {
	case VectorTarget::Isa::Neon:
		t.bytes = 16;
		break;
	case VectorTarget::Isa::Avx2:
		t.bytes = 32;
		break;
	default:
		t.bytes = 64;
		break;
	}
	return t;
}

void compare(const VectorKernel& kernel, const Module& original, const Module& changed, int runs) {
	std::mt19937_64 random(7);
	const auto result = nir::typeOf(original.signatures[original.functions[0].signature].result);
	for (int run = 0; run < runs; ++run) {
		KernelInput input(kernel, random, !kernel.noOverlap && run % 3 == 0);
		const auto before = input.memory;
		const uint64_t want = test::Evaluator(original).call("kernel", input.args);
		const auto after = input.memory;
		// (in place: the arguments point into the memory)
		std::copy(before.begin(), before.end(), input.memory.begin());
		const uint64_t got = test::Evaluator(changed).call("kernel", input.args);
		INFO("run " << run);
		REQUIRE((want == got || (result == TypeId::F64 && testing::sameWord(want, got))));
		REQUIRE(std::equal(after.begin(), after.end(), input.memory.begin(), testing::sameWord));
	}
}

} // namespace

TEST_CASE("vectorized loops compute what the original loops do", "[nir][vectorize]") {
	using Isa = VectorTarget::Isa;
	const auto isa = GENERATE(Isa::Avx512, Isa::Avx2, Isa::Neon);
	for (const auto& kernel : testing::vectorKernels()) {
		DYNAMIC_SECTION(kernel.name << " isa " << int(isa)) {
			const auto m = parseOk(kernel.body);
			simd::VectorizeConfig config;
			config.target = target(isa);
			config.noOverlap = config.groupUpdates = kernel.noOverlap;
			std::string notes;
			const auto vectorized = apply(simd::makeVectorizePass(config), m, &notes);
			INFO(notes);
			CHECK(notes.find(kernel.note) != std::string::npos);
			REQUIRE(vectorized.has_value() == kernel.vectorized);
			if (!vectorized) {
				continue;
			}
			INFO(print(*vectorized));
			compare(kernel, m, *vectorized, 150);
			// what the target lacks in scalar code, and all of it for a target without vectors
			if (const auto legal = apply(simd::makeLegalizeVectorsPass(config.target), *vectorized)) {
				INFO(print(*legal));
				compare(kernel, m, *legal, 60);
				REQUIRE_FALSE(apply(simd::makeLegalizeVectorsPass(config.target), *legal).has_value());
			}
			const auto scalar = apply(simd::makeLegalizeVectorsPass(VectorTarget {}), *vectorized);
			REQUIRE(scalar.has_value());
			for (const auto& inst : scalar->insts) {
				REQUIRE_FALSE(simd::isVectorOp(inst.op));
			}
			INFO(print(*scalar));
			compare(kernel, m, *scalar, 60);
		}
	}
}

TEST_CASE("what the author of a loop said about it decides for that loop", "[nir][vectorize]") {
	const auto& kernels = testing::vectorKernels();
	const auto named = [&](std::string_view name) {
		const auto it = std::find_if(kernels.begin(), kernels.end(), [&](const auto& k) { return k.name == name; });
		REQUIRE(it != kernels.end());
		return *it;
	};
	// a loop over the rows in a loop that runs twice
	const auto nested = named("nested");
	const std::string outer = "^b1(%j: i64, %k: i64)", inner = "^b2(%i: i64, %l: i64, %p: ptr)";
	const auto saying = [&](const std::string& label, const std::string& attributes) {
		auto text = nested.body;
		const auto at = text.find(label + ":");
		REQUIRE(at != std::string::npos);
		return parseOk(text.insert(at + label.size(), attributes));
	};
	const auto plain = parseOk(nested.body);
	simd::VectorizeConfig config;
	config.target = target(VectorTarget::Isa::Avx2);
	const auto run = [&](const Module& m, std::string& notes) {
		notes.clear();
		return apply(simd::makeVectorizePass(config), m, &notes);
	};
	std::string notes;

	SECTION("a loop that is to stay scalar stays scalar") {
		REQUIRE(run(plain, notes).has_value());
		CHECK_FALSE(run(saying(inner, " loop(novectorize)"), notes).has_value());
		CHECK(notes == "vectorize: @kernel loop ^b2: not vectorized: its author keeps it scalar\n");
		config.everyLoop = false;
		CHECK_FALSE(run(saying(inner, " loop(novectorize)"), notes).has_value());
		CHECK(notes.find("its author keeps it scalar") != std::string::npos);
		config.everyLoop = true;
		// said about the loop around it, it is not said about this one
		CHECK(run(saying(outer, " loop(novectorize)"), notes).has_value());
	}
	SECTION("without simd.vectorize only a loop that asks is a candidate") {
		config.everyLoop = false;
		CHECK_FALSE(run(plain, notes).has_value());
		CHECK(notes.empty());
		CHECK_FALSE(run(saying(inner, " loop(nooverlap, unroll 2)"), notes).has_value());
		CHECK_FALSE(run(saying(outer, " loop(vectorize)"), notes).has_value());
		CHECK(notes.empty());
		const auto asked = saying(inner, " loop(vectorize, unroll 4)");
		const auto vectorized = run(asked, notes);
		REQUIRE(vectorized.has_value());
		CHECK(notes.find(": vectorized, ") != std::string::npos);
		CHECK(notes.find("overlap checks") != std::string::npos);
		compare(nested, asked, *vectorized, 60);
		// the loop that does the last rows has no wishes: they were about the loop that is the vector loop now
		CHECK(print(*vectorized).find(" loop(") == std::string::npos);
	}
	SECTION("a promise about one loop is simd.vectorize.noOverlap for it") {
		const auto promised = saying(inner, " loop(vectorize, nooverlap)");
		const auto vectorized = run(promised, notes);
		REQUIRE(vectorized.has_value());
		CHECK(notes.find(": vectorized, ") != std::string::npos);
		CHECK(notes.find("overlap checks") == std::string::npos);
		auto kept = nested;
		kept.noOverlap = true; // inputs that keep the promise
		compare(kept, promised, *vectorized, 60);
		// the promise still holds for the loop that is left
		const auto text = print(*vectorized);
		const auto at = text.find(" loop(");
		REQUIRE(at != std::string::npos);
		CHECK(text.compare(at, 17, " loop(nooverlap):") == 0);
		CHECK(text.find(" loop(", at + 1) == std::string::npos);
	}
	SECTION("the promise is enough for the updates of groups") {
		const auto groups = named("groupUpdates");
		auto m = parseOk(groups.body);
		config.groupUpdates = true;
		CHECK_FALSE(run(m, notes).has_value());
		// (on every block: on one that is no header the word means nothing)
		for (auto& block : m.blocks) {
			block.loop = nir::LOOP_NO_OVERLAP;
		}
		const auto vectorized = run(m, notes);
		REQUIRE(vectorized.has_value());
		CHECK(notes.find("group update") != std::string::npos);
		compare(groups, m, *vectorized, 60);
	}
}

TEST_CASE("random loops compute what they did before", "[nir][vectorize]") {
	const char* wanted = std::getenv("NAUTILUS_VECTORIZE_LOOPS"); // more of them for a long run
	const uint64_t loops = wanted != nullptr ? std::strtoull(wanted, nullptr, 10) : 400;
	const std::array targets = {VectorTarget::Isa::Avx512, VectorTarget::Isa::Avx2, VectorTarget::Isa::Neon};
	uint64_t vectorizedLoops = 0;
	for (uint64_t seed = 0; seed < loops; ++seed) {
		const auto kernel = testing::RandomKernel(seed).make();
		INFO("seed " << seed << "\n" << kernel.body);
		const auto m = parseOk(kernel.body);
		simd::VectorizeConfig config;
		config.target = target(targets[seed % targets.size()]);
		const auto vectorized = apply(simd::makeVectorizePass(config), m, nullptr);
		if (!vectorized) {
			continue;
		}
		++vectorizedLoops;
		INFO(print(*vectorized));
		compare(kernel, m, *vectorized, 12);
		if (const auto legal = apply(simd::makeLegalizeVectorsPass(config.target), *vectorized)) {
			INFO(print(*legal));
			compare(kernel, m, *legal, 6);
		}
		const auto scalar = apply(simd::makeLegalizeVectorsPass(VectorTarget {}), *vectorized);
		REQUIRE(scalar.has_value());
		compare(kernel, m, *scalar, 6);
	}
	INFO(vectorizedLoops << " of " << loops << " loops were vectorized");
	REQUIRE(vectorizedLoops > loops / 3);
	SUCCEED();
}

namespace {

/// A row that reads (l) and writes (s, x) columns of 32-bit values, in this order. They start as many bytes behind
/// `%a`, and the written ones, if `known` is false, another `%d` bytes that the pass does not know.
std::string neighbours(const char* order, bool known, int64_t writeAt, int64_t alsoAt) {
	const auto address = [](const std::string& name, const char* base, int64_t at) {
		return "  %" + name + "0 = add " + base + ", " + std::to_string(at) + ":i64\n  %" + name + " = add %" + name +
		       "0, %o\n";
	};
	std::string body = "  %o = mul %i, 4:i64\n" + address("r", "%a", 0) + address("w", known ? "%a" : "%b", writeAt) +
	                   address("x", known ? "%a" : "%b", alsoAt);
	for (const char* c = order; *c != 0; ++c) {
		body += *c == 'l'   ? "  %v = load %r : i32\n  %t = add %s, %v\n"
		        : *c == 's' ? "  store %w, %ii\n"
		                    : "  %y = bxor %ii, 77:i32\n  store %x, %y\n";
	}
	return R"(nir 1.0
func export @kernel : (ptr, i64, i64) -> i32 {
^b0(%a: ptr, %n: i64, %d: i64):
  %b = add %a, %d
  br ^b1(0:i64, 0:i32)
^b1(%i: i64, %s: i32):
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^out
^b2:
  %ii = cast.trunc %i : i32
)" + body + R"(  %next = add %i, 1:i64
  br ^b1(%next, %t)
^out:
  ret %s
}
)";
}

} // namespace

TEST_CASE("a step keeps the order of accesses to the same bytes", "[nir][vectorize]") {
	// every distance at which two rows of a step can meet, known to the pass or only when the loop runs
	const auto isa = GENERATE(VectorTarget::Isa::Avx512, VectorTarget::Isa::Neon);
	const char* order = GENERATE("ls", "sl", "lsx", "sxl", "slx");
	simd::VectorizeConfig config;
	config.target = target(isa);
	const int64_t lanes = config.target.bytes / 4, reach = 4 * lanes + 6;
	uint32_t vectorized = 0, refused = 0;
	for (int64_t distance = -reach; distance <= reach; ++distance) {
		for (const bool known : {true, false}) {
			if (known && distance % 2 != 0) {
				continue;
			}
			const auto m = parseOk(neighbours(order, known, known ? distance : 0, known ? 2 * distance : -12));
			std::string notes;
			const auto changed = apply(simd::makeVectorizePass(config), m, &notes);
			(changed ? vectorized : refused) += known ? 1 : 0;
			REQUIRE((changed.has_value() || known));
			if (!changed) {
				CHECK((notes.find("a row depends on one that the same step does") != std::string::npos ||
				       notes.find("reads back what the row has stored") != std::string::npos));
				continue;
			}
			std::vector<uint8_t> before(1024), first, second;
			std::iota(before.begin(), before.end(), uint8_t(1));
			const auto run = [&](const Module& module, std::vector<uint8_t>& memory) {
				memory = before;
				const std::vector<uint64_t> args {reinterpret_cast<uint64_t>(memory.data() + 300),
				                                  static_cast<uint64_t>(3 * lanes + 2),
				                                  static_cast<uint64_t>(known ? 0 : distance)};
				return test::Evaluator(module).call("kernel", args);
			};
			const auto want = run(m, first), got = run(*changed, second);
			INFO("distance " << distance << " known " << known << " order " << order << "\n"
			                 << notes << print(*changed));
			REQUIRE(want == got);
			REQUIRE(first == second);
		}
	}
	// (a loop that reads ahead of what it writes, or far behind, is one)
	REQUIRE(vectorized > 0);
	REQUIRE(refused > 0);
}

namespace {

/// `sum += a[i] * b[i]` or `out[k++] = i` for the rows with `c[i] < bound`, and what the branch says about them.
std::string filtered(bool sum, const std::string& probability) {
	const std::string row = sum ? "  %pa = add %a, %o\n  %pb = add %b, %o\n  %x = load %pa : f64\n"
	                              "  %y = load %pb : f64\n  %xy = mul %x, %y\n  %s2 = add %s, %xy\n"
	                              "  br ^next(%k, %s2)\n"
	                            : "  %ko = mul %k, 8:i64\n  %p = add %a, %ko\n  store %p, %i\n"
	                              "  %k2 = add %k, 1:i64\n  br ^next(%k2, %s)\n";
	return R"(nir 1.0
func export @kernel : (ptr, ptr, ptr, i64, i64) -> )" +
	       std::string(sum ? "f64" : "i64") + R"( {
^b0(%c: ptr, %a: ptr, %b: ptr, %n: i64, %bound: i64):
  br ^b1(0:i64, 0:i64, 0.0:f64)
^b1(%i: i64, %k: i64, %s: f64):
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^out
^b2:
  %o = mul %i, 8:i64
  %pc = add %c, %o
  %v = load %pc : i64
  %t = cmp.lt.s %v, %bound
  condbr %t, ^keep, ^next(%k, %s))" +
	       probability + "\n^keep:\n" + row + R"(^next(%k3: i64, %s3: f64):
  %i2 = add %i, 1:i64
  br ^b1(%i2, %k3, %s3)
^out:
  ret )" + (sum ? "%s\n}\n" : "%k\n}\n");
}

} // namespace

TEST_CASE("a step without a row is left early where that pays", "[nir][vectorize]") {
	struct Case {
		bool sum;
		const char* probability;
		bool skips;
	};
	// what is behind the filter of an ordered sum costs more than the branches of the original loop; an append is cheap
	const auto c = GENERATE(Case {true, "", true}, Case {true, " prob 0.5", true}, Case {true, " prob 0.001", true},
	                        Case {true, " prob 0.2", false}, Case {true, " prob 0.9", false}, Case {false, "", false},
	                        Case {false, " prob 0.001", true}, Case {false, " prob 0.9", false});
	const auto isa = GENERATE(VectorTarget::Isa::Avx512, VectorTarget::Isa::Avx2);
	const testing::VectorKernel kernel {
	    "filtered", {testing::Arg::I64, testing::Arg::F64, testing::Arg::F64, testing::Arg::Rows, testing::Arg::Bound},
	    "",         false,
	    true,       filtered(c.sum, c.probability)};
	const auto m = parseOk(kernel.body);
	simd::VectorizeConfig config;
	config.target = target(isa);
	std::string notes;
	const auto changed = apply(simd::makeVectorizePass(config), m, &notes);
	INFO(notes << c.probability);
	REQUIRE(changed.has_value());
	CHECK((notes.find("skips steps without a row") != std::string::npos) == c.skips);
	INFO(print(*changed));
	compare(kernel, m, *changed, 150);
}

namespace {

/// A counted loop whose rows add 1 under `depth` filters in each other, with a branch at every join.
std::string nestedFilters(uint32_t depth) {
	const auto n = [](uint32_t k) {
		return std::to_string(k);
	};
	std::string text = "  %o = mul %i, 8:i64\n  %p = add %a, %o\n  %v = load %p : i64\n  br ^f0\n";
	for (uint32_t k = 0; k < depth; ++k) {
		text += "^f" + n(k) + ":\n  %c" + n(k) + " = cmp.gt.s %v, " + n(k) + ":i64\n  condbr %c" + n(k) + ", ^f" +
		        n(k + 1) + ", ^j" + n(k) + "(%s)\n";
	}
	text += "^f" + n(depth) + ":\n  %one = add %s, 1:i64\n  br ^j" + n(depth - 1) + "(%one)\n";
	for (uint32_t k = depth; k-- > 0;) {
		const std::string next = k == 0 ? "^latch(%s0)" : "^j" + n(k - 1) + "(%s" + n(k) + ")";
		text += "^j" + n(k) + "(%s" + n(k) + ": i64):\n  %d" + n(k) + " = cmp.lt.s %v, " + n(2 * k) +
		        ":i64\n  condbr %d" + n(k) + ", ^y" + n(k) + ", ^z" + n(k) + "\n^y" + n(k) +
		        ":\n  store %p, 1:i64\n  br " + next + "\n^z" + n(k) + ":\n  store %p, 0:i64\n  br " + next + "\n";
	}
	return text;
}

std::string counted(const std::string& name, const std::string& body) {
	return "func export @" + name + R"( : (ptr, i64) -> i64 {
^b0(%a: ptr, %n: i64):
  br ^b1(0:i64, 0:i64)
^b1(%i: i64, %s: i64):
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^out
^b2:
)" + body + R"(^latch(%t: i64):
  %next = add %i, 1:i64
  br ^b1(%next, %t)
^out:
  ret %s
}
)";
}

} // namespace

TEST_CASE("loops that go lane by lane are left alone where that is slow", "[nir][vectorize]") {
	// on NEON: the filter alone is fast, what it guards is not
	const std::pair<const char*, bool> bodies[] = {
	    {"  %p = mul %i, 4:i64\n  %q = add %a, %p\n  %v = load %q : i32\n  %c = cmp.lt.s %v, 7:i32\n"
	     "  %one = cast.zext %c : i64\n  %u = add %s, %one\n  br ^latch(%u)\n",
	     true},
	    {"  %p = mul %i, 4:i64\n  %q = add %a, %p\n  %v = load %q : i32\n  %c = cmp.lt.s %v, 7:i32\n"
	     "  condbr %c, ^yes, ^latch(%s)\n^yes:\n  %p2 = mul %i, 8:i64\n  %q2 = add %a, %p2\n"
	     "  %w = load %q2 : i64\n  %t1 = add %s, %w\n  br ^latch(%t1)\n",
	     false}};
	for (const auto& [body, vectorized] : bodies) {
		const auto m = parseOk("nir 1.0\n" + counted("f", body));
		for (const bool slow : {false, true}) {
			simd::VectorizeConfig config;
			config.target = target(VectorTarget::Isa::Neon);
			config.target.slowLanes = slow;
			std::string notes;
			const auto changed = apply(simd::makeVectorizePass(config), m, &notes);
			INFO(notes);
			CHECK(changed.has_value() == (vectorized || !slow));
			CHECK((notes.find("lane by lane") != std::string::npos) == !changed.has_value());
		}
	}
}

TEST_CASE("filtered sums that LLVM vectorizes better are left to it", "[nir][vectorize]") {
	// (the values and the sum have one width, or two)
	for (const bool wideSum : {false, true}) {
		const std::string t = wideSum ? "i64" : "i32";
		const auto m = parseOk("nir 1.0\nfunc export @f : (ptr, i64) -> " + t + R"( {
^b0(%a: ptr, %n: i64):
  br ^b1(0:i64, 0:)" + t + R"()
^b1(%i: i64, %s: )" + t + R"():
  %more = cmp.lt.s %i, %n
  condbr %more, ^b2, ^out
^b2:
  %p = mul %i, 4:i64
  %q = add %a, %p
  %v = load %q : i32
  %c = cmp.lt.s %v, 7:i32
  condbr %c, ^yes, ^latch(%s)
^yes:
)" + (wideSum ? "  %w = cast.sext %v : i64\n  %u = add %s, %w\n" : "  %u = add %s, %v\n") +
		                       R"(  br ^latch(%u)
^latch(%x: )" + t + R"():
  %next = add %i, 1:i64
  br ^b1(%next, %x)
^out:
  ret %s
}
)");
		simd::VectorizeConfig config;
		config.target = target(VectorTarget::Isa::Llvm);
		config.target.vectorizesItself = true;
		std::string notes;
		const auto changed = apply(simd::makeVectorizePass(config), m, &notes);
		INFO(notes);
		CHECK(changed.has_value() == wideSum);
		CHECK((notes.find("one width") != std::string::npos) != wideSum);
	}
}

TEST_CASE("the code of a vectorized loop grows with the loop", "[nir][vectorize]") {
	simd::VectorizeConfig config;
	config.target = target(VectorTarget::Isa::Avx512);
	std::array<size_t, 2> sizes {};
	for (size_t i = 0; i < sizes.size(); ++i) {
		const auto m = parseOk("nir 1.0\n" + counted("f", nestedFilters(i == 0 ? 10 : 20)));
		std::string notes;
		const auto changed = apply(simd::makeVectorizePass(config), m, &notes);
		INFO(notes);
		REQUIRE(changed.has_value());
		sizes[i] = changed->insts.size();
	}
	REQUIRE(sizes[1] < 3 * sizes[0]);
}
