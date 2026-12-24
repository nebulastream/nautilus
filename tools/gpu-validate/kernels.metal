// The benchmark kernels as one writes them in Metal, for gpu-validate: the same algorithms as in Kernels.hpp.
// Launched by the plugin's runtime, so the arguments come its way: every pointer has a buffer index in order, and the
// 8-byte slots of all the arguments follow in the next one.
#include <metal_stdlib>
using namespace metal;

#define POSITION                                                                                                       \
	uint3 threadInBlock [[thread_position_in_threadgroup]], uint3 block [[threadgroup_position_in_grid]],              \
	    uint3 blockSize [[threads_per_threadgroup]], uint3 gridSize [[threadgroups_per_grid]],                         \
	    uint lane [[thread_index_in_simdgroup]], uint warpSize [[threads_per_simdgroup]]
#define GLOBAL (block.x * blockSize.x + threadInBlock.x)

struct VecAddArgs {
	ulong pointers[3];
	uint n;
};
kernel void vecAdd(device const float* a [[buffer(0)]], device const float* b [[buffer(1)]],
                   device float* c [[buffer(2)]], constant VecAddArgs* args [[buffer(3)]], POSITION) {
	const uint i = GLOBAL;
	if (i < args->n) {
		c[i] = a[i] + b[i];
	}
}

struct SaxpyArgs {
	ulong pointers[2];
	float a;
	uint unused;
	uint n;
};
kernel void saxpy(device const float* x [[buffer(0)]], device float* y [[buffer(1)]],
                  constant SaxpyArgs* args [[buffer(2)]], POSITION) {
	const uint i = GLOBAL;
	if (i < args->n) {
		y[i] = args->a * x[i] + y[i];
	}
}

struct ScanArgs {
	ulong pointers[3];
	uint n;
};
kernel void scanBlocks(device const uint* in [[buffer(0)]], device uint* out [[buffer(1)]],
                       device uint* sums [[buffer(2)]], constant ScanArgs* args [[buffer(3)]], POSITION) {
	threadgroup uint values[2][256];
	const uint t = threadInBlock.x;
	const uint i = GLOBAL;
	uint value = i < args->n ? in[i] : 0;
	uint round = 0;
	for (uint distance = 1; distance < 256; distance *= 2) {
		values[round][t] = value;
		threadgroup_barrier(mem_flags::mem_threadgroup);
		if (t >= distance) {
			value += values[round][t - distance];
		}
		round = 1 - round;
	}
	if (i < args->n) {
		out[i] = value;
	}
	if (t == 255) {
		sums[block.x] = value;
	}
}

struct OffsetArgs {
	ulong pointers[2];
	uint n;
};
kernel void addOffsets(device uint* out [[buffer(0)]], device const uint* sums [[buffer(1)]],
                       constant OffsetArgs* args [[buffer(2)]], POSITION) {
	const uint i = GLOBAL;
	if (i < args->n && block.x > 0) {
		out[i] += sums[block.x - 1];
	}
}

struct ReduceArgs {
	ulong pointers[2];
	uint n;
	uint unused;
	uint perBlock;
};
kernel void reduction(device const uint* in [[buffer(0)]], device uint* results [[buffer(1)]],
                      constant ReduceArgs* args [[buffer(2)]], POSITION) {
	threadgroup uint warps[8];
	const uint begin = block.x * args->perBlock;
	const uint end = min(begin + args->perBlock, args->n);
	uint sum = 0;
	for (uint i = begin + threadInBlock.x; i < end; i += 256) {
		sum += in[i];
	}
	for (uint mask = 16; mask != 0; mask /= 2) {
		sum += simd_shuffle_xor(sum, ushort(mask));
	}
	if (lane == 0) {
		warps[threadInBlock.x / 32] = sum;
	}
	threadgroup_barrier(mem_flags::mem_threadgroup);
	if (threadInBlock.x == 0) {
		for (uint w = 1; w < 8; ++w) {
			sum += warps[w];
		}
		results[block.x] = sum;
	}
}

struct FilterArgs {
	ulong pointers[5];
	uint n;
	uint unused;
	uint perBlock;
};
kernel void filterAggregate(device const int* shipdate [[buffer(0)]], device const int* discount [[buffer(1)]],
                            device const int* quantity [[buffer(2)]], device const int* price [[buffer(3)]],
                            device long* results [[buffer(4)]], constant FilterArgs* args [[buffer(5)]], POSITION) {
	threadgroup long shared[256];
	const uint t = threadInBlock.x;
	const uint begin = block.x * args->perBlock;
	const uint end = min(begin + args->perBlock, args->n);
	long sum = 0;
	for (uint i = begin + t; i < end; i += 256) {
		if (shipdate[i] >= 8766 && shipdate[i] < 9131 && discount[i] >= 5 && discount[i] <= 7 && quantity[i] < 24) {
			sum += long(price[i]) * long(discount[i]);
		}
	}
	shared[t] = sum;
	threadgroup_barrier(mem_flags::mem_threadgroup);
	if (t < 16) {
		for (uint i = t + 16; i < 256; i += 16) {
			sum += shared[i];
		}
		shared[t] = sum;
	}
	threadgroup_barrier(mem_flags::mem_threadgroup);
	if (t == 0) {
		for (uint i = 1; i < 16; ++i) {
			sum += shared[i];
		}
		results[block.x] = sum;
	}
}
