#pragma once

#define NAUTILUS_FUZZ_GPU
#include "../../../../nautilus/test/fuzz/Harness.hpp"
#ifdef NAUTILUS_GPU_TEST_CXX // both GPU backends and Clang
#include "common/SourceDevice.hpp"
#endif
#include "nautilus/gpu/gpu.hpp"
#include "nautilus/gpu/runtime.hpp"
#include "runtime/Device.hpp"
#include <algorithm>
#include <cfenv>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The GPU mode of the differential fuzzer (17-gpu.md §5.2). It draws the programs of the fuzzer (Ast.hpp), but every
// thread of a launch evaluates the program, on a slice of the buffer and with arguments of its own. What the threads
// then do together (shared memory, atomics, warp operations) is drawn from the input as well. The oracle is the
// evaluator of the fuzzer, run once per thread. The peers are the interpreter, the devices on the host and the CUDA and
// Metal devices: the real one where there is one, otherwise the generated source on the host (SourceDevice.hpp). Every
// CUDA source is also compiled by NVRTC where that can be loaded.
namespace nautilus::fuzz {

namespace gpufuzz {

/// Drops what device code does not have: calls of host functions become arithmetic on their operands, the address of
/// the buffer, which differs from device to device, becomes what it points to, and only programs over f64 cast to it
/// (Metal has no double).
template <typename T>
void adaptToDevice(Ast& ast) {
	for (Node& n : ast.nodes) {
		if (n.kind == Kind::PtrToInt) {
			n.kind = Kind::Load;
		} else if (n.kind == Kind::Cast && !std::is_same_v<T, double> && static_cast<TypeId>(n.imm) == TypeId::F64) {
			n.imm = static_cast<uint64_t>(TypeId::F32);
		} else if (n.kind == Kind::Call) {
			const auto call = calleeDescriptor(n.imm);
			n.imm = 0;
			if (call.usesPointer) {
				n.kind = Kind::Store; // the same operands: the pointer and the value
			} else if (call.arity == 0) {
				n.kind = Kind::Const;
				n.imm = packImm<T>(T(1));
			} else if (call.arity == 1) {
				n.kind = std::is_same_v<T, bool> ? Kind::Not : Kind::Neg;
			} else if (call.arity == 2) {
				n.kind = std::is_same_v<T, bool> ? Kind::Xor : Kind::Add;
			} else {
				n.kind = Kind::Select;
			}
		}
	}
}

/// What the threads of a block do with their results, one after the other. A thread stores what comes out.
struct Cooperation {
	bool exchange = false; ///< through shared memory: take the result of the next thread of the block
	bool shuffle = false;  ///< through the warp: take the result of the neighboring lane
	bool vote = false;     ///< take 1 if every lane of the warp has a nonzero result
	int atomic = -1;       ///< combine the results of the block in device memory: add, xor, min or max
	static constexpr const char* ATOMICS[] = {"add", "xor", "min", "max"};

	template <typename T>
	static Cooperation draw(uint8_t bits) {
		Cooperation c;
		c.exchange = (bits & 1) != 0;
		c.vote = (bits & 2) != 0;
		if constexpr (gpu::WarpValue<T>) {
			c.shuffle = (bits & 4) != 0;
		}
		if constexpr (gpu::AtomicInteger<T>) {
			c.atomic = (bits & 8) != 0 ? (bits >> 4) & 3 : -1;
		}
		return c;
	}
	[[nodiscard]] std::string str() const {
		return std::string(exchange ? "+exchange" : "") + (shuffle ? "+shuffle" : "") + (vote ? "+vote" : "") +
		       (atomic >= 0 ? std::string("+atomic-") + ATOMICS[atomic] : "");
	}
};

constexpr uint32_t ARGUMENTS = 3;
constexpr uint32_t MAX_BLOCK = 40; ///< one warp of 32 lanes and one of 8
/// The warp of the oracle; a device whose warps have another size, which Metal allows, runs no warp operation.
constexpr uint32_t WARP = 32;

/// The program the kernels record.
template <typename T>
struct Program {
	const Ast* ast = nullptr;
	Cooperation cooperation;
	static Program& current() {
		static Program program;
		return program;
	}
};

/// Every thread has BUFFER_ELEMS elements of `memory`, one of `perThread` and one of `out`, every block one of `tally`.
template <typename T>
void kernelBody(val<T*> memory, val<const T*> perThread, val<T*> out, val<T*> tally, val<T> a, val<T> b) {
	const auto& program = Program<T>::current();
	const auto& cooperation = program.cooperation;
	const val<uint32_t> thread = gpu::globalIdx_x();
	const TracedArgs<T, ARGUMENTS> args {a, val<T>(perThread[thread]), b};
	val<T> result = evalNautilus<T>(*program.ast, memory + thread * uint32_t(BUFFER_ELEMS), args);
	const val<T> zero(T(0));
	const val<T> one(T(1));
	if (cooperation.exchange) {
		auto shared = gpu::sharedArray<T, MAX_BLOCK>();
		shared[gpu::threadIdx_x()] = result;
		gpu::syncThreads();
		result = shared[(gpu::threadIdx_x() + 1u) % gpu::blockDim_x()];
	}
	if constexpr (gpu::WarpValue<T>) {
		if (cooperation.shuffle) {
			result = gpu::warpShuffleXor(result, 1u);
		}
	}
	if (cooperation.vote) {
		result = select(gpu::warpAll(result != zero), one, result);
	}
	if constexpr (gpu::AtomicInteger<T>) {
		const val<T*> slot = tally + gpu::blockIdx_x();
		switch (cooperation.atomic) {
		case 0:
			gpu::atomicAdd(slot, result);
			break;
		case 1:
			gpu::atomicXor(slot, result);
			break;
		case 2:
			gpu::atomicMin(slot, result);
			break;
		case 3:
			gpu::atomicMax(slot, result);
			break;
		default:
			break;
		}
	}
	out[thread] = result;
}

template <typename T>
void launchProgram(val<T*> memory, val<const T*> perThread, val<T*> out, val<T*> tally, val<T> a, val<T> b,
                   val<uint32_t> grid, val<uint32_t> block) {
	static gpu::NautilusKernelFunction kernel {std::string("fuzz_") + typeSuffix<T>(), kernelBody<T>};
	const auto threads = static_cast<val<uint64_t>>(grid * block);
	gpu::launch(kernel, gpu::GridDim {grid}, gpu::BlockDim {block},
	            gpu::copyInOut(memory, threads * uint64_t(BUFFER_ELEMS)), gpu::copyIn(perThread, threads),
	            gpu::copyOut(out, threads), gpu::copyInOut(tally, static_cast<val<uint64_t>>(grid)), a, b);
}

/// The state of a launch before it and after it. Values are kept in plain arrays: std::vector<bool> has none.
template <typename T>
struct Run {
	struct Element {
		T value;
	};
	std::vector<Element> memory, perThread, out, tally;
	T a {}, b {};
	uint32_t grid = 1, block = 2;

	[[nodiscard]] uint32_t threads() const {
		return grid * block;
	}
	static T* data(std::vector<Element>& elements) {
		static_assert(sizeof(Element) == sizeof(T));
		return reinterpret_cast<T*>(elements.data());
	}
};

template <typename T>
T combine(int operation, T x, T y) {
	switch (operation) {
	case 0:
		return static_cast<T>(static_cast<std::make_unsigned_t<T>>(x) + static_cast<std::make_unsigned_t<T>>(y));
	case 1:
		return x ^ y;
	case 2:
		return std::min(x, y);
	default:
		return std::max(x, y);
	}
}

/// What the kernel has to leave behind.
template <typename T>
void runOracle(const Program<T>& program, Run<T>& run) {
	using Element = typename Run<T>::Element;
	for (uint32_t thread = 0; thread < run.threads(); ++thread) {
		std::array<T, BUFFER_ELEMS> slice;
		const auto at = run.memory.begin() + thread * BUFFER_ELEMS;
		std::transform(at, at + BUFFER_ELEMS, slice.begin(), [](Element e) { return e.value; });
		const std::array<T, ARGUMENTS> args {run.a, run.perThread[thread].value, run.b};
		run.out[thread].value = evalNative<T>(*program.ast, args, slice);
		std::transform(slice.begin(), slice.end(), at, [](T value) { return Element {value}; });
	}
	const auto& cooperation = program.cooperation;
	for (uint32_t block = 0; block < run.grid; ++block) {
		auto* results = run.out.data() + block * run.block;
		if (cooperation.exchange) {
			std::rotate(results, results + 1, results + run.block);
		}
		if (cooperation.shuffle) {
			for (uint32_t t = 0; t < run.block; t += 2) {
				std::swap(results[t], results[t + 1]);
			}
		}
		for (uint32_t warp = 0; cooperation.vote && warp < run.block; warp += WARP) {
			auto* end = results + std::min(warp + WARP, run.block);
			if (std::all_of(results + warp, end, [](Element e) { return e.value != T(0); })) {
				std::fill(results + warp, end, Element {T(1)});
			}
		}
		if constexpr (gpu::AtomicInteger<T>) {
			for (uint32_t t = 0; cooperation.atomic >= 0 && t < run.block; ++t) {
				run.tally[block].value = combine(cooperation.atomic, run.tally[block].value, results[t].value);
			}
		}
	}
}

/// The first element two runs disagree on, as "expected" and "got"; nothing if they agree.
template <typename T>
std::optional<std::pair<std::string, std::string>> difference(const Run<T>& expected, const Run<T>& got) {
	const auto first = [](const char* name, const auto& e, const auto& g) {
		std::optional<std::pair<std::string, std::string>> found;
		for (size_t i = 0; i < e.size() && !found; ++i) {
			if (!valuesEqual<T>(e[i].value, g[i].value)) {
				const auto where = std::string(name) + "[" + std::to_string(i) + "] = ";
				found = {where + formatValue<T>(e[i].value), where + formatValue<T>(g[i].value)};
			}
		}
		return found;
	};
	if (auto found = first("out", expected.out, got.out)) {
		return found;
	}
	if (auto found = first("memory", expected.memory, got.memory)) {
		return found;
	}
	return first("tally", expected.tally, got.tally);
}

struct Peer {
	std::string backend; ///< of the function that launches; `interpreter` for no compilation
	std::optional<gpu::DeviceKind> device;
	bool hardware = false;
	[[nodiscard]] std::string name() const {
		return device ? std::string(gpu::deviceName(*device)) : backend;
	}
};

inline std::vector<Peer> makePeers() {
	std::vector<std::string> backends;
#ifdef ENABLE_ASMJIT_BACKEND
	backends.emplace_back("asmjit");
#endif
#ifdef ENABLE_TBC_BACKEND
	backends.emplace_back("tbc");
#endif
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
	std::vector<Peer> peers;
	if (!edgeArithmeticMode()) { // the interpreter divides as the host does
		peers.push_back({"interpreter", {}});
	}
	if (backends.empty()) {
		return peers;
	}
	// the host compiles the kernels for these two, so every backend is a peer
	for (const auto& backend : backends) {
		peers.push_back({backend, gpu::DeviceKind::Cpu});
	}
	peers.push_back({backends.front(), gpu::DeviceKind::Emulator});

	peers.push_back({backends.front(), gpu::DeviceKind::Cuda});
	peers.push_back({backends.front(), gpu::DeviceKind::Metal});
	if (const char* filter = std::getenv("NAUTILUS_FUZZ_BACKENDS")) {
		const std::string list = std::string(",") + filter + ",";
		std::erase_if(peers, [&](const Peer& peer) { return list.find("," + peer.name() + ",") == std::string::npos; });
	}

	// what a report of a run may claim depends on the line printed here
	std::string line;
	std::erase_if(peers, [&](Peer& peer) {
		std::string how;
		if (peer.device == gpu::DeviceKind::Cuda || peer.device == gpu::DeviceKind::Metal) {
			peer.hardware = gpu::runtime::findDevice(*peer.device) != nullptr;
			how = " (device)";
			if (!peer.hardware) {
#ifdef NAUTILUS_GPU_TEST_CXX
				how = " (source on the host)";
				if (peer.device == gpu::DeviceKind::Cuda) {
					std::string why;
					const auto* nvrtc = gpu::cuda::compiler(why);
					how = nvrtc != nullptr ? " (source on the host, and through NVRTC)" : how;
					gpu::runtime::replaceDevice(*peer.device, std::make_unique<gpu::testing::CheckedCudaDevice>(nvrtc));
				} else {
					gpu::runtime::replaceDevice(*peer.device,
					                            std::make_unique<gpu::testing::SourceDevice>(*peer.device));
				}
#else
				return true;
#endif
			}
		}
		line += (line.empty() ? "" : ", ") + peer.name() + how;
		return false;
	});
	std::fprintf(stderr, "GPU mode%s: %s\n", edgeArithmeticMode() ? ", edge arithmetic" : "", line.c_str());
	return peers;
}

/// Made once: afterwards the devices that stand in for missing hardware look like hardware.
inline const std::vector<Peer>& activePeers() {
	static const std::vector<Peer> peers = makePeers();
	return peers;
}

/// Runs with denormal floats taken as zero, as a Metal device may.
struct FlushDenormals {
	std::fenv_t previous {};
	FlushDenormals() {
		std::fegetenv(&previous);
#if defined(__APPLE__) && defined(__aarch64__)
		std::fesetenv(FE_DFL_DISABLE_DENORMS_ENV);
#endif
	}
	~FlushDenormals() {
		std::fesetenv(&previous);
	}
	FlushDenormals(const FlushDenormals&) = delete;
	FlushDenormals& operator=(const FlushDenormals&) = delete;
};

template <typename T>
std::vector<Finding> check(ByteReader& reader) {
	const uint8_t shape = reader.byte();
	const uint8_t together = reader.byte();
	Ast ast = generate<T>(reader, ARGUMENTS);
	adaptToDevice<T>(ast);
	auto& program = Program<T>::current();
	program = {&ast, Cooperation::draw<T>(together)};

	Run<T> initial;
	constexpr uint32_t blocks[] = {2, 8, 32, MAX_BLOCK};
	initial.block = blocks[shape & 3];
	initial.grid = 1 + (shape >> 2) % 3;
	initial.a = reader.consume<T>();
	initial.b = reader.consume<T>();
	const auto consume = [&](size_t n, size_t fresh) {
		std::vector<typename Run<T>::Element> elements(n);
		for (size_t i = 0; i < n; ++i) {
			// an input has bytes for a few threads only: the others see the same values, rotated by their index
			elements[i].value = i < fresh ? reader.consume<T>() : elements[(i + i / fresh) % fresh].value;
		}
		return elements;
	};
	initial.perThread = consume(initial.threads(), 5);
	initial.memory = consume(initial.threads() * BUFFER_ELEMS, BUFFER_ELEMS);
	initial.tally = consume(initial.grid, 1);
	initial.out.resize(initial.threads());

	Run<T> expected = initial;
	runOracle(program, expected);

	Finding finding;
	finding.typeName = typeSuffix<T>();
	finding.shape = "gpu" + program.cooperation.str();
	finding.program = toString<T>(ast);
	finding.args = {formatValue<T>(initial.a), "perThread[thread]", formatValue<T>(initial.b)};
	for (uint32_t i = 0; i < BUFFER_ELEMS; ++i) {
		finding.memory.push_back(formatValue<T>(initial.memory[i].value));
	}
	finding.hasParam = astHasParam(ast);

	std::vector<Finding> findings;
	for (const auto& peer : activePeers()) {
		finding.backend = peer.name();
		finding.config = peer.device ? "host " + peer.backend : "default";
		if (peer.device == gpu::DeviceKind::Metal) {
			const bool wide = program.cooperation.atomic >= 0 && sizeof(T) == 8;
			if (std::is_same_v<T, double> || wide) {
				continue; // Metal has neither
			}
		}
		try {
			auto engine = makeEngine(peer.backend, [&](engine::Options& options) {
				if (peer.device) {
					options.setOption("gpu.device", std::string(gpu::deviceName(*peer.device)));
				}
			});
			auto compiled = engine.registerFunction(launchProgram<T>);
			Run<T> run = initial;
			compiled(run.data(run.memory), run.data(run.perThread), run.data(run.out), run.data(run.tally), run.a,
			         run.b, run.grid, run.block);
			const auto wrong = difference(expected, run);
			if (!wrong) {
				continue;
			}
			if (peer.hardware && peer.device == gpu::DeviceKind::Metal && std::is_same_v<T, float>) {
				// MSL lets a device flush denormals: a program whose result depends on that has no one right result
				Run<T> flushed = initial;
				{
					const FlushDenormals flush;
					runOracle(program, flushed);
				}
				if (difference(expected, flushed)) {
					continue;
				}
			}
			finding.exception = false;
			finding.expected = wrong->first;
			finding.got = wrong->second + " (" + std::to_string(run.grid) + " blocks of " + std::to_string(run.block) +
			              " threads)";
		} catch (const std::exception& e) {
			finding.exception = true;
			finding.what = e.what();
		}
		findings.push_back(finding);
	}
	return findings;
}

} // namespace gpufuzz

inline std::vector<Finding> checkOneGpu(const uint8_t* data, size_t size) {
	deviceDivision() = true;
	ByteReader reader(data, size);
	const TypeId type = ROOT_TYPES[reader.byte() % std::size(ROOT_TYPES)];
	return dispatchRootType(type == TypeId::Enum ? TypeId::U32 : type,
	                        [&]<typename T>() { return gpufuzz::check<T>(reader); });
}

} // namespace nautilus::fuzz
