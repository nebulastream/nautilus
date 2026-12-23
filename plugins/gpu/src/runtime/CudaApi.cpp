#include "runtime/CudaApi.hpp"
#include "nautilus/gpu/runtime.hpp"
#include <algorithm>
#include <dlfcn.h>
#include <vector>

namespace nautilus::gpu::cuda {

namespace {

template <typename Api>
struct Loaded {
	Api api;
	bool available = false;
	std::string why;
};

void* openFirst(std::initializer_list<const char*> names, std::string& why) {
	for (const auto* name : names) {
		// never closed: the libraries register handlers that run when the process ends
		if (void* library = dlopen(name, RTLD_NOW | RTLD_LOCAL)) {
			return library;
		}
	}
	why = std::string("cannot load ") + *names.begin();
	return nullptr;
}

template <typename F>
void bind(void* library, const char* symbol, F& function, std::string& why) {
	function = reinterpret_cast<F>(dlsym(library, symbol));
	if (function == nullptr && why.empty()) {
		why = std::string("the library has no ") + symbol;
	}
}

} // namespace

const DriverApi* driver(std::string& why) {
	static const auto* loaded = [] {
		auto* result = new Loaded<DriverApi>();
		if (void* library = openFirst({"libcuda.so.1", "libcuda.so"}, result->why)) {
#define NAUTILUS_CUDA_BIND(member, symbol, parameters) bind(library, symbol, result->api.member, result->why);
			NAUTILUS_CUDA_FUNCTIONS(NAUTILUS_CUDA_BIND)
#undef NAUTILUS_CUDA_BIND
			result->available = result->why.empty();
		} else {
			result->why += " (no NVIDIA driver)";
		}
		return result;
	}();
	why = loaded->why;
	return loaded->available ? &loaded->api : nullptr;
}

const CompilerApi* compiler(std::string& why) {
	static const auto* loaded = [] {
		auto* result = new Loaded<CompilerApi>();
		if (void* library =
		        openFirst({"libnvrtc.so", "libnvrtc.so.13", "libnvrtc.so.12", "libnvrtc.so.11.2"}, result->why)) {
#define NAUTILUS_NVRTC_BIND(type, member, symbol, parameters) bind(library, symbol, result->api.member, result->why);
			NAUTILUS_NVRTC_FUNCTIONS(NAUTILUS_NVRTC_BIND)
#undef NAUTILUS_NVRTC_BIND
			result->available = result->why.empty();
		} else {
			result->why += " (install the CUDA toolkit, or put its lib directory on LD_LIBRARY_PATH)";
		}
		return result;
	}();
	why = loaded->why;
	return loaded->available ? &loaded->api : nullptr;
}

std::string compileToPtx(const CompilerApi& nvrtc, const std::string& source, int capability, bool fastMath) {
	int count = 0;
	std::vector<int> known;
	if (nvrtc.getNumSupportedArchs(&count) == SUCCESS && count > 0) {
		known.resize(static_cast<size_t>(count));
		if (nvrtc.getSupportedArchs(known.data()) != SUCCESS) {
			known.clear();
		}
	}
	// PTX of an older architecture runs on a newer device, so a GPU younger than the toolkit works
	int target = 0;
	for (int arch : known) {
		target = arch <= capability ? std::max(target, arch) : target;
	}
	target = target != 0 ? target : capability;

	const auto architecture = "--gpu-architecture=compute_" + std::to_string(target);
	std::vector<const char*> options {architecture.c_str(), "--std=c++17"};
	// a contracted multiply-add rounds once: without fast math every device computes what the host computes
	options.push_back(fastMath ? "--use_fast_math" : "--fmad=false");

	Program program = nullptr;
	auto check = [&](Result result, const char* what) {
		if (result != SUCCESS) {
			std::string message = std::string("NVRTC: ") + what + ": " + nvrtc.getErrorString(result);
			if (program != nullptr) {
				nvrtc.destroyProgram(&program);
			}
			throw GPUCompileError(message, source);
		}
	};
	check(nvrtc.createProgram(&program, source.c_str(), "nautilus.cu", 0, nullptr, nullptr), "create program");
	const auto compiled = nvrtc.compileProgram(program, static_cast<int>(options.size()), options.data());
	std::string log;
	size_t size = 0;
	if (nvrtc.getProgramLogSize(program, &size) == SUCCESS && size > 1) {
		log.resize(size);
		nvrtc.getProgramLog(program, log.data());
		log.resize(size - 1); // the size includes the terminating 0
	}
	if (compiled != SUCCESS) {
		nvrtc.destroyProgram(&program);
		throw GPUCompileError(
		    std::string("NVRTC rejected the device code: ") + nvrtc.getErrorString(compiled) + "\n" + log, source, log);
	}
	std::string ptx;
	check(nvrtc.getPtxSize(program, &size), "PTX size");
	ptx.resize(size);
	check(nvrtc.getPtx(program, ptx.data()), "PTX");
	ptx.resize(size - 1);
	nvrtc.destroyProgram(&program);
	return ptx;
}

} // namespace nautilus::gpu::cuda
