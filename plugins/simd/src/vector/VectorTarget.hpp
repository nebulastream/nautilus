#pragma once

#include "nautilus/options.hpp"
#include "vector/VectorOps.hpp"
#include <string_view>

namespace nautilus::simd {

/// What the backend of a compile does with the vector operations (`simd.*`) on this machine: the vectorizer takes the
/// number of lanes from it, the legalizer the operations it has to expand.
struct VectorTarget {
	enum class Isa : uint8_t {
		None,   ///< no vector registers: every vector value is split into scalars
		Memory, ///< an interpreter: vectors are in memory, and native functions carry out the operations
		Neon,   ///< AsmJit, 16-byte registers, masks are vectors
		Avx2,   ///< AsmJit, 32-byte registers, masks are vectors
		Avx512, ///< AsmJit, registers of up to 64 bytes and mask registers (F, BW, DQ and VL)
		Llvm,   ///< LLVM lowers every operation itself, for the CPU it finds
		Wasm,   ///< `v128` of WebAssembly, several for a wider vector, masks are vectors
	};
	Isa isa = Isa::None;
	/// The bytes of the vectors the vectorizer uses; 0 if vectors do not pay on this target.
	uint32_t bytes = 0;
	/// The backend vectorizes plain column loops itself: only what it cannot do (filters, appends, gathers) pays.
	bool vectorizesItself = false;
	/// The CPU has no masked loads, compressing stores or gathers, and a step only a few rows: loops that need them are
	/// slower with vectors, and the vectorizer leaves them alone.
	bool slowLanes = false;
	/// A lookup for each lane takes longer than the loop without vectors, whatever else is in it.
	bool slowGathers = false;
	/// `Memory`: the number of lanes from which a call costs less than an instruction for each lane. A function whose
	/// vectors all have fewer is split into scalars, unless it has an `fma`, which is a call either way.
	uint32_t callLanes = 0;

	/// Whether the registers of the target hold a vector or mask of this shape. The vectorizer only makes such; a
	/// function that uses another one gets scalars instead of vectors.
	[[nodiscard]] bool fits(simd::Shape shape) const;

	/// Whether the target lowers the operation. `elem` is the element type of the result (of the value for a store, of
	/// the operands for a compare, a reduction or an extract), `from` the one of the operand of a cast.
	[[nodiscard]] bool legal(simd::VOp op, nir::TypeId elem, uint8_t flags, nir::TypeId from = nir::TypeId::Void) const;
};

/// The target of `backend` ("mlir", "asmjit", "tbc", "cpp", "wasm") on this machine. `simd.isa` lowers it, for tests
/// and measurements: it never names more than the CPU has.
VectorTarget vectorTargetOf(std::string_view backend, const engine::Options& options);

/// Whether `tbc` compiles to machine code with these options. The plugin sets it: this library does not link the
/// backends. Unset, `tbc` interprets.
extern bool (*tbcStitchesCode)(const engine::Options& options);

/// The bytes of the widest vectors that the backends compile to instructions of this CPU: 16, 32 or 64.
uint32_t hostVectorBytes();

} // namespace nautilus::simd
