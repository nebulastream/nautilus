#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <chrono>
#ifdef ENABLE_TBC_BACKEND
#include "nautilus/compiler/backends/tbc/TBCNirBackend.hpp"
#endif
#ifdef ENABLE_C_BACKEND
#include "nautilus/compiler/backends/cpp/CPPNirBackend.hpp"
#endif
#ifdef ENABLE_MLIR_BACKEND
#include "nautilus/compiler/backends/mlir/MLIRNirBackend.hpp"
#endif
#ifdef ENABLE_ASMJIT_BACKEND
#include "nautilus/compiler/backends/asmjit/AsmJitNirBackend.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirLowering.hpp"
#endif

namespace nautilus::compiler::nirbackend {

PayloadResult NirBackend::compilePayload(const std::shared_ptr<const nir::Module>&, const CompileContext&) const {
	return {nullptr, "backend"};
}

LinkableResult NirBackend::compileLinkable(const std::shared_ptr<const nir::Module>&, const LinkableRequest&,
                                           const CompileContext&) const {
	LinkableResult result;
	result.reason = "backend";
	return result;
}

std::vector<std::string> NirBackend::payloadDependence(const std::vector<void*>& addresses,
                                                       const engine::Options&) const {
	return std::vector<std::string>(addresses.size());
}

std::string NirBackend::payloadTarget(const engine::Options&) const {
	return {};
}

LoadedPayload NirBackend::loadPayload(const std::shared_ptr<const nir::Module>&, const nir::NativePayload&,
                                      const CompileContext&) const {
	return {nullptr, "backend"};
}

NirBackend::~NirBackend() = default;

NirBackendRegistry& NirBackendRegistry::instance() {
	static NirBackendRegistry registry;
	return registry;
}

NirBackendRegistry::NirBackendRegistry() {
#ifdef ENABLE_TBC_BACKEND
	registerBackend("tbc", std::make_unique<tbc::TBCNirBackend>());
#endif
#ifdef ENABLE_C_BACKEND
	registerBackend("cpp", std::make_unique<cpp::CPPNirBackend>());
#endif
#ifdef ENABLE_MLIR_BACKEND
	registerBackend("mlir", std::make_unique<mlir::MLIRNirBackend>());
#endif
#if defined(ENABLE_ASMJIT_BACKEND) && defined(NAUTILUS_ASMJIT_NIR_LOWERING)
	registerBackend("asmjit", std::make_unique<asmjit::AsmJitNirBackend>());
#endif
}

void NirBackendRegistry::registerBackend(const std::string& name, std::unique_ptr<NirBackend> backend) {
	backends_[name] = std::move(backend);
}

const NirBackend* NirBackendRegistry::find(const std::string& name) const {
	auto it = backends_.find(name);
	return it == backends_.end() ? nullptr : it->second.get();
}

namespace detail {
std::shared_ptr<const nir::Module> legalize(std::shared_ptr<const nir::Module> module, const CompileContext& context,
                                            passes::ExtensionTarget target, std::string_view enableIntrinsicsOption) {
	const auto start = std::chrono::steady_clock::now();
	target.useExpansions = context.options.getOptionOrDefault("ir.expandExtensions", true);
	if (!enableIntrinsicsOption.empty() && !context.options.getOptionOrDefault(enableIntrinsicsOption, true)) {
		target.keepsType = nullptr;
		target.lowersOp = nullptr;
		target.expandsCall = nullptr;
	}
	std::shared_ptr<const nir::Module> legal;
	try {
		legal = passes::legalizedFor(module, target);
	} catch (const passes::UnsupportedExtension& e) {
		throw NotImplementedException(e.what());
	}
	if (context.options.getOptionOrDefault("tracing.verifyNir", false)) {
		if (const auto diagnostics = nir::verify(*legal); !diagnostics.empty()) {
			throw RuntimeException("the legalized module does not verify: " + diagnostics.front().str() + "\n" +
			                       nir::print(*legal) + "\nfrom\n" + nir::print(*module));
		}
	}
	context.dumpHandler.dump("after_nir_legalization", "nir", [&]() { return nir::printAnnotated(*legal); });
	if (context.statistics != nullptr) {
		context.statistics->recordTimingMs("extensions.legalization.ms", start);
		context.statistics->set("extensions.legalizedInstructions", static_cast<int64_t>(legal->insts.size()));
	}
	return legal;
}
} // namespace detail

HostEnvironment hostEnvironmentFor(const link::ImportLink* importLink, const engine::Options& options) {
	HostEnvironment host;
	if (importLink != nullptr) {
		host.imports = &importLink->slots;
	}
	if (const auto& symbols = options.symbolEnvironment(); symbols && symbols->resolver()) {
		host.resolveSymbol = [symbols](std::string_view name) -> void* {
			return symbols->resolver()(name);
		};
	}
	if (const auto& bindings = options.getRuntimeBindings(); !bindings.entries().empty()) {
		// a copy of the snapshot: the lowering may outlive the options
		host.bindingAddress = [bindings](const nir::Module& module, uint32_t index) -> void* {
			const auto it = bindings.entries().find(std::string(module.name(module.bindings.at(index).nameId)));
			return it == bindings.entries().end() ? nullptr : it->second->address;
		};
	}
	return host;
}

void checkStackSlots(std::span<const nir::AllocaRecord> allocas, const char* backend, uint64_t limit) {
	uint64_t total = 0;
	for (const auto& alloca : allocas) {
		total += uint64_t {alloca.size} + alloca.align;
	}
	if (total > limit) {
		throw NotImplementedException(std::string(backend) + ": the stack slots of a function take " +
		                              std::to_string(total) + " bytes, more than the limit of " +
		                              std::to_string(limit));
	}
}

void* resolvePointer(const nir::Module& module, uint32_t pointerIndex, const HostEnvironment& host) {
	const auto& record = module.pointers.at(pointerIndex);
	switch (static_cast<nir::PointerMode>(record.mode)) {
	case nir::PointerMode::ProcessLocal:
		return reinterpret_cast<void*>(record.address);
	case nir::PointerMode::PortableByName: {
		const auto name = module.name(record.nameId);
		void* address = host.resolveSymbol ? host.resolveSymbol(name) : nullptr;
		if (address == nullptr) {
			throw RuntimeException(
			    "the symbol \"" + std::string(name) + "\" of pointer #p" + std::to_string(pointerIndex) +
			    (host.resolveSymbol ? " cannot be resolved" : " cannot be resolved: no SymbolResolver is installed"));
		}
		return address;
	}
	case nir::PointerMode::PortableBuildId: {
		const auto buildId = module.name(record.nameId);
		void* address = process::resolveInElf(buildId, record.address);
		if (address == nullptr) {
			throw RuntimeException("pointer #p" + std::to_string(pointerIndex) + " is offset " +
			                       std::to_string(record.address) + " of the loaded object with the build id " +
			                       std::string(buildId) + ", which this process does not have");
		}
		return address;
	}
	}
	throw RuntimeException("a pointer of an unknown mode");
}

} // namespace nautilus::compiler::nirbackend
