
#pragma once

#include <asmjit/core/builder.h>

namespace nautilus::compiler {
class CompilationStatistics;
} // namespace nautilus::compiler

namespace nautilus::compiler::asmjit {

/// Post-register-allocation legalization of load / store offsets for the AsmJit AArch64 backend.
///
/// The register allocator's stack slots get their final offsets only once the frame is laid out, after allocation.
/// An A64 load or store encodes its offset either as an unsigned 12-bit immediate scaled by the access size or as a
/// signed 9-bit one, so in a large frame a slot can be out of reach of `[sp, #offset]` (an 8-byte slot beyond 32760
/// bytes, a 4-byte slot beyond 16380). AsmJit would then fail to encode the access with
/// `kErrorInvalidDisplacement`.
///
/// This pass runs after AsmJit's register allocation pass (which the compiler adds when it is attached), when every
/// operand is physical and every stack slot is `[sp|x29, #final_offset]`, and before the code is serialized. It
/// rewrites each load or store whose fixed offset the instruction cannot encode so that the address is computed into
/// a register first:
///
///  * a load into a general purpose register computes the address into its own destination;
///  * any other access (stores, vector loads) uses x17 (or x16, x15, x14, whichever the instruction does not use),
///    saved below SP for the duration of the access: the register allocator may have assigned every register, and
///    the frame has no slot set aside for it.
///
/// It must run whenever the A64 backend compiles, independently of the optional peephole pass. The number of
/// rewritten accesses, if any, is recorded in @ref CompilationStatistics (if non-null) under
/// `asmjit.legalizedMemOffsets`.
class A64MemOffsetLegalizationPass : public ::asmjit::Pass {
public:
	A64MemOffsetLegalizationPass(::asmjit::BaseBuilder& builder, CompilationStatistics* statistics) noexcept
	    : ::asmjit::Pass(builder, "A64MemOffsetLegalizationPass"), statistics_(statistics) {
	}

	::asmjit::Error run(::asmjit::axl::Arena& arena, ::asmjit::Logger* logger) override;

private:
	CompilationStatistics* statistics_ = nullptr;
};

} // namespace nautilus::compiler::asmjit
