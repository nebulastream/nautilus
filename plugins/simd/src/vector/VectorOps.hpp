#pragma once

#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Types.hpp"
#include <cstdint>
#include <optional>

/// The vector types and operations of the SIMD plugin (docs/plans/nautilus-0.4/13-nir-spec.md §5.12): `simd.vec<T,N>`,
/// `simd.mask<N>` and `simd.*`. `val<vec<T>>` records them and the loop vectorizer (Vectorize.cpp) writes them. A
/// backend lowers what its target has, and LegalizeVectors.cpp expands the rest to scalar NIR, so that a module with
/// vectors runs on every backend.
namespace nautilus::simd {

/// A vector type: `lanes` values of `elem`, or a mask of `lanes` bools (`elem` is `Bool`).
struct Shape {
	nir::TypeId elem = nir::TypeId::Void;
	uint32_t lanes = 0;

	[[nodiscard]] constexpr bool isMask() const {
		return elem == nir::TypeId::Bool;
	}
	/// The bytes of a vector in memory; a mask has no memory form.
	[[nodiscard]] constexpr uint32_t bytes() const {
		return nir::sizeOf(elem) * lanes;
	}
	constexpr bool operator==(const Shape&) const = default;
};

constexpr uint32_t MAX_LANES = 16;
constexpr uint32_t MAX_BYTES = 64;

namespace detail {
// The types are registered in one go and in this order, so that an id says the shape: for 2, 4, 8 and 16 lanes the mask
// and the vectors of these elements that fit in 64 bytes.
constexpr nir::TypeId ELEMS[] = {nir::TypeId::Bool, nir::TypeId::I8,  nir::TypeId::I16, nir::TypeId::I32,
                                 nir::TypeId::F32,  nir::TypeId::I64, nir::TypeId::F64};
constexpr uint32_t KINDS = 7;
/// The id of the first type and the opcode of the first operation; no id has this value before the registration.
constexpr uint32_t UNREGISTERED = 1u << 30;
extern uint32_t firstType, firstOp;
} // namespace detail

constexpr uint32_t TYPE_COUNT = 3 * detail::KINDS + 5;

/// The type with this shape, or `Void` if there is none.
inline nir::TypeId typeOf(nir::TypeId elem, uint32_t lanes) {
	const uint32_t row = lanes == 2 ? 0 : lanes == 4 ? 1 : lanes == 8 ? 2 : lanes == 16 ? 3 : 4;
	for (uint32_t k = 0; row < 4 && k < detail::KINDS; ++k) {
		if (detail::ELEMS[k] == elem && row * detail::KINDS + k < TYPE_COUNT) {
			return static_cast<nir::TypeId>(detail::firstType + row * detail::KINDS + k);
		}
	}
	return nir::TypeId::Void;
}
inline nir::TypeId maskOf(uint32_t lanes) {
	return typeOf(nir::TypeId::Bool, lanes);
}
inline std::optional<Shape> shapeOf(nir::TypeId t) {
	const uint32_t index = static_cast<uint32_t>(t) - detail::firstType;
	if (index >= TYPE_COUNT) {
		return std::nullopt;
	}
	return Shape {detail::ELEMS[index % detail::KINDS], 2u << (index / detail::KINDS)};
}

/// The operations, in the order of their opcodes. V is a vector, M a mask, S a scalar of the element type, P a `ptr`.
/// The positions of a gather or scatter are i64 offsets in bytes or i32 numbers of elements.
enum class VOp : uint16_t {
	Splat,       ///< S -> V, bool -> M: every lane is a
	Step,        ///< S, stride -> V: lane k is a + k * stride (wrapping, integers)
	Add,         ///< V, V -> V
	Sub,         ///< V, V -> V
	Mul,         ///< V, V -> V
	Div,         ///< V, V -> V (floats)
	Fma,         ///< V, V, V -> V (floats): a * b + c, rounded once
	Min,         ///< V, V -> V: b < a ? b : a; flags bit 0 unsigned
	Max,         ///< V, V -> V: a < b ? b : a; flags bit 0 unsigned
	BAnd,        ///< V, V -> V or M, M -> M
	BOr,         ///< V, V -> V or M, M -> M
	BXor,        ///< V, V -> V or M, M -> M
	Shl,         ///< V, V -> V
	Shr,         ///< V, V -> V; flags bit 0 unsigned, as `shr`
	FNeg,        ///< V -> V
	BNot,        ///< V -> V or M -> M
	Cmp,         ///< V, V -> M; flags as `cmp`
	Select,      ///< M, V, V -> V
	Shuffle,     ///< V, V, [a lane of (a, b) for each lane] -> V
	Cast,        ///< V -> V with as many lanes; flags as `cast` (no pointer kinds). M -> V of integers: only `sext`
	Load,        ///< P -> V: the lanes from consecutive elements
	LoadMasked,  ///< P, M -> V: only the elements of set lanes are read, the other lanes are 0
	Store,       ///< P, V
	StoreMasked, ///< P, V, M: only the elements of set lanes are written
	StorePacked, ///< P, V, M: the set lanes, in order, to consecutive elements from a; flags: PACKED_SPARE
	Gather,      ///< P, V of positions, M -> V: lane k from a + b[k] where set, else 0
	Scatter,     ///< [P, V of positions, V, M], lane by lane; flags 0: store, 1: add to the element
	Count,       ///< M -> i64: the number of set lanes
	Any,         ///< M -> bool: whether a lane is set
	Reduce,      ///< V -> S; flags: Reduction. Floats half by half: a[k] with a[k + half], until one is left
	Extract,     ///< V, lane -> S or M, lane -> bool
	Insert,      ///< V, S, lane -> V
	End,         ///< a hint where scalar code follows a vector loop
	Count_
};
constexpr uint16_t OP_COUNT = static_cast<uint16_t>(VOp::Count_);

/// The flag of `StorePacked`: a whole vector may be written, what is behind the set lanes is undefined afterwards.
constexpr uint8_t PACKED_SPARE = 1;

enum class Reduction : uint8_t { Add, SMin, SMax, UMin, UMax };

inline uint16_t opcodeOf(VOp op) {
	return static_cast<uint16_t>(detail::firstOp + static_cast<uint16_t>(op));
}
inline bool isVectorOp(uint16_t opcode) {
	return uint32_t(opcode) - detail::firstOp < OP_COUNT;
}
inline VOp vopOf(uint16_t opcode) {
	return static_cast<VOp>(opcode - detail::firstOp);
}

/// Registers the types, the operations and the passes of the plugin, once. Has to run before the first engine.
void registerVectorExtensions();

} // namespace nautilus::simd
