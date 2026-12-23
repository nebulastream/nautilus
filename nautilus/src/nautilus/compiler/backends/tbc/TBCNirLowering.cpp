#include "nautilus/compiler/backends/tbc/TBCNirLowering.hpp"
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
#include <cstring>
#include <functional>
#include <map>
#include <utility>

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

uint64_t widthMask(unsigned bits) {
	return bits == 64 ? ~uint64_t {0} : (uint64_t {1} << bits) - 1;
}

class Lowering {
public:
	Lowering(const nir::Module& module, uint32_t function, TBCProgram& program, TBCFunction& out,
	         const nirbackend::HostEnvironment& host)
	    : m_(module), f_(function), rec_(module.functions[function]), insts_(module.functionInsts(function)),
	      blocks_(module.functionBlocks(function)), program_(program), out_(out), host_(host), uses_(module, function) {
	}

	void run() {
		const uint32_t blockCount = static_cast<uint32_t>(blocks_.size());
		blockLabel_.resize(blockCount);
		argRegs_.resize(blockCount);
		for (uint32_t b = 0; b < blockCount; ++b) {
			blockLabel_[b] = newLabel();
		}

		analyzeValues();
		coalesceBlockArguments();
		threadBlocks();

		// registers of the block arguments; those of the entry block are the function's parameters
		for (uint32_t b = 0; b < blockCount; ++b) {
			for (uint32_t k = 0; k < blocks_[b].argCount; ++k) {
				argRegs_[b].push_back(classRegister(blocks_[b].first + k));
			}
		}
		out_.argRegs = argRegs_[0];

		// one pinned register per alloca, laid out with its alignment; the pointers are computed at frame-push time
		uint32_t allocaOffset = 0;
		for (const auto& alloca : m_.functionAllocas(f_)) {
			const uint32_t align = alloca.align == 0 ? 1 : alloca.align;
			if (align > 16) {
				throw NotImplementedException("tbc: alloca alignment > 16 is not supported");
			}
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
	const nir::FunctionRecord& rec_;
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
		// Folding: an instruction that emits nothing, because each of its users reads its operands instead. Its users
		// are all in its own block.
		bool folded;
	};
	std::vector<Value> values_;
	static constexpr uint32_t kMaxClassSize = 16; // bounds the pairwise interference checks
	std::vector<uint32_t> lastPadEntry_; // block -> its last instruction that can continue at a landing pad, or 0

	std::vector<uint32_t> blockLabel_;
	std::vector<uint32_t>
	    threaded_;             // block -> the block where its execution starts (itself, unless it only branches on)
	std::vector<char> elided_; // block -> nothing jumps to it, so it is not emitted
	std::vector<std::vector<uint16_t>> argRegs_;
	std::vector<uint16_t> allocaRegs_;
	std::vector<std::pair<uint16_t, uint64_t>> constInits_;
	std::map<std::pair<uint64_t, uint32_t>, uint16_t> constRegs_; // (bits, constant pool index or ~0) -> register
	std::vector<uint16_t> scratch_;

	std::vector<uint16_t> freeRegs_;

	// ---- code and labels --------------------------------------------------------------------------------------

	struct Fixup {
		uint32_t at;    // the instruction the offset is relative to
		uint32_t label; // the branch target
		bool loHi;      // the offset sits in the a|b words of the second word of a fused branch (at + 1)
	};
	std::vector<int32_t> labelPos_;
	std::vector<Fixup> fixups_;
	std::vector<std::function<void()>> cold_;
	uint32_t exitLabel_ = kUnbound;
	uint32_t nextBlock_ = kUnbound; // the block emitted next, for fall-through

	uint32_t newLabel() {
		labelPos_.push_back(-1);
		return static_cast<uint32_t>(labelPos_.size() - 1);
	}
	void bind(uint32_t label) {
		labelPos_[label] = static_cast<int32_t>(out_.code.size());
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
		fixups_.push_back({static_cast<uint32_t>(out_.code.size()), label, false});
		emit(op, a);
	}
	/// A fused compare-and-branch: two words, the second one holds the offset (as in the 0.3 lowering).
	void emitFusedBranch(Op op, uint16_t l, uint16_t r, uint32_t label) {
		fixups_.push_back({static_cast<uint32_t>(out_.code.size()), label, true});
		emit(op, l, r);
		emit(Op::TRAP);
	}
	void jump(uint32_t label) {
		emitBranch(Op::JMP, 0, label);
	}

	void patchFixups() {
		for (const auto& fixup : fixups_) {
			const int32_t target = labelPos_[fixup.label];
			if (target < 0) {
				throw RuntimeException("tbc: a branch to a label that was never bound");
			}
			const auto packed = static_cast<uint32_t>(target - static_cast<int32_t>(fixup.at));
			if (fixup.loHi) {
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
		auto key = std::make_pair(bits, ~0u);
		auto it = constRegs_.find(key);
		if (it != constRegs_.end()) {
			return it->second;
		}
		const auto reg = newRegister();
		constInits_.emplace_back(reg, bits);
		constRegs_.emplace(key, reg);
		return reg;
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

	/// The register that holds the value of `r`.
	uint16_t reg(nir::Ref r) {
		if (nir::isConstRef(r)) {
			return constSlot(m_.consts.record(r).bits);
		}
		const auto reg = values_[r].reg;
		if (reg == kUnbound) {
			throw RuntimeException("tbc: value %" + std::to_string(r) + " is used before it is lowered");
		}
		return static_cast<uint16_t>(reg);
	}

	uint16_t defineResult(uint32_t id) {
		Value& value = values_[id];
		if (values_[value.classRoot].classSize > 1) {
			return classRegister(id); // the register of the block parameter that it is passed to
		}
		uint16_t r;
		if (value.localTemp && !freeRegs_.empty()) {
			r = freeRegs_.back();
			freeRegs_.pop_back();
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

	/// Whether `id`, whose users are all in its own block, needs no instruction of its own: `ptr + constant` becomes
	/// the offset of the loads and stores that use it, and the scaled (and widened) index of `ptr + index * size`
	/// becomes the operand of one indexed-address instruction. The users must have been decided already.
	bool foldsIntoUsers(uint32_t id, const nir::Inst& inst, std::span<const uint32_t> users) const {
		auto addsToPointer = [&](const nir::Inst& add) {
			return static_cast<N>(add.op) == N::Add && static_cast<TypeId>(add.type) == TypeId::Ptr &&
			       (add.a == id) != (add.b == id) && !nir::isConstRef(add.a) && !nir::isConstRef(add.b);
		};
		switch (static_cast<N>(inst.op)) {
		case N::Add: {
			nir::Ref base;
			int64_t offset;
			return constantOffset(inst, base, offset) && std::ranges::all_of(users, [&](uint32_t user) {
				       const auto op = static_cast<N>(insts_[user].op);
				       return op == N::Load || (op == N::Store && insts_[user].b != id);
			       });
		}
		case N::Mul:
		case N::Shl:
			return scaleOf(inst) >= 0 &&
			       std::ranges::all_of(users, [&](uint32_t user) { return addsToPointer(insts_[user]); });
		case N::Cast:
			return widensI32(inst) && std::ranges::all_of(users, [&](uint32_t user) {
				       return (values_[user].folded && scaleOf(insts_[user]) >= 0) || addsToPointer(insts_[user]);
			       });
		default:
			return false;
		}
	}

	/// The base register and the constant offset of a load or store address.
	std::pair<uint16_t, uint16_t> foldedAddress(nir::Ref address) {
		nir::Ref base = 0;
		int64_t offset = 0;
		constantOffset(insts_[address], base, offset);
		return {reg(base), static_cast<uint16_t>(offset)};
	}

	/// `ptr + index` whose index is folded: one indexed-address instruction.
	bool lowerIndexedAddress(uint32_t id, const nir::Inst& inst) {
		nir::Ref base = inst.a, index = inst.b;
		if (nir::isValueRef(base) && values_[base].folded) {
			std::swap(base, index);
		}
		if (!nir::isValueRef(index) || !values_[index].folded) {
			return false;
		}
		int scale = scaleOf(insts_[index]);
		if (scale >= 0) {
			index = insts_[index].a;
		} else {
			scale = 0; // a widened index of a byte array
		}
		Op op = Op::ADDR_i64_x1;
		if (values_[index].folded) {
			op = (insts_[index].flags & 15) == 0 ? Op::ADDR_i32_x1 : Op::ADDR_ui32_x1;
			index = insts_[index].a;
		}
		const auto l = reg(base), r = reg(index);
		releaseOperands(id);
		const auto dst = defineResult(id);
		emit(family(op, scale), dst, l, r);
		return true;
	}

	// ---- lifetimes --------------------------------------------------------------------------------------------

	/// Fills `values_` and `lastPadEntry_`. Users come after what they use, so one pass that goes backward through each
	/// block sees them first. The use table lists them in order, so its ends tell the last one and whether all of them
	/// are in the block, without another walk over the operands.
	void analyzeValues() {
		values_.resize(insts_.size());
		lastPadEntry_.assign(blocks_.size(), 0);
		for (uint32_t b = 0; b < blocks_.size(); ++b) {
			const auto& block = blocks_[b];
			const uint32_t firstInst = block.first + block.argCount;
			bool folds = false; // whether an instruction of the block is folded
			for (uint32_t id = block.first + block.count; id-- > block.first;) {
				const nir::Inst& inst = insts_[id];
				const auto users = uses_.users(id);
				uint32_t lastUse = 0;
				bool local = true;
				if (!users.empty()) {
					lastUse = users.back();
					local = users.front() >= block.first && lastUse < block.first + block.count;
				}
				if (folds && local) {
					for (const auto user : users) {
						lastUse = std::max(lastUse, values_[user].folded ? values_[user].lastUse : user);
					}
				}
				bool folded = false;
				if (id >= firstInst) {
					switch (static_cast<N>(inst.op)) {
					case N::Add:
					case N::Mul:
					case N::Shl:
					case N::Cast:
						folded = local && !users.empty() && foldsIntoUsers(id, inst, users);
						folds |= folded;
						break;
					case N::Div:
					case N::Rem:
					case N::Call:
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
				               .folded = folded};
			}
		}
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
		const auto users = uses_.users(other);
		for (auto it = std::lower_bound(users.begin(), users.end(), block.first);
		     it != users.end() && *it < block.first + block.count; ++it) {
			if ((values_[*it].folded ? values_[*it].lastUse : *it) > from) {
				return true;
			}
		}
		return false;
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
			if (static_cast<N>(terminator.op) != N::Br) {
				continue;
			}
			const uint32_t* list = m_.extra.data() + terminator.c;
			if (list[0] == 0) {
				continue;
			}
			const uint32_t pad = lastPadEntry_[b];
			for (uint32_t i = 0; i < list[0]; ++i) {
				const nir::Ref value = list[1 + i];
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

	const nir::BlockRecord& blockOfValue(uint32_t id) const {
		auto it = std::upper_bound(blocks_.begin(), blocks_.end(), id,
		                           [](uint32_t v, const nir::BlockRecord& block) { return v < block.first; });
		return *(it - 1);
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
	void releaseOperands(uint32_t id) {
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
	void releaseAfter(uint32_t id) {
		releaseOperands(id);
		if (values_[id].pooled && values_[id].lastUse == 0) {
			release(values_[id]);
		}
	}

	void release(Value& value) {
		value.pooled = false;
		freeRegs_.push_back(static_cast<uint16_t>(value.reg));
	}

	// ---- blocks -----------------------------------------------------------------------------------------------

	void lowerBlock(uint32_t b) {
		bind(blockLabel_[b]);
		nextBlock_ = b + 1;
		while (nextBlock_ < blocks_.size() && elided_[nextBlock_]) {
			++nextBlock_;
		}
		const auto& block = blocks_[b];
		for (uint32_t k = block.argCount; k < block.count; ++k) {
			if (values_[block.first + k].folded) {
				continue; // its users read its operands
			}
			lowerInstruction(block.first + k);
			if (program_.recordSources) {
				out_.nirInst.resize(out_.code.size(), block.first + k);
			}
			releaseAfter(block.first + k);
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
			const auto dst = defineResult(id);
			emit(static_cast<TypeId>(inst.type) == TypeId::F32 ? Op::NEG_f32 : Op::NEG_f64, dst, src);
			return;
		}
		case N::And:
		case N::Or: {
			const auto l = reg(inst.a), r = reg(inst.b);
			const auto dst = defineResult(id);
			emit(op == N::And ? Op::AND_b : Op::OR_b, dst, l, r);
			return;
		}
		case N::Not: {
			const auto src = reg(inst.a);
			const auto dst = defineResult(id);
			emit(Op::NOT_b, dst, src);
			return;
		}
		case N::BAnd:
		case N::BOr:
		case N::BXor: {
			const auto base = op == N::BAnd ? Op::BAND_i8 : op == N::BOr ? Op::BOR_i8 : Op::BXOR_i8;
			const auto l = reg(inst.a), r = reg(inst.b);
			const auto dst = defineResult(id);
			emit(family(base, familyIndex(static_cast<TypeId>(inst.type), false)), dst, l, r);
			return;
		}
		case N::BNot: {
			const auto src = reg(inst.a);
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
			const auto cond = reg(inst.a), t = reg(inst.b), f = reg(inst.c);
			const auto dst = defineResult(id);
			emit(Op::SELECT, dst, cond, t);
			out_.code.push_back(Instr {opIndex(Op::TRAP), f, 0, 0}); // the operand word is never dispatched
			return;
		}
		case N::Cast:
			return lowerCast(id, inst);
		case N::Load: {
			if (nir::isValueRef(inst.a) && values_[inst.a].folded) {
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
		if (op == N::Add && type == TypeId::Ptr && lowerIndexedAddress(id, inst)) {
			return;
		}
		const int index = familyIndex(type, false);
		// a small constant operand folds into the 16-bit immediate of the i32/i64 forms (`c` of the instruction)
		if (index == 2 || index == 3) {
			nir::Ref value = inst.a, constant = inst.b;
			if (!nir::isConstRef(constant) && nir::isConstRef(value) && op != N::Sub) {
				std::swap(value, constant); // add and mul commute
			}
			int64_t imm;
			if (nir::isConstRef(constant) && !nir::isConstRef(value) && smallImmediate(constant, type, imm)) {
				const auto l = reg(value);
				releaseOperands(id);
				const auto dst = defineResult(id);
				const Op immBase = op == N::Add ? Op::ADD_imm_i32 : op == N::Sub ? Op::SUB_imm_i32 : Op::MUL_imm_i32;
				emit(static_cast<Op>(opIndex(immBase) + (index == 3 ? 1 : 0)), dst, l, static_cast<uint16_t>(imm));
				return;
			}
		}
		const auto l = reg(inst.a), r = reg(inst.b);
		releaseOperands(id);
		const auto dst = defineResult(id);
		emit(family(base, index), dst, l, r);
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

	/// The compare-and-branch form of a comparison, for the opposite predicate if `inverted`, or COUNT. An equality has
	/// no signedness, so the unsigned types only have the four orderings.
	Op fusedBranchOp(const nir::Inst& cmp, bool inverted) const {
		static constexpr unsigned opposite[] = {1, 0, 5, 4, 3, 2}; // eq ne lt le gt ge
		const unsigned given = cmp.flags & 7;
		const unsigned predicate = inverted ? opposite[given] : given;
		const int index = compareIndex(cmp);
		const bool wide = index == 3 || index == 7;
		if (index != 2 && index != 3 && index != 6 && index != 7) {
			return Op::COUNT;
		}
		if (index <= 3 || predicate < 2) {
			return static_cast<Op>(opIndex(Op::CJMP_EQ_i32) + predicate * 2 + (wide ? 1 : 0));
		}
		return static_cast<Op>(opIndex(Op::CJMP_LT_ui32) + (predicate - 2) * 2 + (wide ? 1 : 0));
	}

	/// A comparison of i32 or i64 whose only user is the conditional branch right behind it: the branch compares and
	/// jumps in one instruction (`tbc.superinstructions` of the 0.3 lowering).
	bool fusesIntoBranch(uint32_t id) const {
		const nir::Inst& inst = insts_[id];
		if (static_cast<N>(inst.op) != N::Cmp || uses_.useCount(id) != 1 || id + 1 >= insts_.size()) {
			return false;
		}
		const nir::Inst& next = insts_[id + 1];
		if (static_cast<N>(next.op) != N::CondBr || next.a != id) {
			return false;
		}
		return fusedBranchOp(inst, false) != Op::COUNT;
	}

	void lowerCompare(uint32_t id, const nir::Inst& inst) {
		if (fusesIntoBranch(id)) {
			return; // emitted by the branch
		}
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

	void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
		const auto type = static_cast<TypeId>(inst.type);
		const bool isUnsigned = op == N::Shr && (inst.flags & 1) != 0;
		const auto index = familyIndex(type, isUnsigned);
		const unsigned bits = bitWidth(type);
		const auto value = reg(inst.a);
		// the amount is taken modulo the bit width (D10)
		uint16_t amount;
		if (nir::isConstRef(inst.b)) {
			amount = constSlot(m_.consts.record(inst.b).bits & (bits - 1));
		} else {
			amount = scratch(0);
			emit(family(Op::BAND_i8, index), amount, reg(inst.b), constSlot(bits - 1));
		}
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
		const bool checked = (inst.flags & 2) != 0;
		const auto index = familyIndex(type, isUnsigned);
		const unsigned bits = bitWidth(type);
		const auto l = reg(inst.a), r = reg(inst.b);
		if (checked) {
			// the divisor is zero, or the signed minimum is divided by -1: take the cold path that throws (13 §5.10)
			const auto zero = scratch(0);
			emit(family(Op::EQ_i8, index), zero, r, constSlot(0));
			uint16_t bad = zero;
			if (!isUnsigned) {
				const auto isMin = scratch(1), isMinusOne = scratch(2);
				emit(family(Op::EQ_i8, index), isMin, l, constSlot(uint64_t {1} << (bits - 1)));
				emit(family(Op::EQ_i8, index), isMinusOne, r, constSlot(widthMask(bits)));
				emit(Op::AND_b, isMin, isMin, isMinusOne);
				emit(Op::OR_b, zero, zero, isMin);
			}
			const auto cold = newLabel();
			emitBranch(Op::CJMP, bad, cold);
			const auto target = unwindLabel(inst.c);
			cold_.push_back([this, cold, target]() {
				bind(cold);
				emitThrowArith();
				jump(target);
			});
		}
		const auto dst = defineResult(id);
		emit(family(op == N::Div ? Op::DIV_i8 : Op::MOD_i8, index), dst, l, r);
	}

	/// The call of `nautilus_rt_throw_arith` through its capture thunk, which stores the exception for the pad.
	void emitThrowArith() {
		CallSite site;
		site.target = nirbackend::throwArithThunk();
		site.returnType = Type::v;
		site.argTypes = {Type::ptr};
		site.argRegs = {constSlot(reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()))};
		emit(Op::CALL_EXT, kNoReg, addCallSite(std::move(site)));
	}

	// ---- casts ------------------------------------------------------------------------------------------------

	void lowerCast(uint32_t id, const nir::Inst& inst) {
		const auto kind = inst.flags & 15;
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		const auto src = reg(inst.a);
		const auto dst = defineResult(id);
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
		case 6: { // fptoui: saturating, through a helper (D11)
			const bool isSigned = kind == 5;
			const unsigned bits = bitWidth(to);
			void* helper = nirbackend::floatToIntHelper(isSigned, bits, bitWidth(from));
			if (helper == nullptr) {
				throw NotImplementedException("tbc: unsupported float to integer cast");
			}
			const auto resultType = bits == 8    ? (isSigned ? Type::i8 : Type::ui8)
			                        : bits == 16 ? (isSigned ? Type::i16 : Type::ui16)
			                        : bits == 32 ? (isSigned ? Type::i32 : Type::ui32)
			                                     : (isSigned ? Type::i64 : Type::ui64);
			// the result register was defined above; the call writes it
			CallSite site;
			site.target = helper;
			site.returnType = resultType;
			site.argTypes = {from == TypeId::F32 ? Type::f32 : Type::f64};
			site.argRegs = {src};
			emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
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

	using Moves = std::vector<std::pair<uint16_t, uint16_t>>; // destination, source

	/// The moves that pass the arguments of an edge to the parameter registers of `target`. A coalesced argument is
	/// already there, and a parameter that nobody reads gets none.
	Moves edgeMoves(uint32_t target, std::span<const uint32_t> args) {
		Moves moves;
		for (size_t i = 0; i < args.size(); ++i) {
			if (uses_.useCount(blocks_[target].first + static_cast<uint32_t>(i)) == 0) {
				continue;
			}
			const uint16_t dst = argRegs_[target][i];
			const uint16_t src = reg(args[i]);
			if (dst != src) {
				moves.emplace_back(dst, src);
			}
		}
		return moves;
	}

	/// Emits the moves of an edge: a parallel copy, since an argument may be a parameter of the target itself.
	void emitParallelCopy(Moves pairs) {
		// a move is safe once no other pending move reads its destination; edges have few moves, so they are searched
		size_t remaining = pairs.size();
		while (remaining > 0) {
			bool progressed = false;
			for (size_t i = 0; i < remaining;) {
				const auto [dst, src] = pairs[i];
				bool read = false;
				for (size_t j = 0; j < remaining && !read; ++j) {
					read = j != i && pairs[j].second == dst;
				}
				if (read) {
					++i;
					continue;
				}
				emit(Op::MOV, dst, src);
				pairs[i] = pairs[--remaining];
				progressed = true;
			}
			if (!progressed) {
				// only cycles are left: stash one destination in a temporary
				const uint16_t dst = pairs[0].first;
				const uint16_t temp = newRegister();
				emit(Op::MOV, temp, dst);
				for (size_t j = 0; j < remaining; ++j) {
					if (pairs[j].second == dst) {
						pairs[j].second = temp;
					}
				}
			}
		}
	}

	/// Finds the blocks that only branch on to another one without a move (empty arms, critical edges whose arguments
	/// are coalesced). Jumps to such a block go to where it leads, so nothing is emitted for it.
	void threadBlocks() {
		const auto count = static_cast<uint32_t>(blocks_.size());
		auto forwardsTo = [&](uint32_t b) {
			const auto& block = blocks_[b];
			const nir::Inst& inst = insts_[block.first + block.argCount];
			if (b == 0 || static_cast<N>(inst.op) != N::Br) {
				return b;
			}
			const uint32_t* list = m_.extra.data() + inst.c;
			for (uint32_t i = 0; i < list[0]; ++i) {
				const uint32_t parameter = blocks_[inst.a].first + i;
				if (uses_.useCount(parameter) != 0 &&
				    (!nir::isValueRef(list[1 + i]) || values_[list[1 + i]].folded ||
				     values_[list[1 + i]].classRoot != values_[parameter].classRoot)) {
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
		const uint32_t body = block.count - block.argCount;
		if (static_cast<N>(terminator.op) == N::CondBr &&
		    (body == 1 || (body == 2 && !nir::isConstRef(terminator.a) && fusesIntoBranch(terminator.a))) &&
		    m_.extra[terminator.c + 1] == 0 && m_.extra[terminator.c + 3] == 0) {
			lowerCondBr(terminator);
			return;
		}
		jump(blockLabel_[target]);
	}

	void lowerCondBr(const nir::Inst& inst) {
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t trueArgc = list[1];
		const uint32_t falseBlock = list[2 + trueArgc];
		const uint32_t falseArgc = list[3 + trueArgc];
		const bool fused = !nir::isConstRef(inst.a) && fusesIntoBranch(inst.a);
		const nir::Inst* cmp = fused ? &insts_[inst.a] : nullptr;
		const auto cond = fused ? uint16_t {0} : reg(inst.a);
		Moves trueMoves = edgeMoves(inst.b, std::span<const uint32_t>(list + 2, trueArgc));
		Moves falseMoves = edgeMoves(falseBlock, std::span<const uint32_t>(list + 4 + trueArgc, falseArgc));
		const uint32_t trueTarget = threaded_[inst.b], falseTarget = threaded_[falseBlock];

		// Only the edge that is not jumped to can carry moves in place. A fused comparison can branch on the opposite
		// condition, so either edge can be that one; prefer the edge with moves, then the one that falls through.
		if (fused && falseMoves.empty() &&
		    (!trueMoves.empty() || (trueTarget == nextBlock_ && falseTarget != nextBlock_))) {
			emitFusedBranch(fusedBranchOp(*cmp, true), reg(cmp->a), reg(cmp->b), blockLabel_[falseTarget]);
			emitParallelCopy(std::move(trueMoves));
			if (trueTarget != nextBlock_) {
				jump(blockLabel_[trueTarget]);
			}
			return;
		}
		// moves on both edges: those of the true edge go to a stub after the function body
		const auto label = trueMoves.empty() ? blockLabel_[trueTarget] : newLabel();
		if (fused) {
			emitFusedBranch(fusedBranchOp(*cmp, false), reg(cmp->a), reg(cmp->b), label);
		} else {
			emitBranch(Op::CJMP, cond, label);
		}
		emitParallelCopy(std::move(falseMoves));
		if (falseTarget != nextBlock_) {
			jump(blockLabel_[falseTarget]);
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
		program_.callsites.emplace_back(std::move(site));
		return static_cast<uint16_t>(program_.callsites.size() - 1);
	}

	/// A call of a native helper that cannot throw.
	void emitHelperCall(void* target, std::vector<Type> argTypes, std::vector<uint16_t> argRegs, Type returnType,
	                    uint16_t dst) {
		CallSite site;
		site.target = target;
		site.returnType = returnType;
		site.argTypes = std::move(argTypes);
		site.argRegs = std::move(argRegs);
		emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
	}

	struct CallArgs {
		std::vector<uint16_t> regs;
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

	CallSite siteFor(uint32_t signature, std::vector<uint16_t> argRegs) {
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

	void lowerCall(uint32_t id, const nir::Inst& inst) {
		const auto& callee = m_.callees.at(inst.a);
		auto args = callArguments(m_.extra.data() + inst.c);
		auto site = siteFor(callee.signature, args.regs);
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
	void lowerImportedCall(CallSite site, const nir::CalleeRecord& callee, const CallArgs& args, uint16_t dst) {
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
			site.argTypes.insert(site.argTypes.begin(), Type::ptr);
			site.argRegs.insert(site.argRegs.begin(), target);
			site.target = thunk;
			emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
		}
		emitCheckPending(args.unwind);
	}

	void emitNativeCall(CallSite site, void* target, const CallArgs& args, uint16_t dst,
	                    void* intrinsicThunk = nullptr) {
		if (args.unwind == nir::NO_UNWIND) {
			site.target = target;
			emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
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
		site.argTypes.insert(site.argTypes.begin(), Type::ptr);
		site.argRegs.insert(site.argRegs.begin(), constSlot(reinterpret_cast<uint64_t>(target)));
		site.target = thunk;
		emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
		emitCheckPending(args.unwind);
	}

	void lowerCallIndirect(uint32_t id, const nir::Inst& inst) {
		const uint32_t* list = m_.extra.data() + inst.c;
		auto args = callArguments(list);
		auto site = siteFor(inst.b, args.regs);
		const auto target = reg(inst.a);
		const auto dst = resultRegister(id, inst);
		if (args.unwind == nir::NO_UNWIND) {
			emit(Op::CALL_IND, dst, target, addCallSite(std::move(site)));
			return;
		}
		if (args.thunk == nir::NONE) {
			throw RuntimeException("tbc: an indirect call that may throw names no capture thunk");
		}
		site.argTypes.insert(site.argTypes.begin(), Type::ptr);
		site.argRegs.insert(site.argRegs.begin(), target);
		site.target = nirbackend::resolvePointer(m_, args.thunk, host_);
		emit(Op::CALL_EXT, dst, addCallSite(std::move(site)));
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
		out_.initImage.assign(nextRegister_, 0);
		for (const auto& [r, bits] : constInits_) {
			out_.initImage[r] = bits;
		}
		// +2 slack slots so the alloca area can be 16-aligned at runtime
		const uint32_t allocaSlots = out_.allocaBytes > 0 ? (out_.allocaBytes + 7) / 8 + 2 : 0;
		out_.frameSlots = 3 + nextRegister_ + allocaSlots;
	}
};

} // namespace

void TBCNirLowering::lower(const nir::Module& module, uint32_t function, TBCProgram& program, TBCFunction& out,
                           const nirbackend::HostEnvironment& host) {
	Lowering(module, function, program, out, host).run();
}

} // namespace nautilus::compiler::tbc
