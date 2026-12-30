#pragma once

#include <cstdint>

namespace nautilus {

/// What the author of an explicit loop (`For`, `While` of `nautilus/control_flow.hpp`) says about it. The compiler
/// cannot find any of it in the loop itself, and without it only the options of the engine say it, for every loop of a
/// module at once.
///
/// @code
///   For(val<int64_t>(0), n, [&](val<int64_t> i) { out[i] = table[key[i]]; },
///       LoopAttributes {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true});
/// @endcode
///
/// `vectorize` and `unroll` are wishes, which change how fast the loop runs and not what it computes. `noOverlap` is a
/// promise. A loop that is interpreted (`engine.compilation=false`) runs as it is written.
struct LoopAttributes {
	enum class Vectorize : uint8_t {
		Default, ///< as the options of the engine say (`simd.vectorize`)
		Enable,  ///< make vector code of this loop where that is possible, also without `simd.vectorize`
		Disable, ///< keep this loop scalar
	};

	Vectorize vectorize = Vectorize::Default;

	/// A promise: no memory that the loop writes overlaps other memory that the loop reads or writes, except where one
	/// iteration reads and writes the same address. It is what `simd.vectorize.noOverlap` promises for every loop of a
	/// module. If it does not hold, the results of the loop are wrong.
	bool noOverlap = false;

	/// How many copies of the body one step of the compiled loop has: 0 leaves that to the compiler, 1 keeps the loop
	/// as it is. Read by the `mlir` backend.
	uint16_t unroll = 0;

	/// The attributes as NIR holds them, in the record of the loop's header (13-nir-spec.md §4.3.1).
	[[nodiscard]] constexpr uint32_t word() const {
		return static_cast<uint32_t>(vectorize) | (noOverlap ? 4u : 0u) | (static_cast<uint32_t>(unroll) << 16);
	}
};

} // namespace nautilus
