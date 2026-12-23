// The benchmark kernels as one writes them in CUDA C++, for gpu-validate: the same algorithms as in Kernels.hpp.
// Compiled by NVRTC, like the generated code.
#define GLOBAL (blockIdx.x * blockDim.x + threadIdx.x)

extern "C" __global__ void vecAdd(const float* a, const float* b, float* c, unsigned n) {
	const unsigned i = GLOBAL;
	if (i < n) {
		c[i] = a[i] + b[i];
	}
}

extern "C" __global__ void saxpy(const float* x, float* y, float a, unsigned n) {
	const unsigned i = GLOBAL;
	if (i < n) {
		y[i] = a * x[i] + y[i];
	}
}

extern "C" __global__ void scanBlocks(const unsigned* in, unsigned* out, unsigned* sums, unsigned n) {
	static __shared__ unsigned values[2][256];
	const unsigned t = threadIdx.x;
	const unsigned i = GLOBAL;
	unsigned value = i < n ? in[i] : 0;
	unsigned round = 0;
	for (unsigned distance = 1; distance < 256; distance *= 2) {
		values[round][t] = value;
		__syncthreads();
		if (t >= distance) {
			value += values[round][t - distance];
		}
		round = 1 - round;
	}
	if (i < n) {
		out[i] = value;
	}
	if (t == 255) {
		sums[blockIdx.x] = value;
	}
}

extern "C" __global__ void addOffsets(unsigned* out, const unsigned* sums, unsigned n) {
	const unsigned i = GLOBAL;
	if (i < n && blockIdx.x > 0) {
		out[i] += sums[blockIdx.x - 1];
	}
}

extern "C" __global__ void reduction(const unsigned* in, unsigned* results, unsigned n, unsigned perBlock) {
	static __shared__ unsigned warps[8];
	const unsigned begin = blockIdx.x * perBlock;
	const unsigned end = begin + perBlock < n ? begin + perBlock : n;
	unsigned sum = 0;
	for (unsigned i = begin + threadIdx.x; i < end; i += 256) {
		sum += in[i];
	}
	for (int mask = 16; mask != 0; mask /= 2) {
		sum += __shfl_xor_sync(0xffffffffu, sum, mask);
	}
	if (threadIdx.x % 32 == 0) {
		warps[threadIdx.x / 32] = sum;
	}
	__syncthreads();
	if (threadIdx.x == 0) {
		for (unsigned w = 1; w < 8; ++w) {
			sum += warps[w];
		}
		results[blockIdx.x] = sum;
	}
}

extern "C" __global__ void filterAggregate(const int* shipdate, const int* discount, const int* quantity,
                                           const int* price, long long* results, unsigned n, unsigned perBlock) {
	static __shared__ long long shared[256];
	const unsigned t = threadIdx.x;
	const unsigned begin = blockIdx.x * perBlock;
	const unsigned end = begin + perBlock < n ? begin + perBlock : n;
	long long sum = 0;
	for (unsigned i = begin + t; i < end; i += 256) {
		if (shipdate[i] >= 8766 && shipdate[i] < 9131 && discount[i] >= 5 && discount[i] <= 7 && quantity[i] < 24) {
			sum += static_cast<long long>(price[i]) * discount[i];
		}
	}
	shared[t] = sum;
	__syncthreads();
	if (t < 16) {
		for (unsigned i = t + 16; i < 256; i += 16) {
			sum += shared[i];
		}
		shared[t] = sum;
	}
	__syncthreads();
	if (t == 0) {
		for (unsigned i = 1; i < 16; ++i) {
			sum += shared[i];
		}
		results[blockIdx.x] = sum;
	}
}
