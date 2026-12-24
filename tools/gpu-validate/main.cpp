#include "DirectDispatch.hpp"
#include "Kernels.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/gpu/memory.hpp"
#include "nautilus/gpu/runtime.hpp"
#include "runtime/Device.hpp"
#ifdef NAUTILUS_GPU_TEST_CXX
#include "common/SourceDevice.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

// nautilus-gpu-benchmark: the benchmarks of tools/gpu-validate, one JSON object on stdout. See usage().
//
// --dry-run runs everything on the host, small, to check the kernels and the tool. Such a run says nothing about a
// GPU, so it measures nothing: its output has no times.
using namespace nautilus;
using namespace nautilus::gpu;

namespace {

int usage() {
	std::fprintf(stderr, "usage: nautilus-gpu-benchmark --device cuda|metal [--elements N] [--rounds N]\n"
	                     "       nautilus-gpu-benchmark --dry-run --device cuda|metal|cpu|emulator\n"
	                     "A dry run needs no GPU: cuda and metal are then the sources compiled for the host.\n");
	return 2;
}

std::string jsonString(std::string_view text) {
	std::string out = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			out += '\\';
			out += c;
		} else {
			out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
		}
	}
	return out + "\"";
}

double median(std::vector<double> values) {
	std::sort(values.begin(), values.end());
	const auto n = values.size();
	return n % 2 != 0 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2;
}

std::string summary(const std::vector<double>& values) {
	char text[128];
	std::snprintf(text, sizeof(text), "{\"median\":%.6g,\"min\":%.6g,\"max\":%.6g}", median(values),
	              *std::min_element(values.begin(), values.end()), *std::max_element(values.begin(), values.end()));
	return text;
}

/// Stands in front of the device to keep the modules the engine loads, whose kernels the direct dispatch runs.
class Recorder final : public runtime::Device {
public:
	explicit Recorder(runtime::Device& device) : device_(device) {
	}
	std::shared_ptr<runtime::DeviceModule> load(const runtime::DeviceSource& source) override {
		return last = device_.load(source);
	}
	DeviceInfo info() const override {
		return device_.info();
	}
	std::string toolchain() const override {
		return device_.toolchain();
	}
	void launch(const runtime::Launch& launch) override {
		device_.launch(launch);
	}
	void synchronize() override {
		device_.synchronize();
	}
	void* allocate(size_t bytes, bool managed) override {
		return device_.allocate(bytes, managed);
	}
	void release(void* pointer, bool managed) noexcept override {
		device_.release(pointer, managed);
	}
	void copyToDevice(void* target, const void* source, size_t bytes) override {
		device_.copyToDevice(target, source, bytes);
	}
	void copyToHost(void* target, const void* source, size_t bytes) override {
		device_.copyToHost(target, source, bytes);
	}
	std::shared_ptr<runtime::DeviceModule> last;

private:
	runtime::Device& device_;
};

/// The hand-written kernels of the device, launched through the same runtime as the generated ones, so that the
/// comparison is one of device code.
class HandWritten {
public:
	HandWritten(runtime::Device& device, const std::string& path) {
		std::ifstream file(path);
		std::stringstream text;
		text << file.rdbuf();
		if (!file) {
			throw std::runtime_error("cannot read " + path);
		}
		runtime::DeviceSource source;
		source.source = text.str();
		const runtime::Kernel::Param p {true, 8}, v {false, 4};
		add(source, "vecAdd", {p, p, p, v});
		add(source, "saxpy", {p, p, v, v});
		add(source, "scanBlocks", {p, p, p, v}, true);
		add(source, "addOffsets", {p, p, v});
		add(source, "reduction", {p, p, v, v}, true);
		add(source, "filterAggregate", {p, p, p, p, p, v, v}, true);
		module_ = device.load(source);
	}

	template <typename... Args>
	void launch(const char* name, uint32_t blocks, Args... args) const {
		const auto kernel = std::find_if(module_->kernels.begin(), module_->kernels.end(),
		                                 [&](const auto& k) { return k->name == name; });
		uint64_t argv[sizeof...(Args)] = {};
		size_t i = 0;
		(std::memcpy(&argv[i++], &args, sizeof(Args)), ...);
		runtime::Launch launch;
		launch.kernel = kernel->get();
		launch.grid = {blocks, 1, 1};
		launch.block = {validate::BLOCK, 1, 1};
		launch.argv = argv;
		(*kernel)->device->launch(launch);
	}

private:
	static void add(runtime::DeviceSource& source, const char* name, std::vector<runtime::Kernel::Param> params,
	                bool interleaves = false) {
		runtime::Kernel kernel;
		kernel.name = name;
		kernel.params = std::move(params);
		kernel.interleaves = interleaves;
		kernel.timed = true;
		source.kernels.push_back({name, kernel});
	}
	std::shared_ptr<runtime::DeviceModule> module_;
};

struct Benchmark {
	std::string name;
	uint64_t bytes = 0; ///< read and written by one run
	std::shared_ptr<engine::CompiledModule> module;
	std::function<void()> reset, generated, handWritten;
	/// Whether the last run left the right results.
	std::function<bool()> correct;
};

struct Settings {
	DeviceKind kind = DeviceKind::Cpu;
	bool dryRun = false;
	uint32_t elements = 1u << 24;
	uint32_t rounds = 30;
};

constexpr uint32_t WARM_UP = 3;

uint32_t blocksFor(uint32_t n) {
	return n / validate::BLOCK + (n % validate::BLOCK != 0 ? 1 : 0);
}

/// The input: small integers in the floats, so that every sum is exact.
template <typename T, typename Value>
std::vector<T> generate(uint32_t n, Value&& value) {
	std::vector<T> data(n);
	uint64_t state = 0x9E3779B97F4A7C15ull;
	for (auto& x : data) {
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		x = static_cast<T>(value(static_cast<uint32_t>(state >> 33)));
	}
	return data;
}

template <typename... Raw>
auto compile(engine::NautilusEngine& engine, const char* name, void (*function)(val<Raw>...)) {
	auto module = engine.createModule(name);
	module.registerFunction("run", function); // the kernels have the name of the benchmark
	return std::make_shared<engine::CompiledModule>(module.compile());
}

/// The buffers live in the closures.
std::vector<Benchmark> makeBenchmarks(const Settings& settings, engine::NautilusEngine& engine,
                                      const std::shared_ptr<HandWritten>& hand) {
	const auto n = settings.elements;
	const auto kind = settings.kind;
	const auto blocks = blocksFor(n);
	const uint32_t reductionBlocks = std::min(blocks, validate::REDUCTION_BLOCKS);
	const uint32_t perBlock = (blocks + reductionBlocks - 1) / reductionBlocks * validate::BLOCK;
	std::vector<Benchmark> all;

	auto small = [](uint32_t r) {
		return static_cast<float>(r % 1000);
	};
	const auto x = generate<float>(n, small);
	const auto y = generate<float>(n, [&](uint32_t r) { return small(r >> 8); });
	auto dx = std::make_shared<DeviceBuffer<float>>(x, kind);
	auto dy = std::make_shared<DeviceBuffer<float>>(y, kind);
	auto out = std::make_shared<DeviceBuffer<float>>(n, kind);
	{
		auto module = compile(engine, "vecAdd", validate::vecAdd);
		auto f = module->getFunction<void(const float*, const float*, float*, uint32_t)>("run");
		all.push_back({"vecAdd", 12ull * n, module, [out, n] { out->copyFrom(std::vector<float>(n, -1.0f)); },
		               [=]() mutable { f(dx->get(), dy->get(), out->get(), n); },
		               [=] { hand->launch("vecAdd", blocks, dx->get(), dy->get(), out->get(), n); },
		               [=] {
			               const auto z = out->toVector();
			               for (uint32_t i = 0; i < n; ++i) {
				               if (z[i] != x[i] + y[i]) {
					               return false;
				               }
			               }
			               return true;
		               }});
	}
	{
		auto module = compile(engine, "saxpy", validate::saxpy);
		auto f = module->getFunction<void(const float*, float*, float, uint32_t)>("run");
		all.push_back({"saxpy", 12ull * n, module, [out, y] { out->copyFrom(y); },
		               [=]() mutable { f(dx->get(), out->get(), 2.0f, n); },
		               [=] { hand->launch("saxpy", blocks, dx->get(), out->get(), 2.0f, n); },
		               [=] {
			               const auto z = out->toVector();
			               for (uint32_t i = 0; i < n; ++i) {
				               if (z[i] != 2.0f * x[i] + y[i]) {
					               return false;
				               }
			               }
			               return true;
		               }});
	}
	const auto integers = generate<uint32_t>(n, [](uint32_t r) { return r; });
	auto in = std::make_shared<DeviceBuffer<uint32_t>>(integers, kind);
	{
		auto module = compile(engine, "prefixSum", validate::prefixSum);
		auto f = module->getFunction<void(const uint32_t*, uint32_t*, uint32_t*, uint32_t)>("run");
		auto prefix = std::make_shared<DeviceBuffer<uint32_t>>(n, kind);
		const uint32_t n1 = blocks, n2 = blocksFor(n1), n3 = blocksFor(n2);
		auto sums = std::make_shared<DeviceBuffer<uint32_t>>(n1 + n2 + n3, kind);
		all.push_back({"prefixSum", 8ull * n, module, [prefix, n] { prefix->copyFrom(std::vector<uint32_t>(n, 0)); },
		               [=]() mutable { f(in->get(), prefix->get(), sums->get(), n); },
		               [=] {
			               auto *level1 = sums->get(), *level2 = level1 + n1, *level3 = level2 + n2;
			               hand->launch("scanBlocks", n1, in->get(), prefix->get(), level1, n);
			               hand->launch("scanBlocks", n2, level1, level1, level2, n1);
			               hand->launch("scanBlocks", n3, level2, level2, level3, n2);
			               hand->launch("addOffsets", n2, level1, level2, n1);
			               hand->launch("addOffsets", n1, prefix->get(), level1, n);
		               },
		               [=] {
			               std::vector<uint32_t> expected(n);
			               std::partial_sum(integers.begin(), integers.end(), expected.begin());
			               return prefix->toVector() == expected;
		               }});
	}
	{
		auto module = compile(engine, "reduction", validate::reduction);
		auto f = module->getFunction<void(const uint32_t*, uint32_t*, uint32_t, uint32_t, uint32_t)>("run");
		auto results = std::make_shared<DeviceBuffer<uint32_t>>(reductionBlocks, kind);
		const auto expected = std::accumulate(integers.begin(), integers.end(), 0u);
		all.push_back({"reduction", 4ull * n, module,
		               [=] { results->copyFrom(std::vector<uint32_t>(reductionBlocks, 0)); },
		               [=]() mutable { f(in->get(), results->get(), n, perBlock, reductionBlocks); },
		               [=] { hand->launch("reduction", reductionBlocks, in->get(), results->get(), n, perBlock); },
		               [=] {
			               const auto sums = results->toVector();
			               return std::accumulate(sums.begin(), sums.end(), 0u) == expected;
		               }});
	}
	{
		const auto shipdate = generate<int32_t>(n, [](uint32_t r) { return 8036 + r % 2526; });
		const auto discount = generate<int32_t>(n, [](uint32_t r) { return (r >> 5) % 11; });
		const auto quantity = generate<int32_t>(n, [](uint32_t r) { return 1 + (r >> 9) % 50; });
		const auto price = generate<int32_t>(n, [](uint32_t r) { return 90000 + (r >> 3) % 10000000; });
		int64_t expected = 0;
		for (uint32_t i = 0; i < n; ++i) {
			if (shipdate[i] >= 8766 && shipdate[i] < 9131 && discount[i] >= 5 && discount[i] <= 7 && quantity[i] < 24) {
				expected += int64_t(price[i]) * discount[i];
			}
		}
		auto module = compile(engine, "filterAggregate", validate::filterAggregate);
		auto f = module->getFunction<void(const int32_t*, const int32_t*, const int32_t*, const int32_t*, int64_t*,
		                                  uint32_t, uint32_t, uint32_t)>("run");
		auto columns = std::make_shared<std::vector<DeviceBuffer<int32_t>>>();
		for (const auto* column : {&shipdate, &discount, &quantity, &price}) {
			columns->emplace_back(*column, kind);
		}
		auto results = std::make_shared<DeviceBuffer<int64_t>>(reductionBlocks, kind);
		auto column = [columns](size_t i) {
			return static_cast<const int32_t*>((*columns)[i].get());
		};
		all.push_back({"filterAggregate", 16ull * n, module,
		               [=] { results->copyFrom(std::vector<int64_t>(reductionBlocks, 0)); },
		               [=]() mutable {
			               f(column(0), column(1), column(2), column(3), results->get(), n, perBlock, reductionBlocks);
		               },
		               [=] {
			               hand->launch("filterAggregate", reductionBlocks, column(0), column(1), column(2), column(3),
			                            results->get(), n, perBlock);
		               },
		               [=] {
			               const auto sums = results->toVector();
			               return std::accumulate(sums.begin(), sums.end(), int64_t(0)) == expected;
		               }});
	}
	return all;
}

bool runAndCheck(const Benchmark& benchmark, const std::function<void()>& run) {
	benchmark.reset();
	run();
	return benchmark.correct();
}

double deviceMs(const std::function<void()>& run) {
	const auto before = gpu::statistics().kernelMs;
	run();
	return gpu::statistics().kernelMs - before;
}

NautilusKernelFunction touchKernel {"touch", [](val<uint32_t*> out) {
	                                    if (globalIdx_x() == 0u) {
		                                    out[0] = 1u;
	                                    }
                                    }};
void touch(val<uint32_t*> out) {
	launch(touchKernel, GridDim {1u}, BlockDim {validate::BLOCK}, out);
}

/// How long a launch takes from the traced function, and with the vendor's API alone: the same pipeline, one block.
std::string launchOverhead(const Settings& settings, engine::Options options, Recorder& recorder) {
	options.setOption("gpu.kernelTiming", false);
	engine::NautilusEngine engine(options);
	const auto module = compile(engine, "touch", touch);
	auto f = module->getFunction<void(uint32_t*)>("run");
	DeviceBuffer<uint32_t> out(std::vector<uint32_t> {0}, settings.kind);
	f(out.get());
	if (out.toVector()[0] != 1) {
		throw std::runtime_error("the launch benchmark is broken");
	}
	if (settings.dryRun) {
		return "{\"correct\":true}";
	}
	const auto direct = validate::makeDirectDispatch(*recorder.last->kernels.front(), validate::BLOCK);
	if (direct == nullptr) {
		throw std::runtime_error("this build has no direct dispatch for the device");
	}
	const auto microseconds = [](auto&& run) {
		constexpr uint32_t launches = 200;
		const auto start = std::chrono::steady_clock::now();
		for (uint32_t i = 0; i < launches; ++i) {
			run();
		}
		return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / launches;
	};
	std::vector<double> nautilus, vendor;
	for (uint32_t round = 0; round < WARM_UP + settings.rounds; ++round) {
		const double n = microseconds([&] { f(out.get()); });
		const double v = microseconds([&] { direct->run(); });
		if (round >= WARM_UP) {
			nautilus.push_back(n);
			vendor.push_back(v);
		}
	}
	return "{\"correct\":true,\"nautilusUs\":" + summary(nautilus) + ",\"directUs\":" + summary(vendor) + "}";
}

int run(const Settings& settings) {
	if (settings.dryRun) {
#ifdef NAUTILUS_GPU_TEST_CXX
		if (settings.kind == DeviceKind::Cuda) {
			std::string why;
			const auto* nvrtc = cuda::compiler(why);
			std::fprintf(stderr, "%s\n", nvrtc != nullptr ? "NVRTC compiles the kernels too" : "no NVRTC");
			runtime::replaceDevice(settings.kind, std::make_unique<gpu::testing::CheckedCudaDevice>(nvrtc));
		} else if (settings.kind == DeviceKind::Metal) {
			runtime::replaceDevice(settings.kind, std::make_unique<gpu::testing::SourceDevice>(settings.kind));
		}
#endif
	}
	auto& device = runtime::requireDevice(settings.kind);
	const auto info = device.info();
	auto recorderOwner = std::make_unique<Recorder>(device);
	auto& recorder = *recorderOwner;
	runtime::replaceDevice(settings.kind, std::move(recorderOwner));

	engine::Options options;
	options.setOption("gpu.device", std::string(deviceName(settings.kind)));
	options.setOption("gpu.kernelTiming", !settings.dryRun);
	// one tier: a promotion in the background would share the machine with the measurement
#if defined(ENABLE_ASMJIT_BACKEND)
	options.setOption("engine.backend", std::string("asmjit"));
#elif defined(ENABLE_TBC_BACKEND)
	options.setOption("engine.backend", std::string("tbc"));
#endif
	engine::NautilusEngine engine(options);

	std::shared_ptr<HandWritten> hand;
	if (settings.kind == DeviceKind::Cuda || settings.kind == DeviceKind::Metal) {
		const bool cuda = settings.kind == DeviceKind::Cuda;
		hand = std::make_shared<HandWritten>(device,
		                                     std::string(GPU_VALIDATE_DIR) + (cuda ? "/kernels.cu" : "/kernels.metal"));
	}

	std::string json = "{\"dryRun\":" + std::string(settings.dryRun ? "true" : "false") +
	                   ",\"device\":{\"kind\":" + jsonString(deviceName(settings.kind)) +
	                   ",\"name\":" + jsonString(info.name) + ",\"toolchain\":" + jsonString(device.toolchain()) +
	                   ",\"totalMemory\":" + std::to_string(info.totalMemory) + "}" +
	                   ",\"elements\":" + std::to_string(settings.elements) +
	                   ",\"rounds\":" + std::to_string(settings.dryRun ? 1 : settings.rounds) + ",\"benchmarks\":[";
	bool allCorrect = true;
	bool first = true;
	for (const auto& benchmark : makeBenchmarks(settings, engine, hand)) {
		std::fprintf(stderr, "%s\n", benchmark.name.c_str());
		const bool generatedCorrect = runAndCheck(benchmark, benchmark.generated);
		const bool handCorrect = hand == nullptr || runAndCheck(benchmark, benchmark.handWritten);
		allCorrect = allCorrect && generatedCorrect && handCorrect;
		json += std::string(first ? "" : ",") + "{\"name\":" + jsonString(benchmark.name) +
		        ",\"generatedCorrect\":" + (generatedCorrect ? "true" : "false") + ",\"handWrittenCorrect\":" +
		        (hand == nullptr ? "null"
		         : handCorrect   ? "true"
		                         : "false") +
		        ",\"kernels\":[";
		first = false;
		const auto report = benchmark.module->explain();
		for (size_t k = 0; k < report.kernels.size(); ++k) {
			json += std::string(k == 0 ? "" : ",") + "{\"name\":" + jsonString(report.kernels[k].name);
			for (const auto& [resource, value] : report.kernels[k].resources) {
				json += "," + jsonString(resource) + ":" + std::to_string(value);
			}
			json += "}";
		}
		json += "]";
		if (!settings.dryRun) {
			std::vector<double> generated, handWritten;
			for (uint32_t round = 0; round < WARM_UP + settings.rounds; ++round) {
				const double g = deviceMs(benchmark.generated);
				const double h = deviceMs(benchmark.handWritten);
				if (round >= WARM_UP) {
					generated.push_back(g);
					handWritten.push_back(h);
				}
			}
			char compileMs[32];
			const auto* value = benchmark.module->getStatistics()->find("gpu.compileMs");
			std::snprintf(compileMs, sizeof(compileMs), "%.6g", value != nullptr ? std::get<double>(*value) : 0.0);
			json += ",\"bytes\":" + std::to_string(benchmark.bytes) + ",\"compileMs\":" + compileMs +
			        ",\"generatedMs\":" + summary(generated) + ",\"handWrittenMs\":" + summary(handWritten);
		}
		json += "}";
	}
	std::fprintf(stderr, "launch\n");
	json += "],\"launch\":" + launchOverhead(settings, options, recorder) + "}";
	std::printf("%s\n", json.c_str());
	return allCorrect ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
	Settings settings;
	bool device = false, sized = false;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--dry-run") {
			settings.dryRun = true;
			continue;
		}
		if (i + 1 == argc) {
			return usage();
		}
		const std::string value = argv[++i];
		if (arg == "--device") {
			for (const auto kind : {DeviceKind::Cuda, DeviceKind::Metal, DeviceKind::Cpu, DeviceKind::Emulator}) {
				if (deviceName(kind) == value) {
					settings.kind = kind;
					device = true;
				}
			}
		} else if (arg == "--elements") {
			settings.elements = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
			sized = true;
		} else if (arg == "--rounds") {
			settings.rounds = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
		} else {
			return usage();
		}
	}
	const bool onHost = settings.kind == DeviceKind::Cpu || settings.kind == DeviceKind::Emulator;
	if (!device || (onHost && !settings.dryRun) || settings.rounds == 0) {
		return usage();
	}
	if (settings.dryRun && !sized) {
		settings.elements = 100'003; // three levels of sums, and a last block that is not full
	}
	if (settings.elements == 0 || settings.elements > 1u << 24) {
		std::fprintf(stderr, "1 to 2^24 elements: the prefix sum has three levels of 256\n");
		return 2;
	}
	try {
		return run(settings);
	} catch (const std::exception& e) {
		std::fprintf(stderr, "error: %s\n", e.what());
		return 1;
	}
}
