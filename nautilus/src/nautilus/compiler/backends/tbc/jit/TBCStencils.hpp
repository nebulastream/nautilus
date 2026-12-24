#pragma once

#include "nautilus/compiler/backends/tbc/TBCOpcodes.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencilRuntime.hpp"
#include <array>
#include <cstddef>

namespace nautilus::compiler::tbc::jit {

enum class RegClass : uint8_t { None = 0, Int = 1, Float = 2 };

/// How an opcode uses one of its instruction fields. An untyped operand (SELECT) has the class None.
enum class OperandRole : uint8_t { None, Read, Write, ReadWrite, Immediate };
struct OperandUse {
	OperandRole role = OperandRole::None;
	RegClass cls = RegClass::None;
};
/// The operands of an opcode with a stencil, by field: a, b, c, and d for field a of the second word.
struct OpcodeOperands {
	OperandUse a, b, c, d;
	// what follows from them
	uint8_t registers = 0;  // the ones that a stencil can have in a register: bits 0 to 3 for a to d
	uint8_t reads = 0;      // the ones that it reads from one, or from a slot
	bool writes = false;    // field a
	bool updates = false;   // field a, after reading it
	bool immediate = false; // field c
};

extern const std::array<OpcodeOperands, kOpCount> kOperands; // by opcode

/// The index of the SELECT stencils for values in floating-point registers.
constexpr uint32_t kSelectFloat = kOpCount;

/// The generated stencils, resolved against the current Op enum by opcode name.
class ResolvedStencils {
public:
	constexpr explicit ResolvedStencils(const StencilTable* table);

	/// False when no stencil table exists for this target (JIT unavailable).
	bool valid() const {
		return table_ != nullptr;
	}
	const StencilTable& table() const {
		return *table_;
	}
	/// The stencil of an opcode (or kSelectFloat) for a placement, or nullptr.
	const StencilRow* find(uint32_t op, uint32_t placement) const {
		const auto index = index_[op * kPlacementCount + placement];
		return index == kMissing ? nullptr : &table_->stencils[index];
	}

private:
	static constexpr uint16_t kMissing = 0xFFFF;
	const StencilTable* table_;
	std::array<uint16_t, size_t {kOpCount + 1} * kPlacementCount> index_ {};
};

/// Built by the compiler: matching the names takes as long as stitching a program of a thousand instructions, which a
/// process that compiles a few small functions would notice.
extern const ResolvedStencils kStencils;

} // namespace nautilus::compiler::tbc::jit
