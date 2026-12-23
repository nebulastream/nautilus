// What CUDA C++ has beyond C++, on the host: the source that the plugin generates for a GPU compiles with this header
// in front of it, and its device functions ask the grid emulator of the test process.
#include <cstdint>
#include <cstring>
#include <math.h>
#include <utility>

#define __global__
#define __device__
#define __shared__
#define __forceinline__ inline
#define __align__(n) __attribute__((aligned(n)))

extern "C" {
#define NAUT_XYZ(name) uint32_t nautilus_gpu_##name##_x(), nautilus_gpu_##name##_y(), nautilus_gpu_##name##_z();
NAUT_XYZ(thread_idx)
NAUT_XYZ(block_idx)
NAUT_XYZ(block_dim)
NAUT_XYZ(grid_dim)
#undef NAUT_XYZ
uint32_t nautilus_gpu_lane_idx();
void nautilus_gpu_sync_threads();
}
namespace nautilus::gpu::runtime {
enum class WarpOp : uint8_t { Shuffle, ShuffleXor, Any, All, Ballot };
uint64_t warpExchange(WarpOp op, uint64_t value, uint32_t operand) noexcept;
} // namespace nautilus::gpu::runtime

struct uint3 {
	unsigned x, y, z;
};
#define threadIdx (uint3 {nautilus_gpu_thread_idx_x(), nautilus_gpu_thread_idx_y(), nautilus_gpu_thread_idx_z()})
#define blockIdx (uint3 {nautilus_gpu_block_idx_x(), nautilus_gpu_block_idx_y(), nautilus_gpu_block_idx_z()})
#define blockDim (uint3 {nautilus_gpu_block_dim_x(), nautilus_gpu_block_dim_y(), nautilus_gpu_block_dim_z()})
#define gridDim (uint3 {nautilus_gpu_grid_dim_x(), nautilus_gpu_grid_dim_y(), nautilus_gpu_grid_dim_z()})
inline void __syncthreads() {
	nautilus_gpu_sync_threads();
}

using nautilus::gpu::runtime::warpExchange;
using nautilus::gpu::runtime::WarpOp;
template <typename T>
T naut_exchange(WarpOp op, T value, int operand) {
	uint64_t word = 0;
	memcpy(&word, &value, sizeof(T));
	word = warpExchange(op, word, static_cast<uint32_t>(operand));
	memcpy(&value, &word, sizeof(T));
	return value;
}
template <typename T>
T __shfl_sync(unsigned, T value, int lane) {
	return naut_exchange(WarpOp::Shuffle, value, lane);
}
template <typename T>
T __shfl_xor_sync(unsigned, T value, int mask) {
	return naut_exchange(WarpOp::ShuffleXor, value, mask);
}
inline int __any_sync(unsigned, int c) {
	return static_cast<int>(warpExchange(WarpOp::Any, c != 0, 0));
}
inline int __all_sync(unsigned, int c) {
	return static_cast<int>(warpExchange(WarpOp::All, c != 0, 0));
}
inline unsigned __ballot_sync(unsigned, int c) {
	return static_cast<unsigned>(warpExchange(WarpOp::Ballot, c != 0, 0));
}

inline int __clz(int x) {
	return x == 0 ? 32 : __builtin_clz(static_cast<unsigned>(x));
}
inline int __clzll(long long x) {
	return x == 0 ? 64 : __builtin_clzll(static_cast<unsigned long long>(x));
}
inline int __ffs(int x) {
	return __builtin_ffs(x);
}
inline int __ffsll(long long x) {
	return __builtin_ffsll(x);
}
inline int __popc(unsigned x) {
	return __builtin_popcount(x);
}
inline int __popcll(unsigned long long x) {
	return __builtin_popcountll(x);
}

// one GPU thread runs at a time, so the plain operations are atomic; the types are those of the CUDA functions
#define NAUT_ATOMIC(name, T, expression)                                                                               \
	inline T name(T* p, T v) {                                                                                         \
		T old = *p;                                                                                                    \
		*p = expression;                                                                                               \
		return old;                                                                                                    \
	}
#define NAUT_ATOMIC_INTEGERS(name, expression)                                                                         \
	NAUT_ATOMIC(name, int, expression)                                                                                 \
	NAUT_ATOMIC(name, unsigned, expression)                                                                            \
	NAUT_ATOMIC(name, long long, expression)                                                                           \
	NAUT_ATOMIC(name, unsigned long long, expression)
NAUT_ATOMIC_INTEGERS(atomicMin, v < old ? v : old)
NAUT_ATOMIC_INTEGERS(atomicMax, v > old ? v : old)
NAUT_ATOMIC_INTEGERS(atomicAnd, old& v)
NAUT_ATOMIC_INTEGERS(atomicOr, old | v)
NAUT_ATOMIC_INTEGERS(atomicXor, old ^ v)
NAUT_ATOMIC(atomicAdd, int, old + v)
NAUT_ATOMIC(atomicAdd, unsigned, old + v)
NAUT_ATOMIC(atomicAdd, unsigned long long, old + v)
NAUT_ATOMIC(atomicAdd, float, old + v)
NAUT_ATOMIC(atomicExch, int, v)
NAUT_ATOMIC(atomicExch, unsigned, v)
NAUT_ATOMIC(atomicExch, unsigned long long, v)
NAUT_ATOMIC(atomicExch, float, v)
template <typename T>
T atomicCAS(T* p, T expected, T desired) {
	T old = *p;
	if (old == expected) {
		*p = desired;
	}
	return old;
}

/// Calls a kernel with the 8-byte slots of a launch.
template <typename... A, size_t... I>
void naut_call(void (*kernel)(A...), uint64_t* argv, std::index_sequence<I...>) {
	kernel(*reinterpret_cast<A*>(argv + I)...);
}
template <typename... A>
void naut_call(void (*kernel)(A...), uint64_t* argv) {
	naut_call(kernel, argv, std::index_sequence_for<A...> {});
}
