#pragma once

#include "nautilus/passes/MutableFunction.hpp"

namespace nautilus::simd {

/// Expands every vector operation of a function for a backend that interprets: a vector is a slot of the frame, a mask
/// an `i64` with a bit for each lane, and an operation a call of the native function for it (VectorFunctions.hpp).
/// Returns the number of expanded operations.
uint64_t moveVectorsToMemory(passes::MutableFunction& fn, nir::Module& out);

} // namespace nautilus::simd
