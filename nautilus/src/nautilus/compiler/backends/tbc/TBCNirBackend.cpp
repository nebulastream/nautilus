#include "nautilus/compiler/backends/tbc/TBCNirBackend.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/backends/NirCodeProfile.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/compiler/backends/tbc/TBCClosure.hpp"
#include "nautilus/compiler/backends/tbc/TBCExecutable.hpp"
#include "nautilus/compiler/backends/tbc/TBCNirLowering.hpp"
#include "nautilus/compiler/backends/tbc/TBCProgramSetup.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <chrono>

namespace nautilus::compiler::tbc {

std::unique_ptr<Executable> TBCNirBackend::compile(std::shared_ptr<const nir::Module> modulePtr,
                                                   const nirbackend::CompileContext& context) const {
	const auto backendStart = std::chrono::steady_clock::now();
	modulePtr = nirbackend::legalizeExtensions(std::move(modulePtr), context);
	const nir::Module& module = *modulePtr;
	if (context.cancellation != nullptr && context.cancellation->cancelled()) {
		return nullptr;
	}

	auto program = std::make_shared<TBCProgram>();
	program->owner = modulePtr;
	configureProgram(*program, context.options);

	// every signature and the function index exist before any function is lowered
	program->functions.resize(module.functions.size());
	for (uint32_t i = 0; i < module.functions.size(); ++i) {
		const auto& record = module.functions[i];
		if (record.level != static_cast<uint8_t>(nir::Level::SSA)) {
			throw RuntimeException("tbc: function #" + std::to_string(i) + " is not an SSA function");
		}
		auto& function = program->functions[i];
		function.name = std::string(module.name(record.nameId));
		program->functionIndex[function.name] = i;
		const auto& signature = module.signatures[record.signature];
		function.returnType = tbcTypeOfWord(signature.result);
		for (uint32_t p = 0; p < signature.paramCount; ++p) {
			function.argTypes.push_back(tbcTypeOfWord(module.paramType(signature, p)));
		}
	}
	createClosures(*program);

	// the lines of the dump
	program->recordSources |=
	    !module.debugInstLocations.empty() && context.dumpHandler.shouldDump("after_tbc_generation");

	int64_t totalInstructions = 0;
	int64_t maxRegisters = 0;
	for (uint32_t i = 0; i < module.functions.size(); ++i) {
		if (context.cancellation != nullptr && context.cancellation->cancelled()) {
			return nullptr;
		}
		auto& function = program->functions[i];
		TBCNirLowering::lower(module, i, *program, function, context.host);
		totalInstructions += static_cast<int64_t>(function.code.size());
		maxRegisters = std::max<int64_t>(maxRegisters, function.regSlots);
	}

	context.dumpHandler.dump("after_tbc_generation", "tbc", [&program, &module]() {
		std::string out;
		for (uint32_t f = 0; f < program->functions.size(); ++f) {
			const auto& function = program->functions[f];
			out += function.toString([&](size_t pc) {
				const auto inst = pc < function.nirInst.size() ? function.nirInst[pc] : nir::NONE;
				const auto location = inst != nir::NONE ? module.locationOf(f, inst) : nir::NONE;
				return location != nir::NONE ? "  ; " + module.locationText(location) : std::string();
			});
			out += "\n";
		}
		return out;
	});

	finishProgram(*program, context.options, context.statistics, totalInstructions, maxRegisters, backendStart);

	// D14: the stitched code of the copy-and-patch mode is code in executable memory that no ELF names, so its
	// functions and regions are published like those of asmjit; each stitched instruction is a mark. The interpreter
	// runs the handlers of the host binary, which the host's own symbols name.
	ModuleIndex symbols = NO_MODULE;
	if (program->recordSources && program->jit != nullptr && program->jit->base != 0) {
		const auto& jit = *program->jit;
		NirCodeMap map;
		map.base = jit.base;
		map.size = jit.functionsEnd;
		map.functionOffsets.assign(module.functions.size(), jit.functionsEnd);
		uint32_t next = jit.functionsEnd;
		for (uint32_t f = static_cast<uint32_t>(program->functions.size()); f-- > 0;) {
			const auto& words = jit.wordOffsets[f];
			if (!words.empty()) {
				next = words[0];
			}
			map.functionOffsets[f] = next;
		}
		for (uint32_t f = 0; f < program->functions.size(); ++f) {
			const auto& words = jit.wordOffsets[f];
			const auto& sources = program->functions[f].nirInst;
			for (uint32_t w = 0; w < words.size() && w < sources.size(); ++w) {
				if (w == 0 || words[w] != 0) {
					map.marks.push_back(NirCodeMark {f, sources[w], words[w]});
				}
			}
		}
		symbols = publishNirCode(module, map, context.options, newCodeUnit("tbc"));
	}
	auto executable = std::make_unique<TBCExecutable>(std::move(program), nirbackend::functionsNeedingCapture(module));
	executable->publishedSymbols(symbols);
	return executable;
}

} // namespace nautilus::compiler::tbc
