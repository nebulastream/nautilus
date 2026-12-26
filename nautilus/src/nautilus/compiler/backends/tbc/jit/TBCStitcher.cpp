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
		if (jitAllocator().alloc(span, code_.size()) != asmjit::kErrorOk) {
			whyNot_ = "executable memory allocation failed";
			return nullptr;
		}
		result->rx = span.rx();
		result->codeBytes = code_.size();
		if (jitAllocator().write(span, [&](asmjit::JitAllocator::Span& s) noexcept -> asmjit::Error {
			    std::memcpy(s.rw(), code_.data(), code_.size());
			    return asmjit::kErrorOk;
		    }) != asmjit::kErrorOk) {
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

	// ---- register assignment ----------------------------------------------------------------------------------------

	/// Finds the loops, and what the register assignment has to know about each word: its position in the order that
	/// live ranges are measured in, and how often it runs, estimated as 8 to the power of its loop depth.
	///
	/// A loop is a backward branch and everything between it and its target. The code behind `coldStart` is not in this
	/// order. It consists of regions that only branches lead to, and it runs in place of such a branch: a region has
	/// the positions of the branches that enter it, and closes a loop there if it jumps back. If it calls something it
	/// is a slow path, which hardly ever runs.
	void findLoops() {
		const auto& code = fn_->code;
		const auto count = static_cast<uint32_t>(code.size());
		const uint32_t cold = std::min(fn_->coldStart, count);
		loopEnd_.assign(count, 0);
		isTarget_.assign(count, 0);
		headers_.clear();
		weight_.assign(count, 1.0f);
		positions_.resize(count);
		for (uint32_t word = 0; word < count; ++word) {
			positions_[word] = {word + 1, word + 1};
		}
		backward_.clear();
		coldEntries_.clear();
		ordered_ = true;
		uint32_t lastWord = 0;
		for (uint32_t word = 0; word < count; word += opWords(code[word].op)) {
			lastWord = word;
			forEachTarget(word, [&](uint32_t target) {
				isTarget_[target] = 1;
				if (target >= cold) {
					coldEntries_.emplace_back(target, word);
				} else if (target <= word && word < cold) {
					addLoop(target, word + 1);
				}
			});
		}
		// the code must not end in the middle of something, and neither must a region
		ordered_ = ordered_ && endsControlFlow(lastWord);
		placeColdRegions(cold);
		if (!headers_.empty()) {
			depthChanges_.clear();
			for (const uint32_t header : headers_) {
				depthChanges_.emplace_back(header, 1);
				depthChanges_.emplace_back(std::min(loopEnd_[header], count), -1);
			}
			std::sort(depthChanges_.begin(), depthChanges_.end());
			int32_t depth = 0;
			uint32_t from = 0;
			for (const auto& [word, change] : depthChanges_) {
				if (depth != 0) {
					std::fill(weight_.begin() + from, weight_.begin() + word,
					          static_cast<float>(uint32_t {1} << (3 * std::min(depth, 6))));
				}
				depth += change;
				from = word;
			}
		}
		for (const auto& [begin, end, calls] : regions_) {
			const float weight = calls ? 0.0f : weight_[positions_[begin].max - 1];
			std::fill(weight_.begin() + begin, weight_.begin() + end, weight);
		}
	}

	template <class F>
	void forEachTarget(uint32_t word, F&& visit) const {
		if (branchTarget(fn_->code, word) >= 0) {
			visit(targetOf(word));
			const Instr& inst = fn_->code[word];
			if (inst.op >= opIndex(Op::CJMP_EQ_i32) && inst.op <= opIndex(Op::CJMP_NGE_f64)) {
				if (const auto offset = elseOffset(fn_->code[word + 1]); offset != 2) {
					visit(static_cast<uint32_t>(static_cast<int64_t>(word) + offset));
				}
			}
		}
	}
	bool endsControlFlow(uint32_t word) const {
		const auto op = static_cast<Op>(fn_->code[word].op);
		return op == Op::JMP || op == Op::RET;
	}

	/// A loop from the word `header` to the position `end`.
	void addLoop(uint32_t header, uint32_t end) {
		backward_.emplace_back(header + 1, end);
		if (loopEnd_[header] == 0) {
			headers_.push_back(header);
		}
		loopEnd_[header] = std::max(loopEnd_[header], end);
	}

	void placeColdRegions(uint32_t cold) {
		const auto& code = fn_->code;
		const auto count = static_cast<uint32_t>(code.size());
		regions_.clear();
		std::sort(coldEntries_.begin(), coldEntries_.end());
		for (size_t i = 0; i < coldEntries_.size();) {
			const uint32_t begin = coldEntries_[i].first;
			Position at {~0u, 0};
			for (; i < coldEntries_.size() && coldEntries_[i].first == begin; ++i) {
				const uint32_t from = coldEntries_[i].second;
				ordered_ = ordered_ && from < begin; // else its position is not known yet
				at.min = std::min(at.min, positions_[from].min);
				at.max = std::max(at.max, positions_[from].max);
			}
			const uint32_t end = i < coldEntries_.size() ? coldEntries_[i].first : count;
			std::fill(positions_.begin() + begin, positions_.begin() + end, at);
			bool calls = false;
			uint32_t last = begin;
			for (uint32_t word = begin; word < end; word += opWords(code[word].op)) {
				last = word;
				const auto op = static_cast<Op>(code[word].op);
				calls = calls || op == Op::CALL || op == Op::CALL_EXT || op == Op::CALL_IND;
				forEachTarget(word, [&](uint32_t target) {
					if (target < cold && target < at.max) {
						addLoop(target, at.max);
					}
				});
			}
			ordered_ = ordered_ && endsControlFlow(last);
			regions_.push_back({begin, end, calls});
		}
	}

	/// The constant in a slot, if an instruction of this kind can hold it.
	std::optional<int32_t> immediateOf(ImmediateKind kind, bool wide, uint16_t reg) const {
		const auto& slot = slots_.at(reg);
		if (!slot.constant) {
			return std::nullopt;
		}
		const auto value = wide ? static_cast<int64_t>(slot.bits) : int64_t {static_cast<int32_t>(slot.bits)};
		const bool fits = kind == ImmediateKind::Compare    ? Emitter::fitsCompare(value)
		                  : kind == ImmediateKind::Multiply ? Emitter::fitsMultiply(value)
		                  : kind == ImmediateKind::Scaled   ? Emitter::fitsScaled(value)
		                  : kind <= ImmediateKind::Subtract ? Emitter::fitsArithmetic(value)
		                                                    : Emitter::fitsLogical(value);
		// (the least value cannot be negated)
		if (!fits || value <= std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max()) {
			return std::nullopt;
		}
		return static_cast<int32_t>(value);
	}
	/// The constant that an instruction of the form Arithmetic, Scaled or Compare computes with.
	std::optional<int32_t> immediateOperand(const Instr& inst, OpcodeForm form) const {
		return form.form == Form::Arithmetic ? immediateOf(form.kind, form.wide, inst.c)
		       : form.form == Form::Scaled   ? immediateOf(ImmediateKind::Scaled, true, inst.b)
		                                     : immediateOf(ImmediateKind::Compare, form.wide, inst.b);
	}
	/// The constant that an instruction of the form Predicate compares with, extended from its type.
	std::optional<int32_t> predicateImmediate(const Instr& inst, OpcodeForm form) const {
		if (form.bits == 0) {
			return immediateOf(ImmediateKind::Compare, form.wide, inst.c);
		}
		const auto& slot = slots_.at(inst.c);
		if (!slot.constant || form.bits != 8) { // (a constant of 16 bits makes the instruction slow to decode)
			return std::nullopt;
		}
		return static_cast<int8_t>(slot.bits);
	}
	/// The integer constant that an instruction of the form Store writes.
	std::optional<int32_t> storedImmediate(const Instr& inst, OpcodeForm form) const {
		const auto& slot = slots_.at(inst.b);
		if (!slot.constant || form.isFloat || form.size == 1) {
			return std::nullopt;
		}
		const auto value = static_cast<int64_t>(slot.bits);
		if (form.size == 3 && value != static_cast<int32_t>(value)) {
			return std::nullopt;
		}
		return static_cast<int32_t>(value);
	}

	/// What the analysis fills in: the table of the function, or the one of a loop that may get pins of its own.
	template <bool kInLoop>
	std::vector<SlotInfo>& analyzed() {
		return kInLoop ? loopSlots_ : slots_;
	}
	template <bool kInLoop>
	void use(uint16_t reg, RegClass cls, float weight) {
		auto& slot = analyzed<kInLoop>().at(reg);
		slot.firstRead = std::min(slot.firstRead, position_.min);
		access<kInLoop>(reg, cls, weight);
	}
	template <bool kInLoop>
	void access(uint16_t reg, RegClass cls, float weight) {
		auto& slot = analyzed<kInLoop>().at(reg);
		if (kInLoop && slot.first == ~0u) {
			touched_.push_back(reg);
		}
		slot.first = std::min(slot.first, position_.min);
		slot.last = std::max(slot.last, position_.max);
		slot.uses += weight;
		slot.classes |= static_cast<uint8_t>(cls);
	}
	template <bool kInLoop>
	void define(uint16_t reg, RegClass cls, float weight) {
		if (reg != kNoReg) {
			access<kInLoop>(reg, cls, weight);
			analyzed<kInLoop>()[reg].written = true;
			if (slots_[reg].constant) {
				overwritten_.push_back(reg);
			}
		}
	}
	template <bool kInLoop>
	void useOperand(uint16_t reg, OperandUse operand, float weight) {
		if (operand.role == OperandRole::Read || operand.role == OperandRole::ReadWrite) {
			use<kInLoop>(reg, operand.cls, weight);
		}
		if (operand.role == OperandRole::Write || operand.role == OperandRole::ReadWrite) {
			define<kInLoop>(reg, operand.cls, weight);
		}
	}

	void analyze() {
		findLoops();
		size_t overwritten;
		overwritten_.clear();
		do {
			// a slot with an initial value that is not a constant after all changes what was assumed about its
			// users
			overwritten = overwritten_.size();
			analyzeSlots();
		} while (overwritten != overwritten_.size());
	}
	/// Collects how the function uses the slots of its frame, and when.
	void analyzeSlots() {
		slots_.assign(fn_->regSlots, SlotInfo {});
		const auto positions = fn_->code.size() + 2;
		internalCalls_.assign(positions, 0);
		externalCalls_.assign(positions, 0);
		hasInternalCalls_ = hasExternalCalls_ = hasHotExternalCalls_ = false;
		outgoingSlots_ = 0;
		for (const auto& [reg, bits] : fn_->constants) {
			auto& slot = slots_.at(reg);
			slot.constant = std::find(overwritten_.begin(), overwritten_.end(), reg) == overwritten_.end();
			slot.bits = bits;
			slot.first = 0;
		}
		for (const auto reg : fn_->argRegs) {
			slots_.at(reg).first = 0;
		}
		for (const auto& [reg, offset] : fn_->allocaRegs) {
			slots_.at(reg).first = 0;
		}
		analyzeCode<false>(0, static_cast<uint32_t>(fn_->code.size()));
	}
	template <bool kInLoop>
	void analyzeCode(uint32_t begin, uint32_t end) {
		const auto& code = fn_->code;
		for (uint32_t word = begin; word < end; word += opWords(code[word].op)) {
			const Instr& inst = code[word];
			const float weight = weight_[word];
			position_ = positions_[word];
			const OpcodeForm form = formOf(inst.op);
			switch (form.form) {
			case Form::Nop:
			case Form::Jump:
			case Form::CheckPending:
				break;
			case Form::Move:
				use<kInLoop>(inst.b, RegClass::None, weight);
				define<kInLoop>(inst.a, RegClass::None, weight);
				break;
			case Form::Return:
				if (inst.a != kNoReg) {
					use<kInLoop>(inst.a, RegClass::None, weight);
				}
				break;
			case Form::Call: {
				const auto& site = program_.callsites.at(inst.c);
				const auto& callee = program_.functions.at(inst.b);
				hasInternalCalls_ = true;
				internalCalls_[position_.max] += kInLoop ? 0 : weight;
				for (size_t i = 0; i < site.argRegs.size(); ++i) {
					use<kInLoop>(site.argRegs[i], RegClass::None, weight);
					outgoingSlots_ = std::max<uint32_t>(outgoingSlots_, kHeaderSlots + callee.argRegs.at(i) + 1);
				}
				define<kInLoop>(inst.a, RegClass::None, weight);
				break;
			}
			case Form::NativeCall:
				analyzeNativeCall<kInLoop>(program_.callsites.at(inst.b), inst.a, weight);
				break;
			case Form::IndirectCall:
				use<kInLoop>(inst.b, RegClass::Int, weight);
				analyzeNativeCall<kInLoop>(program_.callsites.at(inst.c), inst.a, weight);
				break;
			case Form::MoveImmediate:
				define<kInLoop>(inst.a, RegClass::Int, weight);
				break;
			case Form::Select: {
				const auto cls = inst.op >= opIndex(Op::SELECT_EQ_f32) ? RegClass::Float : RegClass::Int;
				use<kInLoop>(inst.b, cls, weight);
				if (cls == RegClass::Float || !immediateOf(ImmediateKind::Compare, form.wide, inst.c)) {
					use<kInLoop>(inst.c, cls, weight);
				}
				use<kInLoop>(code.at(word + 1).a, RegClass::None, weight);
				use<kInLoop>(code.at(word + 1).b, RegClass::None, weight);
				define<kInLoop>(inst.a, RegClass::None, weight);
				break;
			}
			case Form::ArithmeticImmediate:
				use<kInLoop>(inst.b, RegClass::Int, weight);
				define<kInLoop>(inst.a, RegClass::Int, weight);
				break;
			case Form::Shift:
				use<kInLoop>(inst.b, RegClass::Int, weight);
				if (!slots_.at(inst.c).constant) {
					use<kInLoop>(inst.c, RegClass::Int, weight);
				}
				define<kInLoop>(inst.a, RegClass::Int, weight);
				break;
			case Form::Arithmetic:
			case Form::Scaled: {
				const bool constant = immediateOperand(inst, form).has_value();
				if (!constant || form.form == Form::Arithmetic) {
					use<kInLoop>(inst.b, RegClass::Int, weight);
				}
				if (!constant || form.form == Form::Scaled) {
					use<kInLoop>(inst.c, RegClass::Int, weight);
				}
				define<kInLoop>(inst.a, RegClass::Int, weight);
				break;
			}
			case Form::Compare:
				use<kInLoop>(inst.a, RegClass::Int, weight);
				if (!immediateOperand(inst, form)) {
					use<kInLoop>(inst.b, RegClass::Int, weight);
				}
				break;
			case Form::Predicate:
				use<kInLoop>(inst.b, RegClass::Int, weight);
				if (!predicateImmediate(inst, form)) {
					use<kInLoop>(inst.c, RegClass::Int, weight);
				}
				define<kInLoop>(inst.a, RegClass::Int, weight);
				break;
			case Form::Store:
				use<kInLoop>(inst.a, RegClass::Int, weight);
				if (!storedImmediate(inst, form)) {
					use<kInLoop>(inst.b, form.isFloat ? RegClass::Float : RegClass::Int, weight);
				}
				if (form.index > IndexKind::Offset) {
					use<kInLoop>(inst.c, RegClass::Int, weight);
				}
				break;
			case Form::Bool:
			case Form::Load:
			case Form::LoadAndAdd:
			case Form::IndexedAddress:
			case Form::Stencil:
				if (inst.op < kOpCount) {
					const auto& operands = kOperands[inst.op];
					useOperand<kInLoop>(inst.b, operands.b, weight);
					useOperand<kInLoop>(inst.c, operands.c, weight);
					if (operands.d.role != OperandRole::None) {
						useOperand<kInLoop>(code.at(word + 1).a, operands.d, weight);
					}
					useOperand<kInLoop>(inst.a, operands.a, weight);
				}
				break;
			}
		}
	}

	template <bool kInLoop>
	void analyzeNativeCall(const CallSite& site, uint16_t dst, float weight) {
		hasExternalCalls_ = true;
		hasHotExternalCalls_ = hasHotExternalCalls_ || weight > 0;
		externalCalls_[position_.max] += kInLoop ? 0 : weight;
		for (size_t i = 0; i < site.argRegs.size(); ++i) {
			use<kInLoop>(site.argRegs[i], i < site.argTypes.size() ? classOf(site.argTypes[i]) : RegClass::None,
			             weight);
		}
		define<kInLoop>(dst, classOf(site.returnType), weight);
	}

	/// Completes the live ranges: what is live where a loop starts is live until it ends.
	void extendRanges() {
		const auto end = static_cast<uint32_t>(fn_->code.size());
		std::sort(backward_.begin(), backward_.end());
		for (auto& slot : slots_) {
			// a slot that is read before the code writes it, in the order of the positions, gets its value in a way
			// that this does not follow
			if (!ordered_ || (slot.first != 0 && slot.firstRead <= slot.first)) {
				slot.first = 0;
				slot.last = end;
				continue;
			}
			// one pass is enough: a loop that extends the range only adds loops with a greater header
			auto loop = std::upper_bound(backward_.begin(), backward_.end(), std::pair {slot.first, ~0u});
			for (; loop != backward_.end() && loop->first <= slot.last; ++loop) {
				slot.last = std::max(slot.last, loop->second);
			}
		}
	}

	static constexpr uint32_t kIntPinCount = std::size(Registers::kIntPins);
	static constexpr uint32_t kPinCount = kIntPinCount + std::size(Registers::kFloatPins);
	static bool isCalleeSaved(uint32_t pin) {
		return pin < Registers::kCalleeSavedPins;
	}
	static constexpr uint32_t kAllIntPins = (1u << kIntPinCount) - 1;
	static constexpr uint32_t kAllFloatPins = (1u << kPinCount) - 1 - kAllIntPins;
	static constexpr uint32_t kAllCalleeSavedPins = (1u << Registers::kCalleeSavedPins) - 1;
	/// Tries the pins of a set until `take` accepts one, those in `last` after the others.
	template <class F>
	static bool takeOneOf(uint32_t pins, uint32_t last, F&& take) {
		for (uint32_t left : {pins & ~last, pins & last}) {
			for (; left != 0; left &= left - 1) {
				if (take(static_cast<uint32_t>(std::countr_zero(left)))) {
					return true;
				}
			}
		}
		return false;
	}

	/// The slot that is in a pin over a range of positions, both inclusive.
	struct PinnedRange {
		uint32_t first, last;
		uint16_t reg;
	};
	/// The first range of a pin that ends at `position` or later.
	static std::vector<PinnedRange>::iterator rangeFrom(std::vector<PinnedRange>& ranges, uint32_t position) {
		return std::lower_bound(ranges.begin(), ranges.end(), position,
		                        [](const PinnedRange& range, uint32_t at) { return range.last < at; });
	}

	/// Pins the slots that are used most, as long as that is more often than they have to be saved and loaded again
	/// around calls. Slots that are not live at the same time can share a pin. A slot that holds integers at one
	/// time and floats at another stays in memory.
	void assignPins() {
		for (auto& ranges : pinned_) {
			ranges.clear();
		}
		underPressure_ = false;
		candidates_.clear();
		for (uint32_t reg = 0; reg < slots_.size(); ++reg) {
			const auto& slot = slots_[reg];
			if (slot.uses > 1 && !slot.isMixed()) {
				candidates_.push_back(static_cast<uint16_t>(reg));
			} else {
				underPressure_ = underPressure_ || slot.uses >= kLoopWeight;
			}
		}
		std::sort(candidates_.begin(), candidates_.end(), [&](uint16_t l, uint16_t r) {
			return slots_[l].uses != slots_[r].uses ? slots_[l].uses > slots_[r].uses : l < r;
		});
		if (hasInternalCalls_) {
			std::partial_sum(internalCalls_.begin(), internalCalls_.end(), internalCalls_.begin());
		}
		if (hasExternalCalls_) {
			std::partial_sum(externalCalls_.begin(), externalCalls_.end(), externalCalls_.begin());
		}
		uint32_t full = 0; // the pins that hold one slot all the time
		const auto positionEnd = static_cast<uint32_t>(fn_->code.size());
		for (const auto reg : candidates_) {
			auto& slot = slots_[reg];
			// the calls while it is live, except for those that read it last or write it first
			const auto callsOf = [&](const std::vector<float>& calls) {
				return slot.last > slot.first + 1 ? calls[slot.last - 1] - calls[slot.first] : 0.0f;
			};
			const float perCall = slot.written ? 2.0f : 1.0f;
			const float worth = slot.uses - 1 - perCall * callsOf(internalCalls_);
			const float external = perCall * callsOf(externalCalls_);
			if (worth <= 0) {
				continue;
			}
			// the pins that survive calls go to the slots that need that
			const uint32_t pins = (slot.isFloat() ? kAllFloatPins : kAllIntPins) & ~full;
			const PinnedRange range {slot.first, slot.last, reg};
			takeOneOf(worth > external ? pins : pins & kAllCalleeSavedPins, external > 0 ? 0 : kAllCalleeSavedPins,
			          [&](uint32_t pin) {
				          if (!pinOver(pinned_[pin], range)) {
					          return false;
				          }
				          full |= uint32_t {range.first == 0 && range.last >= positionEnd} << pin;
				          slot.pinIsFloat = slot.isFloat();
				          slot.pin = registerOf(pin);
				          return true;
			          });
			underPressure_ = underPressure_ || (slot.pin == kNoPin && slot.uses >= kLoopWeight);
		}
	}
	static MachineReg registerOf(uint32_t pin) {
		return pin < kIntPinCount ? Registers::kIntPins[pin] : Registers::kFloatPins[pin - kIntPinCount];
	}
	/// Adds a range to those of a pin, unless it overlaps one of them.
	static bool pinOver(std::vector<PinnedRange>& ranges, const PinnedRange& range) {
		const auto next = rangeFrom(ranges, range.first);
		if (next != ranges.end() && next->first <= range.last) {
			return false;
		}
		ranges.insert(next, range);
		return true;
	}

	// ---- loops with pins of their own -------------------------------------------------------------------------------
	//
	// A pin holds its slot for the whole function, so what several hot loops use may not fit although each of them
	// needs only a few slots. Such a loop gets an assignment of its own. The slots whose place in the loop is another
	// one go through the frame on the edges that enter and leave it: at the header, which has a second address for
	// branches from outside, behind the last instruction, and in code out of line for the other exits. (Linear scan
	// splits the live ranges at the boundaries of loops for the same reason, and resolves the edges in the same way.)
	//
	// These loops do not contain each other: of the loops of a nest, the one is chosen that saves most accesses of the
	// frame, or several next to each other in it. A function whose hot slots all have a pin does not get here.

	/// A slot that is somewhere else in a loop. The place that is not in effect is here, the other one in `slots_`.
	struct MovedSlot {
		uint16_t reg;
		MachineReg pin;
		bool pinIsFloat;
		bool written; // in the loop
	};
	struct LoopPins {
		uint32_t begin = 0, end = 0;  // words
		uint32_t first = 0, last = 0; // positions
		uint32_t entry = 0;           // offset of the code that enters the loop
		float gain = 0;               // accesses of the frame that it saves
		std::vector<MovedSlot> moved;
		size_t crossing = 0; // the first ones of `moved` that are live before or behind the loop, too
		std::array<std::vector<PinnedRange>, kPinCount> pinned;
	};
	/// How much more often a loop runs than the code around it, as in `weight_`.
	static constexpr float kLoopWeight = 8;

	void assignLoopPins() {
		loops_.clear();
		crossings_.clear();
		currentLoop_ = nullptr;
		if (!underPressure_ || !ordered_ || backward_.empty()) {
			return;
		}
		const auto& code = fn_->code;
		const uint32_t cold = std::min(fn_->coldStart, static_cast<uint32_t>(code.size()));
		loopSlots_.assign(slots_.size(), SlotInfo {});
		touched_.clear();
		std::sort(regions_.begin(), regions_.end(), [&](const ColdRegion& l, const ColdRegion& r) {
			return positions_[l.begin].min < positions_[r.begin].min;
		});
		// in the order of their headers, so that a loop is in front of those in it
		size_t budget = code.size() * 8; // of words to look at, for deep nests
		for (uint32_t word = 0; word < cold; ++word) {
			if (loopEnd_[word] == 0) {
				continue;
			}
			LoopPins loop;
			loop.begin = word;
			loop.first = word + 1;
			loop.last = loopEnd_[word];
			loop.end = loop.last - 1 + opWords(code[loop.last - 1].op);
			if (loop.end > cold || budget < loop.end - loop.begin) {
				continue;
			}
			budget -= loop.end - loop.begin;
			assignPinsIn(loop);
			if (loop.gain > 0) {
				loops_.push_back(std::move(loop));
			}
		}
		chooseLoops();
		dropEnteredLoops();
		for (const auto& loop : loops_) {
			for (const auto& moved : loop.moved) {
				slots_[moved.reg].inFrame = slots_[moved.reg].inFrame || moved.pin == kNoPin;
			}
		}
	}

	/// The accesses of the frame that a pin saves in a range of positions.
	float worthIn(const SlotInfo& used, const PinnedRange& range, bool native) const {
		const auto callsOf = [&](const std::vector<float>& calls) {
			return calls[range.last] - calls[range.first - 1];
		};
		const float perCall = slots_[range.reg].written ? 2.0f : 1.0f;
		return used.uses - perCall * (callsOf(internalCalls_) + (native ? callsOf(externalCalls_) : 0.0f));
	}

	bool isLiveAt(uint16_t reg, uint32_t first, uint32_t last) const {
		return slots_[reg].first <= first && slots_[reg].last >= last;
	}

	/// The same as `assignPins` for what the loop uses.
	void assignPinsIn(LoopPins& loop) {
		for (const auto reg : touched_) {
			loopSlots_[reg] = SlotInfo {};
		}
		touched_.clear();
		analyzeCode<true>(loop.begin, loop.end);
		auto region = std::lower_bound(
		    regions_.begin(), regions_.end(), loop.first,
		    [&](const ColdRegion& region, uint32_t position) { return positions_[region.begin].min < position; });
		for (; region != regions_.end() && positions_[region->begin].min <= loop.last; ++region) {
			if (positions_[region->begin].max <= loop.last) {
				analyzeCode<true>(region->begin, region->end);
			}
		}

		const float outside = weight_[loop.begin] / kLoopWeight;
		float unpinned = 0;
		uint32_t busy = 0; // the pins whose slots the loop uses
		for (const auto reg : touched_) {
			if (slots_[reg].pin == kNoPin) {
				unpinned += loopSlots_[reg].uses;
			} else {
				busy |= 1u << pinOf(slots_[reg]);
			}
		}
		if (unpinned <= outside) {
			return;
		}
		std::sort(touched_.begin(), touched_.end(), [&](uint16_t l, uint16_t r) {
			return loopSlots_[l].uses != loopSlots_[r].uses ? loopSlots_[l].uses > loopSlots_[r].uses : l < r;
		});
		float gain = 0;
		uint32_t full = 0; // the pins that hold one slot in all of the loop
		for (const auto reg : touched_) {
			auto& used = loopSlots_[reg];
			const auto& slot = slots_[reg];
			const PinnedRange range {std::max(slot.first, loop.first), std::min(slot.last, loop.last), reg};
			const uint32_t old = slot.pin == kNoPin ? kPinCount : pinOf(slot);
			const float worth[] = {worthIn(used, range, true), worthIn(used, range, false)}; // by isCalleeSaved
			if (old != kPinCount) {
				gain -= worth[isCalleeSaved(old)];
			}
			if (used.isMixed()) {
				continue;
			}
			const bool isFloat = used.isFloat() || (used.classes == 0 && slot.isFloat() && !slot.isMixed());
			const float moves = outside * ((slot.first < loop.first ? 1.0f : 0.0f) +
			                               (used.written && slot.last > loop.last ? 1.0f : 0.0f));
			const auto take = [&](uint32_t pin) {
				const float saved = worth[isCalleeSaved(pin)];
				if (saved <= (pin == old ? 0.0f : moves) || !pinOver(loop.pinned[pin], range)) {
					return false;
				}
				full |= uint32_t {range.first == loop.first && range.last == loop.last} << pin;
				used.pin = registerOf(pin);
				used.pinIsFloat = isFloat;
				gain += saved;
				return true;
			};
			if ((old != kPinCount && isFloat == slot.pinIsFloat && take(old)) ||
			    std::max(worth[0], worth[1]) <= moves) {
				continue;
			}
			const bool crossesCalls = externalCalls_[range.last] > externalCalls_[range.first - 1];
			const uint32_t pins = (isFloat ? kAllFloatPins : kAllIntPins) & ~full;
			const uint32_t last = crossesCalls ? 0 : kAllCalleeSavedPins;
			// the slots that the loop does not use make room first
			if (!takeOneOf(pins & ~busy, last, take)) {
				takeOneOf(pins & busy, last, take);
			}
		}
		const auto move = [&](uint16_t reg, const SlotInfo& used) {
			const auto& slot = slots_[reg];
			loop.moved.push_back({reg, used.pin, used.pinIsFloat, used.written});
			if (isLiveAt(reg, loop.first, loop.first)) {
				gain -= outside * ((slot.pin != kNoPin && slot.written) + (used.pin != kNoPin));
			}
			if (slot.last > loop.last) {
				gain -= outside * ((used.pin != kNoPin && used.written) + (slot.pin != kNoPin));
			}
		};
		for (const auto reg : touched_) {
			if (loopSlots_[reg].pin != slots_[reg].pin ||
			    (slots_[reg].pin != kNoPin && loopSlots_[reg].pinIsFloat != slots_[reg].pinIsFloat)) {
				move(reg, loopSlots_[reg]);
			}
		}
		// what is live through the loop stays where it is if the pin is free
		for (uint32_t pin = 0; pin < kPinCount; ++pin) {
			for (auto range = rangeFrom(pinned_[pin], loop.first);
			     range != pinned_[pin].end() && range->first <= loop.last; ++range) {
				if (loopSlots_[range->reg].first == ~0u &&
				    !pinOver(loop.pinned[pin],
				             {std::max(range->first, loop.first), std::min(range->last, loop.last), range->reg})) {
					move(range->reg, SlotInfo {});
				}
			}
		}
		// An edge into or out of the loop only looks at the slots that are live across its boundaries. There are at
		// most twice as many of them as pins, whereas `moved` grows with the loop.
		loop.crossing = static_cast<size_t>(std::partition(loop.moved.begin(), loop.moved.end(),
		                                                   [&](const MovedSlot& moved) {
			                                                   return slots_[moved.reg].first < loop.first ||
			                                                          slots_[moved.reg].last > loop.last;
		                                                   }) -
		                                    loop.moved.begin());
		loop.gain = gain;
	}
	static uint32_t pinOf(const SlotInfo& slot) {
		if (slot.pinIsFloat) {
			return kIntPinCount + static_cast<uint32_t>(std::find(std::begin(Registers::kFloatPins),
			                                                      std::end(Registers::kFloatPins), slot.pin) -
			                                            std::begin(Registers::kFloatPins));
		}
		return static_cast<uint32_t>(
		    std::find(std::begin(Registers::kIntPins), std::end(Registers::kIntPins), slot.pin) -
		    std::begin(Registers::kIntPins));
	}

	/// Of the loops of a nest, keeps the outer one or those in it, whatever saves more.
	void chooseLoops() {
		best_.assign(loops_.size(), 0.0f);
		for (size_t i = loops_.size(); i-- > 0;) {
			float inner = 0;
			for (size_t j = i + 1; j < loops_.size() && loops_[j].begin < loops_[i].end;) {
				inner += best_[j];
				const uint32_t end = loops_[j].end;
				do {
					++j;
				} while (j < loops_.size() && loops_[j].begin < end);
			}
			best_[i] = std::max(inner, loops_[i].gain);
			if (inner >= loops_[i].gain) {
				loops_[i].gain = 0;
			}
		}
		uint32_t end = 0;
		std::erase_if(loops_, [&](const LoopPins& loop) {
			if (loop.gain <= 0 || loop.begin < end) {
				return true;
			}
			end = loop.end;
			return false;
		});
	}

	/// A loop that is entered other than at its header cannot have pins of its own.
	void dropEnteredLoops() {
		if (loops_.empty()) {
			return;
		}
		entered_.clear();
		const auto& code = fn_->code;
		for (uint32_t word = 0; word < code.size(); word += opWords(code[word].op)) {
			forEachTarget(word, [&](uint32_t target) {
				const auto* loop = loopOf(target);
				if (loop != nullptr && target != loop->begin && loop != loopOf(word)) {
					entered_.push_back(loop->begin);
				}
			});
		}
		std::erase_if(loops_, [&](const LoopPins& loop) {
			return std::find(entered_.begin(), entered_.end(), loop.begin) != entered_.end();
		});
	}

	/// The loop with pins of its own that a word is in. Cold code belongs to the one that all branches come from which
	/// lead to it.
	LoopPins* loopOf(uint32_t word) {
		const auto [min, max] = positions_[word];
		const auto next =
		    std::upper_bound(loops_.begin(), loops_.end(), min,
		                     [](uint32_t position, const LoopPins& loop) { return position < loop.first; });
		if (next == loops_.begin()) {
			return nullptr;
		}
		auto& loop = *std::prev(next);
		// (the second word of the last instruction has a position behind the loop, but nothing asks for it)
		return max <= loop.last ? &loop : nullptr;
	}

	std::span<const MovedSlot> crossingSlots(const LoopPins& loop) const {
		return {loop.moved.data(), loop.crossing};
	}
	/// Puts the places in a loop into effect, or those outside of it again.
	void switchPlaces(LoopPins& loop) {
		for (auto& moved : loop.moved) {
			std::swap(slots_[moved.reg].pin, moved.pin);
			std::swap(slots_[moved.reg].pinIsFloat, moved.pinIsFloat);
		}
		std::swap(pinned_, loop.pinned);
	}
	void enterLoop(LoopPins& loop) {
		loop.entry = code_.size();
		for (const auto& moved : crossingSlots(loop)) {
			if (slots_[moved.reg].written && isLiveAt(moved.reg, loop.first, loop.first)) {
				writeBack(moved.reg);
			}
		}
		switchPlaces(loop);
		loadMoved(loop, positions_[loop.begin]);
	}
	/// From the places in the loop to those outside of it, which are in effect, on an edge to `target`.
	void leaveLoop(const LoopPins& loop, uint32_t target) {
		const auto [first, last] = positions_[target];
		for (const auto& moved : crossingSlots(loop)) {
			if (moved.written && isLiveAt(moved.reg, first, last)) {
				writeBack(moved.reg, moved.pin, moved.pinIsFloat);
			}
		}
		loadMoved(loop, positions_[target]);
	}

	void loadMoved(const LoopPins& loop, Position target) {
		for (const auto& moved : crossingSlots(loop)) {
			if (isLiveAt(moved.reg, target.min, target.max)) {
				loadPin(moved.reg);
			}
		}
	}

	/// Between two instructions: enters or leaves a loop.
	void changeLoop(uint32_t word, uint32_t previous) {
		auto* loop = loopOf(word);
		if (loop == currentLoop_) {
			return;
		}
		if (currentLoop_ != nullptr) {
			const bool fallsThrough =
			    !endsControlFlow(previous) ||
			    (static_cast<Op>(fn_->code[previous].op) == Op::JMP && targetOf(previous) == word);
			switchPlaces(*currentLoop_);
			if (fallsThrough) {
				leaveLoop(*currentLoop_, word);
			}
		}
		if (loop != nullptr) {
			if (word == loop->begin) {
				enterLoop(*loop);
			} else {
				switchPlaces(*loop); // cold code, which only branches in the loop lead to
			}
		}
		currentLoop_ = loop;
	}

	/// Completes the branches into and out of loops.
	void emitCrossings() {
		if (currentLoop_ != nullptr) {
			switchPlaces(*currentLoop_);
			currentLoop_ = nullptr;
		}
		for (const auto& [field, target, from] : crossings_) {
			const auto* to = loopOf(target);
			if (from == nullptr) {
				emit_.patchJump(field, to->entry);
				continue;
			}
			emit_.patchJump(field, code_.size());
			leaveLoop(*from, target);
			emit_.patchJump(emit_.jump(), to != nullptr ? to->entry : words_[target]);
		}
	}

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

	// ---- code -------------------------------------------------------------------------------------------------------

	void branchTo(uint32_t field, uint32_t targetWord) {
		if (!loops_.empty() && loopOf(targetWord) != currentLoop_) {
			crossings_.push_back({field, targetWord, currentLoop_});
			return;
		}
		if (targetWord <= currentWord_ && emit_.jumpBackShort(field, words_[targetWord])) {
			return;
		}
		wordFixups_.emplace_back(field, targetWord);
	}

	void emitPrologue() {
		const auto& fn = *fn_;
		const int64_t frameEnd = (int64_t {frameDistance(fn)} - kHeaderSlots) * kSlotBytes;
		// the arguments of a call are written before the callee makes this check
		const int64_t limit = frameEnd + int64_t {outgoingSlots_} * kSlotBytes;
		if (limit > (int64_t {1} << 30)) {
			emit_.patchJump(emit_.jump(), overflow_);
			return;
		}
		emit_.loadAddress(Registers::kScratch, Registers::kFrame, limit);
		emit_.patchJump(emit_.jumpIfScratchAbove(Registers::kContext, offsetof(VMContext, stitchedEnd)), overflow_);

		size_t constants = 0;
		for (const auto& [reg, bits] : fn.constants) {
			constants += slots_[reg].isRead(); // the others are part of the instructions
		}
		const bool initWithHelper = constants > kInlineConstants || !fn.allocaRegs.empty();
		callsAnything_ = hasInternalCalls_ || hasExternalCalls_ || initWithHelper;
		leaves_[functionIndex_] = !hasInternalCalls_ && !hasExternalCalls_;
		if (callsAnything_) {
			emit_.enterCaller();
		}
		// what a native function that calls back into the VM pushes its frames on; the frames of this function's
		// callees are gone by the time it returns, but they may have changed it
		stackSetOnEntry_ = hasHotExternalCalls_ && !hasInternalCalls_;
		if (stackSetOnEntry_) {
			setContextStack();
		}
		if (initWithHelper) {
			emit_.move(Registers::kIntArguments[0], Registers::kFrame);
			emit_.moveImmediate(Registers::kIntArguments[1], reinterpret_cast<uint64_t>(&fn));
			emit_.callNative(reinterpret_cast<const void*>(&tbcJitInitFrame));
		}
		for (const auto& [reg, bits] : fn.constants) {
			const auto& slot = slots_[reg];
			if (!slot.isRead()) {
				continue;
			}
			if (!initWithHelper && (slot.pin == kNoPin || slot.pinIsFloat || slot.written || slot.inFrame)) {
				emit_.storeImmediate(bits, Registers::kFrame, offsetOf(reg));
			}
			loadPin(reg);
		}
		for (const auto& [reg, offset] : fn.allocaRegs) {
			loadPin(reg);
		}
		for (const auto reg : fn.argRegs) {
			loadPin(reg);
		}
	}

	void setContextStack() {
		emit_.loadAddress(Registers::kScratch, Registers::kFrame,
		                  (int64_t {frameDistance(*fn_)} - kHeaderSlots) * kSlotBytes);
		emit_.store(Registers::kScratch, Registers::kContext, offsetof(VMContext, sp));
	}

	void emitInstruction(uint32_t word, uint32_t next) {
		const Instr& inst = fn_->code[word];
		currentWord_ = word;
		position_ = positions_[word];
		inColdCode_ = word >= fn_->coldStart;
		const OpcodeForm form = formOf(inst.op);
		switch (form.form) {
		case Form::Nop:
			return;
		case Form::Move:
			return copy(inst.a, inst.b);
		case Form::MoveImmediate:
			if (const auto& slot = slots_[inst.a]; slot.pin != kNoPin) {
				emit_.moveImmediate(slot.pin, movedImmediate(inst));
			} else {
				emit_.storeImmediate(movedImmediate(inst), Registers::kFrame, offsetOf(inst.a));
			}
			return;
		case Form::Jump:
			if (const auto target = targetOf(word); target != next) {
				branchTo(emit_.jump(), target);
			}
			return;
		case Form::Return:
			if (inst.a == kNoReg) {
				emit_.moveImmediate(Registers::kResult, 0);
			} else {
				read(Registers::kResult, inst.a);
				if (fn_->returnType == Type::f32) {
					emit_.zeroExtend(Registers::kResult, 32); // the rest of a floating-point register is undefined
				}
			}
			if (callsAnything_) {
				emit_.leaveCaller();
			}
			return emit_.ret();
		case Form::Call:
			return emitCall(inst);
		case Form::NativeCall: {
			const auto& site = program_.callsites[inst.b];
			return site.native == NativeCall::Dynamic
			           ? emitHelperCall(site, inst.a, reinterpret_cast<const void*>(&tbcJitExtCall), kNoReg)
			           : emitNativeCall(site, inst.a, kNoReg);
		}
		case Form::IndirectCall: {
			const auto& site = program_.callsites[inst.c];
			return site.native == NativeCall::Dynamic
			           ? emitHelperCall(site, inst.a, reinterpret_cast<const void*>(&tbcJitIndCall), inst.b)
			           : emitNativeCall(site, inst.a, inst.b);
		}
		case Form::CheckPending:
			return emitCheckPending(targetOf(word));
		case Form::Select:
			return emitSelect(inst, form, fn_->code[word + 1]);
		case Form::Shift:
			if (slots_[inst.c].constant) {
				return emitShift(inst, form);
			}
			break;
		case Form::ArithmeticImmediate:
			return emitImmediateOperation(inst, form, int32_t {static_cast<int16_t>(inst.c)});
		case Form::Arithmetic:
			if (const auto value = immediateOperand(inst, form)) {
				return emitImmediateOperation(inst, form, *value);
			}
#if defined(__x86_64__)
			return emitOperation(inst, form);
#endif
			break;
		case Form::Scaled:
			if (const auto value = immediateOperand(inst, form)) {
				const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
				emit_.addScaled(to, inRegister(inst.c, Registers::kTemporaries[0]), inst.op - opIndex(Op::ADDR_i64_x1),
				                *value);
				return write(inst.a, to);
			}
#if defined(__x86_64__)
			return emitIndexedAddress(inst, form);
#endif
			break;
		case Form::Predicate:
			return emitPredicate(inst, form);
		case Form::Bool: {
			const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
			const MachineReg l = inRegister(inst.b, Registers::kTemporaries[0]);
			const MachineReg r = inRegister(inst.c, Registers::kTemporaries[1]);
			emit_.logical(form.kind == ImmediateKind::And ? Logical::And : Logical::Or, to, l, r);
			write(inst.a, to);
			if (Emitter::kLogicalSetsFlags) {
				flagsEnd_ = code_.size();
				flagsSlot_ = inst.a;
			}
			return;
		}
#if defined(__x86_64__)
		case Form::Load:
			return emitLoad(inst, form);
		case Form::Store:
			return emitStore(inst, form);
		case Form::LoadAndAdd:
			return emitLoadAndAdd(inst, form);
		case Form::IndexedAddress:
			return emitIndexedAddress(inst, form);
#else
		case Form::Load:
		case Form::Store:
		case Form::LoadAndAdd:
		case Form::IndexedAddress:
			break;
#endif
		case Form::Compare:
			if (const auto value = immediateOperand(inst, form)) {
				return emitCompareAndBranch(inst, *value, word, next);
			}
			break;
		case Form::Stencil:
			if (flagsEnd_ == code_.size() && isTarget_[word] == 0 && emitOnFlags(inst, word)) {
				return;
			}
			break;
		}
		emitStencil(word, next);
	}

	/// An instruction that branches or selects on the bool that the one in front of it computed.
	bool emitOnFlags(const Instr& inst, uint32_t word) {
		switch (static_cast<Op>(inst.op)) {
		case Op::CJMP:
		case Op::CJMPN:
			if (inst.a != flagsSlot_) {
				return false;
			}
			branchTo(emit_.jumpIf(static_cast<Op>(inst.op) == Op::CJMP ? Condition::Ne : Condition::Eq),
			         targetOf(word));
			return true;
		case Op::SELECT:
			if (inst.b != flagsSlot_ || slots_[inst.a].pinIsFloat) {
				return false;
			}
			emitSelected(Condition::Ne, inst.a, inst.c, fn_->code[word + 1].a);
			return true;
		default:
			return false;
		}
	}

	/// The register that holds a slot: its pin, or `temporary` after a load. Leaves the flags alone.
	MachineReg inRegister(uint16_t reg, MachineReg temporary) {
		const auto& slot = slots_[reg];
		if (slot.pin == kNoPin) {
			if (isImmediate(slot) && slot.bits != 0) {
				emit_.moveImmediate(temporary, slot.bits);
			} else {
				emit_.load(temporary, Registers::kFrame, offsetOf(reg));
			}
			return temporary;
		}
		if (slot.pinIsFloat) {
			emit_.moveFloatToInt(temporary, slot.pin);
			return temporary;
		}
		return slot.pin;
	}
	MachineReg inFloatRegister(uint16_t reg, MachineReg temporary) {
		const auto& slot = slots_[reg];
		if (slot.pinIsFloat) {
			return slot.pin;
		}
		if (slot.pin != kNoPin) {
			emit_.moveIntToFloat(temporary, slot.pin);
		} else {
			emit_.loadFloat(temporary, Registers::kFrame, offsetOf(reg));
		}
		return temporary;
	}
	/// The integer register to compute the new value of a slot in; `write` puts it into its place.
	MachineReg resultRegister(uint16_t reg, MachineReg temporary) const {
		const auto& slot = slots_[reg];
		return slot.pin == kNoPin || slot.pinIsFloat ? temporary : slot.pin;
	}

	void emitShift(const Instr& inst, const OpcodeForm& form) {
		const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
		const MachineReg from = inRegister(inst.b, Registers::kTemporaries[0]);
		const auto amount = static_cast<uint32_t>(slots_[inst.c].bits) & (form.wide ? 63 : 31);
		emit_.shiftImmediate(form.shift, form.wide, to, from, amount);
		write(inst.a, to);
	}

	/// Compares integers into a bool.
	void emitPredicate(const Instr& inst, const OpcodeForm& form) {
		const auto& temporaries = Registers::kTemporaries;
		const auto value = predicateImmediate(inst, form);
		const MachineReg l = inRegister(inst.b, temporaries[0]);
		const MachineReg r = value ? l : inRegister(inst.c, temporaries[1]);
		const MachineReg to = resultRegister(inst.a, Registers::kScratch);
		const bool isZero = Emitter::kZeroesFirst && to != l && to != r;
		if (isZero) {
			emit_.moveImmediate(to, 0);
		}
		if (form.bits != 0) {
			value ? emit_.compareNarrow8(l, *value) : emit_.compareNarrow(form.bits, l, r);
		} else {
			value ? emit_.compareImmediate(form.wide, l, *value) : emit_.compare(form.wide, l, r);
		}
		emit_.setCondition(form.condition, to, isZero);
		write(inst.a, to);
	}

#if defined(__x86_64__)
	/// The address that the operands `base` and `c` of an instruction name; uses the two temporaries.
	Address addressIn(uint16_t base, uint16_t c, const OpcodeForm& form) {
		Address address {inRegister(base, Registers::kTemporaries[0])};
		if (form.index == IndexKind::Offset) {
			address.offset = static_cast<int16_t>(c);
		} else if (form.index != IndexKind::None) {
			address.index = inRegister(c, Registers::kTemporaries[1]);
			address.scale = form.scale;
			if (form.index != IndexKind::Whole) {
				emit_.widen(form.index == IndexKind::Signed32, Registers::kTemporaries[1], address.index);
				address.index = Registers::kTemporaries[1];
			}
		}
		return address;
	}
	static Address inFrame(uint16_t reg) {
		return {Registers::kFrame, Address::kNoIndex, 0, static_cast<int32_t>(offsetOf(reg))};
	}
	MachineReg floatResultRegister(uint16_t reg) const {
		return slots_[reg].pinIsFloat ? slots_[reg].pin : Registers::kFloatTemporaries[0];
	}

	void emitLoad(const Instr& inst, const OpcodeForm& form) {
		const Address from = addressIn(inst.b, inst.c, form);
		if (form.isFloat) {
			const MachineReg to = floatResultRegister(inst.a);
			emit_.loadFloatValue(form.size == 3, to, from);
			return writeFloat(inst.a, to);
		}
		const MachineReg to = resultRegister(inst.a, Registers::kScratch);
		emit_.loadValue(form.size, to, from);
		write(inst.a, to);
	}

	void emitStore(const Instr& inst, const OpcodeForm& form) {
		const Address to = addressIn(inst.a, inst.c, form);
		if (form.isFloat) {
			return emit_.storeFloatValue(form.size == 3, inFloatRegister(inst.b, Registers::kFloatTemporaries[0]), to);
		}
		if (const auto value = storedImmediate(inst, form)) {
			return emit_.storeConstant(form.size, *value, to);
		}
		emit_.storeValue(form.size, inRegister(inst.b, Registers::kScratch), to);
	}

	void emitLoadAndAdd(const Instr& inst, const OpcodeForm& form) {
		const Address from = addressIn(inst.b, inst.c, form);
		if (form.isFloat) {
			const MachineReg to = inFloatRegister(inst.a, Registers::kFloatTemporaries[0]);
			emit_.addFloat(form.size == 3, to, from);
			return writeFloat(inst.a, to);
		}
		const auto& slot = slots_[inst.a];
		const bool wide = form.size == 3 || form.widens;
		if (form.widens || slot.pin == kNoPin || slot.pinIsFloat) {
			form.widens ? emit_.loadSignExtended(Registers::kScratch, from)
			            : emit_.loadValue(form.size, Registers::kScratch, from);
			if (slot.pin == kNoPin) {
				emit_.operate(Emitter::Operation::Add, wide, Registers::kScratch, inFrame(inst.a));
				return write(inst.a, Registers::kScratch);
			}
			const MachineReg to = inRegister(inst.a, Registers::kTemporaries[0]);
			emit_.operate(Emitter::Operation::Add, wide, to, Registers::kScratch);
			return write(inst.a, to);
		}
		emit_.operate(Emitter::Operation::Add, wide, slot.pin, from);
	}

	void emitIndexedAddress(const Instr& inst, const OpcodeForm& form) {
		const Address address = addressIn(inst.b, inst.c, form);
		const MachineReg to = resultRegister(inst.a, Registers::kScratch);
		if (address.scale == 0 && (to == address.base || to == address.index)) {
			emit_.operate(Emitter::Operation::Add, true, to, to == address.base ? address.index : address.base);
		} else {
			emit_.addressOf(to, address);
		}
		write(inst.a, to);
	}

	/// `a = b op c` for integers. A slot that has no register is read by the instruction itself.
	void emitOperation(const Instr& inst, const OpcodeForm& form) {
		using Operation = Emitter::Operation;
		static constexpr Operation kOperations[] = {Operation::Add, Operation::Subtract, Operation::Multiply,
		                                            Operation::And, Operation::Or,       Operation::Xor};
		const Operation op = kOperations[static_cast<uint8_t>(form.kind)];
		const auto isInRegister = [&](uint16_t reg) {
			return slots_[reg].pin != kNoPin;
		};
		const auto operate = [&](MachineReg to, uint16_t from) {
			if (isInRegister(from) || isImmediate(slots_[from])) {
				emit_.operate(op, form.wide, to, inRegister(from, Registers::kTemporaries[1]));
			} else {
				emit_.operate(op, form.wide, to, inFrame(from));
			}
		};
		const MachineReg to = resultRegister(inst.a, Registers::kScratch);
		uint16_t left = inst.b, right = inst.c;
		const auto isResult = [&](uint16_t reg) {
			return isInRegister(reg) && !slots_[reg].pinIsFloat && slots_[reg].pin == to;
		};
		if (op != Operation::Subtract && (isResult(right) || !isInRegister(left))) {
			std::swap(left, right);
		}
		if (isResult(right) && !isResult(left)) { // a subtraction
			emit_.negate(form.wide, to);
			if (isInRegister(left) || isImmediate(slots_[left])) {
				emit_.operate(Operation::Add, form.wide, to, inRegister(left, Registers::kTemporaries[1]));
			} else {
				emit_.operate(Operation::Add, form.wide, to, inFrame(left));
			}
		} else if (op == Operation::Add && !isResult(left) && isInRegister(left) && isInRegister(right)) {
			const MachineReg base = inRegister(left, Registers::kTemporaries[0]);
			emit_.addressOf(to, {base, inRegister(right, Registers::kTemporaries[1])}, form.wide);
		} else {
			read(to, left);
			operate(to, right);
		}
		if (form.bits != 0) {
			emit_.zeroExtend(to, form.bits);
		}
		write(inst.a, to);
	}
#endif

	void emitImmediateOperation(const Instr& inst, const OpcodeForm& form, int32_t value) {
		const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
		const MachineReg from = inRegister(inst.b, Registers::kTemporaries[0]);
		switch (form.kind) {
		case ImmediateKind::Add:
		case ImmediateKind::Subtract:
			// Always all 64 bits, since nobody reads the upper half of an i32: recent x86-64 processors add a small
			// constant while they rename the registers, but only to a whole register.
			emit_.add(true, to, from, form.kind == ImmediateKind::Add ? value : -value);
			break;
		case ImmediateKind::Multiply:
			emit_.multiply(form.wide, to, from, value);
			break;
		default:
			emit_.logicalImmediate(form.kind == ImmediateKind::And  ? Logical::And
			                       : form.kind == ImmediateKind::Or ? Logical::Or
			                                                        : Logical::Xor,
			                       form.wide, to, from, value);
		}
		if (form.bits != 0) {
			emit_.zeroExtend(to, form.bits);
		}
		write(inst.a, to);
	}

	void emitCompareAndBranch(const Instr& inst, int32_t value, uint32_t word, uint32_t next) {
		const uint32_t index = inst.op - opIndex(Op::CJMP_EQ_i32);
		const uint32_t target = targetOf(word);
		const uint32_t otherwise = word + static_cast<uint32_t>(elseOffset(fn_->code[word + 1]));
		const MachineReg l = inRegister(inst.a, Registers::kTemporaries[0]);
		if (target <= word) {
			emit_.alignLoopEnd(value >= -128 && value < 128 ? 10 : 13, words_[target]);
		}
		emit_.compareImmediate((index & 1) != 0, l, value);
		branchTo(emit_.jumpIf(static_cast<Condition>(index / 2)), target);
		if (otherwise != next) {
			branchTo(emit_.jump(), otherwise);
		}
	}

	/// Compare and select without a branch. It has five operands, too many for a stencil per placement.
	void emitSelect(const Instr& inst, const OpcodeForm& form, const Instr& values) {
		const auto& temporaries = Registers::kTemporaries;
		Condition condition;
		const bool isFloatResult = slots_[inst.a].pinIsFloat;
		if (inst.op >= opIndex(Op::SELECT_EQ_f32)) {
			const uint32_t index = inst.op - opIndex(Op::SELECT_EQ_f32);
			static constexpr Condition kConditions[] = {Condition::FloatEq, Condition::FloatNe, Condition::FloatGt,
			                                            Condition::FloatGe, Condition::FloatGt, Condition::FloatGe};
			condition = kConditions[index / 2];
			MachineReg l = inFloatRegister(inst.b, Registers::kFloatTemporaries[0]);
			MachineReg r = inFloatRegister(inst.c, Registers::kFloatTemporaries[1]);
			uint16_t greater = inst.b, other = inst.c;
			if (index / 2 == 2 || index / 2 == 3) {
				std::swap(l, r); // less than
				std::swap(greater, other);
			}
			if constexpr (Emitter::kHasMinMax) {
				// `l > r ? l : r` and `l > r ? r : l`; the second operand of the instruction is the result if they
				// are unordered or equal
				const bool isMax = values.a == greater && values.b == other;
				if (condition == Condition::FloatGt && l != r &&
				    (isMax || (values.a == other && values.b == greater))) {
					const MachineReg first = isMax ? l : r, second = isMax ? r : l;
					const MachineReg to = isFloatResult && slots_[inst.a].pin != second ? slots_[inst.a].pin
					                      : second == Registers::kFloatTemporaries[0] ? Registers::kFloatTemporaries[1]
					                                                                  : Registers::kFloatTemporaries[0];
					emit_.moveFloat(to, first);
					emit_.minMax((index & 1) != 0, isMax, to, second);
					return writeFloat(inst.a, to);
				}
			}
			emit_.compareFloat((index & 1) != 0, l, r);
		} else {
			const uint32_t index = inst.op - opIndex(Op::SELECT_EQ_i32);
			condition = static_cast<Condition>(index / 2); // the signed predicates, then the unsigned orderings
			const MachineReg l = inRegister(inst.b, temporaries[0]);
			if (const auto value = immediateOf(ImmediateKind::Compare, form.wide, inst.c)) {
				emit_.compareImmediate((index & 1) != 0, l, *value);
			} else {
				emit_.compare((index & 1) != 0, l, inRegister(inst.c, temporaries[1]));
			}
		}
		if constexpr (Emitter::kSelectsFloats) {
			if (isFloatResult) {
				const MachineReg ifTrue = inFloatRegister(values.a, Registers::kFloatTemporaries[0]);
				const MachineReg ifFalse = inFloatRegister(values.b, Registers::kFloatTemporaries[1]);
				return emit_.selectFloat(condition, slots_[inst.a].pin, ifTrue, ifFalse);
			}
		}
		emitSelected(condition, inst.a, values.a, values.b);
	}

	/// Copies one of two slots, as the flags tell.
	void emitSelected(Condition condition, uint16_t dst, uint16_t trueSlot, uint16_t falseSlot) {
		const auto& temporaries = Registers::kTemporaries;
		const MachineReg ifTrue = inRegister(trueSlot, temporaries[0]);
		const MachineReg ifFalse = inRegister(falseSlot, temporaries[1]);
		const MachineReg to = resultRegister(dst, temporaries[1]);
		emit_.select(condition, to, ifTrue, ifFalse);
		write(dst, to);
	}

	/// A call of another function of the program. The callee keeps the frame and context registers and nothing
	/// else.
	void emitCall(const Instr& inst) {
		const auto& site = program_.callsites[inst.c];
		const auto& callee = program_.functions[inst.b];
		const int64_t distance = int64_t {frameDistance(*fn_)} * kSlotBytes;
		savePins(false);
		if (distance + int64_t {outgoingSlots_} * kSlotBytes < (int64_t {1} << 30)) { // otherwise it is never reached
			for (size_t i = 0; i < site.argRegs.size(); ++i) {
				copyTo(distance + offsetOf(callee.argRegs[i]), site.argRegs[i]);
			}
			emit_.addImmediate(Registers::kFrame, distance);
			calls_.emplace_back(emit_.call(), inst.b);
			emit_.addImmediate(Registers::kFrame, -distance);
		}
		if (inst.a != kNoReg) {
			write(inst.a, Registers::kResult);
		}
		restorePins(inst.a);
	}

	/// Loads an argument of a native call. Pins that are argument registers too may already be overwritten, but the
	/// ones that do not survive the call are in their slots at this point.
	void loadArgument(MachineReg to, uint16_t reg) {
		const auto& slot = slots_[reg];
		if (isImmediate(slot)) {
			emit_.moveImmediate(to, slot.bits);
		} else if (slot.pin != kNoPin && survivesNativeCalls(slot)) {
			emit_.move(to, slot.pin);
		} else if (slot.pin != to || slot.pinIsFloat) {
			emit_.load(to, Registers::kFrame, offsetOf(reg));
		}
	}
	void loadArgument(MachineReg to, uint16_t reg, Type type) {
		loadArgument(to, reg);
		if (type == Type::i8 || type == Type::i16) {
			emit_.signExtend(to, type == Type::i8 ? 8 : 16);
		} else if (type == Type::b || type == Type::ui8 || type == Type::ui16) {
			emit_.zeroExtend(to, type == Type::ui16 ? 16 : 8); // the rest of the slot is undefined
		}
	}

	/// A call that passes all arguments the way the C calling convention does (classifyCallSite), to the target of
	/// the site or the one in `targetReg`.
	void emitNativeCall(const CallSite& site, uint16_t dst, uint16_t targetReg) {
		if (!stackSetOnEntry_) {
			setContextStack();
		}
		savePins(true);

		uint32_t ints = 0, floats = 0;
		stackArguments_.clear();
		for (size_t i = 0; i < site.argRegs.size(); ++i) {
			const bool inFloat = isFloat(site.argTypes[i]);
			if (inFloat ? floats++ >= Registers::kFloatArguments : ints++ >= std::size(Registers::kIntArguments)) {
				stackArguments_.push_back(i);
			}
		}
		const auto stackBytes = static_cast<int64_t>((stackArguments_.size() * kSlotBytes + 15) & ~size_t {15});
		if (stackBytes != 0) {
			emit_.addImmediate(Registers::kStack, -stackBytes);
			for (size_t i = 0; i < stackArguments_.size(); ++i) {
				const auto argument = stackArguments_[i];
				loadArgument(Registers::kScratch, site.argRegs[argument], site.argTypes[argument]);
				emit_.store(Registers::kScratch, Registers::kStack, static_cast<int64_t>(i) * kSlotBytes);
			}
		}
		ints = floats = 0;
		for (size_t i = 0; i < site.argRegs.size(); ++i) {
			const auto reg = site.argRegs[i];
			if (!isFloat(site.argTypes[i])) {
				if (ints < std::size(Registers::kIntArguments)) {
					loadArgument(Registers::kIntArguments[ints++], reg, site.argTypes[i]);
				}
			} else if (floats < Registers::kFloatArguments) {
				const auto to = static_cast<MachineReg>(floats++);
				if (!(slots_[reg].pinIsFloat && slots_[reg].pin == to)) {
					emit_.loadFloat(to, Registers::kFrame, offsetOf(reg));
				}
			}
		}
		if (targetReg == kNoReg) {
			emit_.callNative(site.target);
		} else {
			loadArgument(Registers::kScratch, targetReg);
			emit_.callRegister(Registers::kScratch);
		}
		if (stackBytes != 0) {
			emit_.addImmediate(Registers::kStack, stackBytes);
		}

		if (dst != kNoReg && site.returnType != Type::v) {
			if (isFloat(site.returnType)) {
				if (slots_[dst].pinIsFloat) {
					emit_.moveFloat(slots_[dst].pin, Registers::kFloatResult);
				} else {
					emit_.storeFloat(Registers::kFloatResult, Registers::kFrame, offsetOf(dst));
				}
			} else {
				normalizeResult(site.returnType);
				write(dst, Registers::kResult);
			}
		}
		restorePins(dst);
	}

	/// Only the bits of its type are defined in the register of a native result.
	void normalizeResult(Type type) {
		switch (type) {
		case Type::b:
			return emit_.normalizeBool(Registers::kResult);
		case Type::i8:
		case Type::ui8:
			return emit_.zeroExtend(Registers::kResult, 8);
		case Type::i16:
		case Type::ui16:
			return emit_.zeroExtend(Registers::kResult, 16);
		case Type::i32:
		case Type::ui32:
			return emit_.zeroExtend(Registers::kResult, 32);
		default:
			return;
		}
	}

	/// A call that a helper makes from the values in the slots:
	/// uint64_t helper(context, site, frame, dst, target); it returns 0 if the call failed.
	void emitHelperCall(const CallSite& site, uint16_t dst, const void* helper, uint16_t targetReg) {
		if (!stackSetOnEntry_) {
			setContextStack();
		}
		savePins(true);
		for (const auto reg : site.argRegs) {
			writeBack(reg);
		}
		const auto& arguments = Registers::kIntArguments;
		if (targetReg != kNoReg) {
			loadArgument(arguments[4], targetReg);
		}
		emit_.move(arguments[0], Registers::kContext);
		emit_.moveImmediate(arguments[1], reinterpret_cast<uint64_t>(&site));
		emit_.move(arguments[2], Registers::kFrame);
		emit_.moveImmediate(arguments[3], dst);
		emit_.callNative(helper);
		emit_.move(Registers::kScratch, Registers::kResult);
		emit_.patchJump(emit_.jumpIfScratchZero(), unwind_);
		if (dst != kNoReg) {
			loadPin(dst);
		}
		restorePins(dst);
	}

	/// Branches if the innermost exception frame has a pending exception (exceptionPending).
	void emitCheckPending(uint32_t target) {
		static_assert(sizeof(std::exception_ptr) == sizeof(void*));
		emit_.load(Registers::kScratch, Registers::kContext, offsetof(VMContext, exceptionFrame));
		emit_.load(Registers::kScratch, Registers::kScratch, 0);
		const uint32_t noFrame = emit_.jumpIfScratchZero();
		emit_.load(Registers::kScratch, Registers::kScratch, offsetof(ExceptionFrame, pending));
		branchTo(emit_.jumpIfScratchNotZero(), target);
		emit_.patchJump(noFrame, code_.size());
	}

	void emitStencil(uint32_t word, uint32_t next) {
		const Instr& inst = fn_->code[word];
		if (inst.op >= kOpCount) {
			whyNot_ = "unknown opcode";
			return;
		}
		const OpcodeOperands& operands = kOperands[inst.op];
		const uint16_t regs[] = {inst.a, inst.b, inst.c,
		                         (operands.registers & 8) != 0 ? fn_->code[word + 1].a : kNoReg};
		MachineReg pins[] = {kNoPin, kNoPin, kNoPin, kNoPin};
		uint32_t pinned = 0; // the operands in registers, like `operands.registers`
		for (uint32_t left = operands.registers; left != 0; left &= left - 1) {
			const auto i = static_cast<uint32_t>(std::countr_zero(left));
			pins[i] = slots_[regs[i]].pin;
			pinned |= uint32_t {pins[i] != kNoPin} << i;
		}
		bool anyInt = false, anyFloat = false;
		if (inst.op == opIndex(Op::SELECT)) { // copies slots of either kind
			for (const uint32_t i : {0, 2, 3}) {
				if ((pinned >> i & 1) != 0) {
					(slots_[regs[i]].pinIsFloat ? anyFloat : anyInt) = true;
				}
			}
		}
		const uint32_t op = anyFloat ? kSelectFloat : inst.op;

		const StencilRow* row = nullptr;
		bool loadResult = false;
		if (!(anyInt && anyFloat)) {
			auto place = (pinned & 1) != 0 ? Place::Register : Place::Memory;
			if (operands.writes && (pinned & 1) != 0) {
				// the operands in the same register as the result; the stencils expect at most one
				const uint32_t shared =
				    pinned >> 1 & (uint32_t {regs[1] == regs[0]} | uint32_t {regs[2] == regs[0]} << 1 |
				                   uint32_t {regs[3] == regs[0]} << 2);
				static constexpr Place kPlaces[] = {Place::Register, Place::SameAsB, Place::SameAsC, Place::Memory,
				                                    Place::SameAsD,  Place::Memory,  Place::Memory,  Place::Memory};
				place = kPlaces[shared];
				loadResult = place == Place::Memory;
			}
			// (an opcode that also reads its result has no stencils for a shared register)
			row = operands.updates && loadResult ? nullptr : stencils_.find(op, placementCode(place, pinned >> 1));
			if (row == nullptr && operands.writes && !operands.updates && place != Place::Memory) {
				loadResult = true;
				row = stencils_.find(op, placementCode(Place::Memory, pinned >> 1));
			}
		}
		if (row == nullptr) {
			for (uint32_t i = 0; i < 4; ++i) {
				if ((pinned & operands.reads & 1u << i) != 0) {
					writeBack(regs[i]);
				}
			}
			loadResult = operands.writes && (pinned & 1) != 0;
			row = stencils_.find(inst.op, placementCode(Place::Memory, 0));
			if (row == nullptr) {
				whyNot_ = std::string("no stencil for opcode ") + opName(static_cast<Op>(inst.op));
				return;
			}
		}

		const bool isCompareAndBranch = inst.op >= opIndex(Op::CJMP_EQ_i32) && inst.op <= opIndex(Op::CJMP_NGE_f64);
		const uint32_t otherwise =
		    isCompareAndBranch ? word + static_cast<uint32_t>(elseOffset(fn_->code[word + 1])) : next;
		if (otherwise >= fn_->code.size()) {
			throw RuntimeException("tbc-jit: continuation outside function");
		}
		if (inst.op >= opIndex(Op::CAST_i8_i8) && inst.op <= opIndex(Op::CAST_f64_f64) && (pinned & 1) != 0 &&
		    !loadResult && slots_[regs[0]].pinIsFloat && !(pins[1] == pins[0] && slots_[regs[1]].pinIsFloat)) {
			emit_.breakDependency(pins[0]);
		}
		if (isCompareAndBranch && targetOf(word) <= word) {
			emit_.alignLoopEnd(row->size, words_[targetOf(word)]);
		}
		copyStencil(*row, regs, pins, operands.immediate, word, otherwise);
		if (loadResult) {
			loadPin(regs[0]);
		}
		if (otherwise != next) {
			branchTo(emit_.jump(), otherwise);
		}
	}

	void copyStencil(const StencilRow& row, const uint16_t (&regs)[4], const MachineReg (&pins)[4],
	                 [[maybe_unused]] bool cIsImmediate, uint32_t word, uint32_t otherwise) {
		const StencilTable& table = stencils_.table();
		const uint32_t start = code_.size();
		// by blocks, since hardly any stencil is longer than one
		uint8_t* to = code_.makeRoom(row.size + kStencilPadding);
		for (uint32_t i = 0; i < row.size; i += kStencilPadding) {
			std::memcpy(to + i, table.code + row.code + i, kStencilPadding);
		}
		code_.append(row.size);
		for (const StencilHole hole : std::span(table.holes + row.holes, row.holeCount)) {
			uint8_t* at = to + hole.offset();
			const auto field = static_cast<uint32_t>(hole.sym());
			const auto immediate = [&] {
				return int32_t {static_cast<int16_t>(regs[2])};
			};
			switch (hole.kind()) {
#if defined(__x86_64__)
			case HoleKind::Abs32: {
				const bool isImmediate = hole.sym() == HoleSym::C && cIsImmediate;
				const int32_t value = (isImmediate ? immediate() : int32_t {regs[field]} * 8) + hole.addend();
				std::memcpy(at, &value, sizeof(value));
				break;
			}
			case HoleKind::Rel32:
				if (hole.sym() == HoleSym::Data) {
					dataFixups_.emplace_back(start + hole.offset(), hole.addend());
				} else {
					branchTo(start + hole.offset(), hole.sym() == HoleSym::Target ? targetOf(word) : otherwise);
				}
				break;
			case HoleKind::X64RegLow:
				setRegister(at, pins[field], 0, 1, hole.addend());
				break;
			case HoleKind::X64RegIndex:
				setRegister(at, pins[field], 3, 2, hole.addend());
				break;
			case HoleKind::X64RegHigh:
				setRegister(at, pins[field], 3, 4, hole.addend());
				break;
#else
			case HoleKind::A64Branch26:
				branchTo(start + hole.offset(), hole.sym() == HoleSym::Target ? targetOf(word) : otherwise);
				break;
			case HoleKind::A64Slot:
				if (regs[field] > Registers::kMaxStencilSlot) {
					farAccesses_.emplace_back(start + hole.offset(), regs[field]);
					break;
				}
				setBits(at, uint32_t {regs[field]} << 10);
				break;
			case HoleKind::A64Imm16: {
				const int32_t value = immediate();
				if (value >= 0) {
					setBits(at, static_cast<uint32_t>(value) << 5);
				} else {
					uint32_t instruction;
					std::memcpy(&instruction, at, sizeof(instruction));
					instruction ^= 0x40000000; // movz -> movn
					instruction |= static_cast<uint32_t>(~value) << 5;
					std::memcpy(at, &instruction, sizeof(instruction));
				}
				break;
			}
			case HoleKind::A64Reg:
				setBits(at, uint32_t {pins[field]} << hole.addend());
				break;
#endif
			default:
				throw RuntimeException("tbc-jit: unknown hole");
			}
		}
	}

#if defined(__x86_64__)
	/// Writes the low bits of a register number to the byte at `at` and the highest one to the REX prefix.
	static void setRegister(uint8_t* at, MachineReg reg, uint32_t shift, uint8_t rexBit, int32_t distanceToRex) {
		*at |= static_cast<uint8_t>((reg & 7) << shift);
		at[-distanceToRex] |= reg >= 8 ? rexBit : 0;
	}
#elif defined(__aarch64__)
	static void setBits(uint8_t* at, uint32_t bits) {
		uint32_t instruction;
		std::memcpy(&instruction, at, sizeof(instruction));
		instruction |= bits;
		std::memcpy(at, &instruction, sizeof(instruction));
	}
#endif

	const TBCProgram& program_;
	const ResolvedStencils& stencils_;
	CodeBuffer code_;
	Emitter emit_;
	std::string whyNot_;
	uint32_t unwind_ = 0;
	uint32_t overflow_ = 0;
	std::vector<uint32_t> entries_;                    // by function
	std::vector<uint8_t> leaves_;                      // by function: whether it calls nothing
	std::vector<std::vector<uint32_t>> wordOffsets_;   // by function, for a profile
	std::vector<std::pair<uint32_t, uint32_t>> calls_; // jump field, function
	std::vector<std::pair<uint32_t, int32_t>> dataFixups_;

	// the function that is stitched
	const TBCFunction* fn_ = nullptr;
	uint32_t functionIndex_ = 0;
	std::vector<uint32_t> words_;                           // offset of the code of each word
	std::vector<std::pair<uint32_t, uint32_t>> wordFixups_; // jump field, word
#if !defined(__x86_64__)
	std::vector<std::pair<uint32_t, uint32_t>> farAccesses_; // load or store, slot beyond its reach
#endif
	std::vector<SlotInfo> slots_;
	std::array<std::vector<PinnedRange>, kPinCount> pinned_;
	std::vector<Position> positions_; // by word
	Position position_ {};            // of the current instruction
	bool inColdCode_ = false;
	bool underPressure_ = false;  // whether a slot that is used in a loop has no pin
	std::vector<LoopPins> loops_; // by position
	LoopPins* currentLoop_ = nullptr;
	struct Crossing {
		uint32_t field, target; // jump field, word
		LoopPins* from;
	};
	std::vector<Crossing> crossings_;   // branches into or out of one of `loops_`
	bool ordered_ = true;               // whether the positions are known
	std::vector<uint16_t> overwritten_; // slots with an initial value that the function changes
	uint32_t currentWord_ = 0;          // the one that is emitted; the code of those in front of it is in place
	std::vector<uint8_t> isTarget_;     // by word: whether a branch leads there
	uint32_t flagsEnd_ = ~0u;           // the end of the code after which the flags tell whether `flagsSlot_` is true
	uint16_t flagsSlot_ = 0;
	std::vector<uint32_t> loopEnd_;    // by the word a loop starts at: the word behind it, or 0
	std::vector<float> weight_;        // by word
	std::vector<float> internalCalls_; // by position: the weights of the calls there, then of all up to there
	std::vector<float> externalCalls_;
	bool hasInternalCalls_ = false;
	bool hasExternalCalls_ = false;
	bool hasHotExternalCalls_ = false;
	bool callsAnything_ = false;
	bool stackSetOnEntry_ = false;
	uint32_t outgoingSlots_ = 0; // how much of its frame a callee may have written by its callers

	// scratch space
	std::vector<std::pair<uint32_t, uint32_t>> coldEntries_; // word, the branch that leads there
	std::vector<std::pair<uint32_t, uint32_t>> backward_;    // loops: positions of the header and of the end
	struct ColdRegion {
		uint32_t begin, end;
		bool calls;
	};
	std::vector<ColdRegion> regions_;
	std::vector<uint32_t> headers_;                          // the words that loops start at
	std::vector<std::pair<uint32_t, int32_t>> depthChanges_; // word, by how much
	std::vector<uint16_t> candidates_;
	std::vector<SlotInfo> loopSlots_; // the uses in one loop, and the pins there
	std::vector<uint16_t> touched_;   // the slots that it uses
	std::vector<float> best_;
	std::vector<uint32_t> entered_;
	std::vector<size_t> stackArguments_;
	std::vector<PinnedRange> lostPins_; // of the call that is emitted
};

} // namespace

std::unique_ptr<TBCJitCode> stitchProgram(const TBCProgram& program, std::string* whyNot) {
	return Stitcher(program, kStencils).run(whyNot);
}

bool executableMemoryAvailable() {
	asmjit::JitAllocator::Span span;
	return jitAllocator().alloc(span, 1) == asmjit::kErrorOk && jitAllocator().release(span.rx()) == asmjit::kErrorOk;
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
