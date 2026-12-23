// The kernels of VectorKernels.hpp on every backend, vectorized for the instruction sets of this CPU and expanded to
// scalar code: memory and result must be those of the original loop in the reference evaluator.
#include "../common/NirEval.hpp"
#include "../common/VectorKernels.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/options.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <functional>
#include <utility>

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

uint64_t call(Executable& code, const VectorKernel& kernel, bool returnsDouble, const std::vector<uint64_t>& args) {
	if (kernel.args.back() == Arg::F64Bound) {
		return returnsDouble ? callCounted<double, double>(code, args) : callCounted<uint64_t, double>(code, args);
	}
	return returnsDouble ? callCounted<double, void>(code, args) : callCounted<uint64_t, void>(code, args);
}

/// The names of the backends of this build.
std::vector<std::string> backends() {
	std::vector<std::string> names;
	for (const char* name : {"tbc", "asmjit", "mlir", "cpp"}) {
		if (nirbackend::NirBackendRegistry::instance().find(name) != nullptr) {
			names.emplace_back(name);
		}
	}
	return names;
}

/// Runs `kernel`, compiled with `options`, against the evaluator. Returns what the pass says about the loop.
std::string check(const VectorKernel& kernel, const std::string& backendName, engine::Options options, int runs) {
	const auto original = parseKernel(kernel.body);
	options.setOption("ir.vectorize", true);
	options.setOption("ir.vectorize.noOverlap", kernel.noOverlap);
	options.setOption("ir.vectorize.groupUpdates", kernel.noOverlap);
	passes::PassManager manager;
	passes::addOptionalPasses(manager, passes::optionalPassesOf(options), backendName, options);
	manager.addPass(passes::makeLegalizeVectorsPass(passes::vectorTargetOf(backendName, options)));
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
	const auto code = nirbackend::NirBackendRegistry::instance().find(backendName)->compile(module, context);
	REQUIRE(code != nullptr);

	const bool returnsDouble =
	    nir::typeOf(original.signatures[original.functions[0].signature].result) == nir::TypeId::F64;
	std::mt19937_64 random(11);
	for (int run = 0; run < runs; ++run) {
		KernelInput input(kernel, random, !kernel.noOverlap && run % 3 == 0);
		const auto before = input.memory;
		const uint64_t want = nir::test::Evaluator(original).call("kernel", input.args);
		const auto after = input.memory;
		std::copy(before.begin(), before.end(), input.memory.begin());
		const uint64_t got = call(*code, kernel, returnsDouble, input.args);
		INFO(kernel.name << " run " << run << "\n" << nir::print(*module));
		REQUIRE((want == got || (returnsDouble && testing::sameWord(want, got))));
		REQUIRE(std::equal(after.begin(), after.end(), input.memory.begin(), testing::sameWord));
	}
	return notes.empty() ? "" : notes[0];
}

} // namespace

TEST_CASE("vectorized loops on every backend") {
	for (const auto& backend : backends()) {
		for (const std::string isa : {"auto", "avx2", "scalar"}) {
			for (const auto& kernel : testing::vectorKernels()) {
				DYNAMIC_SECTION(backend << " " << isa << " " << kernel.name) {
					engine::Options options;
					options.setOption("ir.vectorize.isa", isa);
					// (a system compiler per kernel is slow)
					const auto note = check(kernel, backend, options, backend == "cpp" ? 60 : 300);
					INFO(note);
					if (isa == "scalar") {
						CHECK((note.find("not vectorized") == std::string::npos) == kernel.vectorized);
					}
				}
			}
		}
	}
}

TEST_CASE("random vectorized loops on every backend") {
	const char* wanted = std::getenv("NAUTILUS_VECTORIZE_LOOPS"); // more of them for a long run
	for (const auto& backend : backends()) {
		for (const std::string isa : {"auto", "avx2", "scalar"}) {
			DYNAMIC_SECTION(backend << " " << isa) {
				engine::Options options;
				options.setOption("ir.vectorize.isa", isa);
				uint64_t loops = wanted != nullptr ? std::strtoull(wanted, nullptr, 10) : 40;
				if (backend == "cpp") {
					loops = std::min<uint64_t>(loops, 3);
				}
				for (uint64_t seed = 0; seed < loops; ++seed) {
					INFO("seed " << seed);
					check(testing::RandomKernel(seed).make(), backend, options, 10);
				}
			}
		}
	}
}

} // namespace nautilus::compiler
