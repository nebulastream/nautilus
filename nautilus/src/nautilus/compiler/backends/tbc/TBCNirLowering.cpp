#include "nautilus/compiler/backends/tbc/TBCNirLowering.hpp"
#include "nautilus/compiler/backends/ConstantDivision.hpp"
#include "nautilus/compiler/backends/ControlFlowEdges.hpp"
#include "nautilus/compiler/backends/LoopInvariants.hpp"
#include "nautilus/compiler/backends/NativeClosure.hpp"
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
		throw NotImplementedException(
		    "tbc: extension types in a signature are lowered with the extension opcode (M4.1)");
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
		throw NotImplementedException("tbc: an extension type in an operation (M4.1)");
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

	// ---- addresses --------------------------------------------------------------------------------------------

	/// The byte offset of `ptr + constant`, if `id` is one that the 16-bit offset of a load or store can hold.
	bool constantOffset(const nir::Inst& inst, nir::Ref& base, int64_t& offset) const {
		if (static_cast<N>(inst.op) != N::Add || static_cast<TypeId>(inst.type) != TypeId::Ptr) {
			return false;
		}
		base = inst.a;
		nir::Ref constant = inst.b;
		if (nir::isConstRef(base)) {
			std::swap(base, constant);
		}
		return nir::isValueRef(base) && nir::isConstRef(constant) && smallImmediate(constant, TypeId::I64, offset);
	}

	/// log2 of the factor if `inst` multiplies an i64 value by 1, 2, 4 or 8, else -1.
	int scaleOf(const nir::Inst& inst) const {
		const auto op = static_cast<N>(inst.op);
		if ((op != N::Mul && op != N::Shl) || static_cast<TypeId>(inst.type) != TypeId::I64 ||
		    !nir::isValueRef(inst.a) || !nir::isConstRef(inst.b)) {
			return -1;
		}
		const uint64_t bits = m_.consts.record(inst.b).bits;
		if (op == N::Shl) {
			return bits <= 3 ? static_cast<int>(bits) : -1;
		}
		return bits == 1 ? 0 : bits == 2 ? 1 : bits == 4 ? 2 : bits == 8 ? 3 : -1;
	}

	/// Whether `inst` widens an i32 value to i64.
	bool widensI32(const nir::Inst& inst) const {
		const auto kind = inst.flags & 15; // 0 sext, 1 zext
		return static_cast<N>(inst.op) == N::Cast && kind <= 1 && static_cast<TypeId>(inst.type) == TypeId::I64 &&
		       nir::isValueRef(inst.a) && typeOfRef(inst.a) == TypeId::I32;
	}

	bool accessesMemory(uint32_t id) const {
		const auto op = static_cast<N>(insts_[id].op);
		return op == N::Load || op == N::Store;
	}

	/// Whether `id` needs no instruction of its own: `ptr + constant` becomes the offset of the loads and stores that
	/// use it, and the scaled (and widened) index of `ptr + index * size` becomes the operand of one indexed-address
	/// instruction. The users must have been decided already.
	bool foldsIntoUsers(uint32_t id, const nir::Inst& inst, std::span<const uint32_t> users) const {
		// `base + index`, whose base is an i64 as well as a pointer; at most one of its operands folds
		auto addsToPointer = [&](const nir::Inst& add) {
			const auto type = static_cast<TypeId>(add.type);
			const nir::Ref other = add.a == id ? add.b : add.a;
			return static_cast<N>(add.op) == N::Add && (type == TypeId::Ptr || type == TypeId::I64) &&
			       (add.a == id) != (add.b == id) && !nir::isConstRef(other) &&
			       !(other > id && isFoldedIndex(other)); // (one in front of `id` is not decided yet)
		};
		switch (static_cast<N>(inst.op)) {
		case N::Add: {
			nir::Ref base;
			int64_t offset;
			const unsigned elementSize = indexedElementSize(id, inst);
			if (elementSize == 0 && !constantOffset(inst, base, offset)) {
				return false;
			}
			return std::ranges::all_of(users, [&](uint32_t user) {
				const nir::Inst& access = insts_[user];
				const auto op = static_cast<N>(access.op);
				if (op != N::Load && (op != N::Store || access.b == id)) {
					return false;
				}
				const auto type = op == N::Load ? static_cast<TypeId>(access.type) : typeOfRef(access.b);
				return elementSize == 0 || nir::sizeOf(type) == elementSize;
			});
		}
		case N::Cmp:
			// a comparison that only selects: compare-and-select
			return fusedOp(comparisonOf(inst), false, Op::SELECT_EQ_i32) != Op::COUNT &&
			       std::ranges::all_of(users, [&](uint32_t user) {
				       const nir::Inst& select = insts_[user];
				       return static_cast<N>(select.op) == N::Select && select.a == id && select.b != id &&
				              select.c != id;
			       });
		case N::Mul:
		case N::Shl: // of a widened index, by the size of an element (`scaleOf`)
			return std::ranges::all_of(users, [&](uint32_t user) { return addsToPointer(insts_[user]); });
		case N::Cast:
			return widensI32(inst) && std::ranges::all_of(users, [&](uint32_t user) {
				       return (values_[user].folded && scaleOf(insts_[user]) >= 0) || addsToPointer(insts_[user]);
			       });
		default:
			return false;
		}
	}

	/// Whether `inst` only drops upper bits, or adds ones that nobody reads. Instructions read as many bits of a
	/// register as their type has, so the users can read the register of the operand.
	static bool isNarrowInteger(TypeId type) {
		return type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32;
	}
	bool isAlias(const nir::Inst& inst, unsigned bitsRead) const {
		const auto kind = inst.flags & 15; // 0 sext, 1 zext, 2 trunc
		const auto from = typeOfRef(inst.a), to = static_cast<TypeId>(inst.type);
		return isNarrowInteger(to) && nir::isValueRef(inst.a) &&
		       (kind == 2 ? from != TypeId::Bool
		                  : kind <= 1 && isNarrowInteger(from) && nir::sizeOf(from) * 8 >= bitsRead);
	}
	/// How many low bits the instructions of a block read of the i32 value `id`, as far as it is worth to know: what
	/// is computed only to be truncated. (C++ computes with 8 and 16 bits by way of int.)
	uint8_t bitsRead(std::span<const uint32_t> users, uint32_t id) const {
		uint8_t bits = 0;
		for (const auto user : users) {
			const nir::Inst& inst = insts_[user];
			switch (static_cast<N>(inst.op)) {
			case N::Shl:
				if (inst.a != id || !nir::isConstRef(inst.b)) {
					return 32;
				}
				[[fallthrough]];
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
				bits = std::max(bits, values_[user].bits);
				break;
			case N::Cast:
				if ((inst.flags & 15) != 2 || !isNarrowInteger(static_cast<TypeId>(inst.type))) {
					return 32;
				}
				bits = std::max(bits, static_cast<uint8_t>(nir::sizeOf(static_cast<TypeId>(inst.type)) * 8));
				break;
			default:
				return 32;
			}
		}
		return bits;
	}
	/// Whether `r` is a cast that has the register of its operand.
	bool isAliased(nir::Ref r) const {
		return nir::isValueRef(r) && values_[r].folded && static_cast<N>(insts_[r].op) == N::Cast &&
		       (isNarrowInteger(static_cast<TypeId>(insts_[r].type)) || isExtendedAlready(insts_[r]));
	}
	/// The value whose register holds `r`, which is another one for a cast that is an alias.
	nir::Ref aliased(nir::Ref r) const {
		while (isAliased(r)) {
			r = insts_[r].a;
		}
		return r;
	}

	/// The base register and the constant offset of a load or store address.
	std::pair<uint16_t, uint16_t> foldedAddress(nir::Ref address) {
		nir::Ref base = 0;
		int64_t offset = 0;
		constantOffset(insts_[address], base, offset);
		return {reg(base), static_cast<uint16_t>(offset)};
	}

	/// Whether all users of the scaled index `index`, one of which is the addition to a pointer `user`, are such
	/// additions that it is sure to fold into: `x[i]` and `y[i]` often share it.
	bool onlyOffsetsPointers(uint32_t index, uint32_t user) const {
		const auto users = uses_.users(index);
		return !isHoisted(index) && users.front() > index &&
		       ((users.size() == 1 && users.front() == user) ||
		        (users.size() <= 4 && std::ranges::all_of(users, [&](uint32_t other) {
			         const nir::Inst& add = insts_[other];
			         const nir::Ref base = add.a == index ? add.b : add.a;
			         if (static_cast<N>(add.op) != N::Add || add.a == add.b ||
			             static_cast<TypeId>(add.type) != TypeId::Ptr || !nir::isValueRef(base)) {
				         return false;
			         }
			         // only one operand of an addition folds, so the other one must not be able to
			         const auto op = static_cast<N>(insts_[base].op);
			         return op != N::Mul && op != N::Shl && op != N::Cast;
		         })));
	}

	/// The size of the elements that `id`, `ptr + index * size`, can address as part of their loads and stores, else 0.
	/// The scaled index is only added to pointers, which makes it fold in its turn.
	unsigned indexedElementSize(uint32_t id, const nir::Inst& inst) const {
		if (static_cast<TypeId>(inst.type) != TypeId::Ptr || nir::isConstRef(inst.a) || nir::isConstRef(inst.b)) {
			return 0;
		}
		for (const auto index : {inst.b, inst.a}) {
			if (const int scale = scaleOf(insts_[index]); scale >= 0 && onlyOffsetsPointers(index, id)) {
				return 1u << scale;
			}
		}
		return 1; // two registers
	}

	/// The operands of `base + index`, whose index may be folded.
	struct IndexedAddress {
		uint16_t base, index;
		int kind;  // the type of the index: 0 i32, 1 ui32, 2 i64
		int scale; // log2 of the element size
	};
	IndexedAddress indexedAddress(const nir::Inst& add) {
		nir::Ref base = add.a, index = add.b;
		if (isFoldedIndex(base)) {
			std::swap(base, index);
		}
		int scale = 0;
		if (isFoldedIndex(index) && scaleOf(insts_[index]) >= 0) {
			scale = scaleOf(insts_[index]);
			index = insts_[index].a;
		}
		int kind = 2;
		if (isFoldedIndex(index)) {
			kind = (insts_[index].flags & 15) == 0 ? 0 : 1;
			index = insts_[index].a;
		}
		return {reg(base), reg(index), kind, scale};
	}

	/// Whether `r` is a scaled or widened index that its users compute.
	bool isFoldedIndex(nir::Ref r) const {
		return nir::isValueRef(r) && values_[r].folded && !isAliased(r);
	}
	bool hasFoldedIndex(const nir::Inst& add) const {
		return isFoldedIndex(add.a) || isFoldedIndex(add.b);
	}
	/// Whether a folded address is the sum of two registers, not of one and a constant.
	static bool isIndexed(const nir::Inst& add) {
		return !nir::isConstRef(add.a) && !nir::isConstRef(add.b);
	}

	/// `base + index` whose index is folded: one indexed-address instruction.
	bool lowerIndexedAddress(uint32_t id, const nir::Inst& inst) {
		if (!hasFoldedIndex(inst)) {
			return false;
		}
		const auto address = indexedAddress(inst);
		releaseOperands(id);
		const auto dst = defineResult(id);
		if (address.kind == 0 && address.scale == 0 && dst == address.base && accumulateWidened(inst, address)) {
			return true;
		}
		emit(family(Op::ADDR_i32_x1, address.kind * 4 + address.scale), dst, address.base, address.index);
		return true;
	}

	/// `sum = sum + int64_t(x)`, which is a base and an index of bytes, in the register `sum`: the same as `accumulate`
	/// if the instruction in front loads the i32 element `x` of an array.
	bool accumulateWidened(const nir::Inst& add, const IndexedAddress& address) {
		if (out_.code.empty() || lastBound_ == out_.code.size() || out_.code.back().a != address.index) {
			return false;
		}
		Instr& previous = out_.code.back();
		const int load = previous.op - opIndex(Op::LOADX_i8_i32); // by index type, then by element type
		const nir::Ref cast = isFoldedIndex(add.b) ? add.b : add.a;
		const nir::Ref element = insts_[cast].a;
		if (load < 0 || load >= 18 || load % 6 != 2 || uses_.useCount(cast) != 1 || uses_.useCount(element) != 1 ||
		    static_cast<N>(insts_[element].op) != N::Load ||
		    (program_.forJit && (previous.b == address.base || previous.c == address.base))) {
			return false;
		}
		previous.op = opIndex(family(Op::ADDX_i32to64_i32, load / 6 * 5));
		previous.a = address.base;
		return true;
	}

	/// The indexed form of a load or store of type `type`; `op` is the first one of the family.
	static Op indexedOp(Op op, int kind, TypeId type) {
		const int index = type == TypeId::Bool ? 0 : familyIndex(type, false);
		return family(op, kind * 6 + (index >= 8 ? index - 4 : index));
	}

	// ---- lifetimes --------------------------------------------------------------------------------------------

	/// Fills `values_` and `lastPadEntry_`. Users come after what they use, so one pass that goes backward sees them
	/// first. The use table lists them in order, so its ends tell the last one and whether all of them are in the
	/// block, without another walk over the operands.
	void analyzeValues() {
		if (inlining_ || invariants_.empty()) {
			analyzeValuesOf<false>();
		} else {
			analyzeValuesOf<true>();
		}
	}
	/// `kHoists`: whether other blocks than their own compute some of the values. A test for each value that is never
	/// true would take a few percent of the lowering.
	template <bool kHoists>
	void analyzeValuesOf() {
		values_ = std::make_unique_for_overwrite<Value[]>(insts_.size());
		lastPadEntry_.assign(blocks_.size(), 0);
		foldsAcross_ = false;
		const uint32_t* nextHoisted = kHoists ? &invariants_.ids().back() : nullptr;
		uint32_t hoisted = kHoists ? *nextHoisted : nir::NONE; // the next one that the walk comes to
		for (uint32_t b = static_cast<uint32_t>(blocks_.size()); b-- > 0;) {
			const auto& block = blocks_[b];
			const uint32_t firstInst = block.first + block.argCount;
			bool folds = foldsAcross_; // whether an instruction of the block is folded, or one that may use its values
			bool truncates = false;
			for (uint32_t id = block.first + block.count; id-- > block.first;) {
				const nir::Inst& inst = insts_[id];
				const auto users = uses_.users(id);
				uint32_t lastUse = 0;
				bool local = true;
				const bool isAhead = kHoists && id == hoisted;
				if (isAhead) [[unlikely]] {
					hoisted = nextHoisted == invariants_.ids().data() ? nir::NONE : *--nextHoisted;
				}
				if (!users.empty()) {
					lastUse = users.back();
					local = users.front() >= block.first && lastUse < block.first + block.count && !isAhead;
				}
				if (folds && local) {
					for (const auto user : users) {
						lastUse = std::max(lastUse, values_[user].folded ? values_[user].lastUse : user);
						local &= !values_[user].folded || values_[user].localTemp;
					}
				}
				// (a value that a branch passes back to the loop around it has a user in front of it)
				const auto isFoldable = [&] {
					return !users.empty() && (local || (users.front() > id && !isAhead));
				};
				bool folded = false;
				uint8_t bits = 32;
				if (truncates && local && static_cast<TypeId>(inst.type) == TypeId::I32) {
					bits = bitsRead(users, id);
				}
				if (id >= firstInst) {
					switch (static_cast<N>(inst.op)) {
					case N::Add:
						// (most have a user that is neither a load nor a store)
						folded = local && lastUse != 0 && accessesMemory(lastUse) && foldsIntoUsers(id, inst, users);
						folds |= folded;
						break;
					case N::Mul:
					case N::Shl:
						folded = isFoldable() && scaleOf(inst) >= 0 && foldsIntoUsers(id, inst, users);
						folds |= folded;
						foldsAcross_ |= folded && !local;
						break;
					case N::Cast:
						// (stitched code widens it once if it has users in several blocks)
						folded = !users.empty() && ((local && isAlias(inst, bits)) ||
						                            (widensI32(inst) && isFoldable() &&
						                             (isExtendedAlready(inst) || ((local || !program_.forJit) &&
						                                                          foldsIntoUsers(id, inst, users)))));
						folds |= folded;
						foldsAcross_ |= folded && !local;
						truncates |= (inst.flags & 15) == 2;
						break;
					case N::Cmp:
						folded = local && !users.empty() &&
						         (foldsIntoCondition(block, id, inst, users) || foldsIntoUsers(id, inst, users));
						folds |= folded;
						break;
					case N::And:
					case N::Or:
						if (local && !users.empty()) {
							folded = foldsAsCondition(b, id, inst, users);
							folds |= folded;
						}
						break;
					case N::Call: {
						const auto& callee = m_.callees.at(inst.a);
						if (static_cast<CalleeKind>(callee.kind) == CalleeKind::Internal && isSmall(callee.target)) {
							inlinedInsts_ += m_.functionInsts(callee.target).size();
						}
						[[fallthrough]];
					}
					case N::Div:
					case N::Rem:
					case N::CallIndirect:
						if (lastPadEntry_[b] == 0 && entersPad(inst)) {
							lastPadEntry_[b] = id;
						}
						break;
					default:
						break;
					}
				}
				uint32_t nextReleased = kUnbound;
				if (local && !folded && lastUse != 0) {
					nextReleased = std::exchange(values_[lastUse].released, id);
				}
				values_[id] = {.reg = kUnbound,
				               .lastUse = lastUse,
				               .released = kUnbound,
				               .nextReleased = nextReleased,
				               .classRoot = id,
				               .classNext = id,
				               .classSize = 1,
				               .localTemp = local,
				               .pooled = false,
				               .folded = folded,
				               .isFloat = nir::isFloat(static_cast<TypeId>(inst.type)),
				               .bits = bits};
			}
		}
	}

	// ---- conditions -------------------------------------------------------------------------------------------

	bool isBranch(uint32_t id) const {
		return static_cast<N>(insts_[id].op) == N::CondBr;
	}

	/// Whether there is a compare-and-branch for `cmp`: not for all comparisons of narrow values.
	bool fusesIntoBranch(const nir::Inst& cmp) const {
		return nir::sizeOf(typeOfRef(cmp.a)) >= 4 || fusedBranchOp(cmp, false) != Op::COUNT;
	}

	/// Whether a comparison is part of what its only user does: a branch, or an `and` or `or` that is a range check or
	/// that a branch splits.
	bool foldsIntoCondition(const nir::BlockRecord& block, uint32_t id, const nir::Inst& cmp,
	                        std::span<const uint32_t> users) const {
		if (users.size() != 1) {
			return false;
		}
		const uint32_t user = users[0];
		if (user == block.first + block.count - 1) {
			return isBranch(user) && fusesIntoBranch(cmp);
		}
		const auto op = static_cast<N>(insts_[user].op);
		if (op != N::And && op != N::Or) {
			return false;
		}
		if (isSplit(user) && fusesIntoBranch(cmp)) {
			return true;
		}
		const uint32_t outer = values_[user].localTemp && isInnerOfRange(user) ? uses_.users(user)[0] : user;
		const auto* range = rangeOf(outer);
		return range != nullptr && (range->lower == id || range->upper == id);
	}

	/// Whether the `and` or `or` `id`, whose users are all in its block, is the `RangeCheck::inner` of its only one.
	bool isInnerOfRange(uint32_t id) const {
		const auto users = uses_.users(id);
		const auto* range = users.size() == 1 ? rangeOf(users[0]) : nullptr;
		return range != nullptr && range->inner == id;
	}

	/// Decides what becomes of `id`, an `and` or `or` in block `b` whose users are all in the block and decided
	/// already: whether it is a range check, whether a branch splits it, and, as the result, whether it is folded.
	bool foldsAsCondition(uint32_t b, uint32_t id, const nir::Inst& inst, std::span<const uint32_t> users) {
		const auto& block = blocks_[b];
		const uint32_t user = users[0];
		if (isInnerOfRange(id)) {
			if (isSplit(user)) {
				splits_.push_back(id);
			}
			return true; // `branchOn` and `lowerRangeCheck` skip it
		}
		const auto range = rangeCheck(block, id, inst);
		if (range) {
			ranges_.push_back(*range);
		}
		if (users.size() != 1) {
			return false;
		}
		if (range && range->rest == nir::NONE) { // one comparison
			const nir::Inst& select = insts_[user];
			return (user == block.first + block.count - 1 && isBranch(user)) || isSplit(user) ||
			       (static_cast<N>(select.op) == N::Select && select.a == id && select.b != id && select.c != id);
		}
		const bool splits = user == block.first + block.count - 1 && isBranch(user)
		                        ? ifRole_[b] != IfRole::Branches && leavesLoop(b, inst, insts_[user])
		                        : isSplit(user) && insts_[user].op == inst.op;
		if (splits) {
			splits_.push_back(id);
		}
		return splits;
	}

	/// Whether the branch that uses the folded `and` or `or` `id` jumps once per operand.
	bool isSplit(uint32_t id) const {
		return !splits_.empty() && std::ranges::binary_search(splits_, id, std::greater {});
	}

	/// Whether the loop around block `b` ends where one operand of the `and` (`or`) alone decides the branch: `while (a
	/// && b)`. Such a branch goes the same way until the last iteration, so a jump per operand is predicted, and
	/// cheaper than bringing the operands together. (Elsewhere, on data that does not repeat, one branch is. And so it
	/// is in the interpreter: every branch makes the address of the next instruction depend on the values it compares.)
	bool leavesLoop(uint32_t b, const nir::Inst& condition, const nir::Inst& branch) const {
		const auto [header, end] = invariants_.loopAround(b);
		if (header == 0 || !program_.forJit) {
			return false;
		}
		const uint32_t* list = m_.extra.data() + branch.c;
		const uint32_t onTrue = branch.b, onFalse = list[2 + list[1]];
		const bool isAnd = static_cast<N>(condition.op) == N::And;
		const uint32_t decided = isAnd ? onFalse : onTrue, other = isAnd ? onTrue : onFalse;
		const uint32_t argc = isAnd ? list[3 + list[1]] : list[1]; // (the moves of an edge need a label of their own)
		return other >= header && other <= end && (decided < header || decided > end) && argc == 0;
	}

	/// What the comparison `ref` of a value and a constant says about the value: it is at least (`isLower`) or at most
	/// `bound`. Of the opposite comparison if `negate`.
	struct Bound {
		nir::Ref x;
		bool isLower, isUnsigned;
		int64_t bound;
	};
	std::optional<Bound> boundOf(const nir::BlockRecord& block, nir::Ref ref, bool negate) const {
		if (!nir::isValueRef(ref) || !inBlock(block, ref) || static_cast<N>(insts_[ref].op) != N::Cmp ||
		    uses_.useCount(ref) != 1) {
			return std::nullopt;
		}
		const nir::Inst& cmp = insts_[ref];
		const auto type = typeOfRef(cmp.a);
		unsigned predicate = cmp.flags & 7; // eq ne lt le gt ge
		nir::Ref x = cmp.a, constant = cmp.b;
		if (predicate < 2 || (!isNarrowInteger(type) && type != TypeId::I64)) {
			return std::nullopt;
		}
		if (nir::isConstRef(x)) {
			std::swap(x, constant);
			predicate = predicate < 4 ? predicate + 2 : predicate - 2; // lt <-> gt, le <-> ge
		}
		if (nir::isConstRef(x) || !nir::isConstRef(constant)) {
			return std::nullopt;
		}
		if (negate) {
			predicate = 7 - predicate; // lt <-> ge, le <-> gt
		}
		const bool isUnsigned = (cmp.flags & 8) != 0;
		const auto value = static_cast<int64_t>(extended(m_.consts.record(constant).bits, bitWidth(type), !isUnsigned));
		// (an unsigned constant above the greatest signed one, or `value - 1` and `value + 1` that wrap)
		if (value == INT64_MIN || value == INT64_MAX || (isUnsigned && value < 0)) {
			return std::nullopt;
		}
		return Bound {x, predicate >= 4, isUnsigned, value + (predicate == 4 ? 1 : predicate == 2 ? -1 : 0)};
	}

	/// The range check that the `and` or `or` `id` of two comparisons is: of its operands, or of the right one and the
	/// end of the chain on the left, as `a && x >= 1 && x < 5` groups them.
	std::optional<RangeCheck> rangeCheck(const nir::BlockRecord& block, uint32_t id, const nir::Inst& inst) const {
		const bool isOr = static_cast<N>(inst.op) == N::Or;
		const auto second = boundOf(block, inst.b, isOr);
		if (!second || !nir::isValueRef(inst.a)) {
			return std::nullopt;
		}
		const nir::Inst& left = insts_[inst.a];
		RangeCheck range {.id = id, .lower = inst.a, .upper = inst.b, .x = second->x, .negated = isOr};
		if (left.op == inst.op && inBlock(block, inst.a) && uses_.useCount(inst.a) == 1) {
			range.inner = inst.a;
			range.rest = left.a;
			range.lower = left.b;
		}
		const auto first = boundOf(block, range.lower, isOr);
		if (!first || first->x != second->x || first->isLower == second->isLower ||
		    first->isUnsigned != second->isUnsigned) {
			return std::nullopt;
		}
		const int64_t lo = first->isLower ? first->bound : second->bound;
		const int64_t hi = first->isLower ? second->bound : first->bound;
		const unsigned bits = bitWidth(typeOfRef(range.x));
		const int64_t min = first->isUnsigned ? 0 : bits == 64 ? INT64_MIN : -(int64_t {1} << (bits - 1));
		const int64_t max = bits == 64 ? INT64_MAX : (int64_t {1} << (first->isUnsigned ? bits : bits - 1)) - 1;
		if (lo > hi || lo < min || hi > max) { // an empty range, or a bound outside of the type
			return std::nullopt;
		}
		range.lo = static_cast<uint64_t>(lo);
		range.span = static_cast<uint64_t>(hi) - static_cast<uint64_t>(lo);
		return range;
	}

	/// The range check that the `and` or `or` `id` is, if it is one.
	const RangeCheck* rangeOf(uint32_t id) const {
		const auto range = std::ranges::lower_bound(ranges_, id, std::greater {}, &RangeCheck::id);
		return range != ranges_.end() && range->id == id ? &*range : nullptr;
	}

	/// A comparison to emit: of two registers, as the type with the family index `index`.
	struct Comparison {
		int index;
		unsigned predicate; // eq ne lt le gt ge
		uint16_t l = 0, r = 0;
	};

	/// Computes `x - lo` into a scratch register, to be compared with the span of the range.
	Comparison emitRange(const RangeCheck& range) {
		const auto type = typeOfRef(range.x);
		const unsigned bits = bitWidth(type);
		const bool wide = bits == 64;
		uint16_t moved = reg(range.x);
		if (const auto offset = static_cast<int64_t>(0 - range.lo); bits < 32) {
			const auto x = std::exchange(moved, scratch(0));
			if (offset == 0) {
				emit(bits == 8 ? Op::CAST_ui8_ui32 : Op::CAST_ui16_ui32, moved, x);
			} else {
				emit(bits == 8 ? Op::ADD_ui8 : Op::ADD_ui16, moved, x, constSlot(extended(0 - range.lo, bits, false)));
			}
		} else if (offset != 0) {
			const auto x = std::exchange(moved, scratch(0));
			if (offset >= -32768 && offset <= 32767) {
				emit(wide ? Op::ADD_imm_i64 : Op::ADD_imm_i32, moved, x, static_cast<uint16_t>(offset));
			} else {
				emit(wide ? Op::ADD_i64 : Op::ADD_i32, moved, x, constSlot(extended(0 - range.lo, bits, false)));
			}
		}
		return {wide ? 7 : 6, range.negated ? 4u : 3u, moved, constSlot(range.span)};
	}

	/// The one comparison that the folded condition `id` is.
	Comparison emitComparison(uint32_t id) {
		if (const auto* range = rangeOf(id)) {
			return emitRange(*range);
		}
		const nir::Inst& cmp = insts_[id];
		Comparison result = comparisonOf(cmp);
		result.l = reg(cmp.a);
		result.r = reg(cmp.b);
		return result;
	}

	/// Whether the register of a value narrower than 32 bits holds nothing above it. The register of a cast may be the
	/// one of its operand.
	bool isZeroExtended(nir::Ref r) const {
		const auto type = typeOfRef(r);
		if (type == TypeId::Bool) {
			return true;
		}
		if (nir::isConstRef(r)) {
			return m_.consts.record(r).bits >> bitWidth(type) == 0;
		}
		switch (static_cast<N>(insts_[r].op)) {
		case N::Load:
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
			return true;
		default:
			return false;
		}
	}

	/// How to compare the operands of `cmp`: narrow ones that are zero-extended like 32-bit ones, if that is the same.
	Comparison comparisonOf(const nir::Inst& cmp) const {
		const unsigned predicate = cmp.flags & 7;
		int index = compareIndex(cmp);
		if ((index == 0 || index == 1 || index == 4 || index == 5) && (predicate < 2 || index >= 4) &&
		    isZeroExtended(cmp.a) && isZeroExtended(cmp.b)) {
			index = 6;
		}
		return {index, predicate};
	}

	/// Jumps to `target` if the condition `cond` is `when`, else continues behind, or at `otherwise` if that is a
	/// label. Returns whether the last instruction is a fused branch that nothing jumps behind.
	bool branchOn(nir::Ref cond, bool when, uint32_t target, uint32_t otherwise = kUnbound) {
		if (nir::isConstRef(cond) || !values_[cond].folded) {
			emitBranch(when ? Op::CJMP : Op::CJMPN, reg(cond), target);
			return false;
		}
		if (!isSplit(cond)) {
			const auto comparison = emitComparison(cond);
			emitFusedBranch(fusedOp(comparison, !when, Op::CJMP_EQ_i32), comparison.l, comparison.r, target);
			return true;
		}
		const nir::Inst& inst = insts_[cond];
		const bool decides = static_cast<N>(inst.op) == N::Or; // the value of an operand that decides the condition
		const RangeCheck* range = rangeOf(cond);
		const uint32_t skip = decides == when ? target : otherwise != kUnbound ? otherwise : newLabel();
		branchOn(range != nullptr ? range->rest : inst.a, decides, skip);
		bool fused;
		if (range != nullptr) {
			const auto comparison = emitRange(*range);
			emitFusedBranch(fusedOp(comparison, !when, Op::CJMP_EQ_i32), comparison.l, comparison.r, target);
			fused = true;
		} else {
			fused = branchOn(inst.b, when, target, otherwise);
		}
		if (skip != target && skip != otherwise) {
			bind(skip);
			return false;
		}
		return fused;
	}

	// `for (int32_t i = a; i < n; i = i + 1) x[i]` widens i in every iteration. The counter cannot wrap: `i + 1` is
	// computed only where `i < n` holds. So a 64-bit register that counts it stays extended if it starts so, and the
	// widening cast is the register itself.

	/// Finds the i32 parameters of loop headers that are such counters and that a widening cast reads.
	void findCounters() {
		std::vector<ControlFlowEdge> edges;
		for (uint32_t header = 1; header < blocks_.size(); ++header) {
			const auto& block = blocks_[header];
			const nir::Inst& branch = insts_[block.first + block.count - 1];
			if (static_cast<N>(branch.op) != N::CondBr || !nir::isValueRef(branch.a)) {
				continue;
			}
			// the comparison that keeps the loop going: `x < bound` or `x <= bound`, or several that all have to hold
			nir::Ref condition = branch.a;
			for (int i = 0; i < 4 && static_cast<N>(insts_[condition].op) == N::And; ++i) {
				const nir::Inst& both = insts_[condition];
				if (nir::isValueRef(both.b) && static_cast<N>(insts_[both.b].op) == N::Cmp) {
					findCounter(header, branch, insts_[both.b], edges);
				}
				if (!nir::isValueRef(both.a)) {
					break;
				}
				condition = both.a;
			}
			if (static_cast<N>(insts_[condition].op) == N::Cmp) {
				findCounter(header, branch, insts_[condition], edges);
			}
		}
	}

	/// The same for the loop header `header`, which ends in `branch` and stays in the loop only if `cmp` holds.
	void findCounter(uint32_t header, const nir::Inst& branch, const nir::Inst& cmp,
	                 std::vector<ControlFlowEdge>& edges) {
		const auto& block = blocks_[header];
		const auto isCounter = [&](nir::Ref r) {
			return nir::isValueRef(r) && r >= block.first && r < block.first + block.argCount &&
			       typeOfRef(r) == TypeId::I32;
		};
		const unsigned predicate = cmp.flags & 7; // eq ne lt le gt ge
		const bool less = predicate == 2 || predicate == 3, greater = predicate == 4 || predicate == 5;
		const nir::Ref x = less ? cmp.a : cmp.b, bound = less ? cmp.b : cmp.a;
		if ((!less && !greater) || !isCounter(x) || x == bound) {
			return;
		}
		const bool isUnsigned = (cmp.flags & 8) != 0;
		const auto extension = isUnsigned ? Extension::Zero : Extension::Sign;
		if (std::ranges::none_of(uses_.users(x), [&](uint32_t user) {
			    return widensI32(insts_[user]) && (insts_[user].flags & 15) == (isUnsigned ? 1 : 0);
		    })) {
			return;
		}
		const uint32_t trueBlock = branch.b;
		const uint32_t* list = m_.extra.data() + branch.c;
		if (list[2 + list[1]] == trueBlock) {
			return;
		}
		// the greatest value inside the loop, for a bound that is not constant the greatest of the type
		const int64_t typeMax = isUnsigned ? int64_t {0xFFFFFFFF} : int64_t {0x7FFFFFFF};
		const int64_t maxInLoop = (nir::isConstRef(bound) ? extendedConstant(bound, extension) : typeMax) -
		                          (predicate == 2 || predicate == 4 ? 1 : 0);
		if (edges.empty()) {
			edges = collectEdges(m_, insts_, blocks_);
			extended_.assign(insts_.size(), Extension::None);
		}
		bool counts = false, joins = false;
		std::vector<uint32_t> steps;
		for (auto e = firstEdgeTo(edges, header); e != edges.end() && e->to == header; ++e) {
			// (a converted `if` writes the parameters of the block behind it with selects)
			joins = joins || ifRole_[e->from] != IfRole::None;
			const nir::Ref next = e->args[x - block.first];
			if (!nir::isValueRef(next) || next == x) {
				continue;
			}
			const nir::Inst& add = insts_[next];
			int64_t step;
			if (static_cast<N>(add.op) != N::Add || add.a != x || !nir::isConstRef(add.b) ||
			    !smallImmediate(add.b, TypeId::I32, step) || step <= 0 || maxInLoop > typeMax - step ||
			    !onlyThrough(edges, header, trueBlock, blockIndexOf(next))) {
				continue; // a start value, whatever it is: extended on its edge
			}
			counts = true;
			steps.push_back(next);
		}
		if (counts && !joins) {
			extended_[x] = extension;
			for (const auto next : steps) {
				extended_[next] = extension;
			}
		}
	}

	static int64_t extend(uint64_t bits, Extension extension) {
		return extension == Extension::Sign ? static_cast<int64_t>(static_cast<int32_t>(bits))
		                                    : static_cast<int64_t>(static_cast<uint32_t>(bits));
	}
	int64_t extendedConstant(nir::Ref r, Extension extension) const {
		return extend(m_.consts.record(r).bits, extension);
	}

	Extension extensionOf(nir::Ref r) const {
		return extended_.empty() || inlining_ || !nir::isValueRef(r) ? Extension::None : extended_[r];
	}
	/// Whether the operand of `cast`, which widens an i32 value, is already in the register the way it extends it.
	bool isExtendedAlready(const nir::Inst& cast) const {
		const auto extension = (cast.flags & 15) == 0 ? Extension::Sign : Extension::Zero;
		return extensionOf(cast.a) == extension || extensionOfDivision(cast.a) == extension;
	}
	/// The same for a division of i32 values by a constant, which `lowerConstantDivision` computes with 64 bits.
	Extension extensionOfDivision(nir::Ref r) const {
		if (!program_.forJit || !nir::isValueRef(r)) {
			return Extension::None;
		}
		const nir::Inst& inst = insts_[r];
		const auto op = static_cast<N>(inst.op);
		if ((op != N::Div && op != N::Rem) || static_cast<TypeId>(inst.type) != TypeId::I32 ||
		    !nir::isValueRef(inst.a) || !nir::isConstRef(inst.b)) {
			return Extension::None;
		}
		const bool isUnsigned = (inst.flags & 1) != 0;
		const int64_t divisor = extend(m_.consts.record(inst.b).bits, isUnsigned ? Extension::Zero : Extension::Sign);
		if (divisor >= -1 && divisor <= 1) {
			return Extension::None;
		}
		return isUnsigned ? Extension::Zero : Extension::Sign;
	}
	/// How `argument` has to be extended when an edge passes it to `parameter`, a value of a loop header or not.
	Extension extensionOnEdge(uint32_t parameter, nir::Ref argument) const {
		const auto extension = extensionOf(parameter);
		if (extension == Extension::None) {
			return Extension::None;
		}
		const bool extended = nir::isConstRef(argument) ? extendedConstant(argument, extension) ==
		                                                      static_cast<int64_t>(m_.consts.record(argument).bits)
		                                                : extensionOf(argument) == extension;
		return extended ? Extension::None : extension;
	}

	/// Whether the lowering of `inst` writes its result into a register that `defineResult` picks. The others have a
	/// pinned register: a constant slot or the pointer of an alloca.
	static bool definesRegister(const nir::Inst& inst) {
		switch (static_cast<N>(inst.op)) {
		case N::Alloca:
		case N::FuncAddr:
		case N::BindAddr:
		case N::DataAddr:
		case N::PtrConst:
			return false;
		default:
			return true;
		}
	}

	/// Whether `inst`, a division or a call, can continue at a landing pad.
	bool entersPad(const nir::Inst& inst) const {
		uint32_t unwind = nir::NO_UNWIND;
		if (static_cast<N>(inst.op) == N::Div || static_cast<N>(inst.op) == N::Rem) {
			unwind = (inst.flags & 2) != 0 ? inst.c : nir::NO_UNWIND;
		} else {
			const uint32_t* list = m_.extra.data() + inst.c;
			unwind = list[1 + list[0]];
		}
		return unwind != nir::NO_UNWIND && unwind != nir::NO_CLEANUP;
	}

	/// The instruction after which `id`, defined in `block`, holds its value: itself, or the last parameter.
	uint32_t definedAt(const nir::BlockRecord& block, uint32_t id) const {
		return std::max(id, block.first + block.argCount - (block.argCount > 0 ? 1 : 0));
	}

	/// Whether `other` is still needed, or written, in `block` while the register holds `id`: from the definition of
	/// `id` to the end of its block. Values that are live into the successor are not looked for (see below).
	bool interferes(const nir::BlockRecord& block, uint32_t id, uint32_t other) const {
		const uint32_t from = definedAt(block, id);
		if (inBlock(block, other)) {
			const bool parameters = id < block.first + block.argCount && other < block.first + block.argCount;
			if (parameters || other > from) {
				return true;
			}
		}
		return isReadAfter(block, other, from);
	}

	/// Whether an instruction of `block` behind `from` reads the register of `id`, possibly by way of a folded one.
	bool isReadAfter(const nir::BlockRecord& block, uint32_t id, uint32_t from) const {
		const auto users = uses_.users(id);
		for (auto it = std::lower_bound(users.begin(), users.end(), block.first);
		     it != users.end() && *it < block.first + block.count; ++it) {
			const Value& user = values_[*it];
			if (user.folded && !user.localTemp) {
				continue; // below
			}
			if ((user.folded ? user.lastUse : *it) > from) {
				return true;
			}
		}
		return foldsAcross_ && std::ranges::any_of(users, [&](uint32_t user) {
			       return values_[user].folded && !values_[user].localTemp && isReadAfter(block, user, from);
		       });
	}

	/// Gives a value that is only passed on to a block parameter the register of the parameter, so that the edge needs
	/// no move: `i = i + 1` at the end of a loop becomes one instruction. That is done for the arguments of an
	/// unconditional branch from `B` to `T` whose value is defined in `B` and read nowhere else. Such a value is alive
	/// from its definition to the end of `B`, and it may take the register of the parameter if no value that already
	/// shares the register is alive there. Reads and writes in `B` are looked up. No sharing value can be alive at the
	/// end of `B`: the only successor is `T`, which writes the parameter, the parameter is alive on entry to `T`, and
	/// two values that share a register are never alive together. An instruction that can continue at a landing pad
	/// would be a second successor, so there must be none while the value is alive.
	void coalesceBlockArguments() {
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			const auto& block = blocks_[b];
			const nir::Inst& terminator = insts_[block.first + block.count - 1];
			if (static_cast<N>(terminator.op) != N::Br || ifRole_[b] == IfRole::Arm) {
				continue; // an arm is also computed when it is not taken, so it must not write the parameters
			}
			const uint32_t* list = m_.extra.data() + terminator.c;
			if (list[0] == 0) {
				continue;
			}
			const uint32_t pad = lastPadEntry_[b];
			for (uint32_t i = 0; i < list[0]; ++i) {
				const nir::Ref value = aliased(list[1 + i]);
				const uint32_t parameter = blocks_[terminator.a].first + i;
				if (!nir::isValueRef(value) || !inBlock(block, value) || !values_[value].localTemp ||
				    uses_.useCount(parameter) == 0 || values_[value].classRoot == values_[parameter].classRoot ||
				    values_[value].classRoot != value || !definesRegister(insts_[value]) ||
				    pad >= definedAt(block, value) ||
				    values_[value].classSize + values_[values_[parameter].classRoot].classSize > kMaxClassSize) {
					continue;
				}
				if (!classesInterfere(value, parameter)) {
					mergeClasses(parameter, value);
				}
			}
		}
	}

	/// Whether a member of the class of `value` cannot share a register with one of the class of `parameter`. All of
	/// the first are block-local values that are passed on, so each is alive to the end of its own block.
	bool classesInterfere(uint32_t value, uint32_t parameter) const {
		uint32_t member = value;
		do {
			const auto& block = blockOfValue(member);
			uint32_t other = parameter;
			do {
				if (interferes(block, member, other)) {
					return true;
				}
				other = values_[other].classNext;
			} while (other != parameter);
			member = values_[member].classNext;
		} while (member != value);
		return false;
	}

	uint32_t blockIndexOf(uint32_t id) const {
		auto it = std::upper_bound(blocks_.begin(), blocks_.end(), id,
		                           [](uint32_t v, const nir::BlockRecord& block) { return v < block.first; });
		return static_cast<uint32_t>(it - blocks_.begin()) - 1;
	}
	const nir::BlockRecord& blockOfValue(uint32_t id) const {
		return blocks_[blockIndexOf(id)];
	}

	void mergeClasses(uint32_t into, uint32_t from) {
		const uint32_t root = values_[into].classRoot, old = values_[from].classRoot;
		uint32_t member = from;
		do {
			values_[member].classRoot = root;
			member = values_[member].classNext;
		} while (member != from);
		values_[root].classSize += values_[old].classSize;
		std::swap(values_[into].classNext, values_[from].classNext); // joins the two circular lists
	}

	/// Gives the registers of the temporaries back whose last use is `id`. An instruction that reads all its operands
	/// before it writes its result calls it before `defineResult`, so that the result can take an operand's register.
	[[gnu::always_inline]] void releaseOperands(uint32_t id) {
		if (values_[id].released != kUnbound) { // else there is none, or they were released before
			releaseList(std::exchange(values_[id].released, kUnbound));
		}
	}

	void releaseList(uint32_t next) {
		do {
			Value& value = values_[next];
			if (value.pooled) {
				release(value);
			}
			next = value.nextReleased;
		} while (next != kUnbound);
	}

	/// Gives the registers of the temporaries back whose last use is `id`, and the result's own when it is never used.
	[[gnu::always_inline]] void releaseAfter(uint32_t id) {
		releaseOperands(id);
		if (values_[id].pooled && values_[id].lastUse == 0) {
			release(values_[id]);
		}
	}

	void release(Value& value) {
		value.pooled = false;
		freeRegs_[value.isFloat].push_back(static_cast<uint16_t>(value.reg));
	}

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
		default:
			throw NotImplementedException("tbc: extension operations are lowered with the extension opcode (M4.1)");
		}
	}

	// ---- arithmetic -------------------------------------------------------------------------------------------

	void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
		const Op base = op == N::Add ? Op::ADD_i8 : op == N::Sub ? Op::SUB_i8 : Op::MUL_i8;
		const auto type = static_cast<TypeId>(inst.type);
		if (op == N::Add && (type == TypeId::Ptr || type == TypeId::I64) && lowerIndexedAddress(id, inst)) {
			return;
		}
		const int index = familyIndex(type, false);
		// a small constant operand folds into the 16-bit immediate of the i32/i64 forms (`c` of the instruction)
		if (index == 2 || index == 3) {
			nir::Ref value = inst.a, constant = inst.b;
			if (inlining_) [[unlikely]] {
				value = argumentOf(value);
				constant = argumentOf(constant);
			}
			if (!nir::isConstRef(constant) && nir::isConstRef(value) && op != N::Sub) {
				std::swap(value, constant); // add and mul commute
			}
			int64_t imm;
			if (nir::isConstRef(constant) && !nir::isConstRef(value) && smallImmediate(constant, type, imm)) {
				if (op == N::Add && static_cast<N>(insts_[value].op) == N::Add && addsToPrevious(id, value, imm)) {
					return;
				}
				const auto l = reg(value);
				releaseOperands(id);
				const auto dst = defineResult(id);
				// (the next value of a counter: the whole register counts)
				const bool wide = index == 3 || extensionOf(id) != Extension::None;
				const Op immBase = op == N::Add ? Op::ADD_imm_i32 : op == N::Sub ? Op::SUB_imm_i32 : Op::MUL_imm_i32;
				const Op opcode = static_cast<Op>(opIndex(immBase) + (wide ? 1 : 0));
				emit(opcode, dst, l, static_cast<uint16_t>(imm));
				return;
			}
		}
		const auto l = reg(inst.a), r = reg(inst.b);
		releaseOperands(id);
		const auto dst = defineResult(id);
		if (op == N::Add && dst == l && l != r && accumulate(index, inst.b, r, l)) {
			return;
		}
		emit(family(base, index), dst, l, r);
	}

	bool addsImmediate(size_t position) const {
		const auto op = out_.code[position].op;
		return op == opIndex(Op::ADD_imm_i32) || op == opIndex(Op::ADD_imm_i64);
	}
	/// `x + 1 + 2`: adds the constant to the one of the instruction in front of `id`, if that computes `value` and
	/// nothing else reads it. (An addition is neither an alias nor a parameter of an inlined function, whose registers
	/// have more readers than their use counts tell.)
	[[gnu::noinline]] bool addsToPrevious(uint32_t id, nir::Ref value, int64_t imm) {
		if (value + 1 != id || uses_.useCount(value) != 1 || lastBound_ == out_.code.size()) {
			return false;
		}
		const Instr previous = out_.code.back();
		const int64_t sum = imm + static_cast<int16_t>(previous.c);
		if (!addsImmediate(out_.code.size() - 1) || previous.a != values_[value].reg || sum < -32768 || sum > 32767) {
			return false;
		}
		releaseOperands(id);
		out_.code.back().a = defineResult(id);
		out_.code.back().c = static_cast<uint16_t>(sum);
		return true;
	}

	/// `sum = sum + x`, in the register `sum`: merges the addition into the instruction in front of it if that is the
	/// load of an array element or the multiplication that computes `x`, and nothing else reads `x`.
	bool accumulate(int type, nir::Ref value, uint16_t valueReg, uint16_t sum) {
		// (the second word of an instruction is a TRAP, which is neither)
		if (out_.code.empty() || out_.code.back().a != valueReg) {
			return false;
		}
		Instr& previous = out_.code.back();
		const bool multiplies = previous.op == opIndex(family(Op::MUL_i8, type));
		const int load = previous.op - opIndex(Op::LOADX_i8_i32);
		if (!multiplies && (load < 0 || load >= 18)) {
			return false;
		}
		static constexpr int kIndices[] = {-1, -1, 0, 1, -1, -1, -1, -1, 2, 3}; // i32 i64 f32 f64
		if (kIndices[type] < 0 || lastBound_ == out_.code.size() || !nir::isValueRef(value) ||
		    uses_.useCount(value) != 1 || values_[value].folded) {
			return false; // (a folded cast names the register of its operand, which may have other users)
		}
		if (program_.forJit && (previous.b == sum || previous.c == sum)) {
			return false; // the stencils keep the sum in a register of its own
		}
		if (multiplies) {
			previous.op = opIndex(family(Op::MULADD_i32, kIndices[type]));
		} else if (load % 6 == kIndices[type] + 2) {
			previous.op = opIndex(family(Op::ADDX_i32_i32, load / 6 * 5 + kIndices[type]));
		} else {
			return false;
		}
		previous.a = sum;
		return true;
	}

	/// Whether the constant `r` of integer type `type` is representable as the sign-extended 16-bit immediate.
	bool smallImmediate(nir::Ref r, TypeId type, int64_t& value) const {
		const uint64_t bits = m_.consts.record(r).bits;
		value = type == TypeId::I32 ? static_cast<int64_t>(static_cast<int32_t>(bits)) : static_cast<int64_t>(bits);
		return value >= -32768 && value <= 32767;
	}

	/// The family index of a comparison, with the unsigned ordering of pointers and unsigned predicates applied.
	int compareIndex(const nir::Inst& inst) const {
		const unsigned predicate = inst.flags & 7;
		const bool isUnsigned = (inst.flags & 8) != 0;
		const auto type = typeOfRef(inst.a);
		const bool unsignedOrder = isUnsigned || (type == TypeId::Ptr && predicate >= 2);
		return familyIndex(type, unsignedOrder);
	}

	Op fusedBranchOp(const nir::Inst& cmp, bool inverted) const {
		return fusedOp(comparisonOf(cmp), inverted, Op::CJMP_EQ_i32);
	}

	/// The compare-and-branch or compare-and-select form of a comparison (`first` is the first one of its family), for
	/// the opposite predicate if `inverted`, or COUNT. An equality has no signedness, so the unsigned types only have
	/// the four orderings. The opposite of an ordering of floats is its negation, which only the branches have.
	static Op fusedOp(const Comparison& comparison, bool inverted, Op first) {
		static constexpr unsigned opposite[] = {1, 0, 5, 4, 3, 2}; // eq ne lt le gt ge
		const unsigned given = comparison.predicate;
		const unsigned predicate = inverted ? opposite[given] : given;
		const int index = comparison.index;
		const bool wide = index == 3 || index == 7;
		if (index >= 8) {
			if (inverted && given >= 2) {
				return family(first, opIndex(Op::CJMP_NLT_f32) - opIndex(Op::CJMP_EQ_i32) +
				                         static_cast<int>(given - 2) * 2 + index - 8);
			}
			return family(first, opIndex(Op::CJMP_EQ_f32) - opIndex(Op::CJMP_EQ_i32) + static_cast<int>(predicate) * 2 +
			                         index - 8);
		}
		if (index != 2 && index != 3 && index != 6 && index != 7) {
			return Op::COUNT;
		}
		if (index <= 3 || predicate < 2) {
			return family(first, static_cast<int>(predicate * 2) + (wide ? 1 : 0));
		}
		return family(first, 12 + static_cast<int>(predicate - 2) * 2 + (wide ? 1 : 0));
	}

	void lowerCompare(uint32_t id, const nir::Inst& inst) {
		const unsigned predicate = inst.flags & 7;
		const bool isUnsigned = (inst.flags & 8) != 0;
		const auto type = typeOfRef(inst.a);
		// a pointer orders as unsigned 64-bit; equality does not care
		const bool unsignedOrder = isUnsigned || (type == TypeId::Ptr && predicate >= 2);
		const auto index = familyIndex(type, unsignedOrder);
		const auto l = reg(inst.a), r = reg(inst.b);
		releaseOperands(id);
		const auto dst = defineResult(id);
		emit(static_cast<Op>(opIndex(Op::EQ_i8) + static_cast<int>(predicate) * 10 + index), dst, l, r);
	}

	/// A range check whose result is needed as a bool.
	void lowerRangeCheck(uint32_t id, N op, const RangeCheck& range) {
		const auto comparison = emitRange(range);
		const Op compare =
		    static_cast<Op>(opIndex(Op::EQ_i8) + static_cast<int>(comparison.predicate) * 10 + comparison.index);
		if (range.rest == nir::NONE) {
			releaseOperands(id);
			emit(compare, defineResult(id), comparison.l, comparison.r);
			return;
		}
		emit(compare, scratch(0), comparison.l, comparison.r);
		const auto rest = reg(range.rest);
		releaseOperands(id);
		emit(op == N::And ? Op::AND_b : Op::OR_b, defineResult(id), rest, scratch(0));
	}

	void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
		const auto type = static_cast<TypeId>(inst.type);
		const bool isUnsigned = op == N::Shr && (inst.flags & 1) != 0;
		const auto index = familyIndex(type, isUnsigned);
		const unsigned bits = bitWidth(type);
		const auto value = reg(inst.a);
		// the amount is taken modulo the bit width (D10), by the instruction
		const uint16_t amount =
		    nir::isConstRef(inst.b) ? constSlot(m_.consts.record(inst.b).bits & (bits - 1)) : reg(inst.b);
		releaseOperands(id);
		const auto dst = defineResult(id);
		emit(family(op == N::Shl ? Op::SHL_i8 : Op::SHR_i8, index), dst, value, amount);
	}

	/// Where an exception raised at an instruction with unwind entry `unwind` continues: its landing pad, or the exit
	/// of the function.
	uint32_t unwindLabel(uint32_t unwind) {
		return unwind == nir::NO_CLEANUP ? exitLabel() : labelOf(unwind);
	}

	void lowerDivision(N op, uint32_t id, const nir::Inst& inst) {
		const auto type = static_cast<TypeId>(inst.type);
		if (nir::isFloat(type)) {
			const auto l = reg(inst.a), r = reg(inst.b);
			const auto dst = defineResult(id);
			if (op == N::Div) {
				emit(family(Op::DIV_i8, familyIndex(type, false)), dst, l, r);
			} else {
				emitHelperCall(
				    type == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
				                        : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64),
				    {type == TypeId::F32 ? Type::f32 : Type::f64, type == TypeId::F32 ? Type::f32 : Type::f64}, {l, r},
				    type == TypeId::F32 ? Type::f32 : Type::f64, dst);
			}
			return;
		}
		const bool isUnsigned = (inst.flags & 1) != 0;
		bool checked = (inst.flags & 2) != 0;
		if (nir::isConstRef(inst.b)) {
			const auto divisor = extended(m_.consts.record(inst.b).bits, bitWidth(type), !isUnsigned);
			// 0 and -1 may throw, or are not reached
			if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
				if (nir::isValueRef(inst.a) && lowerConstantDivision(op == N::Div, id, inst, isUnsigned, divisor)) {
					return;
				}
				checked = false;
			}
		}
		const auto index = familyIndex(type, isUnsigned);
		const auto l = reg(inst.a), r = reg(inst.b);
		if (checked) {
			// a zero divisor, or the signed minimum divided by -1, takes the cold path that throws (13 §5.10)
			const auto cold = newLabel();
			const auto target = unwindLabel(inst.c);
			cold_.push_back([this, cold, target]() {
				bind(cold);
				emitThrowArith();
				jump(target);
			});
			const auto dst = defineResult(id);
			fixups_.push_back({static_cast<uint32_t>(out_.code.size()), cold, Fixup::Field::SecondWord});
			emit(family(op == N::Div ? Op::DIVC_i8 : Op::MODC_i8, index), dst, l, r);
			emit(Op::TRAP);
			return;
		}
		const auto dst = defineResult(id);
		emit(family(op == N::Div ? Op::DIV_i8 : Op::MOD_i8, index), dst, l, r);
	}

	static uint64_t extended(uint64_t value, unsigned bits, bool isSigned) {
		const unsigned unused = 64 - bits;
		return isSigned ? static_cast<uint64_t>(static_cast<int64_t>(value << unused) >> unused)
		                : value << unused >> unused;
	}

	/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
	/// (ConstantDivision.hpp). That takes several instructions, which pay off in stitched code only; the interpreter
	/// just gets the forms that are one, and otherwise divides (false).
	bool lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, bool isUnsigned, uint64_t divisor) {
		const auto type = static_cast<TypeId>(inst.type);
		const unsigned bits = bitWidth(type);
		const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
		const uint64_t magnitude = negative ? 0 - divisor : divisor;
		const bool powerOfTwo = std::has_single_bit(magnitude);
		const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
		const auto value = reg(inst.a);
		if (powerOfTwo && isUnsigned) {
			const auto constant = constSlot(isDiv ? log : magnitude - 1);
			releaseOperands(id);
			const auto dst = defineResult(id);
			emit(family(isDiv ? Op::SHR_i8 : Op::BAND_i8, familyIndex(type, isDiv)), dst, value, constant);
			return true;
		}
		if (!program_.forJit) {
			return false;
		}

		// 64-bit operations on three temporaries, most of them in place; the last one writes the result, which may
		// share a register with the dividend
		const auto apply = [&](uint16_t to, Op op, uint16_t l, uint16_t r) {
			emit(op, to, l, r);
		};
		const uint16_t quotient = scratch(0), other = scratch(1);
		uint16_t x = value;
		if (bits < 64) {
			x = scratch(2);
			apply(x,
			      static_cast<Op>(opIndex(Op::CAST_i8_i8) + familyIndex(type, isUnsigned) * 10 + (isUnsigned ? 7 : 3)),
			      value, 0);
		}
		const Op shiftRight = isUnsigned ? Op::SHR_ui64 : Op::SHR_i64;
		if (powerOfTwo && log == 0) { // the smallest divisor of a signed type with a positive magnitude
			const auto dst = defineResult(id);
			emit(isDiv ? Op::MOV : Op::BXOR_i64, dst, value, isDiv ? uint16_t {0} : value);
			return true;
		} else if (powerOfTwo) {
			// round toward zero: a negative dividend is moved up by divisor - 1 first
			apply(quotient, Op::SHR_i64, x, constSlot(63));
			apply(quotient, Op::SHR_ui64, quotient, constSlot(64 - log));
			apply(quotient, Op::ADD_i64, quotient, x);
			if (!isDiv) {
				apply(quotient, Op::BAND_i64, quotient, constSlot(~(magnitude - 1)));
				apply(quotient, Op::SUB_i64, x, quotient);
				out_.code.back().a = defineResult(id);
				return true;
			}
			apply(quotient, Op::SHR_i64, quotient, constSlot(log));
		} else {
			// the quotient by the magnitude, still rounded down for a negative dividend
			const auto narrow =
			    bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
			if (narrow.fits) {
				apply(quotient, Op::MUL_i64, x, constSlot(narrow.multiplier));
				apply(quotient, shiftRight, quotient, constSlot(narrow.shift));
			} else {
				// a 32-bit value is far below the precision of the 64-bit reciprocal: its product needs no correction
				const auto wide = bits < 64    ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
				                  : isUnsigned ? unsignedMagic(magnitude)
				                               : signedMagic(magnitude);
				apply(quotient, isUnsigned ? Op::MULHI_ui64 : Op::MULHI_i64, x, constSlot(wide.multiplier));
				unsigned shift = wide.shift;
				if (wide.add && isUnsigned) {
					apply(other, Op::SUB_i64, x, quotient);
					apply(other, Op::SHR_ui64, other, constSlot(1));
					apply(quotient, Op::ADD_i64, quotient, other);
					--shift;
				} else if (wide.add) {
					apply(quotient, Op::ADD_i64, quotient, x);
				}
				if (shift != 0) {
					apply(quotient, shiftRight, quotient, constSlot(shift));
				}
			}
			if (!isUnsigned) {
				apply(other, Op::SHR_ui64, x, constSlot(63));
				apply(quotient, Op::ADD_i64, quotient, other);
			}
		}
		if (!isDiv) {
			// x - quotient * |d|, whatever the sign of the divisor
			if (magnitude <= 32767) {
				apply(quotient, Op::MUL_imm_i64, quotient, static_cast<uint16_t>(magnitude));
			} else {
				apply(quotient, Op::MUL_i64, quotient, constSlot(magnitude));
			}
			apply(quotient, Op::SUB_i64, x, quotient);
		} else if (negative) {
			apply(quotient, Op::SUB_i64, constSlot(0), quotient);
		}
		// (an unsigned 64-bit quotient may need no more than the product)
		out_.code.back().a = defineResult(id);
		return true;
	}

	/// The call of `nautilus_rt_throw_arith` through its capture thunk, which stores the exception for the pad.
	void emitThrowArith() {
		CallSite site;
		site.target = nirbackend::throwArithThunk();
		site.returnType = Type::v;
		site.argTypes = {Type::ptr};
		site.argRegs = {constSlot(reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()))};
		emitExternalCall(kNoReg, std::move(site));
	}

	// ---- casts ------------------------------------------------------------------------------------------------

	void lowerCast(uint32_t id, const nir::Inst& inst) {
		const auto kind = inst.flags & 15;
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		const auto src = reg(inst.a);
		releaseOperands(id);
		const auto dst = defineResult(id);
		if (widensI32(inst) && isExtendedAlready(inst)) {
			return emitMove(dst, src);
		}
		auto castOp = [&](int srcIndex, int dstIndex) {
			emit(static_cast<Op>(opIndex(Op::CAST_i8_i8) + srcIndex * 10 + dstIndex), dst, src);
		};
		switch (kind) {
		case 0: // sext
			if (from == TypeId::Bool) {
				// 0 or -1: zero-extend, then negate
				const auto widened = scratch(0);
				emit(static_cast<Op>(opIndex(Op::CAST_ui8_i8) + familyIndex(to, false)), widened, src);
				emit(family(Op::SUB_i8, familyIndex(to, false)), dst, constSlot(0), widened);
				return;
			}
			castOp(familyIndex(from, false), familyIndex(to, false));
			return;
		case 1: // zext
			castOp(familyIndex(from, true), familyIndex(to, true));
			return;
		case 2: // trunc
			castOp(familyIndex(from, false), familyIndex(to, false));
			return;
		case 3: // sitofp
			castOp(familyIndex(from, false), familyIndex(to, false));
			return;
		case 4: // uitofp
			castOp(familyIndex(from, true), familyIndex(to, false));
			return;
		case 5:   // fptosi
		case 6: { // fptoui: saturating (D11)
			const int width = familyIndex(to, kind == 6);
			if (width >= 8) {
				throw NotImplementedException("tbc: unsupported float to integer cast");
			}
			emit(family(from == TypeId::F32 ? Op::FTOI_f32_i8 : Op::FTOI_f64_i8, width), dst, src);
			return;
		}
		case 7: // fpext
		case 8: // fptrunc
			castOp(familyIndex(from, false), familyIndex(to, false));
			return;
		case 9:  // bitcast
		case 10: // ptrtoint
		case 11: // inttoptr
			emit(Op::MOV, dst, src);
			return;
		default:
			throw RuntimeException("tbc: an invalid cast kind");
		}
	}

	// ---- memory -----------------------------------------------------------------------------------------------

	Op memoryOp(Op base, TypeId type) const {
		if (type == TypeId::Bool) {
			return family(base, 10);
		}
		return family(base, familyIndex(type, false));
	}

	// ---- control flow -----------------------------------------------------------------------------------------

	struct Move {
		uint16_t to, from;
		Extension extension = Extension::None;
	};
	using Moves = std::vector<Move>;

	/// The moves that pass the arguments of an edge to the parameter registers of `target`. A coalesced argument is
	/// already there, and a parameter that nobody reads gets none. The start value of a counter is extended.
	Moves edgeMoves(uint32_t target, std::span<const uint32_t> args) {
		Moves moves;
		for (size_t i = 0; i < args.size(); ++i) {
			const uint32_t parameter = blocks_[target].first + static_cast<uint32_t>(i);
			if (uses_.useCount(parameter) == 0) {
				continue;
			}
			const uint16_t dst = parameterRegister(target, i);
			const uint16_t src = reg(args[i]);
			const auto extension = extensionOnEdge(parameter, args[i]);
			if (dst != src || extension != Extension::None) {
				moves.push_back({dst, src, extension});
			}
		}
		return moves;
	}

	void emitMove(const Move& move) {
		if (move.extension == Extension::None) {
			emitMove(move.to, move.from);
		} else {
			emit(move.extension == Extension::Sign ? Op::CAST_i32_i64 : Op::CAST_ui32_i64, move.to, move.from);
		}
	}

	/// Emits the moves of an edge: a parallel copy, since an argument may be a parameter of the target itself. A move
	/// is safe once no other pending move reads its destination.
	void emitParallelCopy(Moves pairs) {
		if (pairs.size() > 16) {
			return emitLargeParallelCopy(pairs);
		}
		// most edges have few moves, so they are searched
		size_t remaining = pairs.size();
		while (remaining > 0) {
			bool progressed = false;
			for (size_t i = 0; i < remaining;) {
				bool read = false;
				for (size_t j = 0; j < remaining && !read; ++j) {
					read = j != i && pairs[j].from == pairs[i].to;
				}
				if (read) {
					++i;
					continue;
				}
				emitMove(pairs[i]);
				pairs[i] = pairs[--remaining];
				progressed = true;
			}
			if (!progressed) {
				// only cycles are left: stash one destination in a temporary
				const uint16_t dst = pairs[0].to;
				const uint16_t temp = newRegister();
				emitMove(temp, dst);
				for (size_t j = 0; j < remaining; ++j) {
					if (pairs[j].from == dst) {
						pairs[j].from = temp;
					}
				}
			}
		}
	}

	/// The same in linear time: a move becomes safe when the last one that reads its destination is emitted.
	void emitLargeParallelCopy(Moves& pairs) {
		constexpr uint32_t kEmitted = kUnbound;
		std::unordered_map<uint16_t, uint32_t> writer; // the move that writes a register
		writer.reserve(pairs.size());
		for (uint32_t i = 0; i < pairs.size(); ++i) {
			writer.emplace(pairs[i].to, i);
		}
		std::vector<uint32_t> readers(pairs.size(), 0); // by move: how many pending ones read its destination
		const auto written = [&](const Move& move) {    // the move that writes what this one reads
			const auto found = writer.find(move.from);
			return found == writer.end() || &pairs[found->second] == &move ? kUnbound : found->second;
		};
		for (const auto& move : pairs) {
			if (const auto i = written(move); i != kUnbound) {
				++readers[i];
			}
		}
		// Emits a move and those that only waited for it.
		const auto emitFrom = [&](uint32_t i) {
			while (i != kUnbound && readers[i] == 0) {
				readers[i] = kEmitted;
				emitMove(pairs[i]);
				i = written(pairs[i]);
				if (i != kUnbound) {
					--readers[i];
				}
			}
		};
		for (uint32_t i = 0; i < pairs.size(); ++i) {
			emitFrom(i);
		}
		// Only cycles are left, in which one move reads each destination: stash one destination in a temporary.
		for (uint32_t i = 0; i < pairs.size(); ++i) {
			if (readers[i] == kEmitted) {
				continue;
			}
			const uint16_t temp = newRegister();
			emitMove(temp, pairs[i].to);
			uint32_t last = i; // the move that reads it
			for (uint32_t next = written(pairs[last]); next != i; next = written(pairs[last])) {
				last = next;
			}
			readers[i] = 0;
			// (looked up before the last move changes: it ends the chain that starts here)
			pairs[last].from = temp;
			emitFrom(i);
		}
	}

	/// Finds the blocks that only branch on to another one without a move (empty arms, critical edges whose arguments
	/// are coalesced). Jumps to such a block go to where it leads, so nothing is emitted for it.
	void threadBlocks() {
		const auto count = static_cast<uint32_t>(blocks_.size());
		auto forwardsTo = [&](uint32_t b) {
			const auto& block = blocks_[b];
			const nir::Inst& inst = insts_[block.first + block.argCount];
			if (b == 0 || static_cast<N>(inst.op) != N::Br || !invariants_.at(b).empty()) {
				return b;
			}
			const uint32_t* list = m_.extra.data() + inst.c;
			for (uint32_t i = 0; i < list[0]; ++i) {
				const uint32_t parameter = blocks_[inst.a].first + i;
				const nir::Ref value = aliased(list[1 + i]);
				if (uses_.useCount(parameter) != 0 && (!nir::isValueRef(value) || values_[value].folded ||
				                                       values_[value].classRoot != values_[parameter].classRoot ||
				                                       extensionOnEdge(parameter, list[1 + i]) != Extension::None)) {
					return b;
				}
			}
			return inst.a;
		};
		threaded_.resize(count);
		elided_.assign(count, 1);
		for (uint32_t b = 0; b < count; ++b) {
			uint32_t target = b;
			for (int hops = 0; hops < 8; ++hops) { // bounded: an endless loop may consist of such blocks only
				const uint32_t next = forwardsTo(target);
				if (next == target) {
					break;
				}
				target = next;
			}
			threaded_[b] = target;
		}
		elided_[0] = 0;
		for (const auto target : threaded_) {
			elided_[target] = 0;
		}
		for (uint32_t b = 0; b < count; ++b) {
			elided_[b] |= ifRole_[b] == IfRole::Arm;
		}
	}

	/// The label of the code that runs when `block` is entered.
	uint32_t labelOf(uint32_t block) const {
		return blockLabel_[threaded_.at(block)];
	}

	/// Continues at `target` after the moves of the edge: falls through, or jumps. A block that does nothing but branch
	/// on a condition, such as the header of a counted loop, is repeated here instead of jumped to, which
	/// saves the jump in every iteration.
	void continueAt(uint32_t target) {
		target = threaded_[target];
		if (target == nextBlock_) {
			return;
		}
		const auto& block = blocks_[target];
		const uint32_t last = block.first + block.count - 1;
		const nir::Inst& terminator = insts_[last];
		constexpr uint32_t kMaxOperations = 6;
		const uint32_t body = block.first + block.argCount;
		const auto emitsNothing = [&](uint32_t id) {
			return values_[id].folded || isHoisted(id);
		};
		if (static_cast<N>(terminator.op) == N::CondBr && ifRole_[target] == IfRole::None &&
		    last - body <= kMaxOperations && m_.extra[terminator.c + 1] == 0 && m_.extra[terminator.c + 3] == 0 &&
		    std::ranges::all_of(std::views::iota(body, last), emitsNothing)) {
			lowerCondBr(terminator);
			return;
		}
		jump(blockLabel_[target]);
	}

	// ---- if-conversion ----------------------------------------------------------------------------------------

	/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
	/// computes them, if there is one.
	struct Arm {
		uint32_t join;
		std::span<const uint32_t> args;
		uint32_t block = nir::NONE;
	};

	/// The side of the `if` at the end of `from` that enters `target`. An arm of its own is a block that only this
	/// branch enters and that does nothing but a few cheap operations without a side effect; `budget` is what is left
	/// for them.
	Arm armOf(uint32_t from, uint32_t target, std::span<const uint32_t> args, uint32_t& budget) const {
		const Arm direct {target, args};
		const auto& block = blocks_[target];
		if (predecessors_[target] != 1 || block.argCount != 0 || block.count - 1u > budget || target <= from ||
		    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
			return direct;
		}
		const nir::Inst& last = insts_[block.first + block.count - 1];
		if (static_cast<N>(last.op) != N::Br) {
			return direct;
		}
		for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
			switch (static_cast<N>(insts_[i].op)) {
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
			case N::Shl:
			case N::Shr:
			case N::Cast:
				break;
			default:
				return direct;
			}
		}
		budget -= block.count - 1u;
		const uint32_t* list = m_.extra.data() + last.c;
		return {last.a, std::span<const uint32_t>(list + 1, list[0]), target};
	}

	/// The arms of the `if` that ends block `b` if it is worth converting: `if (c) x = x + 1;` and the like, whose arms
	/// are computed ahead of the condition, which then selects the values that they pass to the block where they join.
	/// That takes about as long as a predicted branch, while one on data that does not repeat is mispredicted every
	/// other time.
	std::optional<std::array<Arm, 2>> convertibleArms(uint32_t b) const {
		constexpr uint32_t kMaxOperations = 2, kMaxSelects = 2;
		const nir::Inst& inst = insts_[blocks_[b].first + blocks_[b].count - 1];
		if (static_cast<N>(inst.op) != N::CondBr || nir::isConstRef(inst.a)) {
			return std::nullopt;
		}
		const uint32_t* list = m_.extra.data() + inst.c;
		// a branch that is known to go one way almost always is predicted
		if (const uint32_t probability = list[0];
		    probability != nir::NONE && (probability < (1u << 28) || probability > ~(1u << 28))) {
			return std::nullopt;
		}
		const uint32_t trueArgc = list[1];
		uint32_t budget = kMaxOperations;
		const Arm yes = armOf(b, inst.b, std::span<const uint32_t>(list + 2, trueArgc), budget);
		const Arm no =
		    armOf(b, list[2 + trueArgc], std::span<const uint32_t>(list + 4 + trueArgc, list[3 + trueArgc]), budget);
		if (yes.join != no.join) {
			return std::nullopt;
		}
		uint32_t selects = 0;
		for (uint32_t i = 0; i < yes.args.size(); ++i) {
			if (yes.args[i] != no.args[i] && uses_.useCount(blocks_[yes.join].first + i) != 0 &&
			    (++selects > kMaxSelects || nir::isFloat(typeOfRef(yes.args[i])))) {
				return std::nullopt;
			}
		}
		return std::array {yes, no};
	}

	void findIfs() {
		const auto count = static_cast<uint32_t>(blocks_.size());
		ifRole_.assign(count, IfRole::None);
		if (count < 3) {
			return;
		}
		predecessors_.assign(count, 0);
		const auto enter = [&](uint32_t target) {
			predecessors_[target] = static_cast<uint8_t>(std::min(predecessors_[target] + 1, 2));
		};
		for (const auto& block : blocks_) {
			const nir::Inst& last = insts_[block.first + block.count - 1];
			if (static_cast<N>(last.op) == N::Br) {
				enter(last.a);
			} else if (static_cast<N>(last.op) == N::CondBr) {
				const uint32_t* list = m_.extra.data() + last.c;
				enter(last.b);
				enter(list[2 + list[1]]);
			}
		}
		for (uint32_t b = 0; b < count; ++b) {
			if (const auto arms = convertibleArms(b)) {
				ifRole_[b] = IfRole::Branches;
				for (const Arm& arm : *arms) {
					if (arm.block != nir::NONE) {
						ifRole_[arm.block] = IfRole::Arm;
					}
				}
			}
		}
	}

	/// A value that a converted `if` passes to its join block: one that it selects, or the same one either way.
	struct Assignment {
		uint16_t dst, ifTrue, ifFalse;
		bool selects;
	};

	void lowerConvertedIf(uint32_t b, const nir::Inst& inst) {
		const auto [yes, no] = *convertibleArms(b);
		for (const Arm& arm : {yes, no}) {
			if (arm.block == nir::NONE) {
				continue;
			}
			const auto& block = blocks_[arm.block];
			for (uint32_t id = block.first; id + 1 < block.first + block.count; ++id) {
				if (!values_[id].folded && !isHoisted(id)) {
					lowerInstruction(id);
					releaseAfter(id);
				}
			}
		}
		const bool fused = values_[inst.a].folded;
		const auto comparison = fused ? emitComparison(inst.a) : Comparison {};
		const uint16_t l = fused ? comparison.l : reg(inst.a);
		const uint16_t r = fused ? comparison.r : l;
		const auto emitSelect = [&](uint16_t dst, uint16_t ifTrue, uint16_t ifFalse) {
			if (fused) {
				emit(fusedOp(comparison, false, Op::SELECT_EQ_i32), dst, l, r);
				emit(Op::TRAP, ifTrue, ifFalse);
			} else {
				emit(Op::SELECT, dst, l, ifTrue);
				emit(Op::TRAP, ifFalse);
			}
		};

		std::vector<Assignment> pending;
		for (uint32_t i = 0; i < yes.args.size(); ++i) {
			if (uses_.useCount(blocks_[yes.join].first + i) == 0) {
				continue;
			}
			const Assignment next {parameterRegister(yes.join, i), reg(yes.args[i]), reg(no.args[i]),
			                       yes.args[i] != no.args[i]};
			if (next.selects || next.dst != next.ifTrue) {
				pending.push_back(next);
			}
		}
		// the parameters are written one after the other, each when no other assignment reads it anymore
		Moves last;
		while (!pending.empty()) {
			const auto isRead = [&](const Assignment& a) {
				return std::ranges::any_of(pending, [&](const Assignment& other) {
					return &other != &a && (other.ifTrue == a.dst || other.ifFalse == a.dst ||
					                        (other.selects && (l == a.dst || r == a.dst)));
				});
			};
			auto next = std::ranges::find_if_not(pending, isRead);
			uint16_t dst;
			if (next == pending.end()) {
				next = pending.begin(); // a cycle: through a temporary
				dst = newRegister();
				last.push_back({next->dst, dst});
			} else {
				dst = next->dst;
			}
			next->selects ? emitSelect(dst, next->ifTrue, next->ifFalse) : emitMove(dst, next->ifTrue);
			pending.erase(next);
		}
		for (const auto& move : last) {
			emitMove(move.to, move.from);
		}
		for (const Arm& arm : {yes, no}) {
			if (arm.block != nir::NONE) {
				releaseOperands(blocks_[arm.block].first + blocks_[arm.block].count - 1);
			}
		}
		continueAt(yes.join);
	}

	void lowerCondBr(const nir::Inst& inst) {
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t trueArgc = list[1];
		const uint32_t falseBlock = list[2 + trueArgc];
		const uint32_t falseArgc = list[3 + trueArgc];
		Moves trueMoves = edgeMoves(inst.b, std::span<const uint32_t>(list + 2, trueArgc));
		Moves falseMoves = edgeMoves(falseBlock, std::span<const uint32_t>(list + 4 + trueArgc, falseArgc));
		const uint32_t trueTarget = threaded_[inst.b], falseTarget = threaded_[falseBlock];

		// Only the edge that is not jumped to can carry moves in place. The branch can be taken on the opposite
		// condition, so either edge can be that one; prefer the edge with moves, then the one that falls through.
		if (falseMoves.empty() && (!trueMoves.empty() || (trueTarget == nextBlock_ && falseTarget != nextBlock_))) {
			const bool fused = branchOn(inst.a, false, blockLabel_[falseTarget],
			                            trueMoves.empty() ? blockLabel_[trueTarget] : kUnbound);
			const auto branchEnd = out_.code.size();
			emitParallelCopy(std::move(trueMoves));
			if (trueTarget != nextBlock_) {
				jumpAfterBranch(blockLabel_[trueTarget], fused, branchEnd);
			}
			return;
		}
		// moves on both edges: those of the true edge go to a stub after the function body
		const auto label = trueMoves.empty() ? blockLabel_[trueTarget] : newLabel();
		const bool fused = branchOn(inst.a, true, label, falseMoves.empty() ? blockLabel_[falseTarget] : kUnbound);
		const auto branchEnd = out_.code.size();
		emitParallelCopy(std::move(falseMoves));
		if (falseTarget != nextBlock_) {
			jumpAfterBranch(blockLabel_[falseTarget], fused, branchEnd);
		}
		if (!trueMoves.empty()) {
			cold_.push_back([this, label, moves = std::move(trueMoves), trueTarget]() mutable {
				bind(label);
				emitParallelCopy(std::move(moves));
				jump(blockLabel_[trueTarget]);
			});
		}
	}

	void emitColdCode() {
		out_.coldStart = static_cast<uint32_t>(out_.code.size());
		// a cold block may add more cold blocks only through newLabel, never through cold_
		for (size_t i = 0; i < cold_.size(); ++i) {
			cold_[i]();
		}
		if (program_.recordSources) {
			out_.nirInst.resize(out_.code.size(), nir::NONE);
		}
	}

	// ---- calls ------------------------------------------------------------------------------------------------

	uint16_t addCallSite(CallSite&& site) {
		if (program_.callsites.size() >= kNoReg) {
			throw RuntimeException("tbc: too many call sites in program");
		}
		classifyCallSite(site);
		program_.callsites.emplace_back(std::move(site));
		return static_cast<uint16_t>(program_.callsites.size() - 1);
	}

	/// A call of `site.target`: for the interpreter in the form of its argument count, if it has one.
	void emitExternalCall(uint16_t dst, CallSite&& site) {
		const auto index = addCallSite(std::move(site));
		const auto& added = program_.callsites.back();
		Op op = Op::CALL_EXT;
		if (!program_.forJit && added.native == NativeCall::Integers) {
			op = family(Op::CALLN_0, static_cast<int>(added.argRegs.size()));
		}
		emit(op, dst, index);
	}

	/// A call of a native helper that cannot throw.
	void emitHelperCall(void* target, ArgumentList<Type> argTypes, ArgumentList<uint16_t> argRegs, Type returnType,
	                    uint16_t dst) {
		CallSite site;
		site.target = target;
		site.returnType = returnType;
		site.argTypes = std::move(argTypes);
		site.argRegs = std::move(argRegs);
		emitExternalCall(dst, std::move(site));
	}

	struct CallArgs {
		ArgumentList<uint16_t> regs;
		uint32_t unwind;
		uint32_t thunk;
	};

	CallArgs callArguments(const uint32_t* list) {
		CallArgs a;
		const uint32_t argc = list[0];
		for (uint32_t i = 0; i < argc; ++i) {
			a.regs.push_back(reg(list[1 + i]));
		}
		a.unwind = list[1 + argc];
		a.thunk = list[2 + argc];
		return a;
	}

	CallSite siteFor(uint32_t signature, ArgumentList<uint16_t> argRegs) {
		const auto& sig = m_.signatures[signature];
		CallSite site;
		site.returnType = tbcTypeOfWord(sig.result);
		for (uint32_t p = 0; p < sig.paramCount; ++p) {
			site.argTypes.push_back(tbcTypeOfWord(m_.paramType(sig, p)));
		}
		site.argRegs = std::move(argRegs);
		return site;
	}

	/// After a call that may throw: continue at the pad, or leave the function, if an exception is pending.
	void emitCheckPending(uint32_t unwind) {
		if (unwind != nir::NO_UNWIND) {
			emitBranch(Op::CHECK_PENDING, 0, unwindLabel(unwind));
		}
	}

	uint16_t resultRegister(uint32_t id, const nir::Inst& inst) {
		return static_cast<TypeId>(inst.type) == TypeId::Void ? kNoReg : defineResult(id);
	}

	/// Whether a function has the size of one that is inlined.
	bool isSmall(uint32_t function) const {
		constexpr size_t kMaxOperations = 24;
		const auto& record = m_.functions[function];
		if (record.blockCount != 1 || record.allocaCount != 0) {
			return false;
		}
		const size_t size = m_.functionInsts(function).size(), argCount = m_.functionBlocks(function)[0].argCount;
		return size > argCount && size - argCount <= kMaxOperations;
	}

	/// Whether a callee is one small block of plain value operations: less work than a call of it. It is still
	/// compiled, for other callers and as an export.
	bool isInlinable(uint32_t callee) const {
		if (inlining_ || callee == f_ || !isSmall(callee)) {
			return false;
		}
		const auto insts = m_.functionInsts(callee);
		const uint32_t argCount = m_.functionBlocks(callee)[0].argCount;
		if (static_cast<N>(insts.back().op) != N::Ret) {
			return false;
		}
		return std::ranges::all_of(insts.subspan(argCount, insts.size() - argCount - 1), [](const nir::Inst& inst) {
			switch (static_cast<N>(inst.op)) {
			case N::Div:
			case N::Rem:
				return (inst.flags & 2) == 0; // a checked one has an unwind target of its own
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::FNeg:
			case N::And:
			case N::Or:
			case N::Not:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
			case N::Shl:
			case N::Shr:
			case N::Cmp:
			case N::Select:
			case N::Cast:
			case N::Load:
			case N::Store:
			case N::DataAddr:
			case N::PtrConst:
				return true;
			default:
				return false;
			}
		});
	}

	/// Lowers the body of a callee in place of its call. Its parameters are the registers of the arguments, which
	/// nothing in one block writes.
	void lowerInlined(uint32_t id, const nir::Inst& call, uint32_t callee, const ArgumentList<uint16_t>& args) {
		const auto caller = std::tuple(insts_, blocks_);
		auto uses = std::exchange(uses_, nir::UseTable(m_, callee));
		auto values = std::exchange(values_, {});
		auto ranges = std::exchange(ranges_, {});
		auto splits = std::exchange(splits_, {});
		const bool foldsAcross = foldsAcross_;
		auto padEntries = std::exchange(lastPadEntry_, {});
		auto roles = std::exchange(ifRole_, {IfRole::None});
		insts_ = m_.functionInsts(callee);
		blocks_ = m_.functionBlocks(callee);
		inlining_ = true;
		inlinedArguments_ = {m_.extra.data() + call.c + 1, m_.extra[call.c]};
		analyzeValues();

		const auto& block = blocks_[0];
		for (uint32_t k = 0; k < block.argCount; ++k) {
			values_[block.first + k].reg = args[k];
		}
		const uint32_t ret = block.first + block.count - 1;
		const nir::Ref result = insts_[ret].a == nir::NONE ? nir::NONE : aliased(insts_[ret].a);
		size_t start = SIZE_MAX; // of the instruction that computes the result, if nothing follows it
		for (uint32_t k = block.first + block.argCount; k < ret; ++k) {
			if (!values_[k].folded) {
				start = out_.code.size();
				lowerInstruction(k);
				// (`addsToPrevious` writes it with the instruction in front)
				start = k != result                                                          ? SIZE_MAX
				        : start == out_.code.size() && start > 0 && addsImmediate(start - 1) ? start - 1
				                                                                             : start;
				releaseAfter(k);
			}
		}
		const uint16_t resultReg = result == nir::NONE ? kNoReg : reg(result);
		releaseOperands(ret);

		inlining_ = false;
		std::tie(insts_, blocks_) = caller;
		uses_ = std::move(uses);
		values_ = std::move(values);
		ranges_ = std::move(ranges);
		splits_ = std::move(splits);
		foldsAcross_ = foldsAcross;
		lastPadEntry_ = std::move(padEntries);
		ifRole_ = std::move(roles);
		if (resultReg == kNoReg || static_cast<TypeId>(call.type) == TypeId::Void) {
			return;
		}
		const auto dst = defineResult(id);
		if (start < out_.code.size() && start + opWords(out_.code[start].op) == out_.code.size() &&
		    out_.code[start].a == resultReg) {
			out_.code[start].a = dst;
		} else if (dst != resultReg) {
			emitMove(dst, resultReg);
		}
	}

	void lowerCall(uint32_t id, const nir::Inst& inst) {
		const auto& callee = m_.callees.at(inst.a);
		auto args = callArguments(m_.extra.data() + inst.c);
		if (static_cast<CalleeKind>(callee.kind) == CalleeKind::Internal && args.unwind == nir::NO_UNWIND &&
		    isInlinable(callee.target)) {
			return lowerInlined(id, inst, callee.target, args.regs);
		}
		auto site = siteFor(callee.signature, std::move(args.regs));
		const auto dst = resultRegister(id, inst);

		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::Internal: {
			site.internalFnIdx = callee.target;
			emit(Op::CALL, dst, static_cast<uint16_t>(callee.target), addCallSite(std::move(site)));
			emitCheckPending(args.unwind);
			return;
		}
		case CalleeKind::External:
			return emitNativeCall(std::move(site), nirbackend::resolvePointer(m_, callee.target, host_), args, dst);
		case CalleeKind::Intrinsic: {
			const auto* info = nir::intrinsicOf(m_, callee);
			if (info == nullptr) {
				throw RuntimeException("tbc: an intrinsic callee that is not registered");
			}
			// no backend lowering yet: call the fallback, through the intrinsic's capture thunk if it may throw
			if (args.unwind != nir::NO_UNWIND) {
				args.thunk = nir::NONE;
			}
			return emitNativeCall(std::move(site), info->fallback, args, dst, info->captureThunk);
		}
		case CalleeKind::Imported:
			return lowerImportedCall(std::move(site), callee, args, dst);
		}
	}

	/// A call of an exported function of another module (13 §5.7): load the entry point from the import slot and call
	/// it with the C convention of the signature. The slot is read with a plain load, which the target orders: the call
	/// depends on the loaded address.
	void lowerImportedCall(CallSite&& site, const nir::CalleeRecord& callee, const CallArgs& args, uint16_t dst) {
		if (host_.imports == nullptr) {
			throw RuntimeException("tbc: the module calls an imported function but was not linked");
		}
		const auto slot = callee.target;
		const auto target = newRegister();
		emit(memoryOp(Op::LOAD_i8, TypeId::Ptr), target,
		     constSlot(reinterpret_cast<uint64_t>(host_.imports->address(slot))));
		void* thunk = args.unwind == nir::NO_UNWIND ? nullptr : host_.imports->captureThunk(slot);
		if (thunk == nullptr) {
			emit(Op::CALL_IND, dst, target, addCallSite(std::move(site)));
		} else {
			// the exporter may be code that throws natively (a tier that unwinds): the thunk is a C++ frame that
			// catches it, as for an external call, so that it does not cross the interpreter
			site.argTypes.push_front(Type::ptr);
			site.argRegs.push_front(target);
			site.target = thunk;
			emitExternalCall(dst, std::move(site));
		}
		emitCheckPending(args.unwind);
	}

	void emitNativeCall(CallSite&& site, void* target, const CallArgs& args, uint16_t dst,
	                    void* intrinsicThunk = nullptr) {
		if (args.unwind == nir::NO_UNWIND) {
			site.target = target;
			emitExternalCall(dst, std::move(site));
			return;
		}
		// a call that may throw goes through the capture thunk, a real C++ frame, so that the exception is caught
		// before it crosses the dyncall trampoline; the target becomes the thunk's first argument
		void* thunk = intrinsicThunk;
		if (thunk == nullptr) {
			if (args.thunk == nir::NONE) {
				throw RuntimeException("tbc: a call that may throw names no capture thunk");
			}
			thunk = nirbackend::resolvePointer(m_, args.thunk, host_);
		}
		site.argTypes.push_front(Type::ptr);
		site.argRegs.push_front(constSlot(reinterpret_cast<uint64_t>(target)));
		site.target = thunk;
		emitExternalCall(dst, std::move(site));
		emitCheckPending(args.unwind);
	}

	void lowerCallIndirect(uint32_t id, const nir::Inst& inst) {
		const uint32_t* list = m_.extra.data() + inst.c;
		auto args = callArguments(list);
		auto site = siteFor(inst.b, std::move(args.regs));
		const auto target = reg(inst.a);
		const auto dst = resultRegister(id, inst);
		if (args.unwind == nir::NO_UNWIND) {
			emit(Op::CALL_IND, dst, target, addCallSite(std::move(site)));
			return;
		}
		if (args.thunk == nir::NONE) {
			throw RuntimeException("tbc: an indirect call that may throw names no capture thunk");
		}
		site.argTypes.push_front(Type::ptr);
		site.argRegs.push_front(target);
		site.target = nirbackend::resolvePointer(m_, args.thunk, host_);
		emitExternalCall(dst, std::move(site));
		emitCheckPending(args.unwind);
	}

	void lowerFuncAddr(uint32_t id, const nir::Inst& inst) {
		const auto& callee = m_.callees.at(inst.a);
		uint64_t address = 0;
		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::Internal:
			// internal functions have no machine code; the native closure built for them is a real C function
			address = reinterpret_cast<uint64_t>(closureEntry(program_, callee.target));
			break;
		case CalleeKind::External:
			address = reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, callee.target, host_));
			break;
		case CalleeKind::Imported:
			// the stub that calls through the import slot (13 §5.7) is not built by any backend yet; nothing in the C++
			// front end takes the address of an imported function
			throw NotImplementedException("tbc: the address of an imported function (funcaddr) is not supported");
		case CalleeKind::Intrinsic:
			throw RuntimeException("tbc: an intrinsic has no address");
		}
		values_[id].reg = constSlot(address);
	}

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
