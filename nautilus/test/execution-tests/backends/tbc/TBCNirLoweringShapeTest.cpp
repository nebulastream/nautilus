#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/options.hpp"
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// Guards the quality of the bytecode that `tbc` on NIR emits for small loops: the interpreter pays for every
// instruction of the body, so each of these tests holds the exact code. A change that makes it shorter is welcome to
// update it.
#if defined(ENABLE_TBC_BACKEND)

namespace nautilus::compiler {

namespace {

constexpr const char* internalCallLoop = R"(nir 1.0
callee #c0 = internal @callee : (i64, i64) -> i64

func @callee : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = mul %0, 2:i64
  %3 = add %2, %1
  ret %3
}

func export @loop : (i32) -> i64 {
^b0(%0: i32):
  br ^b1(0:i32, 0:i64)
^b1(%2: i32, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = call #c0(%3, 1:i64)
  %7 = add %2, 1:i32
  br ^b1(%7, %6)
^b3:
  ret %3
}
)";

constexpr const char* externalCallLoop = R"(nir 1.0
pointer #p0 = callee symbol "rt_add"
callee #c0 = external #p0 : (i64, i64) -> i64 attrs(noUnwind)

func export @loop : (i32) -> i64 {
^b0(%0: i32):
  br ^b1(0:i32, 0:i64)
^b1(%2: i32, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = call #c0(%3, 1:i64)
  %7 = add %2, 1:i32
  br ^b1(%7, %6)
^b3:
  ret %3
}
)";

// sum += a[i] over an array of i32 with an i32 counter, as `val<int32_t*>` indexing traces it
constexpr const char* sumLoop = R"(nir 1.0
func export @loop : (ptr, i32) -> i32 {
^b0(%0: ptr, %1: i32):
  br ^b1(0:i32, 0:i32)
^b1(%3: i32, %4: i32):
  %5 = cmp.lt.s %3, %1
  condbr %5, ^b2, ^b3
^b2:
  %7 = cast.sext %3 : i64
  %8 = mul %7, 4:i64
  %9 = add %0, %8
  %10 = load %9 : i32
  %11 = add %4, %10
  %12 = add %3, 1:i32
  br ^b1(%12, %11)
^b3:
  ret %4
}
)";

// reads and writes a field at a constant offset in a loop with an unsigned 64-bit counter
constexpr const char* fieldLoop = R"(nir 1.0
func export @loop : (ptr, i64) -> void {
^b0(%0: ptr, %1: i64):
  br ^b1(0:i64)
^b1(%3: i64):
  %4 = cmp.lt.u %3, %1
  condbr %4, ^b2, ^b3
^b2:
  %6 = add %0, 16:i64
  %7 = load %6 : i64
  %8 = add %7, %3
  store %6, %8
  %10 = add %3, 1:i64
  br ^b1(%10)
^b3:
  ret
}
)";

int64_t dummyCallee(int64_t a, int64_t b) {
	return a + b;
}

struct Lowered {
	int64_t instructions;
	int64_t registers;
	std::string listing;
	std::unique_ptr<Executable> executable;
};

Lowered lowerToTbc(const char* text, const char* mode = "interp") {
	auto parsed = nir::parse(text);
	REQUIRE(parsed.ok());
	auto module = std::make_shared<nir::Module>(std::move(*parsed.module));

	engine::Options options;
	options.setOption("dump.after_tbc_generation", true);
	options.setOption("dump.console", false);
	options.setOption("tbc.mode", std::string(mode));
	const CompilationUnitID unitId = "tbc-nir-lowering-shape-test";
	DumpHandler dumpHandler(options, unitId);
	CompilationStatistics statistics;
	nirbackend::HostEnvironment host;
	host.resolveSymbol = [](std::string_view) -> void* {
		return reinterpret_cast<void*>(&dummyCallee);
	};
	nirbackend::CompileContext context {dumpHandler, options, &statistics, nullptr, host};
	const auto* backend = nirbackend::NirBackendRegistry::instance().find("tbc");
	REQUIRE(backend != nullptr);
	auto executable = backend->compile(module, context);
	REQUIRE(executable != nullptr);

	Lowered result;
	result.instructions = std::get<int64_t>(*statistics.find("tbc.instructions"));
	result.registers = std::get<int64_t>(*statistics.find("tbc.registers.max"));
	const auto& files = dumpHandler.getGeneratedFiles();
	REQUIRE(files.contains("after_tbc_generation"));
	const std::filesystem::path path = files.at("after_tbc_generation");
	std::ifstream in(path);
	std::stringstream buffer;
	buffer << in.rdbuf();
	result.listing = buffer.str();
	std::error_code ignored;
	std::filesystem::remove_all(path.parent_path(), ignored);
	result.executable = std::move(executable);
	return result;
}

bool contains(const std::string& text, const char* needle) {
	return text.find(needle) != std::string::npos;
}

// clamps to a threshold and counts, with an `if` whose arms are empty or compute one value
constexpr const char* ifLoop = R"(nir 1.0
func export @loop : (ptr, i64, i64) -> i64 {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %1
  condbr %6, ^b2, ^b5
^b2:
  %8 = mul %4, 8:i64
  %9 = add %0, %8
  %10 = load %9 : i64
  %11 = cmp.gt.s %10, %2
  condbr %11, ^b3, ^b4(%5)
^b3:
  %13 = add %5, 1:i64
  br ^b4(%13)
^b4(%15: i64):
  %16 = add %4, 1:i64
  br ^b1(%16, %15)
^b5:
  ret %5
}
)";

// y[i] = x[i] * y[i], whose two addresses share the scaled index
constexpr const char* twoArrays = R"(nir 1.0
func export @loop : (ptr, ptr, i32) -> void {
^b0(%0: ptr, %1: ptr, %2: i32):
  br ^b1(0:i32)
^b1(%4: i32):
  %5 = cmp.lt.s %4, %2
  condbr %5, ^b2, ^b3
^b2:
  %7 = cast.sext %4 : i64
  %8 = mul %7, 8:i64
  %9 = add %0, %8
  %10 = load %9 : f64
  %11 = add %1, %8
  %12 = load %11 : f64
  %13 = mul %10, %12
  store %11, %13
  %15 = add %4, 1:i32
  br ^b1(%15)
^b3:
  ret
}
)";

constexpr const char* narrowArithmetic = R"(nir 1.0
func export @narrow : (i16 sext, i16 sext) -> i64 {
^b0(%0: i16, %1: i16):
  %2 = cast.sext %0 : i32
  %3 = cast.sext %1 : i32
  %4 = mul %2, %3
  %5 = add %4, 1:i32
  %6 = add %5, 2:i32
  %7 = cast.trunc %6 : i16
  %8 = cast.sext %7 : i64
  ret %8
}
)";

constexpr const char* widenedSum = R"(nir 1.0
func export @loop : (ptr, i32) -> i64 {
^b0(%0: ptr, %1: i32):
  br ^b1(0:i32, 0:i64)
^b1(%3: i32, %4: i64):
  %5 = cmp.lt.s %3, %1
  condbr %5, ^b2, ^b3
^b2:
  %7 = cast.sext %3 : i64
  %8 = mul %7, 4:i64
  %9 = add %0, %8
  %10 = load %9 : i32
  %11 = cast.sext %10 : i64
  %12 = add %4, %11
  %13 = add %3, 1:i32
  br ^b1(%13, %12)
^b3:
  ret %4
}
)";

// while (i < n && a[i] == b[i])
constexpr const char* commonPrefix = R"(nir 1.0
func export @loop : (ptr, ptr, i32) -> i32 {
^b0(%0: ptr, %1: ptr, %2: i32):
  br ^b1(0:i32)
^b1(%4: i32):
  %5 = cmp.lt.s %4, %2
  %6 = cast.sext %4 : i64
  %7 = add %0, %6
  %8 = load %7 : i8
  %9 = add %1, %6
  %10 = load %9 : i8
  %11 = cmp.eq %8, %10
  %12 = and %5, %11
  condbr %12, ^b2, ^b3
^b2:
  %14 = add %4, 1:i32
  br ^b1(%14)
^b3:
  ret %4
}
)";

// if (x[i] >= 100 && x[i] < 900) sum += y[i], with the index computed ahead of the branch
constexpr const char* scanFilter = R"(nir 1.0
func export @loop : (ptr, ptr, i32) -> i64 {
^b0(%0: ptr, %1: ptr, %2: i32):
  br ^b1(0:i32, 0:i64)
^b1(%4: i32, %5: i64):
  %6 = cmp.lt.s %4, %2
  condbr %6, ^b2, ^b5
^b2:
  %8 = cast.sext %4 : i64
  %9 = mul %8, 8:i64
  %10 = add %0, %9
  %11 = load %10 : i64
  %12 = cmp.ge.s %11, 100:i64
  %13 = cmp.lt.s %11, 900:i64
  %14 = and %12, %13
  condbr %14, ^b3, ^b4(%5)
^b3:
  %16 = add %1, %9
  %17 = load %16 : i64
  %18 = add %5, %17
  br ^b4(%18)
^b4(%20: i64):
  %21 = add %4, 1:i32
  br ^b1(%21, %20)
^b5:
  ret %5
}
)";

// sum += m[i * cols + j] over j
constexpr const char* invariantLoop = R"(nir 1.0
func export @loop : (ptr, i64, i64) -> i64 {
^b0(%0: ptr, %1: i64, %2: i64):
  br ^b1(0:i64, 0:i64)
^b1(%4: i64, %5: i64):
  %6 = cmp.lt.s %4, %2
  condbr %6, ^b2, ^b3
^b2:
  %8 = mul %1, %2
  %9 = add %8, %4
  %10 = mul %9, 8:i64
  %11 = add %0, %10
  %12 = load %11 : i64
  %13 = add %5, %12
  %14 = add %4, 1:i64
  br ^b1(%14, %13)
^b3:
  ret %5
}
)";

constexpr const char* constantDivisions = R"(nir 1.0
func export @divide : (i64) -> i64 {
^b0(%0: i64):
  %1 = div.u %0, 8:i64
  %2 = rem.u %1, 10:i64
  ret %2
}
)";

} // namespace

TEST_CASE("tbc on NIR: a loop that calls a small function computes it in place") {
	const auto lowered = lowerToTbc(internalCallLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "0:\tMOV2 r1 = r3, r2 = r3\n"
	                                  "  2:\tCJMP_GE_i32 r1, r0 -> 7\n"
	                                  "  4:\tADDR_i64_x2 r2, r4, r2\n"
	                                  "  5:\tLOOP_LT_i32 r1, r0 step 1 -> 4\n"
	                                  "  7:\tRET r2\n"));
	// the callee may still be called from outside
	REQUIRE(contains(lowered.listing, "function callee (regs=3,"));
}

TEST_CASE("tbc on NIR: a loop that calls a native function is two instructions") {
	const auto lowered = lowerToTbc(externalCallLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "0:\tMOV2 r1 = r3, r2 = r3\n"
	                                  "  2:\tCJMP_GE_i32 r1, r0 -> 7\n"
	                                  "  4:\tCALLN_2 site0 -> r2\n"
	                                  "  5:\tLOOP_LT_i32 r1, r0 step 1 -> 4\n"
	                                  "  7:\tRET r2\n"));
}

TEST_CASE("tbc on NIR: a loop that sums up an array is two instructions") {
	const auto lowered = lowerToTbc(sumLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "0:\tMOV2 r2 = r4, r3 = r4\n"
	                                  "  2:\tCJMP_GE_i32 r2, r1 -> 7\n"
	                                  "  4:\tADDX_i32_i32 r3, r0, r2\n"
	                                  "  5:\tLOOP_LT_i32 r2, r1 step 1 -> 4\n"
	                                  "  7:\tRET r3\n"));
}

TEST_CASE("tbc on NIR: a constant offset and an unsigned comparison are part of the instruction that uses them") {
	const auto lowered = lowerToTbc(fieldLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "3:\tLOAD_off_i64 r4, r0, 16\n"
	                                  "  4:\tADD_i64 r4, r4, r2\n"
	                                  "  5:\tSTORE_off_i64 r0, r4, 16\n"
	                                  "  6:\tLOOP_LT_ui64 r2, r1 step 1 -> 3\n"));
	REQUIRE(lowered.instructions == 9);
}

TEST_CASE("tbc on NIR: a small if becomes a select") {
	const auto lowered = lowerToTbc(ifLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "SELECT_GT_i64"));
	// the test in front of the loop is the only other branch
	REQUIRE(contains(lowered.listing, "CJMP_GE_i64"));
	REQUIRE(contains(lowered.listing, "LOOP_LT_i64"));
	REQUIRE_FALSE(contains(lowered.listing, "CJMP_GT_i64"));
	REQUIRE_FALSE(contains(lowered.listing, "CJMP_LE_i64"));
	REQUIRE_FALSE(contains(lowered.listing, "JMP -> "));
}

TEST_CASE("tbc on NIR: an index that two arrays share is part of their loads and stores") {
	const auto lowered = lowerToTbc(twoArrays);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "LOADX_f64_i32"));
	REQUIRE(contains(lowered.listing, "STOREX_f64_i32"));
	REQUIRE_FALSE(contains(lowered.listing, "ADDR_"));
	REQUIRE_FALSE(contains(lowered.listing, "CAST_"));
}

TEST_CASE("tbc on NIR: a division by a power of two is a shift, by another constant one instruction") {
	const auto lowered = lowerToTbc(constantDivisions);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "SHR_ui64"));
	REQUIRE_FALSE(contains(lowered.listing, "DIV_ui64"));
	REQUIRE(contains(lowered.listing, "MOD_ui64"));
	REQUIRE(lowered.instructions == 3);
}

TEST_CASE(
    "tbc on NIR: arithmetic on 16 bits needs no casts, and constants that are added one after the other are one") {
	const auto lowered = lowerToTbc(narrowArithmetic);
	INFO(lowered.listing);
	REQUIRE_FALSE(contains(lowered.listing, "CAST_i16_i32"));
	REQUIRE_FALSE(contains(lowered.listing, "CAST_i32_i16"));
	REQUIRE(contains(lowered.listing, "ADD_imm_i32"));
	REQUIRE(contains(lowered.listing, ", 3\n"));
	REQUIRE(lowered.instructions == 4); // the multiplication, the addition, the cast of the result, the return
}

TEST_CASE("tbc on NIR: an i64 sum of i32 elements is one instruction per element") {
	const auto lowered = lowerToTbc(widenedSum);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "ADDX_i32to64_i32"));
	REQUIRE_FALSE(contains(lowered.listing, "LOADX_"));
}

TEST_CASE("tbc on NIR: a range check is one comparison, and an index folds into a load of another block") {
	const auto lowered = lowerToTbc(scanFilter);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "4:\tLOADX_i64_i32 r6, r0, r3\n"
	                                  "  5:\tADD_imm_i64 r7, r6, -100\n"
	                                  "  6:\tCJMP_GT_ui64 r7, r8 -> 9\n"
	                                  "  8:\tADDX_i64_i32 r4, r1, r3\n"
	                                  "  9:\tLOOP_LT_i32 r3, r2 step 1 -> 4\n"));
}

TEST_CASE("tbc on NIR: a product that does not change in a loop is computed ahead of it") {
	const auto lowered = lowerToTbc(invariantLoop);
	INFO(lowered.listing);
	REQUIRE(contains(lowered.listing, "0:\tMUL_i64 r5, r1, r2\n"
	                                  "  1:\tMOV2 r3 = r6, r4 = r6\n"
	                                  "  3:\tCJMP_GE_i64 r3, r2 -> 9\n"
	                                  "  5:\tADD_i64 r7, r5, r3\n"
	                                  "  6:\tADDX_i64_i64 r4, r0, r7\n"
	                                  "  7:\tLOOP_LT_i64 r3, r2 step 1 -> 5\n"));
}

#ifdef ENABLE_TBC_JIT
// what is different for stitched code: no instructions that only save dispatches, but no slow machine instructions
// either
TEST_CASE("tbc on NIR: the copy-and-patch mode has its own loop counters, conditions and divisions") {
	if (!tbc::jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	const auto sum = lowerToTbc(sumLoop, "jit");
	INFO(sum.listing);
	REQUIRE(contains(sum.listing, "4:\tADDX_i32_i64 r3, r0, r2\n"
	                              "  5:\tADD_imm_i64 r2, r2, 1\n"
	                              "  6:\tCJMP_LT_i32 r2, r1 -> 4\n"));
	// a loop that ends where either of two conditions fails has a jump for each
	const auto prefix = lowerToTbc(commonPrefix, "jit");
	INFO(prefix.listing);
	REQUIRE(contains(prefix.listing, "CJMP_GE_i32"));
	REQUIRE(contains(prefix.listing, "CJMP_NE_i32"));
	REQUIRE_FALSE(contains(prefix.listing, "AND_b"));
	const auto divisions = lowerToTbc(constantDivisions, "jit");
	INFO(divisions.listing);
	REQUIRE(contains(divisions.listing, "MULHI_ui64"));
	REQUIRE_FALSE(contains(divisions.listing, "MOD_ui64"));
}
#endif

// A branch that is not taken may continue at an offset of 16 bits; the calls below become far more code than that.
TEST_CASE("tbc on NIR: a loop full of inlined calls is longer than a short offset") {
	std::stringstream text;
	text << "nir 1.0\ncallee #c0 = internal @leaf : (i64) -> i64\n\nfunc @leaf : (i64) -> i64 {\n^b0(%0: i64):\n"
	     << "  %1 = cmp.lt.s %0, 1000000:i64\n";
	int next = 2;
	for (; next < 24; ++next) {
		text << "  %" << next << " = select %1, %" << (next == 2 ? 0 : next - 1) << ", 7:i64\n";
	}
	text << "  ret %" << next - 1 << "\n}\n\nfunc export @loop : (i64, ptr) -> i64 {\n^b0(%0: i64, %1: ptr):\n"
	     << "  %2 = cmp.lt.s %0, 100:i64\n  condbr %2, ^b1, ^b2\n^b1:\n";
	next = 4;
	for (int calls = 0; calls < 900; ++calls) {
		text << "  %" << next++ << " = call #c0(%0)\n";
	}
	// (*%1 counts, so that the edges have no moves; another block follows, so that both targets are far away)
	const int old = next, count = next + 1, test = next + 3;
	text << "  %" << old << " = load %1 : i64\n  %" << count << " = add %" << old << ", 1:i64\n  store %1, %" << count
	     << "\n  %" << test << " = cmp.ge.s %" << count << ", 3:i64\n  condbr %" << test
	     << ", ^b3, ^b1\n^b2:\n  store %1, 5:i64\n  br ^b3\n^b3:\n  %" << test + 4 << " = load %1 : i64\n  ret %"
	     << test + 4 << "\n}\n";
	const auto module = text.str();
	std::vector<const char*> modes = {"interp"};
#ifdef ENABLE_TBC_JIT
	if (tbc::jit::jitRuntimeAvailable()) {
		modes.push_back("jit");
	}
#endif
	for (const char* mode : modes) {
		const auto lowered = lowerToTbc(module.c_str(), mode);
		INFO(mode << " " << lowered.instructions);
		REQUIRE(lowered.instructions > 33000);
		auto loop = lowered.executable->getInvocableMember<int64_t, int64_t, int64_t*>("loop");
		int64_t counter = 0;
		REQUIRE(loop(1, &counter) == 3);
		REQUIRE(loop(100, &counter) == 5);
	}
}

} // namespace nautilus::compiler

#endif
