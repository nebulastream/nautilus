#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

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
		return (inst.flags & 1) != 0;
	case Op::Cmp:
		return (inst.flags & 8) != 0;
	case Op::Cast:
		switch (static_cast<CastKind>(inst.flags & CAST_KIND_MASK)) {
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
