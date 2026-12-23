#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "runtime/Device.hpp"
#include "runtime/HostArrays.hpp"
#include "runtime/Statistics.hpp"
#include <AvailabilityMacros.h>
#include <cstring>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <vector>

#if !__has_feature(objc_arc)
#error "MetalRuntime.mm needs automatic reference counting (-fobjc-arc)"
#endif

namespace nautilus::gpu::runtime {

namespace {

std::string text(NSError* error) {
	return error != nil ? std::string(error.localizedDescription.UTF8String) : std::string("unknown error");
}

class MetalModule final : public DeviceModule {
public:
	/// Keeps the pipelines alive that `Kernel::native` refers to.
	std::vector<id<MTLComputePipelineState>> pipelines;
};

/// The launches of a thread that it has not waited for, and its shared memory for host arrays.
struct ThreadState {
	struct Pending {
		std::string kernel;
		id<MTLCommandBuffer> commands;
		bool timed;
	};
	std::vector<Pending> pending;
	std::vector<id<MTLBuffer>> staging;
};

class MetalDevice final : public Device {
public:
	explicit MetalDevice(id<MTLDevice> device) : device_(device), queue_([device newCommandQueue]) {
		info_.kind = DeviceKind::Metal;
		info_.name = device.name.UTF8String;
		info_.totalMemory = device.recommendedMaxWorkingSetSize;
		info_.maxThreadsPerBlock = static_cast<uint32_t>(device.maxThreadsPerThreadgroup.width);
		info_.maxSharedBytes = static_cast<uint32_t>(device.maxThreadgroupMemoryLength);
	}

	DeviceInfo info() const override {
		return info_;
	}
	std::string toolchain() const override {
		return std::string(NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String) + "-" + info_.name;
	}

	std::shared_ptr<DeviceModule> load(const DeviceSource& source) override {
		@autoreleasepool {
			auto* options = [MTLCompileOptions new];
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
			if (@available(macOS 15.0, *)) {
				options.mathMode = source.fastMath ? MTLMathModeFast : MTLMathModeSafe;
				// a setting of its own, which fastMathEnabled covers: without it sqrt is not correctly rounded
				options.mathFloatingPointFunctions = source.fastMath ? MTLMathFloatingPointFunctionsFast
				                                                     : MTLMathFloatingPointFunctionsPrecise;
			} else
#endif
			{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
				options.fastMathEnabled = source.fastMath ? YES : NO;
#pragma clang diagnostic pop
			}
			NSError* error = nil;
			id<MTLLibrary> library = [device_ newLibraryWithSource:[NSString stringWithUTF8String:source.source.c_str()]
			                                               options:options
			                                                 error:&error];
			if (library == nil) {
				throw GPUCompileError("Metal rejected the device code: " + text(error), source.source, text(error));
			}
			auto result = std::make_shared<MetalModule>();
			for (const auto& entry : source.kernels) {
				id<MTLFunction> function =
				    [library newFunctionWithName:[NSString stringWithUTF8String:entry.symbol.c_str()]];
				error = nil;
				id<MTLComputePipelineState> pipeline =
				    function != nil ? [device_ newComputePipelineStateWithFunction:function error:&error] : nil;
				if (pipeline == nil) {
					throw GPUCompileError("Metal cannot create kernel '" + entry.kernel.name + "': " + text(error),
					                      source.source, text(error));
				}
				auto kernel = std::make_unique<Kernel>(entry.kernel);
				kernel->device = this;
				kernel->kind = DeviceKind::Metal;
				kernel->native = (__bridge void*) pipeline;
				kernel->maxThreadsPerBlock = static_cast<uint32_t>(pipeline.maxTotalThreadsPerThreadgroup);
				kernel->resources.emplace_back("warpSize", static_cast<int64_t>(pipeline.threadExecutionWidth));
				result->pipelines.push_back(pipeline);
				result->kernels.push_back(std::move(kernel));
			}
			return result;
		}
	}

	void launch(const Launch& l) override {
		@autoreleasepool {
			auto& thread = threadState();
			const auto& kernel = *l.kernel;
			const auto pointers = resolvePointers(l, [&](const void* p) { return find(p).buffer != nil; });
			if (!pointers.arrays.empty()) {
				// an enqueued launch may still use the staging memory of this thread, or write what is copied now
				waitForPending(thread);
			}
			for (size_t i = 0; i < pointers.arrays.size(); ++i) {
				const auto& array = pointers.arrays[i];
				id<MTLBuffer> target = staging(thread, i, array.bytes());
				if (array.copyIn) {
					std::memcpy(target.contents, reinterpret_cast<const void*>(array.begin), array.bytes());
				}
			}

			id<MTLCommandBuffer> commands = [queue_ commandBuffer];
			id<MTLComputeCommandEncoder> encoder = [commands computeCommandEncoder];
			[encoder setComputePipelineState:(__bridge id<MTLComputePipelineState>) kernel.native];
			// the emitter gives every pointer a buffer index in order, and the values the one after them
			NSUInteger index = 0;
			bool values = false;
			for (size_t i = 0; i < kernel.params.size(); ++i) {
				if (!kernel.params[i].pointer) {
					values = true;
					continue;
				}
				const auto address = static_cast<uintptr_t>(l.argv[i]);
				if (const int a = pointers.arrayOf[i]; a >= 0) {
					const auto n = static_cast<size_t>(a);
					[encoder setBuffer:thread.staging[n] offset:address - pointers.arrays[n].begin atIndex:index];
				} else {
					const auto place = find(reinterpret_cast<const void*>(address));
					[encoder setBuffer:place.buffer offset:place.offset atIndex:index];
				}
				++index;
			}
			if (values) {
				[encoder setBytes:l.argv length:8 * kernel.params.size() atIndex:index];
			}
			[encoder dispatchThreadgroups:MTLSizeMake(l.grid.x, l.grid.y, l.grid.z)
			        threadsPerThreadgroup:MTLSizeMake(l.block.x, l.block.y, l.block.z)];
			[encoder endEncoding];
			[commands commit];
			thread.pending.push_back({kernel.name, commands, kernel.timed});
			if (l.async && pointers.arrays.empty()) {
				dropFinished(thread);
				return;
			}
			waitForPending(thread);
			for (size_t i = 0; i < pointers.arrays.size(); ++i) {
				const auto& array = pointers.arrays[i];
				if (array.copyOut) {
					std::memcpy(reinterpret_cast<void*>(array.begin), thread.staging[i].contents, array.bytes());
				}
			}
		}
	}

	void synchronize() override {
		@autoreleasepool {
			waitForPending(threadState());
		}
	}

	void* allocate(size_t bytes, bool) override {
		// The memory of Apple GPUs is the memory of the host: one shared buffer is both, and its address on the host
		// names it in a launch.
		@autoreleasepool {
			id<MTLBuffer> buffer = [device_ newBufferWithLength:bytes options:MTLResourceStorageModeShared];
			if (buffer == nil) {
				throw GPUException("allocation of " + std::to_string(bytes) + " bytes of Metal memory failed");
			}
			std::unique_lock lock(mutex_);
			buffers_[reinterpret_cast<uintptr_t>(buffer.contents)] = buffer;
			return buffer.contents;
		}
	}
	void release(void* pointer, bool) noexcept override {
		// a command buffer retains the buffers it uses until it completes
		@autoreleasepool {
			std::unique_lock lock(mutex_);
			buffers_.erase(reinterpret_cast<uintptr_t>(pointer));
		}
	}
	void copyToDevice(void* target, const void* source, size_t bytes) override {
		synchronize(); // a launch this thread enqueued reads the old contents
		std::memcpy(target, source, bytes);
	}
	void copyToHost(void* target, const void* source, size_t bytes) override {
		synchronize();
		std::memcpy(target, source, bytes);
	}

private:
	struct Place {
		id<MTLBuffer> buffer = nil;
		NSUInteger offset = 0;
	};
	/// The buffer that contains an address; nil if none does.
	Place find(const void* pointer) const {
		const auto address = reinterpret_cast<uintptr_t>(pointer);
		std::shared_lock lock(mutex_);
		auto it = buffers_.upper_bound(address);
		if (address == 0 || it == buffers_.begin()) {
			return {};
		}
		--it;
		const auto offset = address - it->first;
		return offset < it->second.length ? Place {it->second, offset} : Place {};
	}

	ThreadState& threadState() const {
		thread_local ThreadState state;
		return state;
	}

	/// Waits for the launches of the thread and raises the first error.
	static void waitForPending(ThreadState& thread) {
		if (thread.pending.empty()) {
			return;
		}
		[thread.pending.back().commands waitUntilCompleted]; // they run in the order of the queue
		std::string message;
		for (const auto& launch : thread.pending) {
			[launch.commands waitUntilCompleted];
			if (launch.commands.status != MTLCommandBufferStatusError) {
				recordTime(launch);
			} else if (message.empty()) {
				message = "kernel '" + launch.kernel + "' failed: " + text(launch.commands.error);
			}
		}
		thread.pending.clear();
		if (!message.empty()) {
			throw GPUException(message);
		}
	}
	/// A thread that launches often and synchronizes rarely does not keep every command buffer.
	static void dropFinished(ThreadState& thread) {
		std::erase_if(thread.pending, [](const auto& launch) {
			if (launch.commands.status != MTLCommandBufferStatusCompleted) {
				return false;
			}
			recordTime(launch);
			return true;
		});
	}
	/// Metal measures every command buffer, and each holds one kernel.
	static void recordTime(const ThreadState::Pending& launch) {
		if (launch.timed) {
			recordKernelTime(launch.commands.GPUEndTime - launch.commands.GPUStartTime);
		}
	}

	id<MTLBuffer> staging(ThreadState& thread, size_t index, size_t bytes) const {
		if (thread.staging.size() <= index) {
			thread.staging.resize(index + 1);
		}
		if (thread.staging[index] == nil || thread.staging[index].length < bytes) {
			thread.staging[index] = [device_ newBufferWithLength:bytes options:MTLResourceStorageModeShared];
			if (thread.staging[index] == nil) {
				throw GPUException("allocation of " + std::to_string(bytes) + " bytes for a host array failed");
			}
		}
		return thread.staging[index];
	}

	id<MTLDevice> device_;
	id<MTLCommandQueue> queue_;
	DeviceInfo info_;
	mutable std::shared_mutex mutex_;
	std::map<uintptr_t, id<MTLBuffer>> buffers_;
};

} // namespace

std::unique_ptr<Device> makeMetalDevice(std::string& why) {
	@autoreleasepool {
		id<MTLDevice> device = MTLCreateSystemDefaultDevice();
		if (device == nil) {
			why = "this Mac offers no Metal device to the process";
			return nullptr;
		}
		return std::make_unique<MetalDevice>(device);
	}
}

} // namespace nautilus::gpu::runtime
