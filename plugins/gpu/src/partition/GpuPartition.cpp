#include "partition/GpuPartition.hpp"
#include "codegen/DeviceBuiltins.hpp"
#include "codegen/DeviceEmitter.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/nir/Hash.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include "partition/DeviceProgram.hpp"
#include "runtime/Device.hpp"
#include "runtime/Statistics.hpp"
#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <set>

namespace nautilus::gpu {

using nir::CalleeKind;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using passes::MInst;
using passes::MutableFunction;

namespace {

bool is(const MInst& mi, Op op) {
	return mi.inst.op == static_cast<uint16_t>(op);
}

bool runsOnHost(DeviceKind kind) {
	return kind == DeviceKind::Cpu || kind == DeviceKind::Emulator;
}

// operands of nautilus_gpu_launch in the list of the call, whose first word is the argument count
constexpr uint32_t KERNEL_ARGUMENT = 1, HOST_ENTRY_ARGUMENT = 2;

/// The kernels that the functions of a module launch.
class LaunchFinder {
public:
	LaunchFinder(const nir::Module& m, const std::vector<std::string>& intrinsics) : m_(m), intrinsics_(intrinsics) {
	}

	bool isLaunch(const MInst& mi) const {
		return is(mi, Op::Call) && codegen::isLaunch(intrinsics_[mi.inst.a]);
	}

	/// The function index of the kernel that `launch` in `fn` launches.
	uint32_t kernelOf(const MutableFunction& fn, const MInst& launch) const {
		std::vector<const MInst*> definitions(fn.nextUid, nullptr);
		std::vector<std::pair<uint32_t, uint32_t>> argument(fn.nextUid, {NONE, 0}); // block uid and position
		for (const auto& b : fn.blocks) {
			for (uint32_t i = 0; i < b.insts.size(); ++i) {
				definitions[b.insts[i].uid] = &b.insts[i];
				if (is(b.insts[i], Op::BlockArg)) {
					argument[b.insts[i].uid] = {b.uid, i};
				}
			}
		}
		std::set<uint32_t> kernels, visited;
		std::vector<Ref> work {launch.list[KERNEL_ARGUMENT]};
		bool unknown = false;
		while (!work.empty()) {
			const Ref r = work.back();
			work.pop_back();
			if (!nir::isValueRef(r) || definitions[r] == nullptr) {
				unknown = true;
				continue;
			}
			if (!visited.insert(r).second) {
				continue;
			}
			const auto& d = *definitions[r];
			if (is(d, Op::FuncAddr) && m_.callees[d.inst.a].kind == static_cast<uint8_t>(CalleeKind::Internal)) {
				kernels.insert(m_.callees[d.inst.a].target);
			} else if (is(d, Op::Cast) && d.inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
				work.push_back(d.inst.a);
			} else if (is(d, Op::BlockArg)) {
				const auto [block, position] = argument[r];
				bool entered = false;
				for (const auto& b : fn.blocks) {
					const auto& t = b.terminator();
					if (is(t, Op::Br) && t.inst.a == block) {
						work.push_back(t.list[1 + position]);
						entered = true;
					} else if (is(t, Op::CondBr)) {
						const auto trueCount = t.list[1];
						if (t.inst.b == block) {
							work.push_back(t.list[2 + position]);
							entered = true;
						}
						if (nir::condBrList(t.list).falseBlock() == block) {
							work.push_back(t.list[4 + trueCount + position]);
							entered = true;
						}
					}
				}
				unknown |= !entered; // a parameter of the function
			} else {
				unknown = true;
			}
		}
		if (unknown || kernels.size() != 1) {
			throw GPUCompileError("NAUT-G002: function '" + std::string(m_.name(fn.record.nameId)) +
			                      "' launches a kernel that is chosen at run time; launch each kernel in a branch of "
			                      "its own");
		}
		return *kernels.begin();
	}

private:
	const nir::Module& m_;
	const std::vector<std::string>& intrinsics_;
};

struct Launches {
	std::vector<MutableFunction> functions;                     ///< every function of the module
	std::map<std::pair<uint32_t, uint32_t>, uint32_t> launches; ///< function and call to the kernel's function
	std::vector<uint32_t> kernels;                              ///< each one once
};
Launches findLaunches(const nir::Module& m, const std::vector<std::string>& intrinsics) {
	const LaunchFinder finder(m, intrinsics);
	Launches result;
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		result.functions.push_back(passes::decode(m, f));
		for (const auto& block : result.functions.back().blocks) {
			for (const auto& mi : block.insts) {
				if (finder.isLaunch(mi)) {
					const auto kernel = finder.kernelOf(result.functions.back(), mi);
					result.launches[{f, mi.uid}] = kernel;
					if (std::find(result.kernels.begin(), result.kernels.end(), kernel) == result.kernels.end()) {
						result.kernels.push_back(kernel);
					}
				}
			}
		}
	}
	return result;
}

/// A name for a function of `m` that no other one has.
std::string uniqueName(const nir::Module& m, std::string name) {
	for (std::string candidate = name;;) {
		const bool taken = std::any_of(m.names.begin(), m.names.end(), [&](const nir::NameRecord& r) {
			return std::string_view(m.nameBytes.data() + r.offset, r.length) == candidate;
		});
		if (!taken) {
			return candidate;
		}
		candidate += '_';
	}
}

/// Kernels that the engine's backend compiles with the host code (`gpu.device=cpu` and `emulator`): a copy of the
/// device functions, whose divisions and shared arrays differ from the originals, and per kernel an entry function
/// that reads the arguments of a launch and calls it.
class HostKernels {
public:
	HostKernels(const nir::Module& in, const DeviceCode& code, nir::Module& out,
	            std::vector<MutableFunction>& functions)
	    : in_(in), out_(out), functions_(functions) {
		std::map<uint32_t, uint32_t> clone;
		for (auto f : code.functions()) {
			auto fn = code.lower(f, out);
			fn.record.nameId = out.internName(uniqueName(out, std::string(in.name(fn.record.nameId)) + "_device"));
			fn.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
			for (auto& block : fn.blocks) {
				for (auto& mi : block.insts) {
					if (is(mi, Op::Call) && out.callees[mi.inst.a].kind == static_cast<uint8_t>(CalleeKind::Internal)) {
						mi.inst.a = clone.at(out.callees[mi.inst.a].target); // callees come first
					}
				}
			}
			clone[f] = addFunction(std::move(fn));
		}
		for (const auto& kernel : code.kernels()) {
			entries_[kernel.function] = addEntry(kernel.function, clone.at(kernel.function));
		}
	}

	/// The callee index of the entry function of a kernel.
	[[nodiscard]] uint32_t entryOf(uint32_t kernel) const {
		return entries_.at(kernel);
	}

private:
	/// Returns the callee index of the new function.
	uint32_t addFunction(MutableFunction fn) {
		const nir::CalleeRecord callee {static_cast<uint8_t>(CalleeKind::Internal),
		                                {},
		                                static_cast<uint32_t>(functions_.size()),
		                                fn.record.signature,
		                                fn.record.attrs};
		functions_.push_back(std::move(fn));
		return out_.internCallee(callee);
	}

	uint32_t addEntry(uint32_t kernel, uint32_t callee) {
		const auto& record = in_.functions[kernel];
		const auto& signature = in_.signatures[record.signature];
		MutableFunction fn;
		fn.record.nameId = out_.internName(uniqueName(out_, std::string(in_.name(record.nameId)) + "_entry"));
		const nir::TypeWord parameter[] = {nir::makeTypeWord(TypeId::Ptr)};
		fn.record.signature = out_.internSignature(nir::makeTypeWord(TypeId::Void), parameter);
		fn.record.level = static_cast<uint8_t>(nir::Level::SSA);
		fn.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		fn.hasLocations = !functions_.empty() && functions_.front().hasLocations;
		fn.hasRegions = !functions_.empty() && functions_.front().hasRegions;
		passes::MBlock block;
		block.uid = fn.freshBlockUid();
		auto append = [&](Op op, TypeId type, uint32_t a, uint32_t b) -> MInst& {
			MInst mi;
			mi.inst = {static_cast<uint16_t>(op), static_cast<uint8_t>(type), 0, a, b, 0};
			mi.uid = fn.freshUid();
			block.insts.push_back(std::move(mi));
			return block.insts.back();
		};
		const auto argv = append(Op::BlockArg, TypeId::Ptr, 0, 0).uid;
		std::vector<uint32_t> list {signature.paramCount};
		for (uint32_t i = 0; i < signature.paramCount; ++i) {
			const auto offset = out_.consts.intern(TypeId::I64, nir::Provenance::Literal, 8ull * i);
			const auto address = i == 0 ? argv : append(Op::Add, TypeId::Ptr, argv, offset).uid;
			list.push_back(append(Op::Load, nir::typeOf(in_.paramType(signature, i)), address, 0).uid);
		}
		list.push_back(nir::NO_UNWIND);
		list.push_back(NONE);
		append(Op::Call, TypeId::Void, callee, 0).list = std::move(list);
		append(Op::Ret, TypeId::Void, NONE, 0);
		fn.blocks.push_back(std::move(block));
		return addFunction(std::move(fn));
	}

	const nir::Module& in_;
	nir::Module& out_;
	std::vector<MutableFunction>& functions_;
	std::map<uint32_t, uint32_t> entries_;
};

/// The compiled device modules of the process: the tiers of a module, and equal modules, share one.
class DeviceModuleCache {
public:
	/// The module of `key` and whether it was there.
	template <class Load>
	std::pair<std::shared_ptr<runtime::DeviceModule>, bool> get(const std::string& key, Load&& load) {
		std::shared_ptr<Entry> entry;
		{
			std::lock_guard lock(mutex_);
			if (entries_.size() >= sweepAt_) {
				std::erase_if(entries_,
				              [](const auto& e) { return e.second.use_count() == 1 && e.second->module.expired(); });
				sweepAt_ = std::max<size_t>(64, 2 * entries_.size());
			}
			auto& slot = entries_[key];
			if (slot == nullptr) {
				slot = std::make_shared<Entry>();
			}
			entry = slot;
		}
		// one thread compiles a module, the others that need it wait for it
		std::lock_guard lock(entry->mutex);
		if (auto module = entry->module.lock()) {
			runtime::counters().deviceCompileHits.fetch_add(1, std::memory_order_relaxed);
			return {module, true};
		}
		auto module = load();
		runtime::counters().deviceCompiles.fetch_add(1, std::memory_order_relaxed);
		entry->module = module;
		return {module, false};
	}

	static DeviceModuleCache& instance() {
		// never destroyed, like the devices: a compile may still run while static objects are destroyed
		static auto* cache = new DeviceModuleCache();
		return *cache;
	}

private:
	struct Entry {
		std::mutex mutex;
		std::weak_ptr<runtime::DeviceModule> module;
	};
	std::mutex mutex_;
	std::map<std::string, std::shared_ptr<Entry>> entries_;
	size_t sweepAt_ = 64;
};

/// What the options of the engine ask of every kernel, whatever device runs it.
void applyOptions(runtime::DeviceSource& source, const engine::Options& options) {
	const bool timed = options.getOptionOrDefault("gpu.kernelTiming", false);
	for (auto& entry : source.kernels) {
		entry.kernel.timed = timed;
	}
}

runtime::DeviceSource describeHostKernels(const DeviceCode& code) {
	runtime::DeviceSource source;
	for (const auto& k : code.kernels()) {
		runtime::DeviceSource::Entry entry;
		entry.kernel.name = k.name;
		entry.kernel.params = k.params;
		entry.kernel.sharedBytes = k.sharedBytes;
		entry.kernel.interleaves = k.interleaves;
		source.kernels.push_back(std::move(entry));
	}
	return source;
}

/// Kernels that were generated but not compiled (`gpu.codegenOnly`); a launch says so.
std::shared_ptr<runtime::DeviceModule> withoutDevice(const runtime::DeviceSource& source, DeviceKind kind) {
	auto module = std::make_shared<runtime::DeviceModule>();
	for (const auto& entry : source.kernels) {
		module->kernels.push_back(std::make_unique<runtime::Kernel>(entry.kernel));
		module->kernels.back()->kind = kind;
	}
	return module;
}

std::shared_ptr<runtime::DeviceModule> compileForDevice(const DeviceCode& code, DeviceKind kind,
                                                        const ext::PassEnvironment& env) {
	const auto& options = env.options;
	auto record = [&](const char* key, std::string value) {
		if (env.statistics != nullptr) {
			env.statistics->set(key, std::move(value));
		}
	};
	if (runsOnHost(kind)) {
		auto source = describeHostKernels(code);
		applyOptions(source, options);
		return runtime::requireDevice(kind).load(source);
	}
	const auto program = code.program();
	const bool fastMath = options.getOptionOrDefault("gpu.fastMath", false);
	const auto dialect = kind == DeviceKind::Cuda ? codegen::Dialect::Cuda : codegen::Dialect::Metal;
	if (env.dumps != nullptr) {
		env.dumps->dump("after_gpu_partition", "nir", [&] { return nir::printAnnotated(program.module); });
	}
	auto generate = [&] {
		auto source = codegen::emitDeviceSource(program, dialect, fastMath);
		applyOptions(source, options);
		if (const auto bytes = options.getOptionOrDefault("gpu.metal.bufferSize", 0);
		    kind == DeviceKind::Metal && bytes > 0) {
			static std::once_flag once;
			std::call_once(once, [] {
				log::warn(
				    "gpu.metal.bufferSize is deprecated: it copies the same number of bytes for every pointer. Use "
				    "gpu::DeviceBuffer, or gpu::hostBuffer(pointer, bytes)");
			});
			for (auto& entry : source.kernels) {
				entry.kernel.undeclaredHostBytes = static_cast<uint64_t>(bytes);
			}
		}
		return source;
	};
	auto dumpSource = [&](const runtime::DeviceSource& source) {
		if (env.dumps != nullptr) {
			env.dumps->dump("after_gpu_generation", kind == DeviceKind::Cuda ? "cu" : "metal",
			                [&] { return source.source; });
		}
	};
	if (options.getOptionOrDefault("gpu.codegenOnly", false)) {
		const auto source = generate();
		dumpSource(source);
		record("gpu.deviceModule", "generated");
		return withoutDevice(source, kind);
	}
	auto& device = runtime::requireDevice(kind);
	if (env.dumps != nullptr && env.dumps->shouldDump("after_gpu_generation")) {
		dumpSource(generate()); // a dump shows the source even if the compiled module is reused
	}
	const auto toolchain = device.toolchain();
	const auto key = nir::structuralHash(program.module, effectiveOptions({})).hex() + "/" +
	                 std::string(deviceName(kind)) + "/" + toolchain + (fastMath ? "/fast/" : "/") +
	                 (options.getOptionOrDefault("gpu.kernelTiming", false) ? "timed/" : "") +
	                 std::to_string(options.getOptionOrDefault("gpu.metal.bufferSize", 0));
	const auto [module, reused] = DeviceModuleCache::instance().get(key, [&] {
		const auto limit = device.info().maxSharedBytes;
		for (const auto& kernel : program.kernels) {
			if (limit != 0 && kernel.sharedBytes > limit) {
				deviceRuleViolated("NAUT-G006", kernel.name,
				                   "uses " + std::to_string(kernel.sharedBytes) +
				                       " bytes of shared memory; the device has " + std::to_string(limit));
			}
		}
		return device.load(generate());
	});
	record("gpu.toolchain", toolchain);
	record("gpu.deviceModule", reused ? "reused" : "compiled");
	return module;
}

/// The kernel of a compiled module by its name. Not by its position: a module that another one compiled, with the same
/// kernels, has them in the order in which that one launches them.
const runtime::Kernel* kernelNamed(const runtime::DeviceModule& module, std::string_view name) {
	for (const auto& kernel : module.kernels) {
		if (kernel->name == name) {
			return kernel.get();
		}
	}
	throw GPUException("the device module has no kernel '" + std::string(name) + "'");
}

/// `gpu.kernel.<n>.*`: what `explain()` lists. The name comes first.
void recordKernels(compiler::CompilationStatistics& statistics, const DeviceCode& code,
                   const runtime::DeviceModule& module) {
	size_t n = 0;
	for (const auto& k : code.kernels()) {
		const auto& kernel = *kernelNamed(module, k.name);
		const auto prefix = "gpu.kernel." + std::to_string(n++) + ".";
		statistics.set(prefix + "name", kernel.name);
		statistics.set(prefix + "sharedBytes", static_cast<int64_t>(kernel.sharedBytes));
		if (kernel.maxThreadsPerBlock != 0) {
			statistics.set(prefix + "maxThreadsPerBlock", static_cast<int64_t>(kernel.maxThreadsPerBlock));
		}
		for (const auto& [name, value] : kernel.resources) {
			statistics.set(prefix + name, value);
		}
	}
}

/// Removes what computed the address of a kernel for a launch and has no other use.
void removeUnusedAddresses(MutableFunction& fn) {
	for (bool changed = true; changed;) {
		changed = false;
		std::vector<char> used(fn.nextUid, 0);
		for (const auto& b : fn.blocks) {
			for (const auto& mi : b.insts) {
				passes::forEachValue(mi, [&](const Ref& r) {
					if (nir::isValueRef(r)) {
						used[r] = 1;
					}
				});
			}
		}
		for (auto& b : fn.blocks) {
			changed |= std::erase_if(b.insts, [&](const MInst& mi) {
				           return !used[mi.uid] && (is(mi, Op::FuncAddr) || is(mi, Op::Cast));
			           }) != 0;
		}
	}
}

} // namespace

std::string deviceSourceOf(const nir::Module& in, DeviceKind kind, const engine::Options& options) {
	const auto intrinsics = intrinsicsOfCallees(in, options);
	const auto launches = findLaunches(in, intrinsics);
	return codegen::emitDeviceSource(DeviceCode(in, launches.kernels, intrinsics).program(),
	                                 kind == DeviceKind::Metal ? codegen::Dialect::Metal : codegen::Dialect::Cuda,
	                                 options.getOptionOrDefault("gpu.fastMath", false))
	    .source;
}

std::optional<nir::Module> partition(const nir::Module& in, const ext::PassEnvironment& env) {
	const auto intrinsics = intrinsicsOfCallees(in, env.options);
	if (std::none_of(intrinsics.begin(), intrinsics.end(), codegen::isLaunch)) {
		return std::nullopt;
	}
	auto [functions, launches, kernels] = findLaunches(in, intrinsics);
	if (launches.empty()) {
		return std::nullopt;
	}

	// the deprecated `engine.backend=cuda` selects the device too
	const auto kind = env.backend == "cuda"    ? DeviceKind::Cuda
	                  : env.backend == "metal" ? DeviceKind::Metal
	                                           : runtime::deviceOfEngine(env.options);
	const auto start = std::chrono::steady_clock::now();
	const DeviceCode code(in, kernels, intrinsics);
	const auto module = compileForDevice(code, kind, env);
	if (env.statistics != nullptr) {
		const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
		env.statistics->set("gpu.device", std::string(deviceName(kind)));
		env.statistics->set("gpu.kernels", static_cast<int64_t>(kernels.size()));
		env.statistics->set("gpu.compileMs", elapsed.count());
		recordKernels(*env.statistics, code, *module);
	}
	if (env.resources == nullptr) {
		throw GPUException("the pass 'gpu.partition' needs an executable that owns the kernels");
	}
	env.resources->push_back(module);

	auto out = passes::copyForRewrite(in);
	const auto hostFunctions = functions.size();
	std::optional<HostKernels> hostKernels;
	if (runsOnHost(kind)) {
		hostKernels.emplace(in, code, out, functions);
	}
	out.module.processToken = nir::currentProcessToken(); // the addresses of the kernels
	for (uint32_t f = 0; f < hostFunctions; ++f) {
		auto& fn = functions[f];
		bool launchesHere = false;
		for (auto& block : fn.blocks) {
			std::vector<MInst> insts;
			insts.reserve(block.insts.size() + 2);
			for (auto& mi : block.insts) {
				const auto launch = launches.find({f, mi.uid});
				if (launch == launches.end()) {
					insts.push_back(std::move(mi));
					continue;
				}
				launchesHere = true;
				auto address = [&](Op op, uint32_t a) {
					MInst value;
					value.inst = {static_cast<uint16_t>(op), static_cast<uint8_t>(TypeId::Ptr), 0, a, 0, 0};
					value.uid = fn.freshUid();
					value.location = mi.location;
					value.region = mi.region;
					insts.push_back(value);
					return value.uid;
				};
				nir::PointerRecord pointer {};
				pointer.kind = static_cast<uint8_t>(nir::PointerKind::TracedAddress);
				pointer.mode = static_cast<uint8_t>(nir::PointerMode::ProcessLocal);
				pointer.provenance = static_cast<uint8_t>(nir::Provenance::RawProcessValue);
				pointer.address =
				    reinterpret_cast<uintptr_t>(kernelNamed(*module, in.name(in.functions[launch->second].nameId)));
				mi.list[KERNEL_ARGUMENT] = address(Op::PtrConst, out.internPointer(pointer));
				if (hostKernels) {
					mi.list[HOST_ENTRY_ARGUMENT] = address(Op::FuncAddr, hostKernels->entryOf(launch->second));
				}
				insts.push_back(std::move(mi));
			}
			block.insts = std::move(insts);
		}
		if (launchesHere) {
			removeUnusedAddresses(fn);
		}
	}
	// the kernels as they were traced, unless host code calls them too
	passes::removeUnreachableFunctions(functions, out);
	for (const auto& fn : functions) {
		passes::encode(fn, out);
	}
	return out;
}

void registerPartitionPass() {
	ext::PassInfo info;
	info.name = "gpu.partition";
	info.point = ext::PassPoint::BeforeLowering;
	info.requirement = ext::PassRequirement::Required;
	info.run = partition;
	ext::ExtensionRegistry::instance().registerPass(std::move(info));
}

} // namespace nautilus::gpu
