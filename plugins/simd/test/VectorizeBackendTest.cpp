// The kernels of VectorKernels.hpp on every backend, vectorized for the instruction sets of this CPU and expanded to
// scalar code: memory and result must be those of the original loop in the reference evaluator.
#include "ExecutionTest.hpp"
#include "common/VectorEval.hpp"
#include "common/VectorKernels.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/options.hpp"
#include "nautilus/passes/Passes.hpp"
#include "nautilus/simd/plugin.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <utility>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <unistd.h>
#define NAUTILUS_TEST_GUARDED_ARRAY
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#define NAUTILUS_TEST_GUARDED_ARRAY
#endif

#ifdef __EMSCRIPTEN__
// Calls element `index` of the function table with the words at `args`. `types` has a letter for the result and for
// each parameter: v, i (i32), l (i64), f, d. WebAssembly checks the signature of an indirect call.
// clang-format off
EM_JS_DEPS(nautilus_vectorize_test, "$getWasmTableEntry,$UTF8ToString")
EM_JS(void, nautilus_test_call, (double index, double types, double args, double result), {
	const view = new DataView(HEAPU8.buffer);
	const [returned, ...parameters] = UTF8ToString(types);
	const get = { i: "getInt32", l: "getBigInt64", f: "getFloat32", d: "getFloat64" };
	const value = getWasmTableEntry(index)(...parameters.map((type, i) => view[get[type]](args + 8 * i, true)));
	const after = new DataView(HEAPU8.buffer);
	after.setBigInt64(result, 0n, true);
	if (returned !== "v") {
		after[get[returned].replace("get", "set")](result, value, true);
	}
})
// clang-format on
#endif

namespace nautilus::compiler {

namespace {

using testing::Arg;
using testing::KernelInput;
using testing::VectorKernel;

nir::Module parseKernel(std::string text) {
	if (const auto at = text.find(" MIX"); at != std::string::npos) {
		text.replace(at + 1, 3, std::to_string(reinterpret_cast<uintptr_t>(&testing::mixBits)));
	}
	auto parsed = nir::parse(testing::numbered(text));
	REQUIRE(parsed.ok());
	return std::move(*parsed.module);
}

/// Calls a kernel: integers and pointers, then at most one double.
template <typename R, typename Last, size_t... I>
uint64_t callWith(Executable& code, const std::vector<uint64_t>& args, std::index_sequence<I...>) {
	R result;
	if constexpr (std::is_void_v<Last>) {
		result = code.template getInvocableMember<R, decltype(uint64_t(I))...>("kernel")(args[I]...);
	} else {
		result = code.template getInvocableMember<R, decltype(uint64_t(I))..., Last>("kernel")(
		    args[I]..., std::bit_cast<Last>(args.back()));
	}
	return std::bit_cast<uint64_t>(result);
}

template <typename R, typename Last>
uint64_t callCounted(Executable& code, const std::vector<uint64_t>& args) {
	switch (args.size() - (std::is_void_v<Last> ? 0 : 1)) {
	case 2:
		return callWith<R, Last>(code, args, std::make_index_sequence<2> {});
	case 3:
		return callWith<R, Last>(code, args, std::make_index_sequence<3> {});
	case 4:
		return callWith<R, Last>(code, args, std::make_index_sequence<4> {});
	case 5:
		return callWith<R, Last>(code, args, std::make_index_sequence<5> {});
	case 6:
		return callWith<R, Last>(code, args, std::make_index_sequence<6> {});
	case 7:
		return callWith<R, Last>(code, args, std::make_index_sequence<7> {});
	default:
		REQUIRE(args.size() == 8);
		return callWith<R, Last>(code, args, std::make_index_sequence<8> {});
	}
}

uint64_t call(Executable& code, const nir::Module& module, const VectorKernel& kernel,
              const std::vector<uint64_t>& args) {
	const auto& signature = module.signatures[module.functions[0].signature];
#ifdef __EMSCRIPTEN__
	const auto letter = [](nir::TypeWord word) {
		switch (nir::typeOf(word)) {
		case nir::TypeId::Void:
			return 'v';
		case nir::TypeId::I64:
		case nir::TypeId::Ptr:
			return 'l';
		case nir::TypeId::F32:
			return 'f';
		case nir::TypeId::F64:
			return 'd';
		default:
			return 'i';
		}
	};
	std::string types(1, letter(signature.result));
	for (uint32_t i = 0; i < signature.paramCount; ++i) {
		types += letter(module.paramType(signature, i));
	}
	const auto address = [](const void* p) {
		return static_cast<double>(reinterpret_cast<uintptr_t>(p));
	};
	uint64_t result = 0;
	nautilus_test_call(address(code.getInvocableFunctionPtr("kernel")), address(types.c_str()), address(args.data()),
	                   address(&result));
	static_cast<void>(kernel);
	return result;
#else
	const bool returnsDouble = nir::typeOf(signature.result) == nir::TypeId::F64;
	if (kernel.args.back() == Arg::F64Bound) {
		return returnsDouble ? callCounted<double, double>(code, args) : callCounted<uint64_t, double>(code, args);
	}
	return returnsDouble ? callCounted<double, void>(code, args) : callCounted<uint64_t, void>(code, args);
#endif
}

/// The names of the backends of this build.
std::vector<std::string> backends() {
	return testing::availableBackends({"tbc", "asmjit", "mlir", "cpp", "wasm"});
}

/// The values of `simd.isa` that make a difference on a backend.
std::vector<std::string> instructionSets(const std::string& backend) {
	if (backend == "wasm") {
		return {"auto", "calls", "scalar"};
	}
#if defined(__aarch64__) || defined(_M_ARM64)
	const char* other = "neon";
#else
	const char* other = "avx2";
#endif
	return {"auto", backend == "tbc" ? "calls" : other, "scalar"};
}

struct CompiledKernel {
	nir::Module original;
	std::shared_ptr<nir::Module> module; ///< what the backend compiled
	std::unique_ptr<Executable> code;
	std::string note; ///< what the pass says about the loop
};

CompiledKernel compileKernel(const VectorKernel& kernel, const std::string& backendName, engine::Options options) {
	CompiledKernel result {parseKernel(kernel.body), nullptr, nullptr, ""};
	const auto& original = result.original;
	options.setOption("simd.vectorize", true);
	options.setOption("simd.vectorize.noOverlap", kernel.noOverlap);
	options.setOption("simd.vectorize.groupUpdates", kernel.noOverlap);
	passes::PassManager manager;
	std::vector<std::shared_ptr<const void>> resources;
	passes::addLoweringPasses(manager, passes::optionalPassesOf(options), true, original, options,
	                          {backendName, nullptr, nullptr, &resources});
	passes::PassContext passContext {options};
	std::vector<std::string> notes;
	passContext.notes = &notes;
	passes::PipelineReport report;
	auto module = std::make_shared<nir::Module>(original);
	if (auto changed = manager.run(original, passContext, report)) {
		REQUIRE(nir::verify(*changed).empty());
		module = std::make_shared<nir::Module>(std::move(*changed));
	}
	module->rebuildIndexes();

	const DumpHandler dumps(options, "vectorize");
	CompilationStatistics statistics;
	const nirbackend::HostEnvironment host;
	const nirbackend::CompileContext context {dumps, options, &statistics, nullptr, host};
	result.code = nirbackend::NirBackendRegistry::instance().find(backendName)->compile(module, context);
	REQUIRE(result.code != nullptr);
	result.module = module;
	result.note = notes.empty() ? "" : notes[0];
	return result;
}

/// The input of a run of a kernel, and what the evaluator says that the kernel returns and leaves in the memory.
struct ExpectedRun {
	KernelInput input;
	std::vector<uint64_t> before, after;
	uint64_t result;
};

std::vector<ExpectedRun> expectedRuns(const VectorKernel& kernel, int runs) {
	const auto module = parseKernel(kernel.body);
	std::vector<ExpectedRun> result;
	result.reserve(static_cast<size_t>(runs));
	std::mt19937_64 random(11);
	for (int run = 0; run < runs; ++run) {
		// (the memory has pointers into itself, which stay valid when the vector moves)
		KernelInput input(kernel, random, !kernel.noOverlap && run % 3 == 0);
		auto before = input.memory;
		const uint64_t want = nir::test::Evaluator(module).call("kernel", input.args);
		auto after = input.memory;
		result.push_back({std::move(input), std::move(before), std::move(after), want});
	}
	return result;
}

/// Runs `kernel`, compiled with `options`, against `runs`. Returns what the pass says about the loop.
std::string check(const VectorKernel& kernel, const std::string& backendName, const engine::Options& options,
                  std::vector<ExpectedRun>& runs) {
	const auto [original, module, code, note] = compileKernel(kernel, backendName, options);
	const bool returnsDouble =
	    nir::typeOf(original.signatures[original.functions[0].signature].result) == nir::TypeId::F64;
	for (size_t run = 0; run < runs.size(); ++run) {
		auto& [input, before, after, want] = runs[run];
		std::copy(before.begin(), before.end(), input.memory.begin());
		const uint64_t got = call(*code, original, kernel, input.args);
		const bool right = (want == got || (returnsDouble && testing::sameWord(want, got))) &&
		                   std::equal(after.begin(), after.end(), input.memory.begin(), testing::sameWord);
		INFO(kernel.name << " run " << run << "\n" << (right ? "" : nir::print(*module)));
		REQUIRE(right);
	}
	return note;
}

#ifdef __EMSCRIPTEN__

/// An array with bytes behind it that nobody may change. WebAssembly has no pages that cannot be touched, only an end
/// of the memory: one of the arrays is there, another one in each run.
class GuardedArray {
public:
	GuardedArray() : number_(count_++ % ARRAYS), bytes_(SIZE + GUARD, std::byte {0x5A}) {
	}
	GuardedArray(const GuardedArray&) = delete;
	GuardedArray& operator=(const GuardedArray&) = delete;

	static constexpr size_t ARRAYS = 6;
	/// Chooses the array that ends with the memory.
	static void atTheEnd(size_t number) {
		chosen_ = number;
	}
	[[nodiscard]] std::byte* last(size_t bytes) const {
		return (number_ == chosen_ ? endOfMemory() : const_cast<std::byte*>(bytes_.data()) + SIZE) - bytes;
	}
	[[nodiscard]] std::byte* forbidden() const {
		return endOfMemory() + 64;
	}
	[[nodiscard]] bool isIntact() const {
		return std::all_of(bytes_.begin() + SIZE, bytes_.end(), [](std::byte b) { return b == std::byte {0x5A}; });
	}

private:
	static constexpr size_t SIZE = 4096, GUARD = 256;

	/// The end of the memory, with SIZE bytes in front of it that belong to this class.
	static std::byte* endOfMemory() {
		static std::byte* end = nullptr;
		const auto size = [] {
			return reinterpret_cast<std::byte*>(__builtin_wasm_memory_size(0) * 65536);
		};
		while (end != size()) {
			auto* const first = static_cast<std::byte*>(sbrk(0));
			REQUIRE(sbrk(std::max<intptr_t>(size() - first, SIZE)) == first);
			if (sbrk(0) == size() && size() - first >= static_cast<ptrdiff_t>(SIZE)) {
				end = size();
			}
		}
		return end;
	}

	inline static size_t count_ = 0, chosen_ = 0;
	size_t number_;
	std::vector<std::byte> bytes_;
};

#elif defined(NAUTILUS_TEST_GUARDED_ARRAY)

/// An array that ends where memory that cannot be touched begins, and with `size` a whole page starts there too.
class GuardedArray {
public:
	GuardedArray() : page_(static_cast<size_t>(sysconf(_SC_PAGESIZE))) {
		void* const p = mmap(nullptr, 3 * page_, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		REQUIRE(p != MAP_FAILED);
		base_ = static_cast<std::byte*>(p);
		REQUIRE(mprotect(base_ + page_, page_, PROT_READ | PROT_WRITE) == 0);
	}
	~GuardedArray() {
		munmap(base_, 3 * page_);
	}
	GuardedArray(const GuardedArray&) = delete;
	GuardedArray& operator=(const GuardedArray&) = delete;

	/// The first of `bytes` bytes at the end of the page.
	[[nodiscard]] std::byte* last(size_t bytes) const {
		return base_ + 2 * page_ - bytes;
	}
	/// An address that faults.
	[[nodiscard]] std::byte* forbidden() const {
		return base_ + 2 * page_ + 64;
	}
	static constexpr size_t ARRAYS = 1;
	static void atTheEnd(size_t) {
	}
	[[nodiscard]] static bool isIntact() {
		return true; // a page that cannot be written
	}

private:
	size_t page_;
	std::byte* base_;
};

#endif

} // namespace

TEST_CASE("vectorized loops on every backend") {
	// The runs are the same for all backends, and the evaluator takes longer than the compiled code: those of the
	// kernel that is tested at the moment are kept. (Catch enters the test case once for every section.)
	static std::string kept;
	static std::vector<ExpectedRun> runs;
	for (const auto& kernel : testing::vectorKernels()) {
		for (const auto& backend : backends()) {
			for (const auto& isa : instructionSets(backend)) {
				DYNAMIC_SECTION(backend << " " << isa << " " << kernel.name) {
					if (kept != kernel.name) {
						kept = kernel.name;
						runs = expectedRuns(kernel, 300);
					}
					engine::Options options;
					options.setOption("simd.isa", isa);
					const auto note = check(kernel, backend, options, runs);
					INFO(note);
					if (isa == "scalar" || isa == "calls" || (isa == "neon" && backend != "cpp")) {
						// (LLVM vectorizes plain loops itself, and the pass leaves them to it)
						const bool left = isa == "neon" && backend == "mlir" &&
						                  note.find("which the backend vectorizes") != std::string::npos;
						CHECK((note.find("not vectorized") == std::string::npos || left) == kernel.vectorized);
					}
				}
			}
		}
	}
}

TEST_CASE("random vectorized loops on every backend") {
	const char* wanted = std::getenv("NAUTILUS_VECTORIZE_LOOPS"); // more of them for a long run
	for (const auto& backend : backends()) {
		for (const auto& isa : instructionSets(backend)) {
			DYNAMIC_SECTION(backend << " " << isa) {
				engine::Options options;
				options.setOption("simd.isa", isa);
				uint64_t loops = wanted != nullptr ? std::strtoull(wanted, nullptr, 10) : 40;
				if (backend == "cpp") {
					loops = std::min<uint64_t>(loops, 3);
				}
				for (uint64_t seed = 0; seed < loops; ++seed) {
					INFO("seed " << seed);
					const auto kernel = testing::RandomKernel(seed).make();
					auto runs = expectedRuns(kernel, 10);
					check(kernel, backend, options, runs);
				}
			}
		}
	}
}

#ifdef NAUTILUS_TEST_GUARDED_ARRAY

// Any access that the original loop does not make faults: every array ends at a page that is not mapped, the arrays
// that only kept rows use end with the last kept row, and the pointers of the other rows lead nowhere.
TEST_CASE("vectorized loops touch only the memory of the rows they keep") {
	const std::pair<const char*, size_t> types[] = {{"i8", 1},  {"i16", 2}, {"i32", 4},
	                                                {"i64", 8}, {"f32", 4}, {"f64", 8}};
	for (const auto& backend : backends()) {
		for (const auto& isa : instructionSets(backend)) {
			if (backend == "cpp" && isa != "auto" && isa != "scalar") {
				continue; // no vectors, as with `auto`
			}
			for (const auto& [type, size] : types) {
				for (const bool pointers : {false, true}) {
					DYNAMIC_SECTION(backend << " " << isa << " " << type << (pointers ? " pointers" : "")) {
						const std::string t = type, bytes = std::to_string(size);
						VectorKernel kernel {"guarded", {}, "", true, true, ""};
						kernel.body = R"(nir 1.0

func export @kernel : (ptr, ptr, ptr, ptr, ptr, i64) -> i64 {
^b0(%a: ptr, %b: ptr, %q: ptr, %stores: ptr, %out: ptr, %n: i64):
  br ^head(0:i64, 0:i64)
^head(%i: i64, %k: i64):
  %more = cmp.lt.s %i, %n
  condbr %more, ^row, ^end
^row:
  %o = mul %i, 4:i64
  %pa = add %a, %o
  %v = load %pa : i32
  %t = cmp.lt.s %v, 50:i32
  condbr %t, ^yes, ^join(%k)
^yes:
  %oi = mul %i, )" + bytes + R"(:i64
  %pb = add %b, %oi
  %w = load %pb : )" + t + "\n" +
						              (pointers ? "  %o8 = mul %i, 8:i64\n  %pq = add %q, %o8\n  %p = load %pq : ptr\n"
						                          "  %x = load %p : " +
						                              t + "\n  %y = add %w, %x\n"
						                        : "  %y = add %w, %w\n") +
						              R"(  %ps = add %stores, %oi
  store %ps, %y
  %ko = mul %k, )" + bytes + R"(:i64
  %pk = add %out, %ko
  store %pk, %w
  %k1 = add %k, 1:i64
  br ^join(%k1)
^join(%k2: i64):
  %nexti = add %i, 1:i64
  br ^head(%nexti, %k2)
^end:
  ret %k
}
)";
						engine::Options options;
						options.setOption("simd.isa", isa);
						const auto compiled = compileKernel(kernel, backend, options);
						INFO(compiled.note << "\n" << nir::print(*compiled.module));
						if (isa == "scalar" || isa == "calls" || (isa == "neon" && backend != "cpp")) {
							REQUIRE(compiled.note.find("not vectorized") == std::string::npos);
						}
						const GuardedArray column, values, addresses, targets, stores, out;
						std::mt19937_64 random(5);
						for (int run = 0; run < 150; ++run) {
							GuardedArray::atTheEnd(static_cast<size_t>(run) / 2 % GuardedArray::ARRAYS);
							const size_t rows = random() % 150, dense = random() % 101;
							std::vector<int32_t> a(rows);
							size_t kept = 0, end = 0; // the number of kept rows, and the row behind the last of them
							for (size_t i = 0; i < rows; ++i) {
								const bool keep = random() % 100 < dense && (run % 2 == 0 || i < rows / 2);
								a[i] = keep ? 49 - static_cast<int32_t>(random() % 9) : 50;
								kept += keep;
								end = keep ? i + 1 : end;
							}
							std::vector<std::byte> words(end * size);
							for (auto& w : words) {
								w = static_cast<std::byte>(random() % 60);
							}
							auto* const pa = column.last(rows * 4);
							auto* const pb = values.last(end * size);
							auto* const pq = addresses.last(end * 8);
							auto* const pt = targets.last(end * size);
							auto* const ps = stores.last(end * size);
							auto* const po = out.last(kept * size);
							std::copy_n(reinterpret_cast<const std::byte*>(a.data()), rows * 4, pa);
							std::copy_n(words.data(), words.size(), pb);
							std::copy_n(words.data(), words.size(), pt);
							for (size_t i = 0; i < end; ++i) {
								const std::byte* const target =
								    a[i] < 50 ? pt + (end - 1 - i) * size : targets.forbidden();
								std::memcpy(pq + i * 8, &target, 8);
							}
							std::vector<uint64_t> args;
							for (const auto* p : {pa, pb, pq, ps, po}) {
								args.push_back(reinterpret_cast<uint64_t>(p));
							}
							args.push_back(rows);
							std::fill_n(ps, end * size, std::byte {7});
							std::fill_n(po, kept * size, std::byte {7});
							const uint64_t want = nir::test::Evaluator(compiled.original).call("kernel", args);
							const std::vector<std::byte> wantStores(ps, ps + end * size), wantOut(po, po + kept * size);
							std::fill_n(ps, end * size, std::byte {7});
							std::fill_n(po, kept * size, std::byte {7});
							const uint64_t got =
							    call(*compiled.code, compiled.original, {"", {Arg::Rows}, "", true, true, ""}, args);
							INFO("run " << run << ", " << rows << " rows, " << kept << " kept");
							REQUIRE(want == kept);
							REQUIRE(got == kept);
							REQUIRE(std::equal(wantStores.begin(), wantStores.end(), ps));
							REQUIRE(std::equal(wantOut.begin(), wantOut.end(), po));
							for (const auto* array : {&column, &values, &addresses, &targets, &stores, &out}) {
								REQUIRE(array->isIntact());
							}
						}
					}
				}
			}
		}
	}
}

#endif

} // namespace nautilus::compiler
