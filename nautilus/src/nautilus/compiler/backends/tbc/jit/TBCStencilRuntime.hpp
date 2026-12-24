#pragma once

#include <cstdint>

// Contract between the stencil extractor (tools/stencils/build_stencils.py), the generated stencil tables
// (jit/generated/stencils_<arch>_<fmt>.inc), and the runtime stitcher (jit/TBCStitcher.cpp).
//
// A stencil is the machine code of one opcode for one placement of its operands, compiled offline with holes that the
// stitcher patches per instruction. See jit/TBCStencilSource.cpp for the source and tools/stencils/README.md for the
// regeneration.

namespace nautilus::compiler::tbc::jit {

/// What a hole is patched with. A to D name an operand field; the kind of the hole decides whether it is the offset of
/// its slot, the immediate or its register.
enum class HoleSym : uint8_t {
	A,
	B,
	C,
	D,        // field a of the second word
	Target,   // the code of the instruction that is branched to
	Continue, // the code of the next instruction
	Data,     // the program's copy of the read-only data of the stencils
};

/// Where and how the value is encoded (build_stencils.py: HOLE_KINDS).
enum class HoleKind : uint8_t {
	Abs32,       // slot offset in bytes or immediate, plus the addend
	Rel32,       // relative to the hole; the addend is -4 and, for Data, the offset in the data image
	X64RegLow,   // register in bits 0-2 of the byte, extended by REX.B; the REX prefix is `addend` bytes before
	X64RegIndex, // register in bits 3-5, extended by REX.X
	X64RegHigh,  // register in bits 3-5, extended by REX.R
	A64Branch26, // imm26 of a b instruction
	A64Slot,     // imm12 of a 64-bit load or store: the register number of the slot
	A64Imm16,    // a movz that loads the sign-extended immediate
	A64Reg,      // register field at bit `addend`
};

/// One hole, packed: offset in the stencil (8 bits), HoleKind (4), HoleSym (4), addend (16, signed).
class StencilHole {
public:
	constexpr StencilHole(uint32_t bits) : bits_(bits) {
	}
	constexpr uint32_t offset() const {
		return bits_ & 0xFF;
	}
	constexpr HoleKind kind() const {
		return static_cast<HoleKind>((bits_ >> 8) & 0xF);
	}
	constexpr HoleSym sym() const {
		return static_cast<HoleSym>((bits_ >> 12) & 0xF);
	}
	constexpr int32_t addend() const {
		return static_cast<int32_t>(bits_) >> 16;
	}

private:
	uint32_t bits_;
};

/// Where the operands of an instruction are.
enum class Place : uint8_t {
	Memory, // in the slot, or not a register
	Register,
	/// Only for a result: the register that operand b, c or d is read from.
	SameAsB,
	SameAsC,
	SameAsD,
};

constexpr uint32_t kPlacementCount = 40;
/// The index of a placement (build_stencils.py: placement_code); bits 0 to 2 of
/// `registers`: whether b, c and d are in one.
constexpr uint32_t placementCode(Place a, uint32_t registers) {
	return static_cast<uint32_t>(a) + 5 * registers;
}

/// The ranges of one stencil in StencilTable::code and StencilTable::holes.
struct StencilRow {
	uint32_t code;
	uint16_t size;
	uint16_t holes;
	uint16_t holeCount;
};

/// How many bytes of StencilTable::code follow the last stencil, so that one can be copied by blocks of this size.
constexpr uint32_t kStencilPadding = 16;

struct StencilVariant {
	uint16_t placement;
	uint16_t stencil;
};

/// The variants of one opcode, by name: TBCStencils.cpp resolves the names against the current Op enum, so a stale
/// generated table degrades (missing stencil => interpreter fallback) and never mis-executes.
struct StencilOpcode {
	const char* name;
	uint16_t firstVariant;
	uint16_t variantCount;
};

struct StencilTable {
	const unsigned char* code;
	const StencilHole* holes;
	const StencilRow* stencils;
	uint32_t stencilCount;
	const StencilVariant* variants;
	const StencilOpcode* opcodes;
	uint32_t opcodeCount;
	const unsigned char* data; // read-only data image, aligned to 16
	uint32_t dataSize;
};

} // namespace nautilus::compiler::tbc::jit
