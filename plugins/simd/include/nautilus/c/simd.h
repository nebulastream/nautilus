/*
 * Nautilus C API: the SIMD plugin.
 *
 * A vector is a value of the type "simd.vec<T,N>", as in "simd.vec<f32,8>", which nautilus_ir_extension_type() finds, and
 * its operations are "simd.<operation>_<type>x<lanes>", as in "simd.add_f32x8", for nautilus_build_extension(). Only the
 * division of integers, which may throw, is called with nautilus_build_call_intrinsic(). Pointers have to be aligned to
 * an element, not to a vector. docs/simd.md has the operations.
 */
#ifndef NAUTILUS_C_SIMD_H
#define NAUTILUS_C_SIMD_H

#include "nautilus/c/common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The width of the vectors of this CPU: 16, 32 or 64 bytes. All lane counts work on every CPU; this one is fast. */
NAUTILUS_C_API size_t nautilus_simd_vector_bytes(void);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_SIMD_H */
