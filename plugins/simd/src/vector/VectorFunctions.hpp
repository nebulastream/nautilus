#pragma once

#include "vector/VectorOps.hpp"

namespace nautilus::simd {

/// The native functions that carry out the vector operations for a backend without vector registers, where one call
/// costs less than an instruction for each lane. Vectors are in memory, with any alignment, and `d` may be an operand;
/// `bits` is a mask, lane k in bit k. All arguments are integers or pointers.
///
///   Splat, Reduce, FNeg, Cast       (d, a)       of `Splat` a is the address of the scalar, of `Reduce` d is
///   Step                            (d, a, stride)
///   Add ... Max, BAnd ... Shr       (d, a, b)
///   Fma                             (d, a, b, c)
///   Cmp                             (a, b) -> bits, for the predicates eq, lt and le only
///   Select                          (d, bits, a, b)
///   Shuffle                         (d, a, b, lanes)   with a uint32_t for each lane
///   Load, Store                     (d, a)       a copy
///   LoadMasked, StoreMasked         (d, a, bits)
///   StorePacked                     (d, a, bits) -> the number of lanes that are on
///   Gather                          (d, base, positions, bits)
///   Scatter                         (base, positions, a, bits)
///   Count                           (bits) -> the number of lanes that are on
///   maskToVector                    (d, bits)    all bits of the lanes that are on
///
/// `elem` is the element type of the vectors, of the result for a cast, `from` the one of the operand of a cast or of
/// the positions. Returns null for an operation that has no function.
void* functionOf(VOp op, nir::TypeId elem, uint32_t lanes, uint8_t flags, nir::TypeId from = nir::TypeId::Void);
void* maskToVectorFunction(nir::TypeId elem, uint32_t lanes);

} // namespace nautilus::simd
