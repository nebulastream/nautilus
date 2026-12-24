#include "DirectDispatch.hpp"
#include "nautilus/gpu/config.hpp"
#include "nautilus/gpu/runtime.hpp"
#ifdef ENABLE_CUDA_BACKEND
#include "runtime/CudaApi.hpp"
#endif

namespace nautilus::gpu::validate {

#ifdef ENABLE_CUDA_BACKEND
namespace {

class CudaDispatch final : public DirectDispatch {
public:
	CudaDispatch(const cuda::DriverApi& api, const runtime::Kernel& kernel, uint32_t block)
	    : api_(api), function_(static_cast<cuda::Function>(kernel.native)), block_(block) {
		// the context the plugin loaded the kernel in
		check(api_.deviceGet(&device_, 0));
		check(api_.primaryCtxRetain(&context_, device_));
		check(api_.ctxPushCurrent(context_));
		check(api_.streamCreate(&stream_, 0));
		check(api_.memAlloc(&memory_, 4));
	}
	~CudaDispatch() override {
		api_.memFree(memory_);
		api_.streamDestroy(stream_);
		cuda::Context popped = nullptr;
		api_.ctxPopCurrent(&popped);
	}
	void run() override {
		void* parameters[] = {&memory_};
		check(api_.launchKernel(function_, 1, 1, 1, block_, 1, 1, 0, stream_, parameters, nullptr));
		check(api_.streamSynchronize(stream_));
	}

private:
	static void check(cuda::Result result) {
		if (result != cuda::SUCCESS) {
			throw GPUException("direct dispatch: CUDA error " + std::to_string(result));
		}
	}
	const cuda::DriverApi& api_;
	cuda::Function function_;
	uint32_t block_;
	cuda::DeviceId device_ = 0;
	cuda::Context context_ = nullptr;
	cuda::Stream stream_ = nullptr;
	cuda::DevicePointer memory_ = 0;
};

} // namespace
#endif

std::unique_ptr<DirectDispatch> makeDirectDispatch(const runtime::Kernel& kernel, uint32_t block) {
#ifdef ENABLE_CUDA_BACKEND
	std::string why;
	if (kernel.kind == DeviceKind::Cuda) {
		if (const auto* api = cuda::driver(why)) {
			return std::make_unique<CudaDispatch>(*api, kernel, block);
		}
	}
#endif
#if defined(__APPLE__) && defined(ENABLE_METAL_BACKEND)
	if (kernel.kind == DeviceKind::Metal) {
		return makeMetalDispatch(kernel, block);
	}
#endif
	(void) kernel;
	(void) block;
	return nullptr;
}

} // namespace nautilus::gpu::validate
