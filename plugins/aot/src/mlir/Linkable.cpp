// Objects for the linker of a program without an engine (docs/plans/nautilus-0.4/21-aot.md §4).
#include "Linkable.hpp"
#include "LinkNames.hpp"
#include "MachOObject.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/mlir/LLVMIROptimizer.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirBackend.hpp"
#include "nautilus/compiler/backends/mlir/MLIRThreadState.hpp"
#include "nautilus/compiler/backends/mlir/ObjectCompiler.hpp"
#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <llvm/Support/Error.h>
#include <set>
#include <stdexcept>

namespace nautilus::aot {

using namespace compiler::mlir;
namespace nirbackend = compiler::nirbackend;

namespace {

/// Whether the backend makes objects for a linker here: ELF where it makes payloads, and Mach-O on Apple silicon.
constexpr bool platformHasLinkableObjects() {
#if defined(__APPLE__) && defined(__aarch64__)
	return true;
#else
	return platformHasPayloads();
#endif
}

} // namespace

LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>& input, const LinkableRequest& request,
                               const engine::ModuleOptions& options) {
	LinkableResult result;
	const auto refuse = [&](const char* reason) {
		result.reason = reason;
		return result;
	};
	if (!platformHasLinkableObjects()) {
		return refuse("target");
	}
	if (transformsModule(options)) {
		return refuse("inlining");
	}
	const compiler::DumpHandler dumpHandler(options, "aot");
	std::vector<std::shared_ptr<const void>> resources;
	const auto source = compiler::CompilationPipeline::runPasses(input, "mlir", options, dumpHandler, resources);
	if (!resources.empty()) {
		return refuse("resources"); // objects of this process that the code refers to
	}
	auto host = nirbackend::hostEnvironmentFor(nullptr, options);
	// a name that no resolver of the options knows is a symbol of this process: to find the function that the backend
	// expands calls of
	host.resolveSymbol = [known = std::move(host.resolveSymbol),
	                      process = dlSymbolResolver()](std::string_view name) -> void* {
		void* address = known ? known(name) : nullptr;
		return address != nullptr ? address : process(name);
	};
	const nirbackend::CompileContext compileContext {dumpHandler, options, nullptr, nullptr, std::move(host)};
	// code generation calls these on its own, and would call the function of the module
	for (const auto& function : source->functions) {
		auto name = request.prefix + std::string(source->name(function.nameId));
		if (function.visibility == static_cast<uint8_t>(nir::Visibility::Exported) &&
		    (isSystemSymbol(name) || name == PERSONALITY || name == PAYLOAD_THROW_ARITH)) {
			result.names.push_back(std::move(name));
		}
	}
	if (!result.names.empty()) {
		return refuse("exports");
	}
	// Unlike a payload, the object does not refer to the tables of an image, so the module may be another one.
	const auto module =
	    nirbackend::legalizeExtensions(source, compileContext, &mlirExtensionTarget, "mlir.enableIntrinsics");
	auto& machine = MLIRThreadState::current().targetMachineFor(
	    options.getOptionOrDefault<std::string>("engine.mlir.targetCpu", "host"), OBJECT_CODEGEN_LEVEL,
	    /*relocatable=*/true);
	auto lowered = lowerForObject(*module, compileContext.host, options);
	llvm::LLVMContext llvmContext;
	auto llvmModule = translateForObject(lowered, options, machine, llvmContext);
	if (llvmModule == nullptr) {
		return refuse("embeddedAddress");
	}
	defineDataObjects(*llvmModule, *module, lowered.imports);
	if (auto error = LLVMIROptimizer::getLLVMOptimizerPipeline(options, compileContext.dumpHandler,
	                                                           &machine)(llvmModule.get())) {
		throw RuntimeException("Could not optimize the LLVM module: " + llvm::toString(std::move(error)));
	}
	result.names = referredIntrinsics(*llvmModule, *module, lowered.imports);
	if (!result.names.empty()) {
		return refuse("intrinsics");
	}
	giveLinkNames(*llvmModule, *module, lowered.imports, request);
	result.object = generateObject(*llvmModule, machine);

	// The object profile of a payload fits here as well. What it does not accept, or a symbol that nothing explains, is
	// a mistake of this backend: an application must never get such an object.
	const auto info = platformHasPayloads() ? inspectPayloadObject(result.object) : inspectMachOObject(result.object);
	if (!info.error.empty()) {
		throw std::logic_error("mlir: the object cannot be given to a linker: " + info.error);
	}
	std::set<std::string> named;
	for (const auto& pointer : module->pointers) {
		if (pointer.nameId != nir::NONE) {
			named.emplace(module->name(pointer.nameId));
		}
	}
	std::set<std::string> bound;
	for (const auto& binding : module->bindings) {
		bound.insert(runtime_binding::symbolName(module->name(binding.nameId)));
	}
	std::set<std::string> intrinsics;
	for (const auto& import : lowered.imports) {
		if (import.cls == nir::ImportClass::Intrinsic) {
			intrinsics.insert(linkNameOf(*module, import.index));
		}
	}
	for (const auto& name : info.undefined) {
		if (named.contains(name)) {
			result.undefined.push_back({name, nir::ImportClass::Pointer});
		} else if (intrinsics.contains(name) && !isSystemSymbol(name)) {
			result.undefined.push_back({name, nir::ImportClass::Intrinsic});
		} else if (bound.contains(name)) {
			result.undefined.push_back({name, nir::ImportClass::Binding});
		} else if (name == PAYLOAD_THROW_ARITH || name == request.runtimeVersion) {
			result.undefined.push_back({name, nir::ImportClass::RuntimeHelper});
		} else if (name == PERSONALITY || isSystemSymbol(name)) {
			result.undefined.push_back({name, nir::ImportClass::SystemSymbol});
		} else {
			throw std::logic_error("mlir: the object refers to the unknown symbol " + name);
		}
	}
	result.triple = machine.getTargetTriple().str();
	result.cpu = machine.getTargetCPU().str();
	result.features = featuresOf(machine);
	return result;
}

} // namespace nautilus::aot
