#include "nautilus/compiler/backends/tbc/jit/TBCEmitter.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencils.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <algorithm>
#include <array>
#include <asmjit/core.h>
#include <cstddef>
#include <cstring>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

// Copy-and-patch stitcher.
//
// Every function is emitted in one walk over its bytecode: an instruction that computes something copies the stencil
// for its operands and patches the holes, and the few that move values or change the frame (moves, jumps, calls,
// returns) are emitted by hand (TBCEmitter.hpp).
//
// Operands live in the slots of the frame, like in the interpreter. The slots that the function uses most, counted by
// loop depth, are "pinned": they live in a machine register, and their slot is out of date. A pin holds for the whole
// function, or for a loop that has an assignment of its own (LoopPins). A slot is written back where something needs
// the values in memory:
//  - around calls, for the pins that the callee may overwrite
//  - at the edges into and out of a loop in which it has another place
//  - for the rare combination of operand places that has no stencil
//
// Calls between stitched functions are machine calls, so that returns are predicted. The frames of the values are still
// on the stack of the VM, at a fixed distance from the caller's; the callee checks that its own fits.
//
// The code is position-independent, apart from the addresses of native functions and call sites. It is published
// through asmjit's JitAllocator, which owns the W^X policy (dual mapping where required, MAP_JIT + thread JIT-write
// toggles on macOS) and the instruction-cache flush.

namespace nautilus::compiler::tbc::jit {

#if defined(__x86_64__) || defined(__aarch64__)

namespace {

asmjit::JitAllocator& jitAllocator() {
	// never destroyed: an engine with static storage duration may release its code later
	static auto* const allocator = new asmjit::JitAllocator();
	return *allocator;
}

/// Concrete stitched-code handle: releases the executable span on program destruction.
struct StitchedCode final : TBCJitCode {
	void* rx = nullptr;
	~StitchedCode() override {
		if (rx != nullptr) {
			jitAllocator().release(rx);
		}
	}
};

constexpr int64_t kSlotBytes = 8;
constexpr uint32_t kHeaderSlots = 3; // TBCFunction: the frame layout
constexpr MachineReg kNoPin = 0xFF;
/// With more constants than this a function calls a helper to initialize its frame.
constexpr size_t kInlineConstants = 16;

RegClass classOf(Type type) {
	return isFloat(type) ? RegClass::Float : RegClass::Int;
}

/// The value of a MOV_imm opcode as it is in the slot.
uint64_t movedImmediate(const Instr& inst) {
	const auto value = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(inst.c)));
	switch (static_cast<Op>(inst.op)) {
	case Op::MOV_imm_i8:
	case Op::MOV_imm_ui8:
		return value & 0xFF;
	case Op::MOV_imm_i16:
	case Op::MOV_imm_ui16:
		return value & 0xFFFF;
	case Op::MOV_imm_i32:
	case Op::MOV_imm_ui32:
		return value & 0xFFFFFFFF;
	default:
		return value;
	}
}

/// What an opcode is to the stitcher: the ones that it encodes itself, or a stencil.
enum class Form : uint8_t {
	Stencil,
	Nop,
	Move,
	MoveImmediate,
	Jump,
	Return,
	Call,
	NativeCall,
	IndirectCall,
	CheckPending,
	Select,
	// these are stencils as long as the operand that may be a constant is none:
	Shift,
	Arithmetic, // a = b op c
	Scaled,     // a = b + c * 2^n
	Compare,    // branches, compares integers
	Predicate,  // a = b < c, compares integers
	// a = b op the immediate c:
	ArithmeticImmediate,
	Bool, // a = b and c, a = b or c
	// x86-64 only; stencils for AArch64:
	Load,           // a = [address of b and c]
	Store,          // [address of a and c] = b
	LoadAndAdd,     // a += [address of b and c]
	IndexedAddress, // a = address of b and c
};
/// What an address adds to its base register: nothing or the immediate c, or the index c.
enum class IndexKind : uint8_t { None, Offset, Signed32, Unsigned32, Whole };
/// How to compute with a constant that the instruction can hold, so that it needs no register and no slot.
enum class ImmediateKind : uint8_t { Add, Subtract, Multiply, And, Or, Xor, Compare, Scaled };

struct OpcodeForm {
	Form form = Form::Stencil;
	bool wide = false;                       // 64 bits
	ImmediateKind kind = ImmediateKind::Add; // of (Arithmetic, ArithmeticImmediate)
	Shift shift = Shift::Left;
	uint8_t bits = 0; // of an integer type narrower than 32 bits
	Condition condition = Condition::Eq;
	// of an access of memory: the value has 1 << size bytes
	uint8_t size = 0;
	bool isFloat = false;
	bool widens = false; // a sum of 64 bits of elements of 32
	IndexKind index = IndexKind::None;
	uint8_t scale = 0;
};

constexpr std::array<OpcodeForm, kOpCount> kForms = [] {
	std::array<OpcodeForm, kOpCount> forms {};
	const auto set = [&](Op op, OpcodeForm form) {
		forms[opIndex(op)] = form;
	};
	const auto fill = [&](Op first, Op last, Form form) {
		for (uint32_t op = opIndex(first); op <= opIndex(last); ++op) {
			forms[op].form = form;
			forms[op].wide = ((op - opIndex(first)) & 1) != 0; // (where the family alternates between 32 and 64 bits)
		}
	};
	set(Op::NOP, {Form::Nop});
	set(Op::MOV, {Form::Move});
	set(Op::JMP, {Form::Jump});
	set(Op::RET, {Form::Return});
	set(Op::CALL, {Form::Call});
	set(Op::CALL_EXT, {Form::NativeCall});
	set(Op::CALL_IND, {Form::IndirectCall});
	set(Op::CHECK_PENDING, {Form::CheckPending});
	fill(Op::MOV_imm_i8, Op::MOV_imm_ui64, Form::MoveImmediate);
	fill(Op::SELECT_EQ_i32, Op::SELECT_GE_f64, Form::Select);
	fill(Op::CJMP_EQ_i32, Op::CJMP_GE_ui64, Form::Compare);
	fill(Op::ADDR_i64_x1, Op::ADDR_i64_x8, Form::Scaled);
	set(Op::SHL_i32, {Form::Shift, false, {}, Shift::Left});
	set(Op::SHL_i64, {Form::Shift, true, {}, Shift::Left});
	set(Op::SHL_ui32, {Form::Shift, false, {}, Shift::Left});
	set(Op::SHL_ui64, {Form::Shift, true, {}, Shift::Left});
	set(Op::SHR_i32, {Form::Shift, false, {}, Shift::RightSigned});
	set(Op::SHR_i64, {Form::Shift, true, {}, Shift::RightSigned});
	set(Op::SHR_ui32, {Form::Shift, false, {}, Shift::Right});
	set(Op::SHR_ui64, {Form::Shift, true, {}, Shift::Right});
	constexpr std::pair<Op, ImmediateKind> kFamilies[] = {
	    {Op::ADD_i8, ImmediateKind::Add},  {Op::SUB_i8, ImmediateKind::Subtract}, {Op::MUL_i8, ImmediateKind::Multiply},
	    {Op::BAND_i8, ImmediateKind::And}, {Op::BOR_i8, ImmediateKind::Or},       {Op::BXOR_i8, ImmediateKind::Xor}};
	for (const auto& [first, kind] : kFamilies) {
		for (const uint32_t type : {2, 3, 6, 7}) { // i32 i64 ui32 ui64
			forms[opIndex(first) + type] = {Form::Arithmetic, (type & 1) != 0, kind};
		}
	}
	const auto setPredicates = [&](std::initializer_list<uint32_t> types) {
		for (uint32_t predicate = 0; predicate < 6; ++predicate) { // eq ne lt le gt ge, like Condition
			for (const uint32_t type : types) {
				OpcodeForm form {Form::Predicate, (type & 3) == 3};
				form.bits = static_cast<uint8_t>((type & 3) == 0 ? 8 : (type & 3) == 1 ? 16 : 0);
				form.condition = static_cast<Condition>(predicate + (type >= 4 && predicate >= 2 ? 4 : 0));
				forms[opIndex(Op::EQ_i8) + predicate * 10 + type] = form;
			}
		}
	};
	set(Op::AND_b, {Form::Bool, false, ImmediateKind::And});
	set(Op::OR_b, {Form::Bool, false, ImmediateKind::Or});
	setPredicates({2, 3, 6, 7});
#if defined(__x86_64__)
	setPredicates({0, 1, 4, 5});
	for (const auto& [first, kind] : kFamilies) {
		for (const uint32_t type : {0, 1, 4, 5}) { // i8 i16 ui8 ui16
			OpcodeForm form {Form::Arithmetic, false, kind};
			form.bits = (type & 1) != 0 ? 16 : 8;
			forms[opIndex(first) + type] = form;
		}
	}
	const auto memory = [](Form form, uint8_t size, bool isFloat, IndexKind index, uint8_t scale) {
		OpcodeForm result {form};
		result.size = size;
		result.isFloat = isFloat;
		result.index = index;
		result.scale = scale;
		return result;
	};
	for (uint32_t type = 0; type <= 10; ++type) { // the integers, f32 f64 b
		const auto size = static_cast<uint8_t>(type < 8 ? type & 3 : type == 8 ? 2 : type == 9 ? 3 : 0);
		const bool isFloat = type == 8 || type == 9;
		forms[opIndex(Op::LOAD_i8) + type] = memory(Form::Load, size, isFloat, IndexKind::None, 0);
		forms[opIndex(Op::LOAD_off_i8) + type] = memory(Form::Load, size, isFloat, IndexKind::Offset, 0);
		forms[opIndex(Op::STORE_i8) + type] = memory(Form::Store, size, isFloat, IndexKind::None, 0);
		forms[opIndex(Op::STORE_off_i8) + type] = memory(Form::Store, size, isFloat, IndexKind::Offset, 0);
	}
	for (uint32_t i = 0; i < 3; ++i) {
		const auto index = static_cast<IndexKind>(static_cast<uint32_t>(IndexKind::Signed32) + i);
		for (uint32_t type = 0; type < 6; ++type) { // i8 i16 i32 i64 f32 f64
			const auto size = static_cast<uint8_t>(type < 4 ? type : type - 2);
			forms[opIndex(Op::LOADX_i8_i32) + i * 6 + type] = memory(Form::Load, size, type >= 4, index, size);
			forms[opIndex(Op::STOREX_i8_i32) + i * 6 + type] = memory(Form::Store, size, type >= 4, index, size);
		}
		for (uint32_t type = 0; type < 5; ++type) { // i32 i64 f32 f64 i32to64
			const uint8_t size = (type & 1) != 0 ? 3 : 2;
			auto& form = forms[opIndex(Op::ADDX_i32_i32) + i * 5 + type];
			form = memory(Form::LoadAndAdd, size, type == 2 || type == 3, index, size);
			form.widens = type == 4;
		}
		for (uint8_t scale = 0; scale < 4; ++scale) {
			auto& form = forms[opIndex(Op::ADDR_i32_x1) + i * 4 + scale];
			if (form.form != Form::Scaled) { // (Scaled falls back to this form)
				form.form = Form::IndexedAddress;
			}
			form.index = index;
			form.scale = scale;
		}
	}
#endif
	for (uint32_t i = 0; i < 6; ++i) { // add, sub, mul; i32, i64
		forms[opIndex(Op::ADD_imm_i32) + i] = {Form::ArithmeticImmediate, (i & 1) != 0,
		                                       static_cast<ImmediateKind>(i / 2)};
	}
	return forms;
}();
static_assert(opIndex(Op::MUL_imm_i64) == opIndex(Op::ADD_imm_i32) + 5);

OpcodeForm formOf(uint16_t op) {
	return op < kOpCount ? kForms[op] : OpcodeForm {};
}

/// The word that a branch goes to, or -1 for an opcode that does not branch.
int64_t branchTarget(const std::vector<Instr>& code, uint32_t word) {
	const Instr& inst = code[word];
	switch (static_cast<Op>(inst.op)) {
	case Op::JMP:
	case Op::CJMP:
	case Op::CJMPN:
	case Op::CHECK_PENDING:
		return int64_t {word} + packedOffset(inst);
	default:
		return branchesFromSecondWord(inst.op) ? int64_t {word} + packedOffsetLoHi(code[word + 1]) : -1;
	}
}

/// The distance between the frames of a caller and its callee, in slots. Not less than 8, so that the machine stack
/// grows by at most a quarter of what the VM stack grows by (kVmBytesPerMachineByte); only the VM stack is checked.
uint32_t frameDistance(const TBCFunction& fn) {
	return std::max<uint32_t>(fn.frameSlots, kVmBytesPerMachineByte * kCallBytes / kSlotBytes);
}

/// What the register assignment knows about one slot of the frame. Its value is live from the position `first` to
/// `last`: position 0 is the entry, and word i of the code has the position i + 1 (see findLoops for the cold code).
struct SlotInfo {
	float uses = 0; // weighted by loop depth
	uint32_t first = ~0u;
	uint32_t last = 0;
	uint32_t firstRead = ~0u;
	/// (cold code counts for nothing in `uses`)
	bool isRead() const {
		return firstRead != ~0u;
	}
	bool isFloat() const {
		return (classes & static_cast<uint8_t>(RegClass::Float)) != 0;
	}
	bool isMixed() const {
		return classes == (static_cast<uint8_t>(RegClass::Int) | static_cast<uint8_t>(RegClass::Float));
	}
	uint8_t classes = 0; // the RegClass of each use
	bool written = false;
	bool constant = false;
	bool inFrame = false; // a constant that a loop reads from its slot, see `LoopPins`
	MachineReg pin = kNoPin;
	bool pinIsFloat = false;
	uint64_t bits = 0; // of a constant
};

class Stitcher {
public:
	Stitcher(const TBCProgram& program, const ResolvedStencils& stencils)
	    : program_(program), stencils_(stencils), emit_(code_) {
	}

	std::unique_ptr<TBCJitCode> run(std::string* whyNot) {
		if (!stencils_.valid()) {
			whyNot_ = "no stencil table for this target";
		} else {
			size_t words = 0;
			for (const auto& fn : program_.functions) {
				words += fn.code.size();
			}
			code_.reserve(static_cast<uint32_t>(std::min<size_t>(1024 + words * 16, size_t {1} << 28)));
			emitStubs();
			entries_.resize(program_.functions.size(), 0);
			leaves_.resize(program_.functions.size(), 0);
			for (uint32_t i = 0; i < program_.functions.size() && whyNot_.empty(); ++i) {
				if (!program_.functions[i].code.empty()) {
					stitchFunction(program_.functions[i], i);
				}
			}
		}
		auto result = whyNot_.empty() ? finish() : nullptr;
		if (result == nullptr && whyNot != nullptr) {
			*whyNot = whyNot_;
		}
		return result;
	}

private:
	// ---- the program ------------------------------------------------------------------------------------------------

	/// Code that is shared by all functions: the way in, and the ways out other than a return.
	void emitStubs() {
		constexpr auto stack = static_cast<int64_t>(offsetof(VMContext, nativeStack));
		constexpr auto returnAddress = static_cast<int64_t>(offsetof(VMContext, nativeReturn));
		// uint64_t enter(fp, context, function), with the convention of the stencils
		emit_.saveNative(stack, returnAddress);
		emit_.enterFunction(Registers::kIntPins[0]);

		unwind_ = code_.size();
		emit_.restoreNative(stack, returnAddress);
		emit_.moveImmediate(Registers::kResult, 0);
		emit_.ret();

		overflow_ = code_.size();
		emit_.enterCaller();
		emit_.move(Registers::kIntArguments[0], Registers::kContext);
		emit_.callNative(reinterpret_cast<const void*>(&tbcJitStackOverflow));
		emit_.patchJump(emit_.jump(), unwind_);
	}

	std::unique_ptr<TBCJitCode> finish() {
		for (const auto& [field, callee] : calls_) {
			if (program_.functions[callee].code.empty()) {
				throw RuntimeException("tbc-jit: call to function without code");
			}
			emit_.patchJump(field, entries_[callee]);
		}
		const uint32_t functionsEnd = code_.size();
		appendData();
		return publish(functionsEnd);
	}

	/// The read-only data that the stencils refer to, if any of them does.
	void appendData() {
		if (dataFixups_.empty()) {
			return;
		}
		const auto& table = stencils_.table();
		const uint32_t padding = -code_.size() & 15;
		std::memset(code_.append(padding), 0, padding);
		const uint32_t base = code_.size();
		std::memcpy(code_.append(table.dataSize), table.data, table.dataSize);
		for (const auto& [field, offset] : dataFixups_) {
			const auto relative = static_cast<int32_t>(base) + offset - static_cast<int32_t>(field);
			std::memcpy(code_.data() + field, &relative, sizeof(relative));
		}
	}

	std::unique_ptr<TBCJitCode> publish(uint32_t functionsEnd) {
		auto result = std::make_unique<StitchedCode>();
		asmjit::JitAllocator::Span span;
		if (jitAllocator().alloc(asmjit::Out(span), code_.size()) != asmjit::Error::kOk) {
			whyNot_ = "executable memory allocation failed";
			return nullptr;
		}
		result->rx = span.rx();
		result->codeBytes = code_.size();
		if (jitAllocator().write(span, [&](asmjit::JitAllocator::Span& s) noexcept -> asmjit::Error {
			    std::memcpy(s.rw(), code_.data(), code_.size());
			    return asmjit::Error::kOk;
		    }) != asmjit::Error::kOk) {
			whyNot_ = "writing the code to executable memory failed";
			return nullptr;
		}
		auto* base = static_cast<uint8_t*>(span.rx());
		result->enter = base;
		result->entries.resize(entries_.size(), nullptr);
		result->leaves = std::move(leaves_);
		for (size_t i = 0; i < entries_.size(); ++i) {
			if (!program_.functions[i].code.empty()) {
				result->entries[i] = base + entries_[i];
			}
		}
		if (program_.recordSources) {
			result->base = reinterpret_cast<uintptr_t>(base);
			result->functionsEnd = functionsEnd;
			result->wordOffsets = std::move(wordOffsets_);
		}
		return result;
	}

	// ---- one function -----------------------------------------------------------------------------------------------

	void stitchFunction(const TBCFunction& fn, uint32_t index) {
		fn_ = &fn;
		functionIndex_ = index;
		words_.assign(fn.code.size(), 0);
		wordFixups_.clear();
		analyze();
		extendRanges();
		assignPins();
		assignLoopPins();

		entries_[index] = code_.size();
		emitPrologue();
		const auto& code = fn.code;
		uint32_t previous = 0;
		for (uint32_t word = 0; word < code.size() && whyNot_.empty();) {
			if (!loops_.empty()) {
				changeLoop(word, previous);
			}
			previous = word;
			if (loopEnd_[word] != 0) {
				emit_.alignLoop();
			}
			words_[word] = code_.size();
			const uint32_t next = word + opWords(code[word].op);
			if (next > code.size()) {
				throw RuntimeException("tbc-jit: truncated instruction");
			}
			emitInstruction(word, next);
			word = next;
		}
		if (!whyNot_.empty()) {
			return;
		}
		emitCrossings();
#if !defined(__x86_64__)
		for (const auto& [at, slot] : farAccesses_) {
			emit_.accessFarSlot(at, slot);
		}
		farAccesses_.clear();
#endif
		for (const auto& [field, target] : wordFixups_) {
			emit_.patchJump(field, words_[target]);
		}
		if (program_.recordSources) {
			// the profile takes the first word for the start of the function
			words_[0] = entries_[index];
			wordOffsets_.resize(program_.functions.size());
			wordOffsets_[index] = words_;
		}
	}

	/// The word that a branch at `word` goes to.
	uint32_t targetOf(uint32_t word) const {
		const auto target = branchTarget(fn_->code, word);
		if (target < 0 || static_cast<size_t>(target) >= fn_->code.size()) {
			throw RuntimeException("tbc-jit: branch target outside function");
		}
		return static_cast<uint32_t>(target);
	}

	/// The least and the greatest position of the branches that lead to a word in the cold code; elsewhere its own.
	struct Position {
		uint32_t min, max;
	};

// The parts in the order of their declarations, which the formatter would sort by name.
// clang-format off
#include "TBCStitcherRegisters.inc.hpp"
#include "TBCStitcherLoops.inc.hpp"
	// clang-format on

	// ---- slots and pins ---------------------------------------------------------------------------------------------

	static int64_t offsetOf(uint32_t reg) {
		return int64_t {reg} * kSlotBytes;
	}
	bool isPinned(uint16_t reg) const {
		return slots_[reg].pin != kNoPin;
	}
	static bool survivesNativeCalls(const SlotInfo& slot) {
		return !slot.pinIsFloat && std::find(Registers::kIntPins, Registers::kIntPins + Registers::kCalleeSavedPins,
		                                     slot.pin) != Registers::kIntPins + Registers::kCalleeSavedPins;
	}
	/// A constant in an integer pin has no copy in its slot; it is loaded as an immediate instead.
	static bool isImmediate(const SlotInfo& slot) {
		return slot.constant && !slot.pinIsFloat;
	}

	void writeBack(uint16_t reg) {
		writeBack(reg, slots_[reg].pin, slots_[reg].pinIsFloat);
	}
	void writeBack(uint16_t reg, MachineReg pin, bool isFloat) {
		if (isFloat) {
			emit_.storeFloat(pin, Registers::kFrame, offsetOf(reg));
		} else if (pin != kNoPin) {
			emit_.store(pin, Registers::kFrame, offsetOf(reg));
		}
	}
	void loadPin(uint16_t reg) {
		const auto& slot = slots_[reg];
		if (slot.pin == kNoPin) {
			return;
		}
		if (slot.pinIsFloat) {
			emit_.loadFloat(slot.pin, Registers::kFrame, offsetOf(reg));
		} else if (slot.constant) {
			emit_.moveImmediate(slot.pin, slot.bits);
		} else {
			emit_.load(slot.pin, Registers::kFrame, offsetOf(reg));
		}
	}
	/// Copies a slot into an integer register that is not a pin.
	void read(MachineReg to, uint16_t reg) {
		const auto& slot = slots_[reg];
		if (isImmediate(slot)) {
			emit_.moveImmediate(to, slot.bits);
		} else if (slot.pinIsFloat) {
			emit_.moveFloatToInt(to, slot.pin);
		} else if (slot.pin != kNoPin) {
			emit_.move(to, slot.pin);
		} else {
			emit_.load(to, Registers::kFrame, offsetOf(reg));
		}
	}
	/// Writes an integer register that is not a pin to a slot.
	void write(uint16_t reg, MachineReg from) {
		const auto& slot = slots_[reg];
		if (slot.pinIsFloat) {
			emit_.moveIntToFloat(slot.pin, from);
		} else if (slot.pin != kNoPin) {
			emit_.move(slot.pin, from);
		} else {
			emit_.store(from, Registers::kFrame, offsetOf(reg));
		}
	}
	void writeFloat(uint16_t reg, MachineReg from) {
		const auto& slot = slots_[reg];
		if (slot.pinIsFloat) {
			emit_.moveFloat(slot.pin, from);
		} else if (slot.pin != kNoPin) {
			emit_.moveFloatToInt(slot.pin, from);
		} else {
			emit_.storeFloat(from, Registers::kFrame, offsetOf(reg));
		}
	}
	/// Copies a slot to memory at an offset from the frame.
	void copyTo(int64_t offset, uint16_t reg) {
		const auto& slot = slots_[reg];
		if (isImmediate(slot)) {
			emit_.storeImmediate(slot.bits, Registers::kFrame, offset);
		} else if (slot.pinIsFloat) {
			emit_.storeFloat(slot.pin, Registers::kFrame, offset);
		} else if (slot.pin != kNoPin) {
			emit_.store(slot.pin, Registers::kFrame, offset);
		} else {
			emit_.load(Registers::kScratch, Registers::kFrame, offsetOf(reg));
			emit_.store(Registers::kScratch, Registers::kFrame, offset);
		}
	}
	void copy(uint16_t to, uint16_t from) {
		const auto& target = slots_[to];
		const auto& source = slots_[from];
		if (target.pin == kNoPin) {
			copyTo(offsetOf(to), from);
		} else if (!target.pinIsFloat) {
			read(target.pin, from);
		} else if (source.pinIsFloat) {
			emit_.moveFloat(target.pin, source.pin);
		} else if (source.pin == kNoPin) {
			emit_.loadFloat(target.pin, Registers::kFrame, offsetOf(from));
		} else {
			read(Registers::kScratch, from);
			emit_.moveIntToFloat(target.pin, Registers::kScratch);
		}
	}

	/// Before a call: writes back the pins that it may overwrite, those that hold a slot at the current position.
	void savePins(bool native) {
		lostPins_.clear();
		for (uint32_t pin = native ? Registers::kCalleeSavedPins : 0; pin < kPinCount; ++pin) {
			if (pinned_[pin].empty()) {
				continue;
			}
			const auto range = rangeFrom(pinned_[pin], position_.max);
			if (range != pinned_[pin].end() && range->first <= position_.min) {
				lostPins_.push_back(*range);
				if (slots_[range->reg].written) {
					writeBack(range->reg);
				}
			}
		}
	}
	/// After that call: loads them again, except for its result.
	void restorePins(uint16_t result) {
		for (const auto& range : lostPins_) {
			if (range.reg != result && (range.last > position_.max || inColdCode_)) {
				loadPin(range.reg);
			}
		}
	}

#include "TBCStitcherCode.inc.hpp"
};

} // namespace

std::unique_ptr<TBCJitCode> stitchProgram(const TBCProgram& program, std::string* whyNot) {
	return Stitcher(program, kStencils).run(whyNot);
}

bool executableMemoryAvailable() {
	asmjit::JitAllocator::Span span;
	return jitAllocator().alloc(asmjit::Out(span), 1) == asmjit::Error::kOk &&
	       jitAllocator().release(span.rx()) == asmjit::Error::kOk;
}

#else

std::unique_ptr<TBCJitCode> stitchProgram(const TBCProgram&, std::string* whyNot) {
	if (whyNot != nullptr) {
		*whyNot = "no stencil table for this target";
	}
	return nullptr;
}

bool executableMemoryAvailable() {
	return false;
}

#endif

} // namespace nautilus::compiler::tbc::jit
