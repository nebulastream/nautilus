#include "ProgramTest.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/config.hpp"
#include <algorithm>

#ifdef ENABLE_TRACING
#include "Golden.hpp"
#include "NirTestUtil.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Printer.hpp"
#include <regex>
#endif

namespace nautilus::testing {

std::vector<RegisteredProgram>& registeredPrograms() {
	static std::vector<RegisteredProgram> programs;
	return programs;
}

namespace {

void forEachProgram(const std::string& category, const std::function<void(const RegisteredProgram&)>& body) {
	size_t programs = 0;
	for (const auto& program : registeredPrograms()) {
		if (program.name.starts_with(category + "/")) {
			++programs;
			DYNAMIC_SECTION(program.name) {
				body(program);
			}
		}
	}
	REQUIRE(programs > 0);
}

} // namespace

void checkProgramsWith(const std::string& category, const OptionsTweak& tweak) {
	forEachProgram(category, [&](const RegisteredProgram& program) {
		for (const auto& backend : availableBackends()) {
			DYNAMIC_SECTION(backend) {
				auto engine = makeEngine(backend, tweak);
				program.run(engine);
			}
		}
	});
}

void checkProgramsOn(const std::string& category, engine::NautilusEngine& engine) {
	forEachProgram(category, [&](const RegisteredProgram& program) { program.run(engine); });
}

namespace details {

namespace {

/// `<data folder>/<category>/<kind>/<name><extension>`
[[maybe_unused]] std::filesystem::path referenceFile(const ProgramOptions& options, const std::string& name,
                                                     const std::string& kind, const std::string& extension) {
	const auto separator = name.find('/');
	REQUIRE(separator != std::string::npos);
	return std::filesystem::path(options.dataFolder) / name.substr(0, separator) / kind /
	       (name.substr(separator + 1) + extension);
}

/// The stage of one backend, with a directory for the dumps that is gone afterwards.
[[maybe_unused]] void runBackend(const std::string& backend, const ProgramStages& stages) {
	const TemporaryDirectory dumps;
	auto engine = makeEngine(backend, [&](engine::Options& options) {
		options.setOption("dump.all", true);
		options.setOption("dump.path", dumps.path());
		options.setOption("ir.verifyAfterEachPass", true);
		if (stages.options.tweak) {
			stages.options.tweak(options);
		}
	});
	stages.onEngine(engine, backend);
}

} // namespace

#ifdef ENABLE_TRACING

struct EvaluatedProgram::State {
	explicit State(nir::Module ssa) : module(std::move(ssa)), evaluator(module) {
	}
	nir::Module module;
	nir::test::Evaluator evaluator;
};

EvaluatedProgram::EvaluatedProgram(const std::function<void()>& wrapper)
    : state_(std::make_unique<State>(traceToSsa(wrapper))) {
}
EvaluatedProgram::~EvaluatedProgram() = default;

uint64_t EvaluatedProgram::call(std::span<const uint64_t> arguments) {
	return state_->evaluator.call("execute", arguments);
}

namespace {

void checkTrace(const std::string& name, const ProgramOptions& options, const std::function<void()>& wrapper) {
	common::Arena arena;
	const auto module = traceToNir(wrapper, arena);
	REQUIRE(nirProblems(module) == "");
	REQUIRE(nirProblems(conversion::convert(module)) == "");
#ifdef __clang__
	// The order in which a compiler evaluates the operands of `a + b * c` is its own, and the trace follows it: the
	// reference dumps are those of Clang.
	if (options.referenceDump != ProgramOptions::Dump::No) {
		const auto file = referenceFile(options, name, "nir", ".nir");
		// host addresses differ from run to run; the dump keeps the shape of the pointers table
		static const std::regex address("0x[0-9a-f]+");
		const auto text = std::regex_replace(nir::print(module), address, "0x0");
		if (options.referenceDump == ProgramOptions::Dump::Required) {
			checkGolden(file, text);
		} else {
			checkGoldenIfPresent(file, text);
		}
	}
#else
	(void) name;
	(void) options;
#endif
}

#if defined(ENABLE_LLVM_IR_TEST) && defined(ENABLE_MLIR_BACKEND)
void checkLlvmIrStage(const ProgramStages& stages) {
	const auto expanded = referenceFile(stages.options, stages.name, "llvm-ir", ".ll");
	const auto called = referenceFile(stages.options, stages.name, "llvm-ir", ".no-intrinsics.ll");
	const bool create = goldenUpdate() == GoldenUpdate::All;
	if (!std::filesystem::exists(expanded) && !std::filesystem::exists(called) && !create) {
		return;
	}
	SECTION("llvm-ir") {
		for (const auto& reference : {expanded, called}) {
			if (std::filesystem::exists(reference) || (create && reference == expanded)) {
				const TemporaryDirectory directory;
				auto engine = makeLlvmIrEngine(directory.path(), reference == expanded, stages.options.tweak);
				compareLlvmIr(stages.llvmIr(engine), reference);
			}
		}
	}
}
#endif

} // namespace

#endif

void runStages(const ProgramStages& stages) {
	if (stages.options.interpreter) {
		SECTION("interpreter") {
			auto engine = makeEngine("interpreter");
			stages.onEngine(engine, "interpreter");
		}
	}
#ifdef ENABLE_TRACING
	SECTION("nir") {
		checkTrace(stages.name, stages.options, stages.wrapper);
	}
	if (stages.options.evaluator) {
		SECTION("evaluator") {
			EvaluatedProgram program(stages.wrapper);
			stages.onEvaluator(program);
		}
	}
	const auto& notOn = stages.options.notOn;
	for (const auto& backend : availableBackends()) {
		if (std::find(notOn.begin(), notOn.end(), backend) != notOn.end()) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			runBackend(backend, stages);
		}
	}
#if defined(ENABLE_LLVM_IR_TEST) && defined(ENABLE_MLIR_BACKEND)
	checkLlvmIrStage(stages);
#endif
#endif
}

} // namespace details

} // namespace nautilus::testing
