#pragma once

#include "nautilus/gpu/intrinsic_targets.hpp"
#include "runtime/CudaApi.hpp"
#include "runtime/Device.hpp"
#include "runtime/Emulator.hpp"
#include "runtime/HostArrays.hpp"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <new>
#include <sstream>
#include <string>
#include <unistd.h>

namespace nautilus::gpu::testing {

/// A CUDA or Metal device for tests: it compiles the source the plugin generated for the device with the host's
/// compiler (with `test/shim` in place of the device's library) and runs it on the grid emulator. What it does not test
/// is the driver, and how the vendor's compiler reads the source. The engine uses a device from several threads, so
/// this one can be, too.
class SourceDevice : public runtime::Device {
public:
	explicit SourceDevice(DeviceKind kind) : kind_(kind) {
	}

	DeviceInfo info() const override {
		return {kind_, "host compiler", 0, 1024, 32768};
	}
	std::string toolchain() const override {
		return toolchain_;
	}
	void setToolchain(std::string toolchain) {
		toolchain_ = std::move(toolchain);
	}

	std::shared_ptr<runtime::DeviceModule> load(const runtime::DeviceSource& source) override {
		// The runtime locks per kernel, so loads of different kernels overlap: each one removes only its own directory.
		static std::atomic<unsigned> loads = 0;
		const auto directory = std::filesystem::temp_directory_path() /
		                       ("nautilus-gpu-" + std::to_string(getpid()) + "-" + std::to_string(++loads));
		std::filesystem::create_directories(directory);
		const auto base = (directory / "module").string();
		// a directory for this call alone: another thread may be compiling, and removing its files, at the same time
		static std::atomic<unsigned> modules {0};
		const auto directory = std::filesystem::temp_directory_path() /
		                       ("nautilus-gpu-" + std::to_string(getpid()) + "-" + std::to_string(++modules));
		std::filesystem::create_directories(directory);
		const auto base = (directory / "kernels").string();
		{
			std::ofstream file(base + ".cpp");
			file << translate(source);
		}
		// -fsigned-char: the char of MSL has a sign, that of the host's compiler has none on ARM Linux
		const std::string command =
		    std::string("\"") + NAUTILUS_GPU_TEST_CXX +
		    "\" -std=c++17 -O1 -fsigned-char -ffp-contract=off -fno-strict-aliasing -w -shared -fPIC "
#ifdef __APPLE__
		    "-undefined dynamic_lookup "
#endif
		    "-I\"" NAUTILUS_GPU_TEST_SHIM "\" \"" +
		    base + ".cpp\" -o \"" + base + ".so\" 2> \"" + base + ".log\"";
		if (std::system(command.c_str()) != 0) {
			std::ifstream file(base + ".log");
			std::stringstream log;
			log << file.rdbuf();
			std::filesystem::remove_all(directory);
			throw GPUCompileError("the host compiler rejected the device code:\n" + log.str() + source.source,
			                      source.source, log.str());
		}
		auto module = std::make_shared<Module>();
		module->library = dlopen((base + ".so").c_str(), RTLD_NOW | RTLD_LOCAL);
		const std::string error = module->library == nullptr ? dlerror() : "";
		std::filesystem::remove_all(directory);
		if (module->library == nullptr) {
			throw GPUException(error);
		}
		for (const auto& entry : source.kernels) {
			auto kernel = std::make_unique<runtime::Kernel>(entry.kernel);
			kernel->device = this;
			kernel->kind = kind_;
			kernel->maxThreadsPerBlock = 1024;
			kernel->native = dlsym(module->library, ("naut_entry_" + entry.symbol).c_str());
			module->kernels.push_back(std::move(kernel));
		}
		return module;
	}

	void launch(const runtime::Launch& l) override {
		const auto& kernel = *l.kernel;
		const auto pointers = runtime::resolvePointers(l, [&](const void* p) { return owns(p); });
		std::vector<std::vector<std::byte>> staging;
		for (const auto& array : pointers.arrays) {
			const auto* begin = reinterpret_cast<const std::byte*>(array.begin);
			if (array.copyIn) {
				staging.emplace_back(begin, begin + array.bytes());
			} else {
				staging.emplace_back(array.bytes(), std::byte {0xA5}); // what the kernel does not write shows
			}
		}
		std::vector<uint64_t> argv(l.argv, l.argv + kernel.params.size());
		for (size_t i = 0; i < argv.size(); ++i) {
			if (const int a = pointers.arrayOf[i]; a >= 0) {
				const auto n = static_cast<size_t>(a);
				argv[i] = reinterpret_cast<uintptr_t>(staging[n].data()) + (argv[i] - pointers.arrays[n].begin);
			}
		}
		const auto entry = reinterpret_cast<void (*)(uint64_t*)>(kernel.native);
		runtime::runGrid(kernel.name, l.grid, l.block, 0, kernel.interleaves, [&] { entry(argv.data()); });
		for (size_t i = 0; i < staging.size(); ++i) {
			if (pointers.arrays[i].copyOut) {
				std::memcpy(reinterpret_cast<void*>(pointers.arrays[i].begin), staging[i].data(), staging[i].size());
			}
		}
	}
	void synchronize() override {
	}

	void* allocate(size_t bytes, bool) override {
		auto* pointer = ::operator new(bytes, std::align_val_t {64});
		std::scoped_lock lock(mutex_);
		allocations_[reinterpret_cast<uintptr_t>(pointer)] = bytes;
		return pointer;
	}
	void release(void* pointer, bool) noexcept override {
		{
			std::scoped_lock lock(mutex_);
			allocations_.erase(reinterpret_cast<uintptr_t>(pointer));
		}
		::operator delete(pointer, std::align_val_t {64});
	}
	void copyToDevice(void* target, const void* source, size_t bytes) override {
		std::memcpy(target, source, bytes);
	}
	void copyToHost(void* target, const void* source, size_t bytes) override {
		std::memcpy(target, source, bytes);
	}

private:
	struct Module final : runtime::DeviceModule {
		~Module() override {
			if (library != nullptr) {
				dlclose(library);
			}
		}
		void* library = nullptr;
	};

	bool owns(const void* pointer) const {
		const auto address = reinterpret_cast<uintptr_t>(pointer);
		std::scoped_lock lock(mutex_);
		auto it = allocations_.upper_bound(address);
		return it != allocations_.begin() && address - std::prev(it)->first < std::prev(it)->second;
	}

	static void replaceAll(std::string& text, const std::string& what, const std::string& by) {
		for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + by.size())) {
			text.replace(at, what.size(), by);
		}
	}

	/// The source as C++ for the host, with an entry point per kernel that takes the slots of a launch.
	std::string translate(const runtime::DeviceSource& source) const {
		std::string text = source.source;
		if (kind_ == DeviceKind::Cuda) {
			replaceAll(text, "asm(\"mov.u32 %0, %%laneid;\" : \"=r\"(lane));", "lane = nautilus_gpu_lane_idx();");
			text = "#include \"cuda_host.hpp\"\n" + text;
			for (const auto& entry : source.kernels) {
				text += "extern \"C\" void naut_entry_" + entry.symbol + "(uint64_t* argv) { naut_call(" +
				        entry.symbol + ", argv); }\n";
			}
			return text;
		}
		// the blocks run one after the other, so a static variable is the memory of a block
		replaceAll(text, "\tthreadgroup ulong2 naut_shared", "\tstatic threadgroup ulong2 naut_shared");
		text += "extern \"C\" {\n";
		for (const char* name : {"thread_idx", "block_idx", "block_dim", "grid_dim"}) {
			for (const char* axis : {"_x", "_y", "_z"}) {
				text += std::string("uint nautilus_gpu_") + name + axis + "();\n";
			}
		}
		text += "uint nautilus_gpu_lane_idx();\n";
		for (const auto& entry : source.kernels) {
			text += "void naut_entry_" + entry.symbol + "(uint64_t* argv) {\n\t" + entry.symbol + "(";
			bool values = false;
			for (size_t i = 0; i < entry.kernel.params.size(); ++i) {
				if (entry.kernel.params[i].pointer) {
					text += "(device u8*)argv[" + std::to_string(i) + "], ";
				} else {
					values = true;
				}
			}
			text += values ? "(constant u8*)argv" : "";
			text += values ? ", " : "";
			for (const char* name : {"thread_idx", "block_idx", "block_dim", "grid_dim"}) {
				const auto prefix = std::string("nautilus_gpu_") + name;
				text += "uint3 {" + prefix + "_x(), " + prefix + "_y(), " + prefix + "_z()}, ";
			}
			text += "nautilus_gpu_lane_idx(), 32u);\n}\n";
		}
		return text + "}\n";
	}

	DeviceKind kind_;
	std::string toolchain_ = "host";
	mutable std::mutex mutex_;
	std::map<uintptr_t, size_t> allocations_;
};

/// The source device for CUDA that also compiles every source with NVRTC, if there is one: the way the real compiler
/// reads it.
class CheckedCudaDevice final : public SourceDevice {
public:
	/// `nvrtc` may be null.
	explicit CheckedCudaDevice(const cuda::CompilerApi* nvrtc) : SourceDevice(DeviceKind::Cuda), nvrtc_(nvrtc) {
	}
	std::shared_ptr<runtime::DeviceModule> load(const runtime::DeviceSource& source) override {
		if (nvrtc_ != nullptr) {
			(void) cuda::compileToPtx(*nvrtc_, source.source, 75, source.fastMath);
		}
		return SourceDevice::load(source);
	}

private:
	const cuda::CompilerApi* nvrtc_;
};

} // namespace nautilus::gpu::testing
