#pragma once

#include "nautilus/exceptions/RuntimeException.hpp"
#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

// The few machine instructions that the stitcher emits itself, around the stencils: moves between registers and slots,
// jumps, calls and returns. One Emitter per architecture with the same interface.

namespace nautilus::compiler::tbc::jit {

using MachineReg = uint8_t;

/// What `Emitter::select` tests after a comparison. Floats have the four orderless ones; `l < r` is `r > l` for them.
enum class Condition : uint8_t {
	Eq,
	Ne,
	Lt,
	Le,
	Gt,
	Ge,
	Below,
	BelowOrEqual,
	Above,
	AboveOrEqual,
	FloatEq,
	FloatNe,
	FloatGt,
	FloatGe
};

enum class Logical : uint8_t { And, Or, Xor };
enum class Shift : uint8_t { Left, Right, RightSigned };

/// The code of a program while it is stitched. It is position-independent, so it can be copied to its final place.
class CodeBuffer {
public:
	uint32_t size() const {
		return size_;
	}
	uint8_t* data() {
		return bytes_.get();
	}
	/// Where the next bytes go to. There is room for `count` of them, which are not part of the code yet.
	uint8_t* makeRoom(uint32_t count) {
		if (capacity_ - size_ < count) [[unlikely]] {
			grow(count);
		}
		return bytes_.get() + size_;
	}
	/// Appends `count` bytes and returns where to write them.
	uint8_t* append(uint32_t count) {
		uint8_t* at = makeRoom(count);
		size_ += count;
		return at;
	}
	/// Appends the lowest `count` bytes, of up to 8.
	void append(uint64_t bytes, uint32_t count) {
		std::memcpy(makeRoom(sizeof(bytes)), &bytes, sizeof(bytes));
		size_ += count;
	}
	void shrink(uint32_t count) {
		size_ -= count;
	}
	void reserve(uint32_t capacity) {
		if (capacity > capacity_) {
			grow(capacity - size_);
		}
	}

private:
	void grow(uint32_t count) {
		if (size_ > (uint32_t {1} << 30) - count) {
			throw RuntimeException("tbc-jit: the program is too large");
		}
		uint32_t capacity = capacity_ < 4096 ? 4096 : capacity_ * 2;
		if (capacity < size_ + count) {
			capacity = size_ + count;
		}
		std::unique_ptr<uint8_t[]> bytes(new uint8_t[capacity]);
		if (size_ != 0) {
			std::memcpy(bytes.get(), bytes_.get(), size_);
		}
		bytes_ = std::move(bytes);
		capacity_ = capacity;
	}

	std::unique_ptr<uint8_t[]> bytes_;
	uint32_t size_ = 0;
	uint32_t capacity_ = 0;
};

#if defined(__x86_64__)

/// The registers of the stitched code. The first `kCalleeSavedPins` pins survive calls of native functions. The pins
/// are parameters of every stencil (TBCStencilSource.cpp), except for rbx, rbp and r10, which preserve_none cannot
/// pass: no stencil touches those (build_stencils.py checks that). rbp is not a base register of a stencil either,
/// since [rbp] has an encoding of its own; the stitcher encodes the instructions that compute with addresses itself.
struct Registers {
	static constexpr MachineReg kFrame = 12;   // r12
	static constexpr MachineReg kContext = 13; // r13
	static constexpr MachineReg kStack = 4;    // rsp
	static constexpr MachineReg kScratch = 0;  // rax
	static constexpr MachineReg kResult = 0;   // rax
	static constexpr MachineReg kFloatResult = 0;
	/// Free between two instructions, besides the scratch register.
	static constexpr MachineReg kTemporaries[] = {1, 2}; // rcx, rdx
	static constexpr MachineReg kFloatTemporaries[] = {8, 9};
	static constexpr MachineReg kIntPins[] = {14, 15, 3, 5, 8, 9, 10, 11, 7, 6};
	static constexpr uint32_t kCalleeSavedPins = 4;
	static constexpr MachineReg kFloatPins[] = {0, 1, 2, 3, 4, 5, 6, 7};
	static constexpr MachineReg kIntArguments[] = {7, 6, 2, 1, 8, 9};
	static constexpr uint32_t kFloatArguments = 8;
};

/// [base + (index << scale) + offset]
struct Address {
	static constexpr MachineReg kNoIndex = 4; // rsp cannot be one
	MachineReg base;
	MachineReg index = kNoIndex;
	uint8_t scale = 0;
	int32_t offset = 0;
};

class Emitter {
public:
	explicit Emitter(CodeBuffer& code) : code_(code) {
	}

	/// Loads a value of 1 << `size` bytes; an integer is zero-extended.
	void loadValue(uint32_t size, MachineReg to, const Address& from) {
		static constexpr uint32_t kOpcodes[] = {0x0FB6, 0x0FB7, 0x8B, 0x8B};
		memory(0, size == 3, kOpcodes[size], to, from);
	}
	void storeValue(uint32_t size, MachineReg from, const Address& to) {
		// (REX.W makes sil, dil and bpl of the registers 6, 7 and 5, and does nothing else to a byte)
		memory(size == 1 ? 0x66 : 0, size == 3 || size == 0, size == 0 ? 0x88 : 0x89, from, to);
	}
	/// Stores a constant. Not for 16 bits, where the length of the constant changes with the prefix, which is slow.
	void storeConstant(uint32_t size, int32_t value, const Address& to) {
		memory(0, size == 3, size == 0 ? 0xC6 : 0xC7, 0, to);
		putImmediate(value, size == 0);
	}
	void loadFloatValue(bool wide, MachineReg to, const Address& from) {
		memory(wide ? 0xF2 : 0xF3, false, 0x0F10, to, from); // movsd, movss
	}
	void storeFloatValue(bool wide, MachineReg from, const Address& to) {
		memory(wide ? 0xF2 : 0xF3, false, 0x0F11, from, to);
	}
	void loadSignExtended(MachineReg to, const Address& from) {
		memory(0, true, 0x63, to, from); // movsxd
	}
	void addressOf(MachineReg to, const Address& address, bool wide = true) {
		memory(0, wide, 0x8D, to, address);
	}
	/// Extends the 32 bits of `from` to 64.
	void widen(bool isSigned, MachineReg to, MachineReg from) {
		isSigned ? registers(0, true, 0x63, to, from) : registers(0, false, 0x8B, to, from);
	}
	void addFloat(bool wide, MachineReg to, const Address& from) {
		memory(wide ? 0xF2 : 0xF3, false, 0x0F58, to, from);
	}
	/// `to = to op from`
	enum class Operation : uint32_t {
		Add = 0x03,
		Subtract = 0x2B,
		And = 0x23,
		Or = 0x0B,
		Xor = 0x33,
		Multiply = 0x0FAF
	};
	void operate(Operation op, bool wide, MachineReg to, MachineReg from) {
		registers(0, wide, static_cast<uint32_t>(op), to, from);
	}
	void operate(Operation op, bool wide, MachineReg to, const Address& from) {
		memory(0, wide, static_cast<uint32_t>(op), to, from);
	}
	void negate(bool wide, MachineReg to) {
		registers(0, wide, 0xF7, 3, to);
	}
	void compareNarrow(uint32_t bits, MachineReg l, MachineReg r) {
		bits == 8 ? registers(0, true, 0x38, r, l) : registers(0x66, false, 0x39, r, l);
	}
	void compareNarrow8(MachineReg l, int32_t value) {
		registers(0, true, 0x80, 7, l);
		put8(static_cast<uint8_t>(value));
	}
	static constexpr bool kLogicalSetsFlags = true; ///< `logical` leaves whether its result is 0 in the flags
	static constexpr bool kZeroesFirst = true;
	/// `to` = the condition holds. `isZero` says that `to` was 0 before the comparison, which cannot be made now.
	void setCondition(Condition condition, MachineReg to, bool isZero) {
		registers(0, true, 0x0F90u | kConditionCodes[static_cast<uint8_t>(condition)], 0, to);
		if (!isZero) {
			registers(0, false, 0x0FB6, to, to, true);
		}
	}
	/// `to = l op r` for bools, whose registers hold 0 or 1.
	void logical(Logical op, MachineReg to, MachineReg l, MachineReg r) {
		if (to == r) {
			std::swap(l, r);
		}
		move(to, l);
		registers(0, false, op == Logical::And ? 0x23 : 0x0B, to, r);
	}

	/// `base` is the frame, the context or the stack pointer.
	void load(MachineReg to, MachineReg base, int64_t offset) {
		memory(0, true, 0x8B, to, base, offset);
	}
	void store(MachineReg from, MachineReg base, int64_t offset) {
		memory(0, true, 0x89, from, base, offset);
	}
	void loadFloat(MachineReg to, MachineReg base, int64_t offset) {
		memory(0xF3, false, 0x0F7E, to, base, offset); // movq
	}
	void storeFloat(MachineReg from, MachineReg base, int64_t offset) {
		memory(0x66, false, 0x0FD6, from, base, offset); // movq
	}
	/// Clobbers the scratch register.
	void storeImmediate(uint64_t value, MachineReg base, int64_t offset) {
		const auto low = static_cast<int32_t>(value);
		if (static_cast<uint64_t>(static_cast<int64_t>(low)) == value) {
			memory(0, true, 0xC7, 0, base, offset);
			put32(low);
		} else {
			moveImmediate(Registers::kScratch, value);
			store(Registers::kScratch, base, offset);
		}
	}
	void loadAddress(MachineReg to, MachineReg base, int64_t offset) {
		memory(0, true, 0x8D, to, base, offset);
	}
	void move(MachineReg to, MachineReg from) {
		if (to != from) {
			registers(0, true, 0x89, from, to);
		}
	}
	void moveFloat(MachineReg to, MachineReg from) {
		if (to != from) {
			registers(0, false, 0x0F28, to, from); // movaps
		}
	}
	void moveIntToFloat(MachineReg to, MachineReg from) {
		registers(0x66, true, 0x0F6E, to, from);
	}
	void moveFloatToInt(MachineReg to, MachineReg from) {
		registers(0x66, true, 0x0F7E, from, to);
	}
	void moveImmediate(MachineReg to, uint64_t value) {
		if (value == 0) {
			registers(0, false, 0x31, to, to);
		} else if (value <= std::numeric_limits<uint32_t>::max()) {
			if (to >= 8) {
				put8(0x41);
			}
			put8(static_cast<uint8_t>(0xB8 | (to & 7)));
			put32(static_cast<int32_t>(static_cast<uint32_t>(value)));
		} else if (static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(value))) == value) {
			registers(0, true, 0xC7, 0, to);
			put32(static_cast<int32_t>(value));
		} else {
			put8(to >= 8 ? 0x49 : 0x48);
			put8(static_cast<uint8_t>(0xB8 | (to & 7)));
			std::memcpy(code_.append(8), &value, 8);
		}
	}
	void addImmediate(MachineReg to, int64_t value) {
		if (value >= -128 && value < 128) {
			registers(0, true, 0x83, 0, to);
			put8(static_cast<uint8_t>(value));
		} else {
			registers(0, true, 0x81, 0, to);
			put32(checked(value));
		}
	}

	void add(bool wide, MachineReg to, MachineReg from, int32_t value) {
		const bool isShort = value >= -128 && value < 128;
		if (to == from) {
			registers(0, wide, isShort ? 0x83 : 0x81, 0, to);
		} else {
			based(0, wide, 0x8D, to, from, isShort); // lea to, [from + value]
		}
		putImmediate(value, isShort);
	}
	void multiply(bool wide, MachineReg to, MachineReg from, int32_t value) {
		if (value > 0 && std::has_single_bit(static_cast<uint32_t>(value))) {
			return shiftImmediate(Shift::Left, wide, to, from,
			                      static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(value))));
		}
		if (value == 3 || value == 5 || value == 9) {
			const Address sum {
			    .base = from, .index = from, .scale = static_cast<uint8_t>(std::countr_zero(uint32_t(value) - 1))};
			return addressOf(to, sum, wide); // [from + from * (value - 1)]
		}
		const bool isShort = value >= -128 && value < 128;
		registers(0, wide, isShort ? 0x6B : 0x69, to, from);
		putImmediate(value, isShort);
	}
	/// Before a conversion into a floating-point register, which keeps the upper half of the old value and so would
	/// wait for it.
	void breakDependency(MachineReg to) {
		registers(0, false, 0x0F57, to, to); // xorps
	}
	void shiftImmediate(Shift shift, bool wide, MachineReg to, MachineReg from, uint32_t amount) {
		if (to != from) {
			registers(0, wide, 0x89, from, to);
		} else if (amount == 0 && !wide) {
			zeroExtend(to, 32);
		}
		if (amount != 0) {
			registers(0, wide, 0xC1, shift == Shift::Left ? 4 : shift == Shift::Right ? 5 : 7, to);
			put8(static_cast<uint8_t>(amount));
		}
	}

	void compare(bool wide, MachineReg l, MachineReg r) {
		registers(0, wide, 0x39, r, l);
	}
	/// The constants that an instruction can hold where it otherwise reads a register: all of 32 bits.
	static bool fitsArithmetic(int64_t) {
		return true;
	}
	static bool fitsLogical(int64_t) {
		return true;
	}
	static bool fitsMultiply(int64_t) {
		return true;
	}
	static bool fitsCompare(int64_t) {
		return true;
	}
	static bool fitsScaled(int64_t) {
		return true;
	}
	/// `to = (from << shift) + value` of 64 bits, for a shift of up to 3.
	void addScaled(MachineReg to, MachineReg from, uint32_t shift, int32_t value) {
		if (shift == 0) {
			return add(true, to, from, value);
		}
		const bool doubles = shift == 1; // [from + from + value]: a scaled index takes a cycle longer
		const bool isShort = doubles && value >= -128 && value < 128;
		put(0x48 | (to >= 8 ? 4 : 0) | (from >= 8 ? (doubles ? 3 : 2) : 0), 0x8D,
		    (isShort   ? 0x44
		     : doubles ? 0x84
		               : 0x04) |
		        (to & 7) << 3,
		    (doubles ? 0 : shift << 6) | (from & 7) << 3 | (doubles ? from & 7 : 5));
		putImmediate(value, isShort);
	}
	void compareImmediate(bool wide, MachineReg l, int32_t value) {
		arithmeticImmediate(7, wide, l, value);
	}
	void logicalImmediate(Logical op, bool wide, MachineReg to, MachineReg from, int32_t value) {
		move(to, from);
		arithmeticImmediate(op == Logical::And ? 4 : op == Logical::Or ? 1 : 6, wide, to, value);
	}
	uint32_t jumpIf(Condition condition) {
		return conditionalJump(0x80 | kConditionCodes[static_cast<uint8_t>(condition)]);
	}
	void compareFloat(bool wide, MachineReg l, MachineReg r) {
		registers(wide ? 0x66 : 0, false, 0x0F2E, l, r); // ucomiss, ucomisd
	}
	static constexpr bool kHasMinMax = true;
	static constexpr bool kSelectsFloats = false; // SSE2 has no conditional move
	void selectFloat(Condition, MachineReg, MachineReg, MachineReg) {
	}
	/// `to` = `to > other ? to : other`, or with `<` for the minimum.
	void minMax(bool wide, bool isMax, MachineReg to, MachineReg other) {
		registers(wide ? 0xF2 : 0xF3, false, isMax ? 0x0F5F : 0x0F5D, to, other); // maxss, maxsd, minss, minsd
	}
	/// After a comparison: `to` = `ifTrue` if the condition holds, else `ifFalse`. May clobber the scratch register,
	/// which must be none of them.
	void select(Condition condition, MachineReg to, MachineReg ifTrue, MachineReg ifFalse) {
		if (ifTrue == ifFalse) {
			return move(to, ifTrue);
		}
		if (condition == Condition::FloatEq) {
			std::swap(ifTrue, ifFalse);
			condition = Condition::FloatNe;
		}
		if (condition == Condition::FloatNe) {
			// not equal, or unordered (the parity flag)
			const MachineReg result = to == ifTrue ? Registers::kScratch : to;
			move(result, ifFalse);
			registers(0, true, 0x0F45, result, ifTrue);
			registers(0, true, 0x0F4A, result, ifTrue);
			return move(to, result);
		}
		uint8_t code = kConditionCodes[static_cast<uint8_t>(condition)];
		if (to == ifTrue) {
			std::swap(ifTrue, ifFalse);
			code ^= 1;
		}
		move(to, ifFalse);
		registers(0, true, 0x0F40u | code, to, ifTrue);
	}

	/// Extends an argument of 8 or 16 bits to 32.
	void signExtend(MachineReg to, uint32_t bits) {
		registers(0, true, bits == 8 ? 0x0FBE : 0x0FBF, to, to);
	}
	/// Clears everything but the low 8, 16 or 32 bits.
	void zeroExtend(MachineReg to, uint32_t bits) {
		if (bits == 32) {
			registers(0, false, 0x89, to, to);
		} else {
			registers(0, true, bits == 8 ? 0x0FB6 : 0x0FB7, to, to);
		}
	}
	/// `to` = the low 8 bits of `to` are not 0.
	void normalizeBool(MachineReg to) {
		registers(0, true, 0x84, to, to);  // test r8, r8
		registers(0, true, 0x0F95, 0, to); // setne r8
		zeroExtend(to, 8);
	}

	/// Each jump returns the offset of its field for `patchJump`.
	uint32_t jump() {
		return jumpField(0xE9, 1);
	}
	uint32_t call() {
		return jumpField(0xE8, 1);
	}
	/// Compares and jumps if the scratch register is above [base + offset] (unsigned).
	uint32_t jumpIfScratchAbove(MachineReg base, int64_t offset) {
		memory(0, true, 0x3B, Registers::kScratch, base, offset);
		return conditionalJump(0x87);
	}
	uint32_t jumpIfScratchZero() {
		registers(0, true, 0x85, Registers::kScratch, Registers::kScratch);
		return conditionalJump(0x84);
	}
	uint32_t jumpIfScratchNotZero() {
		registers(0, true, 0x85, Registers::kScratch, Registers::kScratch);
		return conditionalJump(0x85);
	}
	void patchJump(uint32_t field, uint32_t target) {
		const auto relative = static_cast<int32_t>(target) - static_cast<int32_t>(field) - 4;
		std::memcpy(code_.data() + field, &relative, 4);
	}
	/// Makes the jump that the code ends with a short one to `target`, if it is near enough.
	bool jumpBackShort(uint32_t field, uint32_t target) {
		const uint32_t size = code_.size();
		if (field + 4 != size || size - target > 128) {
			return false;
		}
		// 0F 8x and four bytes become 7x and one, E9 and four bytes become EB and one. The byte in front of the E9 can
		// be anything, 0F too.
		const bool conditional = code_.data()[field - 1] != 0xE9;
		uint8_t* at = code_.data() + field - (conditional ? 2 : 1);
		at[0] = conditional ? static_cast<uint8_t>(at[1] - 0x10) : uint8_t {0xEB};
		code_.shrink(conditional ? 4 : 3);
		at[1] = static_cast<uint8_t>(target - code_.size());
		return true;
	}

	/// Clobbers the scratch register.
	void callNative(const void* target) {
		moveImmediate(Registers::kScratch, reinterpret_cast<uint64_t>(target));
		callRegister(Registers::kScratch);
	}
	void callRegister(MachineReg target) {
		registers(0, false, 0xFF, 2, target);
	}
	/// The stack pointer is off by 8 at the entry of a function, and has to be a multiple of 16 where it calls.
	void enterCaller() {
		addImmediate(Registers::kStack, -8);
	}
	void leaveCaller() {
		addImmediate(Registers::kStack, 8);
	}
	void ret() {
		put8(0xC3);
	}
	/// Saves what `restoreNative` needs to return from the function that the current one was called from: the stack
	/// pointer, and rbp, the only other register that a caller expects to be preserved (preserve_none).
	void saveNative(int64_t contextStack, int64_t) {
		put8(0x55); // push rbp
		store(Registers::kStack, Registers::kContext, contextStack);
	}
	void restoreNative(int64_t contextStack, int64_t) {
		load(Registers::kStack, Registers::kContext, contextStack);
		put8(0x5D); // pop rbp
	}
	/// Runs the stitched function at `target` between the two, and returns its result.
	void enterFunction(MachineReg target) {
		callRegister(target);
		put8(0x5D); // pop rbp
		ret();
	}

	/// Many x86-64 processors fetch decoded instructions by blocks of 32 bytes, and some do not keep the decoded form
	/// of a block that ends in the middle of a jump (or of the comparison that is fused with it). So a loop starts a
	/// block, and the jump that closes it does not cross into the next one.
	void alignLoop() {
		pad(-code_.size() & 31);
	}
	/// `size` is that of a comparison and a jump of 32 bits, `start` where it goes to.
	void alignLoopEnd(uint32_t size, uint32_t start) {
		size -= code_.size() - start < 100 ? 4 : 0; // jumpBackShort
		if ((code_.size() & 31) + size > 31) {
			pad(-code_.size() & 31);
		}
	}

private:
	/// Appends instructions that do nothing.
	void pad(uint32_t padding) {
		static constexpr uint8_t kNops[9][9] = {{0x90},
		                                        {0x66, 0x90},
		                                        {0x0F, 0x1F, 0x00},
		                                        {0x0F, 0x1F, 0x40, 0x00},
		                                        {0x0F, 0x1F, 0x44, 0x00, 0x00},
		                                        {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00},
		                                        {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00},
		                                        {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
		                                        {0x66, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00}};
		while (padding != 0) {
			const uint32_t length = padding < 9 ? padding : 9;
			std::memcpy(code_.append(length), kNops[length - 1], length);
			padding -= length;
		}
	}
	void put8(uint8_t byte) {
		*code_.append(1) = byte;
	}
	void put(uint32_t first, uint32_t second, uint32_t third, uint32_t fourth) {
		code_.append(first | second << 8 | third << 16 | fourth << 24, 4);
	}
	void put32(int32_t value) {
		std::memcpy(code_.append(4), &value, 4);
	}
	void putImmediate(int32_t value, bool isShort) {
		code_.append(static_cast<uint32_t>(value), isShort ? 1 : 4);
	}
	static int32_t checked(int64_t value) {
		if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max()) {
			throw RuntimeException("tbc-jit: frame offset out of range");
		}
		return static_cast<int32_t>(value);
	}
	/// Prefix, REX, opcode (0x0Fxx: two bytes) and a byte ModRM of the given mode, then a byte SIB if the base needs
	/// it.
	void instruction(uint8_t prefix, bool wide, uint32_t code, MachineReg reg, MachineReg rm, uint32_t mode, bool sib,
	                 bool isByte = false) {
		const uint32_t operands = mode | (reg & 7u) << 3 | (rm & 7u) | (sib ? 0x2400 : 0); // SIB: only a base
		uint64_t bytes = code > 0xFF ? 0x0F | uint64_t {code & 0xFF} << 8 | uint64_t {operands} << 16
		                             : code | uint64_t {operands} << 8;
		uint32_t count = (code > 0xFF ? 3 : 2) + (sib ? 1 : 0);
		const uint32_t rex = (wide ? 8 : 0) | (reg >= 8 ? 4 : 0) | (rm >= 8 ? 1 : 0);
		if (rex != 0 || isByte) { // without a REX prefix, the byte registers 4 to 7 are others
			bytes = bytes << 8 | 0x40 | rex;
			++count;
		}
		if (prefix != 0) {
			bytes = bytes << 8 | prefix;
			++count;
		}
		code_.append(bytes, count);
	}
	void registers(uint8_t prefix, bool wide, uint32_t code, MachineReg reg, MachineReg rm, bool isByte = false) {
		instruction(prefix, wide, code, reg, rm, 0xC0, false, isByte);
	}
	void memory(uint8_t prefix, bool wide, uint32_t code, MachineReg reg, const Address& address) {
		// without a displacement, the base registers rbp and r13 would mean something else
		const bool isShort = address.offset >= -128 && address.offset < 128;
		const uint32_t mode = address.offset == 0 && (address.base & 7) != 5 ? 0 : isShort ? 1 : 2;
		const bool sib = address.index != Address::kNoIndex || (address.base & 7) == 4;
		uint64_t bytes = 0;
		uint32_t count = 0;
		const auto add = [&](uint32_t byte) {
			bytes |= uint64_t {byte} << (8 * count++);
		};
		if (prefix != 0) {
			add(prefix);
		}
		const uint32_t rex =
		    (wide ? 8 : 0) | (reg >= 8 ? 4 : 0) | (address.index >= 8 ? 2 : 0) | (address.base >= 8 ? 1 : 0);
		if (rex != 0) {
			add(0x40 | rex);
		}
		if (code > 0xFF) {
			add(0x0F);
		}
		add(code & 0xFF);
		add(mode << 6 | (reg & 7u) << 3 | (sib ? 4u : address.base & 7u));
		if (sib) {
			add(uint32_t {address.scale} << 6 | (address.index & 7u) << 3 | (address.base & 7u));
		}
		code_.append(bytes, count);
		if (mode != 0) {
			putImmediate(address.offset, mode == 1);
		}
	}
	/// The part of an instruction in front of the displacement from `base`.
	void based(uint8_t prefix, bool wide, uint32_t code, MachineReg reg, MachineReg base, bool isShort) {
		instruction(prefix, wide, code, reg, base, isShort ? 0x40 : 0x80, (base & 7) == 4);
	}
	void memory(uint8_t prefix, bool wide, uint32_t code, MachineReg reg, MachineReg base, int64_t offset) {
		const auto displacement = checked(offset);
		const bool isShort = displacement >= -128 && displacement < 128;
		based(prefix, wide, code, reg, base, isShort);
		putImmediate(displacement, isShort);
	}
	/// In the order of `Condition`; the lowest bit negates one.
	static constexpr uint8_t kConditionCodes[] = {0x4, 0x5, 0xC, 0xE, 0xF, 0xD, 0x2, 0x6, 0x7, 0x3, 0, 0, 0x7, 0x3};

	void arithmeticImmediate(MachineReg operation, bool wide, MachineReg to, int32_t value) {
		const bool isShort = value >= -128 && value < 128;
		registers(0, wide, isShort ? 0x83 : 0x81, operation, to);
		putImmediate(value, isShort);
	}
	uint32_t conditionalJump(uint8_t condition) {
		return jumpField(0x0F | uint64_t {condition} << 8, 2);
	}
	/// An opcode of `count` bytes and 32 bits to patch.
	uint32_t jumpField(uint64_t opcode, uint32_t count) {
		code_.append(opcode, count + 4);
		return code_.size() - 4;
	}

	CodeBuffer& code_;
};

#elif defined(__aarch64__)

struct Registers {
	static constexpr MachineReg kFrame = 20;
	static constexpr MachineReg kContext = 21;
	static constexpr MachineReg kStack = 31;
	static constexpr MachineReg kScratch = 8;
	static constexpr MachineReg kResult = 0;
	static constexpr MachineReg kFloatResult = 0;
	static constexpr MachineReg kTemporaries[] = {1, 2};
	static constexpr MachineReg kFloatTemporaries[] = {16, 17};
	static constexpr MachineReg kIntPins[] = {22, 23, 24, 25, 26, 27, 28, 3, 4, 5, 6, 7};
	static constexpr uint32_t kCalleeSavedPins = 7;
	static constexpr MachineReg kFloatPins[] = {0, 1, 2, 3, 4, 5, 6, 7};
	static constexpr MachineReg kIntArguments[] = {0, 1, 2, 3, 4, 5, 6, 7};
	static constexpr uint32_t kFloatArguments = 8;
	static constexpr uint32_t kMaxStencilSlot = 0xFFF; // imm12 of ldr and str, see `accessFarSlot`
};

class Emitter {
public:
	explicit Emitter(CodeBuffer& code) : code_(code) {
	}

	void load(MachineReg to, MachineReg base, int64_t offset) {
		memory(0xF9400000, to, base, offset);
	}
	void store(MachineReg from, MachineReg base, int64_t offset) {
		memory(0xF9000000, from, base, offset);
	}
	void loadFloat(MachineReg to, MachineReg base, int64_t offset) {
		memory(0xFD400000, to, base, offset);
	}
	void storeFloat(MachineReg from, MachineReg base, int64_t offset) {
		memory(0xFD000000, from, base, offset);
	}
	void storeImmediate(uint64_t value, MachineReg base, int64_t offset) {
		if (value == 0) {
			store(31, base, offset); // xzr
			return;
		}
		moveImmediate(Registers::kScratch, value);
		store(Registers::kScratch, base, offset);
	}
	/// Replaces the load or store of a stencil at `at`, whose slot the instruction cannot reach, by a branch to code
	/// that does it: the stencil keeps its size, and so its branches stay valid. No stencil uses the address scratch
	/// register (the compiler does not run out of others).
	void accessFarSlot(uint32_t at, uint32_t slot) {
		uint32_t instruction;
		std::memcpy(&instruction, code_.data() + at, 4);
		const uint32_t branch = 0x14000000;
		std::memcpy(code_.data() + at, &branch, 4);
		patchJump(at, code_.size());
		loadAddress(kAddressScratch, Registers::kFrame, int64_t {slot} * 8);
		put((instruction & ~reg(31, 5)) | reg(kAddressScratch, 5));
		patchJump(jump(), at + 4);
	}
	void loadAddress(MachineReg to, MachineReg base, int64_t offset) {
		if (offset >= 0 && offset < (int64_t {1} << 24)) {
			const auto value = static_cast<uint32_t>(offset);
			if (value >> 12 != 0) {
				put(0x91400000 | (value >> 12) << 10 | reg(base, 5) | to); // add to, base, #hi, lsl #12
				base = to;
			}
			put(0x91000000 | (value & 0xFFF) << 10 | reg(base, 5) | to);
			return;
		}
		moveImmediate(kAddressScratch, static_cast<uint64_t>(offset));
		put(0x8B206000 | reg(kAddressScratch, 16) | reg(base, 5) | to); // add to, base, scratch, uxtx
	}
	void move(MachineReg to, MachineReg from) {
		if (to != from) {
			put(0xAA0003E0 | reg(from, 16) | to);
		}
	}
	void moveFloat(MachineReg to, MachineReg from) {
		if (to != from) {
			put(0x1E604000 | reg(from, 5) | to);
		}
	}
	void moveIntToFloat(MachineReg to, MachineReg from) {
		put(0x9E670000 | reg(from, 5) | to);
	}
	void moveFloatToInt(MachineReg to, MachineReg from) {
		put(0x9E660000 | reg(from, 5) | to);
	}
	void moveImmediate(MachineReg to, uint64_t value) {
		if (~value <= 0xFFFF) {
			put(0x92800000 | static_cast<uint32_t>(~value) << 5 | to); // movn
			return;
		}
		put(0xD2800000 | static_cast<uint32_t>(value & 0xFFFF) << 5 | to); // movz
		for (uint32_t part = 1; part < 4; ++part) {
			if (const auto bits = static_cast<uint32_t>((value >> (16 * part)) & 0xFFFF); bits != 0) {
				put(0xF2800000 | part << 21 | bits << 5 | to); // movk
			}
		}
	}
	void addImmediate(MachineReg to, int64_t value) {
		if (value >= 0) {
			loadAddress(to, to, value);
		} else if (value > -(int64_t {1} << 24)) {
			const auto amount = static_cast<uint32_t>(-value);
			if (amount >> 12 != 0) {
				put(0xD1400000 | (amount >> 12) << 10 | reg(to, 5) | to); // sub, lsl #12
			}
			if ((amount & 0xFFF) != 0) {
				put(0xD1000000 | (amount & 0xFFF) << 10 | reg(to, 5) | to);
			}
		} else {
			loadAddress(to, to, value);
		}
	}

	void add(bool wide, MachineReg to, MachineReg from, int32_t value) {
		const uint32_t width = wide ? 0x80000000 : 0;
		const auto magnitude = static_cast<uint32_t>(value < 0 ? -value : value);
		if (magnitude <= 0xFFF) {
			put((value < 0 ? 0x51000000 : 0x11000000) | width | magnitude << 10 | reg(from, 5) | to);
			return;
		}
		moveImmediate(kAddressScratch, magnitude);
		put((value < 0 ? 0x4B000000 : 0x0B000000) | width | reg(kAddressScratch, 16) | reg(from, 5) | to);
	}
	void multiply(bool wide, MachineReg to, MachineReg from, int32_t value) {
		const uint32_t width = wide ? 0x80000000 : 0;
		if (value > 0 && std::has_single_bit(static_cast<uint32_t>(value))) {
			return shiftImmediate(Shift::Left, wide, to, from,
			                      static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(value))));
		}
		if (value > 2 && std::has_single_bit(static_cast<uint32_t>(value - 1))) {
			const auto shift = static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(value - 1)));
			put(0x0B000000 | width | reg(from, 16) | shift << 10 | reg(from, 5) | to); // add to, from, from, lsl
			return;
		}
		moveImmediate(kAddressScratch, static_cast<uint64_t>(int64_t {value}));
		put(0x1B007C00 | width | reg(kAddressScratch, 16) | reg(from, 5) | to); // madd, xzr
	}
	void breakDependency(MachineReg) {
	}
	void shiftImmediate(Shift shift, bool wide, MachineReg to, MachineReg from, uint32_t amount) {
		const uint32_t bits = wide ? 64 : 32;
		uint32_t instruction = shift == Shift::RightSigned ? 0x13000000 : 0x53000000; // sbfm, ubfm
		uint32_t rotate = amount, last = bits - 1;
		if (shift == Shift::Left) {
			rotate = (bits - amount) % bits;
			last = bits - 1 - amount;
		}
		if (wide) {
			instruction |= 0x80400000;
		}
		put(instruction | rotate << 16 | last << 10 | reg(from, 5) | to);
	}

	void compare(bool wide, MachineReg l, MachineReg r) {
		put((wide ? 0xEB00001F : 0x6B00001F) | reg(r, 16) | reg(l, 5));
	}
	// (a constant that takes an instruction to load is better kept in a register)
	static bool fitsArithmetic(int64_t value) {
		return value >= -0xFFF && value <= 0xFFF;
	}
	static bool fitsLogical(int64_t) {
		return false;
	}
	static bool fitsMultiply(int64_t) {
		return false;
	}
	static bool fitsCompare(int64_t value) {
		return value >= 0 && value <= 0xFFF;
	}
	static bool fitsScaled(int64_t) {
		return false;
	}
	void addScaled(MachineReg, MachineReg, uint32_t, int32_t) {
	}
	void compareImmediate(bool wide, MachineReg l, int32_t value) {
		put((wide ? 0xF100001F : 0x7100001F) | static_cast<uint32_t>(value) << 10 | reg(l, 5)); // subs xzr
	}
	void logicalImmediate(Logical, bool, MachineReg, MachineReg, int32_t) {
	}
	uint32_t jumpIf(Condition condition) {
		put(0x54000000 | 2 << 5 | (codeOf(condition) ^ 1)); // the opposite condition branches over the jump
		return jump();
	}
	void compareFloat(bool wide, MachineReg l, MachineReg r) {
		put((wide ? 0x1E602000 : 0x1E202000) | reg(r, 16) | reg(l, 5));
	}
	static constexpr bool kHasMinMax = false; // fmax and fmin return a NaN if either operand is one
	void minMax(bool, bool, MachineReg, MachineReg) {
	}
	static constexpr bool kSelectsFloats = true;
	void select(Condition condition, MachineReg to, MachineReg ifTrue, MachineReg ifFalse) {
		put(0x9A800000 | reg(ifFalse, 16) | codeOf(condition) << 12 | reg(ifTrue, 5) | to); // csel
	}
	static constexpr bool kLogicalSetsFlags = false; ///< `logical` leaves whether its result is 0 in the flags
	static constexpr bool kZeroesFirst = false;
	void compareNarrow(uint32_t, MachineReg, MachineReg) {
	}
	void compareNarrow8(MachineReg, int32_t) {
	}
	void setCondition(Condition condition, MachineReg to, bool) {
		put(0x9A9F07E0 | (codeOf(condition) ^ 1) << 12 | to); // cset
	}
	void logical(Logical op, MachineReg to, MachineReg l, MachineReg r) {
		put((op == Logical::And ? 0x0A000000 : 0x2A000000) | reg(r, 16) | reg(l, 5) | to);
	}
	void selectFloat(Condition condition, MachineReg to, MachineReg ifTrue, MachineReg ifFalse) {
		put(0x1E600C00 | reg(ifFalse, 16) | codeOf(condition) << 12 | reg(ifTrue, 5) | to); // fcsel
	}
	static uint32_t codeOf(Condition condition) {
		// eq ne lt le gt ge lo ls hi hs, and eq ne gt ge of floats
		static constexpr uint8_t kCodes[] = {0x0, 0x1, 0xB, 0xD, 0xC, 0xA, 0x3, 0x9, 0x8, 0x2, 0x0, 0x1, 0xC, 0xA};
		return kCodes[static_cast<uint8_t>(condition)];
	}

	void signExtend(MachineReg to, uint32_t bits) {
		put(0x13000000 | (bits - 1) << 10 | reg(to, 5) | to); // sxtb/sxth w
	}
	void zeroExtend(MachineReg to, uint32_t bits) {
		put(0xD3400000 | (bits - 1) << 10 | reg(to, 5) | to); // ubfx x, #0, #bits
	}
	void normalizeBool(MachineReg to) {
		put(0x72001C1F | reg(to, 5)); // tst w, #0xff
		put(0x9A9F07E0 | to);         // cset x, ne
	}

	uint32_t jump() {
		return put(0x14000000);
	}
	uint32_t call() {
		return put(0x94000000);
	}
	uint32_t jumpIfScratchAbove(MachineReg base, int64_t offset) {
		load(kAddressScratch, base, offset);
		put(0xEB00001F | reg(kAddressScratch, 16) | reg(Registers::kScratch, 5)); // cmp scratch, limit
		put(0x54000009 | 2 << 5);                                                 // b.ls over the branch
		return jump();
	}
	uint32_t jumpIfScratchZero() {
		put(0xB5000000 | 2 << 5 | Registers::kScratch); // cbnz over the branch
		return jump();
	}
	uint32_t jumpIfScratchNotZero() {
		put(0xB4000000 | 2 << 5 | Registers::kScratch); // cbz over the branch
		return jump();
	}
	void patchJump(uint32_t field, uint32_t target) {
		const auto delta = (static_cast<int32_t>(target) - static_cast<int32_t>(field)) / 4;
		if (delta < -(1 << 25) || delta >= (1 << 25)) {
			throw RuntimeException("tbc-jit: the program is too large");
		}
		uint32_t instruction;
		std::memcpy(&instruction, code_.data() + field, 4);
		instruction |= static_cast<uint32_t>(delta) & 0x03FFFFFF;
		std::memcpy(code_.data() + field, &instruction, 4);
	}

	void callNative(const void* target) {
		moveImmediate(kAddressScratch, reinterpret_cast<uint64_t>(target));
		callRegister(kAddressScratch);
	}
	void callRegister(MachineReg target) {
		put(0xD63F0000 | reg(target, 5));
	}
	void jumpRegister(MachineReg target) {
		put(0xD61F0000 | reg(target, 5));
	}
	void enterCaller() {
		put(0xF81F0FFE); // str x30, [sp, #-16]!
	}
	void leaveCaller() {
		put(0xF84107FE); // ldr x30, [sp], #16
	}
	void ret() {
		put(0xD65F03C0);
	}
	void saveNative(int64_t contextStack, int64_t contextReturn) {
		put(0x91000000 | reg(31, 5) | Registers::kScratch); // mov scratch, sp
		store(Registers::kScratch, Registers::kContext, contextStack);
		store(30, Registers::kContext, contextReturn);
	}
	void restoreNative(int64_t contextStack, int64_t contextReturn) {
		load(Registers::kScratch, Registers::kContext, contextStack);
		put(0x91000000 | reg(Registers::kScratch, 5) | 31); // mov sp, scratch
		load(30, Registers::kContext, contextReturn);
	}
	void enterFunction(MachineReg target) {
		jumpRegister(target); // which returns to the caller
	}
	void alignLoop() {
	}
	void alignLoopEnd(uint32_t, uint32_t) {
	}
	bool jumpBackShort(uint32_t, uint32_t) {
		return false; // all jumps have the same size
	}

private:
	static constexpr MachineReg kAddressScratch = 16;

	static uint32_t reg(MachineReg number, uint32_t position) {
		return static_cast<uint32_t>(number) << position;
	}
	uint32_t put(uint32_t instruction) {
		const auto at = code_.size();
		std::memcpy(code_.append(4), &instruction, 4);
		return at;
	}
	void memory(uint32_t instruction, MachineReg value, MachineReg base, int64_t offset) {
		if (offset >= 0 && offset <= 0xFFF * 8 && offset % 8 == 0) {
			put(instruction | static_cast<uint32_t>(offset / 8) << 10 | reg(base, 5) | value);
			return;
		}
		loadAddress(kAddressScratch, base, offset);
		put(instruction | reg(kAddressScratch, 5) | value);
	}

	CodeBuffer& code_;
};

#endif

} // namespace nautilus::compiler::tbc::jit
