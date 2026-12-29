// Native payloads (docs/plans/nautilus-0.4/07-serialization.md §2.1, §2.2, plan M5.6): one relocatable object for a
// self-contained module, and the linking of such an object into another process.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/CurrentException.hpp"
#include "nautilus/compiler/backends/mlir/ExceptionPersonality.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/LLVMIROptimizer.hpp"
#include "nautilus/compiler/backends/mlir/MLIRExecutable.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirBackend.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/compiler/backends/mlir/MLIRPassManager.hpp"
#include "nautilus/compiler/backends/mlir/MLIRThreadState.hpp"
#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"
#include "nautilus/compiler/backends/mlir/debug/DebugInfoOptions.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <llvm/ADT/StringSet.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/ExecutionEngine/Orc/CompileUtils.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/xxhash.h>
#include <llvm/TargetParser/AArch64TargetParser.h>
#include <llvm/TargetParser/Host.h>
#include <map>
#include <mlir/Target/LLVMIR/Export.h>
#include <set>

namespace nautilus::compiler::mlir {

namespace {

constexpr const char* BACKEND = "mlir";
constexpr auto CODEGEN_LEVEL = llvm::CodeGenOptLevel::Aggressive;

constexpr bool platformHasPayloads() {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
	return true;
#else
	return false;
#endif
}

#if defined(__aarch64__)
/// Whether code that uses the feature `name` faults on a CPU without it. The other features of a target machine are
/// tuning. Linux reports only some of the extensions of an AArch64 CPU, and LLVM derives the others from its name, so
/// what counts here is LLVM's list of extensions, and the versions of the architecture (`v8.2a`), which stand for
/// several.
bool isInstructionSetFeature(llvm::StringRef name) {
	static const llvm::StringSet<> extensions = [] {
		llvm::StringSet<> names;
		for (const auto& extension : llvm::AArch64::Extensions) {
			names.insert(extension.PosTargetFeature.ltrim('+'));
		}
		return names;
	}();
	return extensions.contains(name) || name.starts_with("v8") || name.starts_with("v9");
}
#else
/// Whether code that uses the feature `name` faults on a CPU without it. Host detection knows every such feature; what
/// a target machine enables beyond them is tuning.
bool isInstructionSetFeature(llvm::StringRef name) {
	static const llvm::StringMap<bool> features = llvm::sys::getHostCPUFeatures();
	return features.contains(name);
}
#endif

/// The instruction-set features `machine` compiles for.
std::set<std::string> enabledFeatures(const llvm::TargetMachine& machine) {
	std::set<std::string> enabled;
	for (const auto& feature : machine.getMCSubtargetInfo()->getEnabledProcessorFeatures()) {
		if (isInstructionSetFeature(feature.Key)) {
			enabled.insert(feature.Key);
		}
	}
	return enabled;
}

/// Whether the host has the instruction-set feature `name`, as LLVM names it.
bool hostHasFeature(const std::string& name) {
#if defined(__aarch64__)
	// what LLVM compiles for on this host, and the baseline that it assumes of every CPU
	static const std::set<std::string> features = [] {
		auto& state = MLIRThreadState::current();
		auto all = enabledFeatures(state.targetMachineFor("host", CODEGEN_LEVEL, /*relocatable=*/true));
		all.merge(enabledFeatures(state.targetMachineFor("generic", CODEGEN_LEVEL, /*relocatable=*/true)));
		return all;
	}();
	return features.contains(name);
#else
	static const llvm::StringMap<bool> features = llvm::sys::getHostCPUFeatures();
	return features.lookup(name);
#endif
}

/// The instruction-set features `machine` compiles for, sorted: `+avx2,+fma,...`.
std::string featuresOf(const llvm::TargetMachine& machine) {
	std::string text;
	for (const auto& name : enabledFeatures(machine)) {
		text += (text.empty() ? "+" : ",+") + name;
	}
	return text;
}

/// The first feature of `features` that this host lacks, or an empty string.
std::string missingFeature(const std::string& features) {
	size_t begin = 0;
	while (begin < features.size()) {
		const auto end = std::min(features.find(',', begin), features.size());
		const auto entry = features.substr(begin, end - begin);
		begin = end + 1;
		if (entry.starts_with('+')) {
			if (!hostHasFeature(entry.substr(1))) {
				return entry.substr(1);
			}
		} else if (!entry.starts_with('-')) {
			return entry;
		}
	}
	return {};
}

bool isAddressConstant(const llvm::Value* value) {
	const auto* expression = llvm::dyn_cast<llvm::ConstantExpr>(value);
	if (expression == nullptr || expression->getOpcode() != llvm::Instruction::IntToPtr) {
		return false;
	}
	const auto* integer = llvm::dyn_cast<llvm::ConstantInt>(expression->getOperand(0));
	return integer != nullptr && !integer->isZero();
}

/// Whether the module has an integer constant as a pointer: an address of this process that the lowering of an
/// extension or an intrinsic put there. The lowering of the core refers to everything by symbol.
bool embedsAddress(const llvm::Module& module) {
	for (const auto& function : module) {
		for (const auto& instruction : llvm::instructions(function)) {
			if (const auto* cast = llvm::dyn_cast<llvm::IntToPtrInst>(&instruction)) {
				const auto* integer = llvm::dyn_cast<llvm::ConstantInt>(cast->getOperand(0));
				if (integer != nullptr && !integer->isZero()) {
					return true;
				}
			}
			for (const auto& operand : instruction.operands()) {
				if (isAddressConstant(operand.get())) {
					return true;
				}
			}
		}
	}
	return false;
}

/// The empty `asm` around an imported address (MLIRNirLowering.cpp) only hides where the address comes from.
void markAddressBarriers(llvm::Module& module) {
	for (auto& function : module) {
		for (auto& instruction : llvm::instructions(function)) {
			auto* call = llvm::dyn_cast<llvm::CallInst>(&instruction);
			const auto* code = call == nullptr ? nullptr : llvm::dyn_cast<llvm::InlineAsm>(call->getCalledOperand());
			if (code != nullptr && code->getAsmString().empty() && !code->hasSideEffects()) {
				call->setDoesNotAccessMemory();
				call->setDoesNotThrow();
				call->addFnAttr(llvm::Attribute::WillReturn);
			}
		}
	}
}

bool wantsDebugInfo(const engine::Options& options) {
	const auto debug = debugInfoOptionsFromEngineOptions(options);
	return debug.emitDebugInfo() || debug.enableDebug || debug.enablePerf || debug.enableSampleSymbols;
}

/// What the import `import` denotes in this process. Throws the reason if it cannot be bound.
void* resolveImport(const nir::Module& module, const nir::PayloadImport& import,
                    const nirbackend::HostEnvironment& host) {
	const auto inBounds = [&](size_t size) {
		if (import.index >= size) {
			throw RuntimeException("import " + import.symbol + " refers to entry " + std::to_string(import.index) +
			                       " of a table of " + std::to_string(size));
		}
	};
	const auto intrinsic = [&]() -> const ext::IntrinsicInfo& {
		inBounds(module.extensions.size());
		nir::CalleeRecord callee {};
		callee.target = import.index;
		const auto* info = module.extensions[import.index].kind == static_cast<uint8_t>(nir::ExtensionKind::Intrinsic)
		                       ? nir::intrinsicOf(module, callee)
		                       : nullptr;
		if (info == nullptr) {
			throw RuntimeException("import " + import.symbol + " is not an intrinsic of this process");
		}
		return *info;
	};
	switch (import.cls) {
	case nir::ImportClass::Pointer:
		inBounds(module.pointers.size());
		// A raw address (mode 0) is that of the module the payload is linked with, which is of this process: the code
		// was compiled without it, perhaps for another module of the same shape (08 §2, "Raw addresses").
		return nirbackend::resolvePointer(module, import.index, host);
	case nir::ImportClass::Binding:
		inBounds(module.bindings.size());
		return host.bindingAddress ? host.bindingAddress(module, import.index) : nullptr;
	case nir::ImportClass::Data:
		inBounds(module.data.size());
		return const_cast<std::remove_cvref_t<decltype(module.dataBytes[0])>*>(module.dataBytes.data() +
		                                                                       module.data[import.index].byteOffset);
	case nir::ImportClass::RuntimeHelper:
		if (import.symbol == PAYLOAD_THROW_ARITH) {
			return nirbackend::throwArithTarget();
		}
		if (import.symbol == PAYLOAD_PERSONALITY) {
			return exceptionPersonalityAddress();
		}
		return nullptr;
	case nir::ImportClass::SystemSymbol:
		return systemSymbolAddress(import.symbol);
	case nir::ImportClass::Intrinsic:
		return intrinsic().fallback;
	case nir::ImportClass::IntrinsicThunk:
		return intrinsic().captureThunk;
	case nir::ImportClass::Stub:
		// the stub of a `funcaddr` exists for an imported callee only, and a payload has no imports (13 §5.7)
		return nullptr;
	case nir::ImportClass::RegisteredSymbol: {
		const auto& hook = getLLVMBackendHooks().symbolAddress;
		if (!hook || !import.symbol.starts_with(PAYLOAD_REGISTERED_PREFIX)) {
			throw RuntimeException("import " + import.symbol + " needs a plugin that this process lacks");
		}
		return hook(import.symbol.substr(std::strlen(PAYLOAD_REGISTERED_PREFIX)));
	}
	}
	return nullptr;
}

/// Whether the options and the plugins of this process make `preOptModuleTransform` change the module.
bool transformsModule(const engine::Options& options) {
	const auto& hooks = getLLVMBackendHooks();
	return options.getOptionOrDefault("mlir.inline_invoke_calls", false) &&
	       (hooks.preOptModuleTransform || hooks.jitSymbolAddress || hooks.callNameOverride);
}

/// Whether the plugin behind the transform can say what it put into a module (LLVMBackendHooks.hpp).
bool transformIsPersistable() {
	const auto& hooks = getLLVMBackendHooks();
	return hooks.preOptModuleTransform && hooks.callNameOverride && hooks.codeIdentity && hooks.symbolName &&
	       hooks.symbolAddress;
}

/// XXH3-128 of what the transform splices into the code of `module` in this process: the identities of its native
/// callees that have one. Nothing if it splices nothing.
std::optional<std::vector<uint8_t>> splicedCode(const nir::Module& module, const nirbackend::HostEnvironment& host) {
	const auto& identity = getLLVMBackendHooks().codeIdentity;
	std::vector<std::string> identities;
	for (uint32_t i = 0; i < module.pointers.size(); ++i) {
		if (module.pointers[i].kind != static_cast<uint8_t>(nir::PointerKind::Callee)) {
			continue;
		}
		void* address = nullptr;
		try {
			address = nirbackend::resolvePointer(module, i, host);
		} catch (...) {
			continue; // the loader reports it
		}
		if (auto text = address != nullptr ? identity(address) : std::nullopt) {
			identities.push_back(std::to_string(i) + ":" + *text + "\n");
		}
	}
	if (identities.empty()) {
		return std::nullopt;
	}
	std::string all;
	for (const auto& text : identities) {
		all += text;
	}
	const auto hash = llvm::xxh3_128bits(llvm::ArrayRef(reinterpret_cast<const uint8_t*>(all.data()), all.size()));
	std::vector<uint8_t> bytes(16);
	std::memcpy(bytes.data(), &hash.low64, 8);
	std::memcpy(bytes.data() + 8, &hash.high64, 8);
	return bytes;
}

/// The address that a symbol of the transform stands for: the transform names what it adds by its address in this
/// process, as `0x…`.
void* addressOfName(llvm::StringRef name) {
	uintptr_t address = 0;
	if (!name.starts_with("0x") || name.getAsInteger(0, address)) {
		return nullptr;
	}
	return reinterpret_cast<void*>(address);
}

/// Gives the native callees of `module` the names by which the transform recognizes them. Returns the import symbol of
/// every name it gave.
std::map<std::string, std::string> nameCalleesForTransform(llvm::Module& llvmModule, const nir::Module& module,
                                                           const std::vector<nir::PayloadImport>& imports,
                                                           const nirbackend::HostEnvironment& host) {
	std::map<std::string, std::string> renamed;
	const auto& hook = getLLVMBackendHooks().callNameOverride;
	for (const auto& import : imports) {
		auto* function = import.cls == nir::ImportClass::Pointer ? llvmModule.getFunction(import.symbol) : nullptr;
		if (function == nullptr || !function->isDeclaration()) {
			continue;
		}
		void* address = nullptr;
		try {
			address = nirbackend::resolvePointer(module, import.index, host);
		} catch (...) {
			continue; // the loader reports it
		}
		const auto name = address != nullptr ? hook(address) : std::nullopt;
		// one function called with two signatures has two declarations and one name: the first one is transformed
		if (name && llvmModule.getNamedValue(*name) == nullptr) {
			function->setName(*name);
			renamed.emplace(*name, import.symbol);
		}
	}
	return renamed;
}

/// After the transform: every address that is left as a name becomes an import. Returns why the module cannot be a
/// payload, if it cannot.
std::string importTransformedNames(llvm::Module& llvmModule, const std::map<std::string, std::string>& renamed,
                                   std::vector<nir::PayloadImport>& imports) {
	std::vector<llvm::GlobalValue*> declarations;
	for (auto& global : llvmModule.global_values()) {
		// a constant whose value the optimizer knew is one too
		if (global.isDeclarationForLinker()) {
			declarations.push_back(&global);
		}
	}
	for (auto* global : declarations) {
		const auto name = global->getName().str();
		if (const auto it = renamed.find(name); it != renamed.end()) {
			global->setName(it->second); // not inlined, or not everywhere: an entry of the pointer table as before
			continue;
		}
		void* address = addressOfName(name);
		if (address == nullptr || global->use_empty()) {
			continue;
		}
		// what the inlined code refers to: in another process it is found by the name it was registered with
		const auto registered = getLLVMBackendHooks().symbolName(address);
		if (!registered) {
			return "inlining: an address without a registered name";
		}
		const auto symbol = PAYLOAD_REGISTERED_PREFIX + *registered;
		if (llvmModule.getNamedValue(symbol) != nullptr) {
			return "inlining: " + *registered + " is registered for two addresses";
		}
		global->setName(symbol);
		imports.push_back({symbol, nir::ImportClass::RegisteredSymbol, 0});
	}
	return {};
}

} // namespace

nirbackend::PayloadResult MLIRNirBackend::compilePayload(const std::shared_ptr<const nir::Module>& module,
                                                         const nirbackend::CompileContext& compileContext) const {
	if (!platformHasPayloads()) {
		return {nullptr, "target"};
	}
	const auto& options = compileContext.options;
	auto* statistics = compileContext.statistics;
	if (wantsDebugInfo(options)) {
		return {nullptr, "debugInfo"};
	}
	if (!module->imports.empty()) {
		return {nullptr, "imports"};
	}
	// An extension operation or type that the backend does not lower by itself is legalized before a compile: it
	// becomes its expansion or a call of its native fallback, an intrinsic that the image does not list. A payload
	// refers to the tables of the image by index (07 §2.1), so such a module has none, and the image is compiled.
	if (passes::usesExtensions(*module) && !passes::supportsExtensions(*module, mlirExtensionTarget())) {
		return {nullptr, "extension.legalized"};
	}
	// The hooks put bitcode that this process registered, and its addresses, into the module (07 §2.1). That can be
	// stored if the plugin says what the bitcode is (the cache has it in its key) and names the addresses.
	const bool transforms = transformsModule(options);
	if (transforms && !transformIsPersistable()) {
		return {nullptr, "inlining"};
	}
	const auto cancelled = [&] {
		return compileContext.cancellation != nullptr && compileContext.cancellation->cancelled();
	};
	if (cancelled()) {
		return {nullptr, "cancelled"};
	}
	const auto start = std::chrono::steady_clock::now();
	auto phaseStart = start;
	const auto endPhase = [&](const char* name) {
		if (statistics != nullptr) {
			statistics->recordTimingMs(name, phaseStart);
		}
		phaseStart = std::chrono::steady_clock::now();
	};
	auto& state = MLIRThreadState::current();
	auto& context = state.context(options.getOptionOrDefault("mlir.enableMultithreading", false));
	auto& machine = state.targetMachineFor(options.getOptionOrDefault<std::string>("engine.mlir.targetCpu", "host"),
	                                       CODEGEN_LEVEL, /*relocatable=*/true);

	MLIRIntrinsicManager intrinsics;
	if (options.getOptionOrDefault("mlir.enableIntrinsics", true)) {
		MLIRIntrinsicPluginRegistry::instance().registerAllIntrinsics(intrinsics);
	}
	auto lowered =
	    lowerNirToMLIR(context, *module, compileContext.host, options, &intrinsics, nullptr, NirLinkage::Persistable);
	endPhase("artifact.payloadLowering.ms");
	if (cancelled()) {
		return {nullptr, "cancelled"};
	}
	if (MLIRPassManager::lowerAndOptimizeMLIRModule(lowered.module, {}, debugInfoOptionsFromEngineOptions(options),
	                                                options.getOptionOrDefault<std::string>("mlir.passPipeline", ""),
	                                                false)) {
		throw RuntimeException("Could not lower and optimize MLIR module.");
	}
	llvm::LLVMContext llvmContext;
	auto llvmModule = ::mlir::translateModuleToLLVMIR(*lowered.module, llvmContext);
	if (!llvmModule) {
		throw RuntimeException("Could not translate the MLIR module to LLVM IR.");
	}
	llvmModule->setDataLayout(machine.createDataLayout());
	llvmModule->setTargetTriple(machine.getTargetTriple());
	llvmModule->setPICLevel(llvm::PICLevel::BigPIC);
	if (embedsAddress(*llvmModule)) {
		return {nullptr, "embeddedAddress"};
	}
	markAddressBarriers(*llvmModule);
	endPhase("artifact.payloadMlir.ms");
	if (cancelled()) {
		return {nullptr, "cancelled"};
	}
	std::map<std::string, std::string> renamed;
	if (transforms) {
		renamed = nameCalleesForTransform(*llvmModule, *module, lowered.imports, compileContext.host);
	}
	// runs the transform before its passes
	if (auto err = LLVMIROptimizer::getLLVMOptimizerPipeline(options, compileContext.dumpHandler,
	                                                         &machine)(llvmModule.get())) {
		throw RuntimeException("Could not optimize the LLVM module: " + llvm::toString(std::move(err)));
	}
	if (transforms) {
		if (auto reason = importTransformedNames(*llvmModule, renamed, lowered.imports); !reason.empty()) {
			return {nullptr, std::move(reason)};
		}
		// Not checked for embedded addresses again: an integer that the spliced code uses as a pointer is a constant
		// of its source (a sentinel, what a sanitizer compares with), the same wherever this bitcode is, and the
		// bitcode is part of the payload's identity. The transform itself refers to addresses by name only.
		// Spliced bitcode brings the requests of its translation unit to the static linker (autolinked libraries).
		// They mean nothing for code that is linked into a process, and the object would have sections for them.
		for (const char* name : {"llvm.linker.options", "llvm.dependent-libraries"}) {
			if (auto* metadata = llvmModule->getNamedMetadata(name)) {
				metadata->eraseFromParent();
			}
		}
	}
	endPhase("artifact.payloadOptimize.ms");
	if (cancelled()) {
		return {nullptr, "cancelled"};
	}
	auto object = llvm::orc::SimpleCompiler(machine)(*llvmModule);
	if (!object) {
		throw RuntimeException("Could not generate the object of a payload: " + llvm::toString(object.takeError()));
	}
	endPhase("artifact.payloadCodegen.ms");

	auto payload = std::make_shared<nir::NativePayload>();
	const auto* begin = reinterpret_cast<const uint8_t*>((*object)->getBufferStart());
	payload->object.assign(begin, begin + (*object)->getBufferSize());
	const auto info = inspectPayloadObject(payload->object);
	if (!info.error.empty()) {
		return {nullptr, "object: " + info.error};
	}
	std::map<std::string, nir::PayloadImport> known;
	for (auto& import : lowered.imports) {
		known.emplace(import.symbol, import);
	}
	for (const auto& name : info.undefined) {
		if (const auto it = known.find(name); it != known.end()) {
			payload->imports.push_back(it->second);
		} else if (systemSymbolAddress(name) != nullptr) {
			payload->imports.push_back({name, nir::ImportClass::SystemSymbol, 0});
		} else {
			return {nullptr, "symbol: " + name};
		}
	}
	payload->backend = BACKEND;
	if (transforms) {
		payload->inlinedBitcode = splicedCode(*module, compileContext.host);
	}
	payload->tier = 1;
	payload->llvmVersion = LLVM_VERSION_STRING;
	payload->triple = machine.getTargetTriple().str();
	payload->dataLayout = machine.createDataLayout().getStringRepresentation();
	payload->cpu = machine.getTargetCPU().str();
	payload->features = featuresOf(machine);
	if (statistics != nullptr) {
		statistics->recordTimingMs("artifact.payloadCompile.ms", start);
		statistics->set("artifact.payloadBytes", static_cast<int64_t>(payload->object.size()));
	}
	return {std::move(payload), {}};
}

std::vector<std::string> MLIRNirBackend::payloadDependence(const std::vector<void*>& addresses,
                                                           const engine::Options& options) const {
	std::vector<std::string> result(addresses.size());
	const bool handlers = options.getOptionOrDefault("mlir.enableIntrinsics", true);
	const bool transforms = transformsModule(options);
	const auto& identity = getLLVMBackendHooks().codeIdentity;
	for (size_t i = 0; i < addresses.size(); ++i) {
		if (handlers && MLIRIntrinsicPluginRegistry::instance().handles(addresses[i])) {
			result[i] = "*"; // the handler expands calls of the function, and has no name
		} else if (transforms && !identity) {
			result[i] = "*";
		} else if (transforms) {
			if (auto text = identity(addresses[i])) {
				result[i] = "inline:" + *text;
			}
		}
	}
	return result;
}

std::string MLIRNirBackend::payloadTarget(const engine::Options& options) const {
	if (!platformHasPayloads()) {
		return {};
	}
	// A cache asks for every module that it looks up, and the text of a CPU never changes. Per thread, as the machines.
	const auto cpu = options.getOptionOrDefault<std::string>("engine.mlir.targetCpu", "host");
	static thread_local std::map<std::string, std::string> texts;
	auto text = texts.find(cpu);
	if (text == texts.end()) {
		const auto& machine = MLIRThreadState::current().targetMachineFor(cpu, CODEGEN_LEVEL, /*relocatable=*/true);
		text = texts
		           .emplace(cpu, std::string(LLVM_VERSION_STRING) + "\n" + machine.getTargetTriple().str() + "\n" +
		                             machine.createDataLayout().getStringRepresentation() + "\n" +
		                             machine.getTargetCPU().str() + "\n" + featuresOf(machine))
		           .first;
	}
	return text->second;
}

nirbackend::LoadedPayload MLIRNirBackend::loadPayload(const std::shared_ptr<const nir::Module>& module,
                                                      const nir::NativePayload& payload,
                                                      const nirbackend::CompileContext& compileContext) const {
	const auto start = std::chrono::steady_clock::now();
	// in the order of 07 §2.2
	if (payload.backend != BACKEND) {
		return {nullptr, "backend: " + payload.backend};
	}
	if (!platformHasPayloads()) {
		return {nullptr, "target"};
	}
	if (wantsDebugInfo(compileContext.options)) {
		return {nullptr, "debugInfo"}; // the options ask for code that describes itself, which a payload does not
	}
	if (payload.llvmVersion != LLVM_VERSION_STRING) {
		return {nullptr, "llvmVersion: " + payload.llvmVersion};
	}
	const auto& machine = MLIRThreadState::current().targetMachine("", CODEGEN_LEVEL);
	if (payload.triple != machine.getTargetTriple().str() ||
	    payload.dataLayout != machine.createDataLayout().getStringRepresentation()) {
		return {nullptr, "target: " + payload.triple};
	}
	if (payload.cpu != "generic" && payload.cpu != llvm::sys::getHostCPUName()) {
		return {nullptr, "cpu: " + payload.cpu};
	}
	if (const auto missing = missingFeature(payload.features); !missing.empty()) {
		return {nullptr, "cpuFeature: " + missing};
	}
	if (payload.inlinedBitcode) {
		// The code has functions of the application in it: only for the same functions in this process, and what they
		// refer to is found through the plugin that spliced them.
		if (!transformsModule(compileContext.options) || !transformIsPersistable() ||
		    splicedCode(*module, compileContext.host) != payload.inlinedBitcode) {
			return {nullptr, "inlining"};
		}
	} else if (transformsModule(compileContext.options) && transformIsPersistable() &&
	           splicedCode(*module, compileContext.host)) {
		return {nullptr, "inlining"}; // this process would inline what the payload calls
	}
	const auto info = inspectPayloadObject(payload.object);
	if (!info.error.empty()) {
		return {nullptr, "object: " + info.error};
	}
	std::map<std::string, void*> addresses;
	for (const auto& import : payload.imports) {
		void* address = nullptr;
		try {
			address = resolveImport(*module, import, compileContext.host);
		} catch (...) {
			return {nullptr, "import: " + describeCurrentException()};
		}
		if (address == nullptr) {
			return {nullptr, "import: " + import.symbol + " cannot be bound"};
		}
		if (!addresses.emplace(import.symbol, address).second) {
			return {nullptr, "import: " + import.symbol + " is listed twice"};
		}
	}
	for (const auto& name : info.undefined) {
		if (!addresses.contains(name)) {
			return {nullptr, "import: the object refers to " + name + ", which is not in its import table"};
		}
	}
	std::string defined;
	for (const auto& function : module->functions) {
		if (function.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
			continue;
		}
		const auto name = std::string(module->name(function.nameId));
		if (!std::binary_search(info.functions.begin(), info.functions.end(), name) || addresses.contains(name)) {
			return {nullptr, "object: the function " + name + " is missing"};
		}
		defined = name;
	}
	if (defined.empty()) {
		return {nullptr, "object: no exported function"};
	}

	// a copy: the linker keeps the buffer until it is done
	auto buffer = llvm::MemoryBuffer::getMemBufferCopy(
	    llvm::StringRef(reinterpret_cast<const char*>(payload.object.data()), payload.object.size()),
	    "nautilus-payload.o");
	std::vector<void*> callees;
	callees.reserve(addresses.size());
	for (const auto& [name, address] : addresses) {
		callees.push_back(address);
	}
	const auto symbolMap = [&addresses](llvm::orc::MangleAndInterner intern) {
		llvm::orc::SymbolMap symbols;
		for (const auto& [name, address] : addresses) {
			symbols[intern(name)] = {llvm::orc::ExecutorAddr::fromPtr(address), llvm::JITSymbolFlags::Exported};
		}
		return symbols;
	};
	auto jit = MLIRJit::createFromObject(std::move(buffer), defined, symbolMap, callees);
	if (!jit) {
		return {nullptr, "link: " + llvm::toString(jit.takeError())};
	}
	if (compileContext.statistics != nullptr) {
		compileContext.statistics->recordTimingMs("artifact.payloadLoad.ms", start);
	}
	return {std::make_unique<MLIRExecutable>(std::move(*jit), module), {}};
}

} // namespace nautilus::compiler::mlir
