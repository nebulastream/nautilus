#include <catch2/catch_all.hpp>
#include <nautilus/config.hpp>

// White-box tests for the tbc copy-and-patch JIT: hand-built TBCPrograms
// stitched and executed directly, covering machinery that user-level kernels
// cannot reach — the helper exception bridge (a VM stack overflow during an
// internal CALL must surface as the same RuntimeException the interpreter
// throws, carried across stitched frames via VMContext::pendingException and
// rethrown by the entry shim) and basic stream-level opcode sanity.
#ifdef ENABLE_TBC_JIT

#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include "nautilus/compiler/backends/tbc/TBCInterpreter.hpp"
#include "nautilus/compiler/backends/tbc/TBCOpcodes.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace nautilus::compiler::tbc {

namespace {

Instr instr(Op op, uint16_t a = 0, uint16_t b = 0, uint16_t c = 0) {
	return Instr {opIndex(op), a, b, c};
}

/// A program whose entry function computes ((7 + 7) * 3) via MOV_imm /
/// ADD_i64 / MUL_imm and returns it: exercises immediate patching, register
/// operands, and RET_VALUE on a hand-authored stream.
std::shared_ptr<TBCProgram> makeArithmeticProgram() {
	auto program = std::make_shared<TBCProgram>();
	auto& fn = program->functions.emplace_back();
	fn.name = "main";
	fn.returnType = Type::i64;
	fn.regSlots = 2;
	fn.frameSlots = 3 + fn.regSlots;
	fn.initImage.assign(fn.regSlots, 0);
	fn.code = {
	    instr(Op::MOV_imm_i64, 0, 0, 7), // r0 = 7
	    instr(Op::ADD_i64, 1, 0, 0),     // r1 = r0 + r0
	    instr(Op::MUL_imm_i64, 1, 1, 3), // r1 = r1 * 3
	    instr(Op::RET, 1),
	};
	program->functionIndex["main"] = 0;
	return program;
}

/// Entry function CALLs a callee whose frame can never fit on the VM stack,
/// so the stack check of the callee fails inside stitched code.
std::shared_ptr<TBCProgram> makeOverflowProgram() {
	auto program = std::make_shared<TBCProgram>();
	program->functions.resize(2);

	auto& main = program->functions[0];
	main.name = "main";
	main.returnType = Type::i64;
	main.regSlots = 1;
	main.frameSlots = 3 + main.regSlots;
	main.initImage.assign(main.regSlots, 0);
	main.code = {
	    instr(Op::CALL, 0, 1, 0), // r0 = call functions[1] via callsites[0]
	    instr(Op::RET, 0),
	};

	auto& huge = program->functions[1];
	huge.name = "huge";
	huge.returnType = Type::i64;
	huge.regSlots = 1;
	// Larger than any realistic VM stack: pushFrame's bounds check must
	// throw before touching the frame.
	huge.frameSlots = 1u << 30;
	huge.initImage.assign(huge.regSlots, 0);
	huge.code = {instr(Op::RET, kNoReg)};

	auto& site = program->callsites.emplace_back();
	site.internalFnIdx = 1;
	site.returnType = Type::i64;

	program->functionIndex["main"] = 0;
	program->functionIndex["huge"] = 1;
	return program;
}

// ---- every opcode against the interpreter ---------------------------------------------------------------------------

/// Where the stitcher keeps the operands of the instruction under test. It is steered by what else the function does
/// with a register: one that is copied a few times gets a machine register, one that is used as an integer and as a
/// float stays in memory.
struct Placement {
	uint32_t pinned;       // bit i: register i
	uint16_t destination;  // register 3, or one of the operands
	uint16_t occupied = 0; // machine registers of each kind that others get first, so the operands get later ones
};
/// More than the stitcher has. Some have an encoding of their own: rbp as a base, or r12 to r15 and the byte registers.
constexpr uint16_t kMostOccupied = 12;

constexpr uint16_t kRegisterCount = 4;
constexpr uint16_t kConstantRegister = kRegisterCount + 2;
constexpr uint16_t kFirstOccupant = kConstantRegister + 1;

/// `instruction` on the parameters r0, r1 and r2 (and a register that holds a constant), which then returns register
/// `returned`.
std::unique_ptr<TBCProgram> makeProbe(const std::vector<Instr>& instruction, Placement placement, uint16_t returned,
                                      Type type, std::optional<uint64_t> constant = std::nullopt) {
	auto program = std::make_unique<TBCProgram>();
	auto& fn = program->functions.emplace_back();
	fn.name = "probe";
	fn.returnType = type;
	fn.regSlots = kRegisterCount + 2;
	fn.frameSlots = 3 + fn.regSlots;
	fn.initImage.assign(fn.regSlots, 0);
	if (constant) {
		fn.regSlots++;
		fn.frameSlots++;
		fn.initImage.push_back(*constant);
		fn.constants.emplace_back(kConstantRegister, *constant);
	}
	fn.argRegs = {0, 1, 2, 3};
	fn.argTypes = {Type::i64, Type::i64, Type::i64, Type::i64};
	fn.code = instruction;
	if (placement.occupied != 0) {
		// they are live all the time and used more often than the operands
		fn.regSlots = kFirstOccupant + 2 * placement.occupied;
		fn.frameSlots = 3 + fn.regSlots;
		fn.initImage.resize(fn.regSlots, 0);
		for (uint16_t reg = kFirstOccupant; reg < fn.regSlots; ++reg) {
			const Op use = (reg - kFirstOccupant) % 2 == 0 ? Op::BNOT_i64 : Op::NEG_f64;
			fn.code.insert(fn.code.begin(), instr(Op::MOV_imm_i64, reg, 0, reg));
			fn.code.insert(fn.code.end(), 12,
			               instr(use, use == Op::BNOT_i64 ? kRegisterCount : kRegisterCount + 1, reg));
		}
	}
	for (uint16_t reg = 0; reg < kRegisterCount; ++reg) {
		if ((placement.pinned >> reg & 1) != 0) {
			fn.code.insert(fn.code.end(), 3, instr(Op::MOV, kRegisterCount, reg));
		} else {
			fn.code.push_back(instr(Op::BNOT_i64, kRegisterCount, reg));
			fn.code.push_back(instr(Op::NEG_f64, kRegisterCount + 1, reg));
		}
	}
	fn.code.push_back(instr(Op::RET, returned));
	return program;
}

const std::vector<uint64_t>& interestingBits() {
	static const std::vector<uint64_t> bits = {
	    0,
	    1,
	    3,
	    0x7F,
	    0x80,
	    0x8000,
	    0x7FFFFFFF,
	    0x80000000,
	    0xFFFFFFFF,
	    0x8000000000000000,
	    ~uint64_t {0},
	    std::bit_cast<uint32_t>(-2.5f),
	    std::bit_cast<uint32_t>(std::numeric_limits<float>::quiet_NaN()),
	    std::bit_cast<uint64_t>(3.75),
	    std::bit_cast<uint64_t>(-1e19),
	    std::bit_cast<uint64_t>(std::numeric_limits<double>::quiet_NaN()),
	};
	return bits;
}

/// The bits are the same, apart from what is undefined: the rest of the slot of a f32 or i32, and which NaN an
/// operation on two of them returns (compilers swap the operands).
bool sameResult(Type type, uint64_t l, uint64_t r) {
	if (type == Type::i32) {
		return static_cast<uint32_t>(l) == static_cast<uint32_t>(r);
	}
	if (type == Type::f32) {
		const auto lf = std::bit_cast<float>(static_cast<uint32_t>(l)),
		           rf = std::bit_cast<float>(static_cast<uint32_t>(r));
		return static_cast<uint32_t>(l) == static_cast<uint32_t>(r) || (std::isnan(lf) && std::isnan(rf));
	}
	return l == r ||
	       (type == Type::f64 && std::isnan(std::bit_cast<double>(l)) && std::isnan(std::bit_cast<double>(r)));
}

/// Runs the instruction that `make` returns for a destination register, in every placement of its operands: in a
/// machine register or not, and in each of the machine registers.
template <class Make>
void compareWithInterpreter(Op op, bool writes, Type resultType, const std::vector<std::array<uint64_t, 3>>& inputs,
                            Make&& make) {
	const auto compare = [&](const Placement& placement, uint16_t returned) {
		const uint16_t destination = placement.destination;
		const Type type = returned == destination ? resultType : Type::i64;
		const auto program = makeProbe(make(destination), placement, returned, type);
		const auto stitched = makeProbe(make(destination), placement, returned, type);
		std::string whyNot;
		stitched->jit = jit::stitchProgram(*stitched, &whyNot);
		INFO(opName(op) << " pinned " << placement.pinned << " behind " << placement.occupied << " destination r"
		                << destination << " returned r" << returned << " " << whyNot);
		REQUIRE(stitched->jit != nullptr);
		size_t mismatches = 0;
		for (const auto& input : inputs) {
			const std::array<uint64_t, 4> args = {input[0], input[1], input[2], 42};
			const uint64_t expected = invoke(*program, 0, args.data(), args.size());
			const uint64_t actual = invoke(*stitched, 0, args.data(), args.size());
			if (!sameResult(type, expected, actual) && ++mismatches == 1) {
				UNSCOPED_INFO("inputs " << std::hex << input[0] << " " << input[1] << " " << input[2] << " expected "
				                        << expected << " actual " << actual);
			}
		}
		REQUIRE(mismatches == 0);
	};
	constexpr uint32_t kAllPinned = (1u << kRegisterCount) - 1;
	for (uint16_t destination = writes ? 0 : 3; destination < kRegisterCount; ++destination) {
		for (uint32_t pinned = 0; pinned <= kAllPinned; ++pinned) {
			for (uint16_t returned = 0; returned < kRegisterCount; ++returned) {
				// whether it leaves the other registers alone: a few placements are enough
				if (returned == destination || pinned % 5 == 0) {
					compare({pinned, destination}, returned);
				}
			}
		}
		for (uint16_t occupied = 1; occupied <= kMostOccupied; ++occupied) {
			compare({kAllPinned, destination, occupied}, destination);
		}
	}
}

std::vector<std::array<uint64_t, 3>> allPairs() {
	std::vector<std::array<uint64_t, 3>> pairs;
	for (const auto l : interestingBits()) {
		for (const auto r : interestingBits()) {
			pairs.push_back({l, r, l ^ (r << 7)});
		}
	}
	return pairs;
}

bool isBetween(Op op, Op first, Op last) {
	return opIndex(op) >= opIndex(first) && opIndex(op) <= opIndex(last);
}

/// Reads bools, whose slots hold 0 or 1 and nothing else.
bool readsBools(Op op) {
	return isBetween(op, Op::AND_b, Op::NOT_b) || op == Op::BAND_b || op == Op::BOR_b || op == Op::BXOR_b;
}

/// The type that an opcode of a family of ten leaves in its slot, as far as a comparison of slots cares.
Type typeInFamily(Op op, Op first) {
	const int index = (opIndex(op) - opIndex(first)) % 10;
	return index == 8 ? Type::f32 : index == 9 ? Type::f64 : Type::i64;
}

} // namespace

// The other tests of the JIT skip where it is unavailable; this one fails if that happens where it should work.
TEST_CASE("TBC JIT white-box: stitched code is available on the supported targets") {
#if defined(__clang__) && ((defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))) ||                    \
                           (defined(__APPLE__) && defined(__aarch64__)))
#if __has_attribute(preserve_none) && !__has_feature(address_sanitizer)
#define EXPECT_STITCHED_CODE 1
#endif
#endif
#ifdef EXPECT_STITCHED_CODE
	REQUIRE(jit::jitRuntimeAvailable());
#else
	SKIP("not a target of the JIT");
#endif
}

// The jump at the end of a loop is shortened afterwards, whatever the bytes in front of it are.
TEST_CASE("TBC JIT white-box: a short jump back behind any immediate") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	for (int32_t immediate = -128; immediate < 0x1000; immediate += immediate < 0x100 ? 1 : 0xFF) {
		// while (--r1 != 0) { r0 += immediate; } return r0;
		TBCProgram program;
		auto& fn = program.functions.emplace_back();
		fn.name = "loop";
		fn.returnType = Type::i64;
		fn.regSlots = 3;
		fn.frameSlots = 3 + fn.regSlots;
		fn.initImage.assign(fn.regSlots, 0);
		fn.constants.emplace_back(2, 0);
		fn.argRegs = {0, 1};
		fn.argTypes = {Type::i64, Type::i64};
		fn.code = {
		    instr(Op::ADD_imm_i64, 1, 1, static_cast<uint16_t>(-1)),
		    instr(Op::CJMP_EQ_i64, 1, 2),
		    instr(Op::TRAP, 4, 0, 2), // to the RET, or behind this word
		    instr(Op::ADD_imm_i64, 0, 0, static_cast<uint16_t>(immediate)),
		    instr(Op::JMP, 0, static_cast<uint16_t>(-4), 0xFFFF),
		    instr(Op::RET, 0),
		};
		std::string whyNot;
		program.jit = jit::stitchProgram(program, &whyNot);
		INFO("immediate " << immediate << " " << whyNot);
		REQUIRE(program.jit != nullptr);
		const std::array<uint64_t, 2> args = {100, 4};
		REQUIRE(static_cast<int64_t>(invoke(program, 0, args.data(), args.size())) == 100 + 3 * int64_t {immediate});
	}
}

TEST_CASE("TBC JIT white-box: every value opcode matches the interpreter wherever its operands are") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	const auto pairs = allPairs();
	const std::vector<std::array<uint64_t, 3>> bools = {{0, 0, 1}, {0, 1, 1}, {1, 0, 0}, {1, 1, 0}};
	std::vector<std::array<uint64_t, 3>> dividends;
	for (const auto l : interestingBits()) {
		for (const uint64_t r : {uint64_t {1}, uint64_t {3}, uint64_t {0x0101010101010107}}) {
			dividends.push_back({l, r, 0});
		}
	}
	for (uint16_t index = opIndex(Op::ADD_i8); index < opIndex(Op::JMP); ++index) {
		const Op op = static_cast<Op>(index);
		if (isBetween(op, Op::LOAD_i8, Op::STORE_off_b) || isBetween(op, Op::ADDR_i32_x1, Op::ADDR_i64_x8) ||
		    isBetween(op, Op::LOADX_i8_i32, Op::STOREX_f64_i64)) {
			continue; // memory, below
		}
		Type type = Type::i64;
		if (isBetween(op, Op::ADD_i8, Op::DIV_f64)) {
			type = typeInFamily(op, Op::ADD_i8);
		} else if (isBetween(op, Op::CAST_i8_i8, Op::CAST_f64_f64)) {
			type = typeInFamily(op, Op::CAST_i8_i8);
		} else if (op == Op::NEG_f32) {
			type = Type::f32;
		}
		const bool divides = isBetween(op, Op::DIV_i8, Op::DIV_ui64) || isBetween(op, Op::MOD_i8, Op::MOD_ui64);
		// a conversion of a float that is out of range is undefined (and never emitted: FTOI converts)
		const bool converts = isBetween(op, Op::CAST_f32_i8, Op::CAST_f64_ui64);
		compareWithInterpreter(op, true, type,
		                       divides          ? dividends
		                       : readsBools(op) ? bools
		                       : converts       ? decltype(pairs) {{0, 0, 0}}
		                                        : pairs,
		                       [&](uint16_t dst) { return std::vector {instr(op, dst, 0, 1)}; });
	}
	// `a += b * c`, whose destination is an operand too
	const std::pair<Op, Type> accumulating[] = {{Op::MULADD_i32, Type::i64},
	                                            {Op::MULADD_i64, Type::i64},
	                                            {Op::MULADD_f32, Type::f32},
	                                            {Op::MULADD_f64, Type::f64}};
	for (const auto& [op, type] : accumulating) {
		compareWithInterpreter(op, true, type, pairs,
		                       [&, op = op](uint16_t dst) { return std::vector {instr(op, dst, 0, 1)}; });
	}
	for (const Op op :
	     {Op::ADD_imm_i32, Op::ADD_imm_i64, Op::SUB_imm_i32, Op::SUB_imm_i64, Op::MUL_imm_i32, Op::MUL_imm_i64}) {
		for (const int value : {0, 1, -1, 3, 5, 9, 127, -128, 128, 4095, -4096, 32767, -32768}) {
			const bool narrow = op == Op::ADD_imm_i32 || op == Op::SUB_imm_i32 || op == Op::MUL_imm_i32;
			compareWithInterpreter(op, true, narrow ? Type::i32 : Type::i64, pairs, [&](uint16_t dst) {
				return std::vector {instr(op, dst, 0, static_cast<uint16_t>(value))};
			});
		}
	}
}

TEST_CASE("TBC JIT white-box: every select matches the interpreter wherever its operands are") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto pairs = allPairs();
	for (uint16_t index = opIndex(Op::SELECT_EQ_i32); index <= opIndex(Op::SELECT_GE_f64); ++index) {
		const Op op = static_cast<Op>(index);
		// the values are the operands themselves, or others
		for (const auto& [ifTrue, ifFalse] : {std::pair {0, 1}, std::pair {1, 0}, std::pair {2, 1}, std::pair {2, 2}}) {
			// only the 32 bits of a f32 count
			const bool isF32 = index >= opIndex(Op::SELECT_EQ_f32) && (index - opIndex(Op::SELECT_EQ_f32)) % 2 == 0;
			compareWithInterpreter(op, true, isF32 ? Type::f32 : Type::i64, pairs, [&](uint16_t dst) {
				return std::vector {instr(op, dst, 0, 1),
				                    instr(Op::TRAP, static_cast<uint16_t>(ifTrue), static_cast<uint16_t>(ifFalse))};
			});
		}
	}
	for (auto& input : pairs) {
		input[2] &= 1; // a bool
	}
	compareWithInterpreter(Op::SELECT, true, Type::i64, pairs, [&](uint16_t dst) {
		return std::vector {instr(Op::SELECT, dst, 2, 0), instr(Op::TRAP, 1)};
	});
}

TEST_CASE("TBC JIT white-box: every branch and checked division matches the interpreter wherever its operands are") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto pairs = allPairs();
	const auto branches = [&](Op op) {
		// taken: r3 = 1; not taken, with an offset of its own or falling through: r3 = 2
		for (const uint16_t otherwise : {uint16_t {2}, uint16_t {4}}) {
			compareWithInterpreter(op, false, Type::i64, pairs, [&](uint16_t) {
				return std::vector {instr(op, 0, 1),
				                    instr(Op::TRAP, 5, 0, otherwise),
				                    instr(Op::MOV_imm_i64, 3, 0, 2),
				                    instr(Op::JMP, 0, 3),
				                    instr(Op::JMP, 0, static_cast<uint16_t>(-2), 0xFFFF),
				                    instr(Op::MOV_imm_i64, 3, 0, 1),
				                    instr(Op::NOP)};
			});
		}
	};
	for (uint16_t index = opIndex(Op::CJMP_EQ_i32); index <= opIndex(Op::CJMP_NGE_f64); ++index) {
		branches(static_cast<Op>(index));
	}
	for (uint16_t index = opIndex(Op::DIVC_i8); index <= opIndex(Op::MODC_ui64); ++index) {
		const Op op = static_cast<Op>(index);
		compareWithInterpreter(op, true, Type::i64, pairs, [&](uint16_t dst) {
			return std::vector {instr(op, dst, 0, 1), instr(Op::TRAP, 3), instr(Op::JMP, 0, 2),
			                    instr(Op::MOV_imm_i64, dst, 0, 77)};
		});
	}
	for (auto& input : pairs) {
		input[2] &= 1;
	}
	for (const Op op : {Op::CJMP, Op::CJMPN}) {
		compareWithInterpreter(op, false, Type::i64, pairs, [&](uint16_t) {
			return std::vector {instr(op, 2, 3), instr(Op::MOV_imm_i64, 3, 0, 2), instr(Op::JMP, 0, 2),
			                    instr(Op::MOV_imm_i64, 3, 0, 1)};
		});
	}
}

// the loads and stores of the AArch64 stencils reach the first 4096 slots
TEST_CASE("TBC JIT white-box: every value opcode matches the interpreter on slots at the end of a large frame") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	constexpr uint16_t kFar = 5000;
	const auto makeFar = [](Op op, uint16_t dst, Type type) {
		auto program = std::make_unique<TBCProgram>();
		auto& fn = program->functions.emplace_back();
		fn.name = "far";
		fn.returnType = type;
		fn.regSlots = kFar + 5;
		fn.frameSlots = 3 + fn.regSlots;
		fn.initImage.assign(fn.regSlots, 0);
		fn.argRegs = {kFar, kFar + 1, kFar + 2};
		fn.argTypes = {Type::i64, Type::i64, Type::i64};
		fn.code = {instr(op, dst, kFar, kFar + 1)};
		for (uint16_t reg = kFar; reg < kFar + 3; ++reg) { // no machine registers, see `Placement`
			fn.code.push_back(instr(Op::BNOT_i64, kFar + 3, reg));
			fn.code.push_back(instr(Op::NEG_f64, kFar + 4, reg));
		}
		fn.code.push_back(instr(Op::RET, dst));
		return program;
	};
	for (uint16_t index = opIndex(Op::ADD_i8); index < opIndex(Op::JMP); ++index) {
		const Op op = static_cast<Op>(index);
		if (isBetween(op, Op::LOAD_i8, Op::STORE_off_b) || isBetween(op, Op::LOADX_i8_i32, Op::STOREX_f64_i64) ||
		    isBetween(op, Op::CAST_f32_i8, Op::CAST_f64_ui64)) {
			continue; // memory, and undefined conversions
		}
		const Type type = isBetween(op, Op::ADD_i8, Op::DIV_f64)            ? typeInFamily(op, Op::ADD_i8)
		                  : isBetween(op, Op::CAST_i8_i8, Op::CAST_f64_f64) ? typeInFamily(op, Op::CAST_i8_i8)
		                  : op == Op::NEG_f32                               ? Type::f32
		                                                                    : Type::i64;
		for (const uint16_t dst : {kFar, uint16_t {kFar + 2}}) {
			const auto program = makeFar(op, dst, type);
			const auto stitched = makeFar(op, dst, type);
			std::string whyNot;
			stitched->jit = jit::stitchProgram(*stitched, &whyNot);
			INFO(opName(op) << " destination r" << dst << " " << whyNot);
			REQUIRE(stitched->jit != nullptr);
			for (const auto& [l, r] : {std::pair<uint64_t, uint64_t> {0x8182838485868788, 0x0101010101010107},
			                           std::pair<uint64_t, uint64_t> {13, 5}}) {
				const uint64_t mask = readsBools(op) ? 1 : ~uint64_t {0};
				const std::array<uint64_t, 3> args = {l & mask, r & mask, 42 & mask};
				REQUIRE(sameResult(type, invoke(*program, 0, args.data(), args.size()),
				                   invoke(*stitched, 0, args.data(), args.size())));
			}
		}
	}
}

// the stitcher makes a constant a part of the instruction if it fits
TEST_CASE("TBC JIT white-box: an operation on a constant matches the interpreter") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	std::vector<uint64_t> constants = interestingBits();
	for (const int64_t value :
	     {2, 5, 6, 8, 9, 16, 17, 100, 127, 128, 4095, 4096, 65537, -1, -2, -3, -8, -128, -129, -4095, -4096}) {
		constants.push_back(static_cast<uint64_t>(value));
	}
	std::vector<Placement> placements = {{0b0000, 3}, {0b0001, 3}, {0b1000, 3}, {0b1001, 3}, {0b1111, 3}};
	for (uint16_t occupied = 1; occupied <= kMostOccupied; ++occupied) {
		placements.push_back({0b1111, 3, occupied});
	}
	const auto compare = [&](Type type, const std::vector<Instr>& code, uint16_t returned) {
		for (const auto constant : constants) {
			for (const auto& placement : placements) {
				const auto program = makeProbe(code, placement, returned, type, constant);
				const auto stitched = makeProbe(code, placement, returned, type, constant);
				stitched->jit = jit::stitchProgram(*stitched, nullptr);
				INFO(opName(static_cast<Op>(code[0].op))
				     << " with " << constant << " pinned " << placement.pinned << " behind " << placement.occupied);
				REQUIRE(stitched->jit != nullptr);
				size_t mismatches = 0;
				for (const auto input : constants) {
					const std::array<uint64_t, 4> args = {input, ~input, 7, 42};
					const uint64_t expected = invoke(*program, 0, args.data(), args.size());
					const uint64_t actual = invoke(*stitched, 0, args.data(), args.size());
					if (!sameResult(type, expected, actual) && ++mismatches == 1) {
						UNSCOPED_INFO("input " << input << " expected " << expected << " actual " << actual);
					}
				}
				REQUIRE(mismatches == 0);
			}
		}
	};
	const std::pair<Op, int> families[] = {{Op::ADD_i8, 10}, {Op::SUB_i8, 10}, {Op::MUL_i8, 10},
	                                       {Op::BAND_i8, 8}, {Op::BOR_i8, 8},  {Op::BXOR_i8, 8},
	                                       {Op::SHL_i8, 8},  {Op::SHR_i8, 8},  {Op::EQ_i8, 60}};
	for (const auto& [first, count] : families) {
		for (int i = 0; i < count; ++i) {
			const auto op = static_cast<Op>(opIndex(first) + i);
			const bool isFamilyOfTen = count >= 10;
			const Type type = first == Op::EQ_i8             ? Type::i64
			                  : isFamilyOfTen && i % 10 == 8 ? Type::f32
			                  : isFamilyOfTen && i % 10 == 9 ? Type::f64
			                  : i % 4 == 2                   ? Type::i32
			                                                 : Type::i64;
			compare(type, {instr(op, 3, 0, kConstantRegister)}, 3);
			compare(type, {instr(op, 0, 0, kConstantRegister)}, 0);
		}
	}
	for (uint16_t index = opIndex(Op::ADDR_i32_x1); index <= opIndex(Op::ADDR_i64_x8); ++index) {
		compare(Type::i64, {instr(static_cast<Op>(index), 3, kConstantRegister, 0)}, 3);
		compare(Type::i64, {instr(static_cast<Op>(index), 0, kConstantRegister, 0)}, 0);
	}
	for (uint16_t index = opIndex(Op::SELECT_EQ_i32); index <= opIndex(Op::SELECT_GE_f64); ++index) {
		compare(Type::i64, {instr(static_cast<Op>(index), 3, 0, kConstantRegister), instr(Op::TRAP, 1, 2)}, 3);
	}
	for (uint16_t index = opIndex(Op::CJMP_EQ_i32); index <= opIndex(Op::CJMP_NGE_f64); ++index) {
		for (const uint16_t otherwise : {uint16_t {2}, uint16_t {4}}) {
			compare(Type::i64,
			        {instr(static_cast<Op>(index), 0, kConstantRegister), instr(Op::TRAP, 5, 0, otherwise),
			         instr(Op::MOV_imm_i64, 3, 0, 2), instr(Op::JMP, 0, 3),
			         instr(Op::JMP, 0, static_cast<uint16_t>(-2), 0xFFFF), instr(Op::MOV_imm_i64, 3, 0, 1),
			         instr(Op::NOP)},
			        3);
		}
	}
}

TEST_CASE("TBC JIT white-box: every load, store and address matches the interpreter wherever its operands are") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	alignas(16) std::array<uint64_t, 16> memory;
	const auto fill = [&] {
		for (size_t i = 0; i < memory.size(); ++i) {
			memory[i] = 0x8182838485868788 * (i + 1);
		}
	};
	fill();
	const auto base = reinterpret_cast<uint64_t>(&memory[8]);
	const std::vector<std::array<uint64_t, 3>> signedIndices = {
	    {base, 0, 0}, {base, 3, 0}, {base, ~uint64_t {0}, 0}, {base, static_cast<uint64_t>(int64_t {-4}), 0}};
	const std::vector<std::array<uint64_t, 3>> indices32 = {
	    {base, 0, 0}, {base, 3, 0}, {base, 0xFFFFFFFF, 0}, {base, 0xFFFFFFFC, 0}};
	const std::vector<std::array<uint64_t, 3>> unsignedIndices = {{base, 0, 0}, {base, 3, 0}, {base, 5, 0}};
	const auto indicesOf = [&](int type) {
		return type == 0 ? indices32 : type == 1 ? unsignedIndices : signedIndices;
	};

	for (uint16_t index = opIndex(Op::ADDR_i32_x1); index <= opIndex(Op::ADDR_i64_x8); ++index) {
		compareWithInterpreter(static_cast<Op>(index), true, Type::i64,
		                       indicesOf((index - opIndex(Op::ADDR_i32_x1)) / 4),
		                       [&](uint16_t dst) { return std::vector {instr(static_cast<Op>(index), dst, 0, 1)}; });
	}
	const auto floatOr64 = [](int type) {
		return type == 4 ? Type::f32 : Type::i64;
	};
	for (uint16_t index = opIndex(Op::LOADX_i8_i32); index <= opIndex(Op::LOADX_f64_i64); ++index) {
		const int offset = index - opIndex(Op::LOADX_i8_i32);
		compareWithInterpreter(static_cast<Op>(index), true, floatOr64(offset % 6), indicesOf(offset / 6),
		                       [&](uint16_t dst) { return std::vector {instr(static_cast<Op>(index), dst, 0, 1)}; });
	}
	for (uint16_t index = opIndex(Op::ADDX_i32_i32); index <= opIndex(Op::ADDX_i32to64_i64); ++index) {
		const int offset = index - opIndex(Op::ADDX_i32_i32);
		const Type type = offset % 5 == 2 ? Type::f32 : offset % 5 == 3 ? Type::f64 : Type::i64;
		compareWithInterpreter(static_cast<Op>(index), true, type, indicesOf(offset / 5),
		                       [&](uint16_t dst) { return std::vector {instr(static_cast<Op>(index), dst, 0, 1)}; });
	}
	for (uint16_t index = opIndex(Op::LOAD_off_i8); index <= opIndex(Op::LOAD_off_b); ++index) {
		const int type = index - opIndex(Op::LOAD_off_i8);
		if (type == 10) {
			memory[8] = memory[9] = memory[7] = 1; // a bool is 0 or 1
		}
		for (const int offset : {0, 8, -8}) {
			compareWithInterpreter(
			    static_cast<Op>(index), true, type == 8 ? Type::f32 : Type::i64, unsignedIndices, [&](uint16_t dst) {
				    return std::vector {instr(static_cast<Op>(index), dst, 0, static_cast<uint16_t>(offset))};
			    });
		}
		compareWithInterpreter(
		    static_cast<Op>(opIndex(Op::LOAD_i8) + type), true, type == 8 ? Type::f32 : Type::i64, unsignedIndices,
		    [&](uint16_t dst) { return std::vector {instr(static_cast<Op>(opIndex(Op::LOAD_i8) + type), dst, 0)}; });
	}

	// a store, and what the memory holds afterwards
	std::vector<Placement> placements;
	for (uint32_t pinned = 0; pinned < (1u << kRegisterCount); ++pinned) {
		placements.push_back({pinned, 3});
	}
	for (uint16_t occupied = 1; occupied <= kMostOccupied; ++occupied) {
		placements.push_back({0b1111, 3, occupied});
	}
	const auto stores = [&](Instr store, const std::vector<std::array<uint64_t, 3>>& inputs) {
		for (const auto& placement : placements) {
			const auto program = makeProbe({store}, placement, 3, Type::i64);
			const auto stitched = makeProbe({store}, placement, 3, Type::i64);
			stitched->jit = jit::stitchProgram(*stitched, nullptr);
			INFO(opName(static_cast<Op>(store.op))
			     << " pinned " << placement.pinned << " behind " << placement.occupied);
			REQUIRE(stitched->jit != nullptr);
			for (const auto& input : inputs) {
				const std::array<uint64_t, 4> args = {input[0], input[1], 0x1122334455667701, 42};
				fill();
				invoke(*program, 0, args.data(), args.size());
				const auto expected = memory;
				fill();
				invoke(*stitched, 0, args.data(), args.size());
				REQUIRE(expected == memory);
			}
		}
	};
	for (uint16_t index = opIndex(Op::STOREX_i8_i32); index <= opIndex(Op::STOREX_f64_i64); ++index) {
		stores(instr(static_cast<Op>(index), 0, 2, 1), indicesOf((index - opIndex(Op::STOREX_i8_i32)) / 6));
	}
	for (uint16_t type = 0; type <= 10; ++type) {
		stores(instr(static_cast<Op>(opIndex(Op::STORE_i8) + type), 0, 2), unsignedIndices);
		for (const int offset : {0, 8, -8}) {
			stores(instr(static_cast<Op>(opIndex(Op::STORE_off_i8) + type), 0, 2, static_cast<uint16_t>(offset)),
			       unsignedIndices);
		}
	}
}

TEST_CASE("TBC JIT white-box: hand-authored stream executes stitched") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto program = makeArithmeticProgram();

	// Interpreter reference on the identical program.
	const uint64_t interp = invoke(*program, 0, nullptr, 0);
	REQUIRE(static_cast<int64_t>(interp) == 42);

	std::string whyNot;
	program->jit = jit::stitchProgram(*program, &whyNot);
	INFO(whyNot);
	REQUIRE(program->jit != nullptr);
	REQUIRE(program->jit->codeBytes > 0);
	REQUIRE(program->jit->entries[0] != nullptr);

	// invoke() dispatches to the stitched code once program->jit is set.
	REQUIRE(invoke(*program, 0, nullptr, 0) == interp);
}

TEST_CASE("TBC JIT white-box: helper exceptions bridge across stitched frames") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	auto program = makeOverflowProgram();

	// Interpreter reference behavior: pushFrame overflow throws.
	REQUIRE_THROWS_AS(invoke(*program, 0, nullptr, 0), RuntimeException);

	std::string whyNot;
	program->jit = jit::stitchProgram(*program, &whyNot);
	INFO(whyNot);
	REQUIRE(program->jit != nullptr);

	// Stitched: the overflow stub records the exception in VMContext::pendingException and leaves through the unwind
	// stub, and the entry shim rethrows — no unwinding ever crosses a stitched frame.
	REQUIRE_THROWS_AS(invoke(*program, 0, nullptr, 0), RuntimeException);

	// The VM context must be fully restored: the arithmetic program still
	// runs on the same thread afterwards.
	auto sane = makeArithmeticProgram();
	sane->jit = jit::stitchProgram(*sane, &whyNot);
	REQUIRE(sane->jit != nullptr);
	REQUIRE(static_cast<int64_t>(invoke(*sane, 0, nullptr, 0)) == 42);
}

TEST_CASE("TBC JIT white-box: stitching reports missing stencils instead of failing") {
	if (!jit::jitRuntimeAvailable()) {
		SKIP("tbc-jit runtime unavailable on this build");
	}
	// HALT never occurs in lowered streams and deliberately has no stencil:
	// stitching must bail out with a reason, leaving the program on the
	// interpreter — the stale-generated-table degradation path.
	auto program = makeArithmeticProgram();
	program->functions[0].code.insert(program->functions[0].code.begin(), instr(Op::HALT));
	std::string whyNot;
	REQUIRE(jit::stitchProgram(*program, &whyNot) == nullptr);
	REQUIRE_FALSE(whyNot.empty());
}

} // namespace nautilus::compiler::tbc

#endif // ENABLE_TBC_JIT
