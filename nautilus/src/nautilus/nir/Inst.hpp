#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <type_traits>

namespace nautilus::nir {

/// `NONE` is 0xFFFFFFFF wherever a u32 field allows "no entry" (13-nir-spec.md, conventions).
constexpr uint32_t NONE = 0xFFFFFFFFu;

/// A 32-bit value reference (§3.2): a value id, a constant (bit 31 set), or NONE.
using Ref = uint32_t;

constexpr uint32_t CONST_BIT = 0x80000000u;
constexpr uint32_t MAX_VALUE_ID = 0x7FFFFFFEu - 0; // ids 0 .. 0x7FFFFFFE
constexpr uint32_t MAX_CONSTANTS = 0x7FFFFFFEu;

constexpr Ref makeConstRef(uint32_t constIndex) {
	return CONST_BIT | constIndex;
}
constexpr bool isNone(Ref r) {
	return r == NONE;
}
constexpr bool isConstRef(Ref r) {
	return r != NONE && r != 0xFFFFFFFEu && (r & CONST_BIT) != 0;
}
constexpr bool isValueRef(Ref r) {
	return r < 0x7FFFFFFFu;
}
/// The two reserved patterns (0x7FFFFFFF, 0xFFFFFFFE) must not occur.
constexpr bool isReservedRef(Ref r) {
	return r == 0x7FFFFFFFu || r == 0xFFFFFFFEu;
}
constexpr uint32_t constIndexOf(Ref r) {
	return r & ~CONST_BIT;
}

/// Unwind entries (§3.4).
constexpr uint32_t NO_UNWIND = 0xFFFFFFFFu;
constexpr uint32_t NO_CLEANUP = 0xFFFFFFFEu;

/// Opcodes below 256 are core, from 256 up extension operations (§3.1).
enum class Op : uint16_t {
#define NIR_OP(name, code, text, a, b, c, flags) name = code,
#include "nautilus/nir/Opcodes.def"
#undef NIR_OP
};
constexpr uint16_t FIRST_EXTENSION_OP = 256;

/// What the field a, b or c of an instruction holds (13-nir-spec.md §5).
enum class OperandKind : uint8_t {
	Unused,     ///< must be 0
	Value,      ///< value reference
	ValueOpt,   ///< value reference, or NONE
	Block,      ///< block id
	Callee,     ///< callee index
	Signature,  ///< signature index
	Alloca,     ///< function-local alloca slot
	Binding,    ///< binding index
	Data,       ///< data object index
	PointerOpt, ///< pointers index, or NONE
	Imm,        ///< immediate
	Extra,      ///< offset in the extra array
	Unwind,     ///< unwind entry (c of div, rem)
};

enum OpFlags : uint8_t {
	OpNone = 0,
	OpTerminator = 1 << 0,
	OpPreSSAOnly = 1 << 1,
	OpMayThrow = 1 << 2,
	OpEffect = 1 << 3, ///< ordered with other effects (§5.0)
	OpPure = 1 << 4,   ///< no effects, may be merged
};

/// 13-nir-spec.md §3.1: the 16-byte instruction record.
struct Inst {
	uint16_t op;
	uint8_t type;
	uint8_t flags;
	uint32_t a, b, c;

	bool operator==(const Inst&) const = default;
};
static_assert(sizeof(Inst) == 16 && alignof(Inst) == 4, "Inst is 16 bytes, 4-byte aligned");

/// Not zero if one of the instructions is an extension operation or defines a value of an extension type. Every compile
/// asks this about every instruction, so the loop reads the word that holds both, eight instructions at a time.
inline uint32_t extensionBits(std::span<const Inst> insts) {
	static_assert(offsetof(Inst, flags) < sizeof(uint32_t));
	using Words = std::array<uint32_t, sizeof(Inst) / sizeof(uint32_t)>;
	constexpr uint32_t mask = std::bit_cast<Words>(Inst {0xFF00, 0xF0, 0, 0, 0, 0})[0];
	auto head = [](const Inst& inst) {
		uint32_t word;
		std::memcpy(&word, &inst, sizeof(word));
		return word;
	};
	uint32_t all = 0;
	const Inst* inst = insts.data();
	const Inst* const end = inst + insts.size();
	for (const Inst* const last = end - insts.size() % 8; inst != last; inst += 8) {
		all |= head(inst[0]) | head(inst[1]) | head(inst[2]) | head(inst[3]);
		all |= head(inst[4]) | head(inst[5]) | head(inst[6]) | head(inst[7]);
	}
	for (; inst != end; ++inst) {
		all |= head(*inst);
	}
	return all & mask;
}

struct OpInfo {
	const char* name;
	OperandKind a, b, c;
	uint8_t flags;
};

namespace detail {
struct CoreOpTable {
	std::array<OpInfo, FIRST_EXTENSION_OP> info {};
	std::array<bool, FIRST_EXTENSION_OP> valid {};
	constexpr CoreOpTable() {
#define NIR_OP(name, code, text, a, b, c, flags)                                                                       \
	info[code] = OpInfo {text, OperandKind::a, OperandKind::b, OperandKind::c, static_cast<uint8_t>(flags)};           \
	valid[code] = true;
#include "nautilus/nir/Opcodes.def"
#undef NIR_OP
	}
};
inline constexpr CoreOpTable coreOpTable;
} // namespace detail

/// Static information of a core opcode; nullptr if the code is not a core opcode.
inline const OpInfo* coreOpInfo(uint16_t op) {
	if (op >= FIRST_EXTENSION_OP || !detail::coreOpTable.valid[op]) {
		return nullptr;
	}
	return &detail::coreOpTable.info[op];
}

constexpr bool isCoreOp(uint16_t op) {
	return op < FIRST_EXTENSION_OP;
}

/// The kind of a `cast` (the low four bits of its flags, 13-nir-spec.md §5.5).
enum class CastKind : uint8_t {
	Sext = 0,
	Zext = 1,
	Trunc = 2,
	SiToFp = 3,
	UiToFp = 4,
	FpToSi = 5,
	FpToUi = 6,
	FpExt = 7,
	FpTrunc = 8,
	Bitcast = 9,
	PtrToInt = 10,
	IntToPtr = 11,
};
constexpr uint8_t CAST_KIND_MASK = 15;

constexpr CastKind castKind(uint8_t flags) {
	return static_cast<CastKind>(flags & CAST_KIND_MASK);
}

/// `sext` or `zext`: the casts that widen an integer.
constexpr bool isIntegerExtension(CastKind kind) {
	return kind == CastKind::Sext || kind == CastKind::Zext;
}

/// The predicate of a `cmp` (the low three bits of its flags, 13-nir-spec.md §5.4). The order is that of the text
/// form; tables are indexed with it, so it is a plain enum.
enum CmpPredicate : uint8_t {
	CMP_EQ = 0,
	CMP_NE = 1,
	CMP_LT = 2,
	CMP_LE = 3,
	CMP_GT = 4,
	CMP_GE = 5,
};
constexpr uint8_t CMP_PREDICATE_MASK = 7;
/// Bit 3 of the flags of a `cmp`: an order of integers reads them as unsigned.
constexpr uint8_t CMP_UNSIGNED = 8;

constexpr CmpPredicate cmpPredicate(uint8_t flags) {
	return static_cast<CmpPredicate>(flags & CMP_PREDICATE_MASK);
}

constexpr bool cmpIsUnsigned(uint8_t flags) {
	return (flags & CMP_UNSIGNED) != 0;
}

/// Whether the predicate is an order (`lt`, `le`, `gt`, `ge`) and not `eq` or `ne`.
constexpr bool isOrder(unsigned predicate) {
	return predicate >= CMP_LT && predicate <= CMP_GE;
}

/// Bit 0 of the flags of `div`, `rem` and `shr` on integers: the unsigned form (13-nir-spec.md §5.1, §5.3).
/// Extension operations that say "flags of `shr`" use the same bit.
constexpr uint8_t UNSIGNED_BIT = 1;
/// Bit 1 of the flags of `div` and `rem` on integers: the division is checked, and `c` is its unwind entry (§5.10).
constexpr uint8_t CHECKED_BIT = 2;

constexpr bool hasUnsignedBit(uint8_t flags) {
	return (flags & UNSIGNED_BIT) != 0;
}

constexpr bool isChecked(uint8_t flags) {
	return (flags & CHECKED_BIT) != 0;
}

/// The alignment code of a `load` or a `store` (the low four bits of its flags, 13-nir-spec.md §5.6): 0 is the
/// natural alignment of the type, k in 1…13 a guaranteed alignment of 2^(k-1) bytes.
constexpr uint8_t ALIGNMENT_CODE_MASK = 15;

constexpr uint8_t alignmentCode(uint8_t flags) {
	return flags & ALIGNMENT_CODE_MASK;
}

/// The alignment in bytes that the flags of a `load` or a `store` state, for a type whose natural alignment is
/// `natural`.
constexpr uint32_t alignmentOf(uint8_t flags, uint32_t natural) {
	const auto code = alignmentCode(flags);
	return code == 0 ? natural : uint32_t {1} << (code - 1);
}

/// The list of a `call` or a `call.indirect` in `extra`: `[argc, args…, unwind, thunk]`, and `attrs` after it for a
/// `call.indirect` (13-nir-spec.md §5.7). `Word` is `uint32_t` or `const uint32_t`.
template <class Word>
struct CallListView {
	Word* list;

	uint32_t argc() const {
		return list[0];
	}
	std::span<Word> args() const {
		return {list + 1, argc()};
	}
	/// The unwind entry, or `NO_UNWIND`.
	Word& unwind() const {
		return list[1 + argc()];
	}
	/// The capture thunk, an index into `pointers`, or `NONE`.
	Word& thunk() const {
		return list[2 + argc()];
	}
	/// The attributes of the callee. Only a `call.indirect` has them.
	Word& attrs() const {
		return list[3 + argc()];
	}
};

/// The list of a `condbr` in `extra`: `[prob, trueArgc, trueArgs…, falseBlock, falseArgc, falseArgs…]`
/// (13-nir-spec.md §5.9). The true block is the field `b` of the instruction.
template <class Word>
struct CondBrListView {
	Word* list;

	Word& probability() const {
		return list[0];
	}
	Word& trueArgc() const {
		return list[1];
	}
	std::span<Word> trueArgs() const {
		return {list + 2, trueArgc()};
	}
	Word& falseBlock() const {
		return list[2 + trueArgc()];
	}
	Word& falseArgc() const {
		return list[3 + trueArgc()];
	}
	std::span<Word> falseArgs() const {
		return {list + 4 + trueArgc(), falseArgc()};
	}
	/// The number of words of the list.
	uint32_t size() const {
		return 4 + trueArgc() + falseArgc();
	}
};

/// The views of a list: of a pointer into `extra`, or of a vector or a span that starts with the list.
template <class Word>
CallListView<Word> callList(Word* list) {
	return {list};
}
template <class List>
auto callList(List& list) -> CallListView<std::remove_reference_t<decltype(*std::data(list))>> {
	return {std::data(list)};
}
template <class Word>
CondBrListView<Word> condBrList(Word* list) {
	return {list};
}
template <class List>
auto condBrList(List& list) -> CondBrListView<std::remove_reference_t<decltype(*std::data(list))>> {
	return {std::data(list)};
}

/// Whether a core instruction is the unsigned form of an operation that has both: `div`, `rem` and `shr` with bit 0 of
/// the flags, `cmp` with bit 3, and the casts that read their operand as unsigned (`zext`, `uitofp`, `fptoui`)
/// (13 §5). NIR values are signless; this is how a pass, a backend or a plugin asks what an operation does with the
/// sign. Plugins and backends call `ext::isUnsignedOp`, which answers for extension operations too (they say it with
/// `ExtOpInfo::unsignedFlags`).
constexpr bool isUnsignedCoreOp(const Inst& inst) {
	switch (static_cast<Op>(inst.op)) {
	case Op::Div:
	case Op::Rem:
	case Op::Shr:
		return hasUnsignedBit(inst.flags);
	case Op::Cmp:
		return cmpIsUnsigned(inst.flags);
	case Op::Cast:
		switch (castKind(inst.flags)) {
		case CastKind::Zext:
		case CastKind::UiToFp:
		case CastKind::FpToUi:
			return true;
		default:
			return false;
		}
	default:
		return false;
	}
}

} // namespace nautilus::nir
