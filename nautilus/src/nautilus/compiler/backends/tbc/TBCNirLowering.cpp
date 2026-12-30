#include "nautilus/compiler/backends/tbc/TBCNirLowering.hpp"
#include "nautilus/compiler/backends/NativeClosure.hpp"
#include "nautilus/compiler/backends/analysis/ConstantDivision.hpp"
#include "nautilus/compiler/backends/analysis/ControlFlowEdges.hpp"
#include "nautilus/compiler/backends/analysis/LoopInvariants.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/compiler/backends/tbc/TBCClosure.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Uses.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::compiler::tbc {

using nir::CalleeKind;
using N = nir::Op;
using nir::TypeId;

Type tbcTypeOfWord(nir::TypeWord word) {
	const auto kind = nir::extKindOf(word);
	switch (nir::typeOf(word)) {
	case TypeId::Void:
		return Type::v;
	case TypeId::Bool:
		return Type::b;
	case TypeId::I8:
		return kind == nir::ExtKind::Zext ? Type::ui8 : Type::i8;
	case TypeId::I16:
		return kind == nir::ExtKind::Zext ? Type::ui16 : Type::i16;
	case TypeId::I32:
		return kind == nir::ExtKind::Zext ? Type::ui32 : Type::i32;
	case TypeId::I64:
		return Type::i64;
	case TypeId::F32:
		return Type::f32;
	case TypeId::F64:
		return Type::f64;
	case TypeId::Ptr:
		return Type::ptr;
	default:
		throw NotImplementedException("tbc: extension types in a signature are lowered with the extension opcode");
	}
}

namespace {

constexpr uint32_t kUnbound = ~0u;

/// Index into the 10-type family order i8, i16, i32, i64, ui8, ui16, ui32, ui64, f32, f64. `bool` runs as ui8 and `ptr`
/// as i64 (ui64 where it is ordered or converted, since a pointer orders as unsigned, 13 §5.4).
inline int familyIndex(TypeId t, bool isUnsigned) {
	static constexpr auto indices = [] {
		std::array<int8_t, 256> table;
		table.fill(-1);
		table[static_cast<uint8_t>(TypeId::I8)] = 0;
		table[static_cast<uint8_t>(TypeId::I16)] = 1;
		table[static_cast<uint8_t>(TypeId::I32)] = 2;
		table[static_cast<uint8_t>(TypeId::I64)] = 3;
		table[static_cast<uint8_t>(TypeId::Ptr)] = 3;
		table[static_cast<uint8_t>(TypeId::Bool)] = 4;
		table[static_cast<uint8_t>(TypeId::F32)] = 8;
		table[static_cast<uint8_t>(TypeId::F64)] = 9;
		return table;
	}();
	const int index = indices[static_cast<uint8_t>(t)];
	if (index < 0) [[unlikely]] {
		throw NotImplementedException("tbc: an extension type in an operation");
	}
	return isUnsigned && index < 4 ? index + 4 : index;
}

Op family(Op base, int index) {
	return static_cast<Op>(opIndex(base) + index);
}

unsigned bitWidth(TypeId t) {
	return nir::sizeOf(t) * 8;
}

class Lowering {
public:
	Lowering(const nir::Module& module, uint32_t function, TBCProgram& program, TBCFunction& out,
	         const nirbackend::HostEnvironment& host)
	    : m_(module), f_(function), insts_(module.functionInsts(function)), blocks_(module.functionBlocks(function)),
	      program_(program), out_(out), host_(host), uses_(module, function) {
	}

	void run() {
		const uint32_t blockCount = static_cast<uint32_t>(blocks_.size());
		blockLabel_.resize(blockCount);
		labelPos_.reserve(blockCount + 8); // one per block, and those of the code that is moved out of line
		for (uint32_t b = 0; b < blockCount; ++b) {
			blockLabel_[b] = newLabel();
		}

		out_.code.reserve(insts_.size() + 8);
		findIfs();
		if (invariants_.findLoops(m_, insts_, blocks_)) {
			invariants_.findIn(m_, insts_, blocks_);
			if (program_.forJit) {
				findCounters(); // the interpreter extends an index as part of the instruction that uses it
			}
		}
		analyzeValues();
		nearOffsets_ = (insts_.size() + inlinedInsts_) * 8 + m_.extra.size() * 4 < 32000;
		coalesceBlockArguments();
		threadBlocks();

		// registers of the block arguments; those of the entry block are the function's parameters
		for (uint32_t b = 0; b < blockCount; ++b) {
			for (uint32_t k = 0; k < blocks_[b].argCount; ++k) {
				const auto parameter = classRegister(blocks_[b].first + k);
				if (b == 0) {
					out_.argRegs.push_back(parameter);
				}
			}
		}

		// one pinned register per alloca, laid out with its alignment; the pointers are computed at frame-push time
		nirbackend::checkStackSlots(m_.functionAllocas(f_), "tbc");
		uint32_t allocaOffset = 0;
		for (const auto& alloca : m_.functionAllocas(f_)) {
			const uint32_t align = alloca.align == 0 ? 1 : alloca.align;
			out_.allocaAlign = std::max(out_.allocaAlign, align);
			allocaOffset = (allocaOffset + align - 1) & ~(align - 1);
			const auto reg = newRegister();
			out_.allocaRegs.emplace_back(reg, allocaOffset);
			allocaRegs_.push_back(reg);
			allocaOffset += alloca.size;
		}
		out_.allocaBytes = allocaOffset;

		for (uint32_t b = 0; b < blockCount; ++b) {
			if (!elided_[b]) {
				lowerBlock(b);
			}
		}
		emitColdCode();
		if (exitLabel_ != kUnbound) {
			bind(exitLabel_);
			emit(Op::RET, kNoReg);
		}
		if (program_.recordSources) {
			out_.nirInst.resize(out_.code.size(), nir::NONE);
		}
		patchFixups();
		finalize();
	}

private:
	const nir::Module& m_;
	uint32_t f_;
	std::span<const nir::Inst> insts_;
	std::span<const nir::BlockRecord> blocks_;
	TBCProgram& program_;
	TBCFunction& out_;
	const nirbackend::HostEnvironment& host_;
	nir::UseTable uses_;

	uint32_t nextRegister_ = 0;

	/// What the lowering knows about a value; one record, so that the analysis writes it in one pass.
	struct Value {
		uint32_t reg; // its register, once there is one
		// The last instruction that reads its register. For a folded one, the last that reads its operands instead.
		// 0 if there is none.
		uint32_t lastUse;
		// The block-local values whose last use is this instruction, as a list through `nextReleased`.
		uint32_t released;
		uint32_t nextReleased;
		// Coalescing: values that share the register of a block parameter. Every value is in the class of its root
		// (itself at first); the members of a class form a circular list.
		uint32_t classRoot;
		uint32_t classNext;
		uint16_t classSize;
		// Register reuse: a value that is defined and used only inside one block (a block-local temporary) takes its
		// register from `freeRegs_` and gives it back after its last use. Values that cross a block edge, block
		// parameters and constants keep a register of their own, so no liveness over loops or unwind edges is needed.
		bool localTemp;
		bool pooled; // the register came from the pool and is not yet released
		// Folding: an instruction that emits nothing, because each of its users reads its operands instead. If it has
		// users in other blocks, neither it nor its operands are local.
		bool folded;
		bool isFloat;
		uint8_t bits; // of an i32 value: how many of its low bits are read
	};
	std::unique_ptr<Value[]> values_;             // one per instruction, written by `analyzeValues`
	static constexpr uint32_t kMaxClassSize = 16; // bounds the pairwise interference checks
	/// `x >= lo && x <= hi`, or the `or` of the opposite: one comparison of `x - lo`.
	struct RangeCheck {
		uint32_t id = 0; // the `and` or `or`
		// Of a chain `(rest && lower) && upper`: the `and` in parentheses, and a condition that is not part of the
		// range.
		uint32_t inner = nir::NONE;
		nir::Ref rest = nir::NONE;
		nir::Ref lower = 0, upper = 0; // the comparisons, in either order
		nir::Ref x = 0;
		uint64_t lo = 0, span = 0; // of the type of x
		bool negated = false;
	};
	std::vector<RangeCheck> ranges_;     // by descending id
	std::vector<uint32_t> splits_;       // descending: folded `and`s and `or`s whose branch jumps once per operand
	bool foldsAcross_ = false;           // whether an instruction is folded into users in other blocks
	LoopInvariants invariants_;          // what is computed at the end of the block that enters a loop
	std::vector<uint32_t> lastPadEntry_; // block -> its last instruction that can continue at a landing pad, or 0

	std::vector<uint32_t> blockLabel_;
	std::vector<uint32_t>
	    threaded_;             // block -> the block where its execution starts (itself, unless it only branches on)
	std::vector<char> elided_; // block -> nothing jumps to it, so it is not emitted
	/// If-conversion: what becomes of a block. `Branches` ends in a branch that selects instead, and `Arm` is computed
	/// there, ahead of the condition.
	enum class IfRole : uint8_t { None, Branches, Arm };
	std::vector<IfRole> ifRole_;
	/// What the upper half of the register of an i32 value is known to be.
	enum class Extension : uint8_t { None, Sign, Zero };
	std::vector<Extension> extended_;            // by instruction, or empty: the loop counters and their next values
	bool inlining_ = false;                      // the current instructions are those of a callee
	std::span<const uint32_t> inlinedArguments_; // what the caller passes to it
	std::vector<uint8_t> predecessors_;          // how many edges enter a block, up to 2
	std::vector<uint16_t> allocaRegs_;
	std::vector<std::pair<uint16_t, uint64_t>> constInits_;
	std::vector<uint32_t> constTable_; // an open-addressed hash table of `constInits_`: 1 + the index, or 0
	std::vector<uint16_t> scratch_;

	/// Released registers, floats apart from the rest: stitched code can only keep a register of the frame in a machine
	/// register if all its values are of one kind.
	std::array<std::vector<uint16_t>, 2> freeRegs_;

	// ---- code and labels --------------------------------------------------------------------------------------

	struct Fixup {
		uint32_t at;    // the instruction the offset is relative to
		uint32_t label; // the branch target
		enum class Field : uint8_t {
			FirstWord,  // b|c of the instruction
			SecondWord, // a|b of its second word (at + 1)
			Else,       // c of its second word: where a fused branch continues that is not taken
		} field;
	};
	std::vector<int32_t> labelPos_;
	std::vector<Fixup> fixups_;
	std::vector<std::function<void()>> cold_;
	uint32_t exitLabel_ = kUnbound;
	uint32_t lastBound_ = kUnbound; // the position of the last bound label
	size_t inlinedInsts_ = 0;       // the size of the callees that may be inlined, for every call of one
	/// Whether every offset in this function fits into 16 bits: an instruction becomes at most eight words, and an
	/// argument of an edge (an entry of `extra`) a move.
	bool nearOffsets_ = false;
	uint32_t currentBlock_ = 0;
	uint32_t nextBlock_ = kUnbound; // the block emitted next, for fall-through

	uint32_t newLabel() {
		labelPos_.push_back(-1);
		return static_cast<uint32_t>(labelPos_.size() - 1);
	}
	void bind(uint32_t label) {
		labelPos_[label] = static_cast<int32_t>(out_.code.size());
		lastBound_ = static_cast<uint32_t>(out_.code.size());
	}
	/// The last instruction if it is an `op` and no label separates it from the next one, so that the next one can be
	/// merged into it.
	Instr* previous(Op op) {
		if (out_.code.empty() || lastBound_ == out_.code.size() || out_.code.back().op != opIndex(op)) {
			return nullptr;
		}
		return &out_.code.back();
	}
	uint32_t exitLabel() {
		if (exitLabel_ == kUnbound) {
			exitLabel_ = newLabel();
		}
		return exitLabel_;
	}

	void emit(Op op, uint16_t a = 0, uint16_t b = 0, uint16_t c = 0) {
		out_.code.push_back(Instr {opIndex(op), a, b, c});
	}
	/// An instruction whose b|c words hold the offset of a label, patched when all labels are bound.
	void emitBranch(Op op, uint16_t a, uint32_t label) {
		fixups_.push_back({static_cast<uint32_t>(out_.code.size()), label, Fixup::Field::FirstWord});
		emit(op, a);
	}
	/// A move. Two in a row are one instruction of the interpreter.
	void emitMove(uint16_t dst, uint16_t src) {
		if (Instr* move = program_.forJit ? nullptr : previous(Op::MOV)) {
			move->op = opIndex(Op::MOV2);
			move->c = dst;
			out_.code.push_back(Instr {opIndex(Op::TRAP), src, 0, 0});
			return;
		}
		emit(Op::MOV, dst, src);
	}
	/// A fused compare-and-branch: two words, the second one holds the offset.
	void emitFusedBranch(Op op, uint16_t l, uint16_t r, uint32_t label) {
		// `i += step` right in front of the test of `i`: the latch of a counted loop is one instruction
		if (!program_.forJit && op <= Op::CJMP_GE_ui64) {
			const bool wide = ((opIndex(op) - opIndex(Op::CJMP_EQ_i32)) & 1) != 0;
			Instr* step = previous(wide ? Op::ADD_imm_i64 : Op::ADD_imm_i32);
			if (step != nullptr && step->a == l && step->b == l && r != l) {
				fixups_.push_back({static_cast<uint32_t>(out_.code.size() - 1), label, Fixup::Field::SecondWord});
				step->op = static_cast<uint16_t>(opIndex(Op::LOOP_EQ_i32) + opIndex(op) - opIndex(Op::CJMP_EQ_i32));
				step->b = r;
				emit(Op::TRAP, 0, 0, 2);
				return;
			}
		}
		fixups_.push_back({static_cast<uint32_t>(out_.code.size()), label, Fixup::Field::SecondWord});
		emit(op, l, r);
		emit(Op::TRAP, 0, 0, 2);
	}
	void jump(uint32_t label) {
		emitBranch(Op::JMP, 0, label);
	}
	/// A jump behind a branch and the moves of its edge. If the branch is a fused one and there are no moves, the
	/// branch gets the target instead; `branchEnd` is the position behind it.
	void jumpAfterBranch(uint32_t label, bool fused, size_t branchEnd) {
		if (fused && out_.code.size() == branchEnd && nearOffsets_) {
			fixups_.push_back({static_cast<uint32_t>(branchEnd - 2), label, Fixup::Field::Else});
			return;
		}
		jump(label);
	}

	void patchFixups() {
		for (const auto& fixup : fixups_) {
			const int32_t target = labelPos_[fixup.label];
			if (target < 0) {
				throw RuntimeException("tbc: a branch to a label that was never bound");
			}
			const auto packed = static_cast<uint32_t>(target - static_cast<int32_t>(fixup.at));
			if (fixup.field == Fixup::Field::Else) {
				if (static_cast<int16_t>(packed) != static_cast<int32_t>(packed)) {
					throw RuntimeException("tbc: a branch is too far for its 16-bit offset");
				}
				out_.code[fixup.at + 1].c = static_cast<uint16_t>(packed);
			} else if (fixup.field == Fixup::Field::SecondWord) {
				out_.code[fixup.at + 1].a = static_cast<uint16_t>(packed & 0xFFFF);
				out_.code[fixup.at + 1].b = static_cast<uint16_t>(packed >> 16);
			} else {
				out_.code[fixup.at].b = static_cast<uint16_t>(packed & 0xFFFF);
				out_.code[fixup.at].c = static_cast<uint16_t>(packed >> 16);
			}
		}
	}

	// ---- registers and constants ------------------------------------------------------------------------------

	uint16_t newRegister() {
		if (nextRegister_ >= kNoReg) {
			throw RuntimeException("tbc: function requires more than 65534 registers");
		}
		return static_cast<uint16_t>(nextRegister_++);
	}

	/// A pinned register whose slot holds `bits` from the first instruction on.
	uint16_t constSlot(uint64_t bits) {
		if (constInits_.size() * 2 >= constTable_.size()) {
			constTable_.assign(std::max<size_t>(16, constTable_.size() * 2), 0);
			for (uint32_t i = 0; i < constInits_.size(); ++i) {
				*findConstant(constInits_[i].second) = i + 1;
			}
		}
		uint32_t* entry = findConstant(bits);
		if (*entry == 0) {
			constInits_.emplace_back(newRegister(), bits);
			*entry = static_cast<uint32_t>(constInits_.size());
		}
		return constInits_[*entry - 1].first;
	}

	/// The entry of `constTable_` for `bits`, or the free one where it belongs.
	uint32_t* findConstant(uint64_t bits) {
		const size_t mask = constTable_.size() - 1;
		size_t at = (bits * 0x9E3779B97F4A7C15) >> 32 & mask;
		while (constTable_[at] != 0 && constInits_[constTable_[at] - 1].second != bits) {
			at = (at + 1) & mask;
		}
		return &constTable_[at];
	}

	uint16_t scratch(unsigned index) {
		while (scratch_.size() <= index) {
			scratch_.push_back(newRegister());
		}
		return scratch_[index];
	}

	TypeId typeOfRef(nir::Ref r) const {
		return nir::isConstRef(r) ? static_cast<TypeId>(m_.consts.record(r).type) : static_cast<TypeId>(insts_[r].type);
	}

	/// `r`, or the constant that the caller passes if `r` is a parameter of the function that is being inlined.
	nir::Ref argumentOf(nir::Ref r) const {
		return nir::isValueRef(r) && r < inlinedArguments_.size() && nir::isConstRef(inlinedArguments_[r])
		           ? inlinedArguments_[r]
		           : r;
	}

	/// The register that holds the value of `r`.
	uint16_t reg(nir::Ref r) {
		if (nir::isConstRef(r)) {
			return constSlot(m_.consts.record(r).bits);
		}
		const auto reg = values_[r].reg;
		if (reg == kUnbound) [[unlikely]] {
			return aliasedRegister(r);
		}
		return static_cast<uint16_t>(reg);
	}
	[[gnu::noinline]] uint16_t aliasedRegister(nir::Ref r) {
		const auto original = aliased(r);
		if (original == r) {
			throw RuntimeException("tbc: value %" + std::to_string(r) + " is used before it is lowered");
		}
		return reg(original);
	}

	uint16_t defineResult(uint32_t id) {
		Value& value = values_[id];
		if (values_[value.classRoot].classSize > 1) {
			return classRegister(id); // the register of the block parameter that it is passed to
		}
		uint16_t r;
		auto& pool = freeRegs_[value.isFloat];
		if (value.localTemp && !pool.empty()) {
			r = pool.back();
			pool.pop_back();
		} else {
			r = newRegister();
		}
		value.pooled = value.localTemp;
		value.reg = r;
		return r;
	}

	/// The register of a block parameter, or of a value coalesced with one; allocated once per class.
	uint16_t classRegister(uint32_t id) {
		const uint32_t root = values_[id].classRoot;
		if (values_[root].reg == kUnbound) {
			values_[root].reg = newRegister();
		}
		values_[id].reg = values_[root].reg;
		return static_cast<uint16_t>(values_[id].reg);
	}

	uint16_t parameterRegister(uint32_t block, size_t index) const {
		return static_cast<uint16_t>(values_[blocks_[block].first + index].reg);
	}

	/// Whether another block than its own computes `id`, ahead of a loop.
	bool isHoisted(uint32_t id) const {
		return !inlining_ && invariants_.contains(id);
	}

	bool inBlock(const nir::BlockRecord& block, uint32_t id) const {
		return id >= block.first && id < block.first + block.count;
	}

// The parts in the order of their declarations, which the formatter would sort by name.
// clang-format off
#include "TBCLoweringAddresses.inc.hpp"
#include "TBCLoweringConditions.inc.hpp"
	// clang-format on

	// ---- blocks -----------------------------------------------------------------------------------------------

	void lowerBlock(uint32_t b) {
		bind(blockLabel_[b]);
		currentBlock_ = b;
		nextBlock_ = b + 1;
		while (nextBlock_ < blocks_.size() && elided_[nextBlock_]) {
			++nextBlock_;
		}
		const auto& block = blocks_[b];
		uint32_t next = block.first + block.argCount;
		const uint32_t terminator = block.first + block.count - 1;
		if (!invariants_.empty()) {
			const auto hoisted = invariants_.ids();
			for (auto it = std::ranges::lower_bound(hoisted, next); it != hoisted.end() && *it < terminator; ++it) {
				lowerInstructions(next, *it);
				next = *it + 1; // another block computes this one
			}
			lowerInstructions(next, terminator);
			lowerHoisted(b);
			next = terminator;
		}
		lowerInstructions(next, terminator + 1);
	}

	void lowerInstructions(uint32_t begin, uint32_t end) {
		for (uint32_t id = begin; id < end; ++id) {
			if (values_[id].folded) {
				continue; // (its users read its operands)
			}
			lowerInstruction(id);
			if (program_.recordSources) {
				out_.nirInst.resize(out_.code.size(), id);
			}
			releaseAfter(id);
		}
	}

	/// What block `b` computes ahead of the loop that it enters.
	void lowerHoisted(uint32_t b) {
		for (const auto& [entry, id] : invariants_.at(b)) {
			for (const nir::Ref r : {insts_[id].a, insts_[id].b}) {
				if (nir::isValueRef(r) && r < id && !definesRegister(insts_[r])) {
					lowerInstruction(r); // a constant whose place is inside of the loop
				}
			}
			lowerInstruction(id);
			if (program_.recordSources) {
				out_.nirInst.resize(out_.code.size(), id);
			}
		}
	}

	void lowerInstruction(uint32_t id) {
		const nir::Inst& inst = insts_[id];
		const auto op = static_cast<N>(inst.op);
		// an extension operation; the switch below names every core operation, so that a new one does not compile
		// until it is lowered here
		if (!nir::isCoreOp(inst.op)) {
			throw NotImplementedException("tbc: extension operations are lowered with the extension opcode");
		}
		switch (op) {
		case N::Add:
		case N::Sub:
		case N::Mul:
			return lowerArithmetic(op, id, inst);
		case N::Div:
		case N::Rem:
			return lowerDivision(op, id, inst);
		case N::FNeg: {
			const auto src = reg(inst.a);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(static_cast<TypeId>(inst.type) == TypeId::F32 ? Op::NEG_f32 : Op::NEG_f64, dst, src);
			return;
		}
		case N::And:
		case N::Or: {
			if (const auto* range = rangeOf(id)) {
				return lowerRangeCheck(id, op, *range);
			}
			const auto l = reg(inst.a), r = reg(inst.b);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(op == N::And ? Op::AND_b : Op::OR_b, dst, l, r);
			return;
		}
		case N::Not: {
			const auto src = reg(inst.a);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(Op::NOT_b, dst, src);
			return;
		}
		case N::BAnd:
		case N::BOr:
		case N::BXor: {
			const auto base = op == N::BAnd ? Op::BAND_i8 : op == N::BOr ? Op::BOR_i8 : Op::BXOR_i8;
			const auto l = reg(inst.a), r = reg(inst.b);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(family(base, familyIndex(static_cast<TypeId>(inst.type), false)), dst, l, r);
			return;
		}
		case N::BNot: {
			const auto src = reg(inst.a);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(Op::BNOT_i64, dst, src); // on the whole slot: consumers read their exact width
			return;
		}
		case N::Shl:
		case N::Shr:
			return lowerShift(op, id, inst);
		case N::Cmp:
			return lowerCompare(id, inst);
		case N::Select: {
			if (nir::isValueRef(inst.a) && values_[inst.a].folded) {
				const auto comparison = emitComparison(inst.a);
				const auto t = reg(inst.b), f = reg(inst.c);
				releaseOperands(id);
				const auto dst = defineResult(id);
				emit(fusedOp(comparison, false, Op::SELECT_EQ_i32), dst, comparison.l, comparison.r);
				out_.code.push_back(Instr {opIndex(Op::TRAP), t, f, 0});
				return;
			}
			const auto cond = reg(inst.a), t = reg(inst.b), f = reg(inst.c);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(Op::SELECT, dst, cond, t);
			out_.code.push_back(Instr {opIndex(Op::TRAP), f, 0, 0}); // the operand word is never dispatched
			return;
		}
		case N::Cast:
			return lowerCast(id, inst);
		case N::Load: {
			if (nir::isValueRef(inst.a) && values_[inst.a].folded) {
				if (isIndexed(insts_[inst.a])) {
					const auto address = indexedAddress(insts_[inst.a]);
					releaseOperands(id);
					const auto dst = defineResult(id);
					emit(indexedOp(Op::LOADX_i8_i32, address.kind, static_cast<TypeId>(inst.type)), dst, address.base,
					     address.index);
					return;
				}
				const auto [base, offset] = foldedAddress(inst.a);
				releaseOperands(id);
				const auto dst = defineResult(id);
				emit(memoryOp(Op::LOAD_off_i8, static_cast<TypeId>(inst.type)), dst, base, offset);
				return;
			}
			const auto address = reg(inst.a);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(memoryOp(Op::LOAD_i8, static_cast<TypeId>(inst.type)), dst, address);
			return;
		}
		case N::Store: {
			if (nir::isValueRef(inst.a) && values_[inst.a].folded) {
				if (isIndexed(insts_[inst.a])) {
					const auto address = indexedAddress(insts_[inst.a]);
					emit(indexedOp(Op::STOREX_i8_i32, address.kind, typeOfRef(inst.b)), address.base, reg(inst.b),
					     address.index);
					return;
				}
				const auto [base, offset] = foldedAddress(inst.a);
				emit(memoryOp(Op::STORE_off_i8, typeOfRef(inst.b)), base, reg(inst.b), offset);
				return;
			}
			const auto address = reg(inst.a), value = reg(inst.b);
			emit(memoryOp(Op::STORE_i8, typeOfRef(inst.b)), address, value);
			return;
		}
		case N::Alloca:
			values_[id].reg = allocaRegs_.at(inst.a);
			return;
		case N::Call:
			return lowerCall(id, inst);
		case N::CallIndirect:
			return lowerCallIndirect(id, inst);
		case N::FuncAddr:
			return lowerFuncAddr(id, inst);
		case N::BindAddr: {
			void* address = host_.bindingAddress ? host_.bindingAddress(m_, inst.a) : nullptr;
			if (address == nullptr) {
				throw RuntimeException("tbc: the host supplies no address for binding #b" + std::to_string(inst.a));
			}
			values_[id].reg = constSlot(reinterpret_cast<uint64_t>(address));
			return;
		}
		case N::DataAddr: {
			const auto& data = m_.data.at(inst.a);
			const auto* address = m_.dataBytes.data() + data.byteOffset;
			values_[id].reg = constSlot(reinterpret_cast<uint64_t>(address));
			return;
		}
		case N::PtrConst: {
			void* address = inst.a == nir::NONE ? nullptr : nirbackend::resolvePointer(m_, inst.a, host_);
			values_[id].reg = constSlot(reinterpret_cast<uint64_t>(address));
			return;
		}
		case N::Br: {
			const uint32_t* list = m_.extra.data() + inst.c;
			emitParallelCopy(edgeMoves(inst.a, std::span<const uint32_t>(list + 1, list[0])));
			continueAt(inst.a);
			return;
		}
		case N::CondBr:
			if (ifRole_[currentBlock_] == IfRole::Branches) {
				return lowerConvertedIf(currentBlock_, inst);
			}
			return lowerCondBr(inst);
		case N::Ret:
			emit(Op::RET, inst.a == nir::NONE ? kNoReg : reg(inst.a));
			return;
		case N::Resume:
			jump(exitLabel());
			return;
		case N::BlockArg:
		case N::Assign:
		case N::Var:
		case N::LoopAttributes:
			throw NotImplementedException("tbc: the operation " + std::string(nir::coreOpInfo(inst.op)->name) +
			                              " is not lowered as an instruction");
		}
	}

// The parts in the order of their declarations, which the formatter would sort by name.
// clang-format off
#include "TBCLoweringArithmetic.inc.hpp"
#include "TBCLoweringControlFlow.inc.hpp"
#include "TBCLoweringCalls.inc.hpp"
	// clang-format on

	// ---- the frame --------------------------------------------------------------------------------------------

	void finalize() {
		out_.regSlots = nextRegister_;
		// storing the constants one by one is cheaper than copying the whole frame unless it consists mostly of them
		out_.sparseInit = constInits_.size() <= 8 || constInits_.size() * 4 <= nextRegister_;
		if (!out_.sparseInit) {
			out_.initImage.assign(nextRegister_, 0);
			for (const auto& [r, bits] : constInits_) {
				out_.initImage[r] = bits;
			}
		}
		out_.constants = std::move(constInits_);
		// slack slots so the alloca area can be aligned at runtime: the frame itself is 8-byte aligned
		const uint32_t allocaSlots = out_.allocaBytes > 0 ? (out_.allocaBytes + out_.allocaAlign + 7) / 8 : 0;
		out_.frameSlots = 3 + nextRegister_ + allocaSlots;
	}
};

} // namespace

void TBCNirLowering::lower(const nir::Module& module, uint32_t function, TBCProgram& program, TBCFunction& out,
                           const nirbackend::HostEnvironment& host) {
	Lowering(module, function, program, out, host).run();
}

} // namespace nautilus::compiler::tbc
