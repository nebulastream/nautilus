/*
 * Nautilus C API: the SIMD plugin.
 *
 * Its operations are intrinsics (nautilus_build_call_intrinsic): "simd.<operation>_<type>x<lanes>", as in
 * "simd.add_f32x8". A vector is a pointer to a value that the operation returns, which stays valid for 32 further
 * vectors of its type; code that keeps one longer copies it into a stack slot. An operand can be any memory with the
 * elements, aligned like one of them. docs/simd.md has the operations.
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
