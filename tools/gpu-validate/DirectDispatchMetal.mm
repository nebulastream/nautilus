#include "DirectDispatch.hpp"
#include "nautilus/gpu/runtime.hpp"
#import <Metal/Metal.h>

namespace nautilus::gpu::validate {

namespace {

class MetalDispatch final : public DirectDispatch {
public:
	MetalDispatch(const runtime::Kernel& kernel, uint32_t block)
	    : pipeline_((__bridge id<MTLComputePipelineState>) kernel.native), block_(block) {
		queue_ = [pipeline_.device newCommandQueue];
		memory_ = [pipeline_.device newBufferWithLength:4 options:MTLResourceStorageModeShared];
	}
	void run() override {
		@autoreleasepool {
			id<MTLCommandBuffer> commands = [queue_ commandBuffer];
			id<MTLComputeCommandEncoder> encoder = [commands computeCommandEncoder];
			[encoder setComputePipelineState:pipeline_];
			[encoder setBuffer:memory_ offset:0 atIndex:0];
			[encoder dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(block_, 1, 1)];
			[encoder endEncoding];
			[commands commit];
			[commands waitUntilCompleted];
			if (commands.status == MTLCommandBufferStatusError) {
				throw GPUException("direct dispatch: the Metal command buffer failed");
			}
		}
	}

private:
	id<MTLComputePipelineState> pipeline_;
	id<MTLCommandQueue> queue_;
	id<MTLBuffer> memory_;
	uint32_t block_;
};

} // namespace

std::unique_ptr<DirectDispatch> makeMetalDispatch(const runtime::Kernel& kernel, uint32_t block) {
	return std::make_unique<MetalDispatch>(kernel, block);
}

} // namespace nautilus::gpu::validate
