#include "nautilus/c/simd.h"
#include "nautilus/vector.hpp"

size_t nautilus_simd_vector_bytes(void) {
	return nautilus::RuntimeSimdWidth();
}
