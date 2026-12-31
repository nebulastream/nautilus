#include "nautilus/aot/Emit.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/aot/EmitChanged.hpp"
#include "nautilus/aot/Header.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/passes/BindingContext.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include "nautilus/rt/runtime.h"
#include "nautilus/tracing/FunctionNameCache.hpp"
#include <algorithm>
#include <fstream>
#include <set>
#include <string_view>

#define NAUTILUS_AOT_TEXT_OF(x) #x
#define NAUTILUS_AOT_TEXT(x) NAUTILUS_AOT_TEXT_OF(x)

namespace nautilus::aot {

namespace {

/// What every object refers to, so that it is linked with a runtime of the interface that it was compiled against.
constexpr const char* RUNTIME_VERSION = "nautilus_rt_abi_" NAUTILUS_AOT_TEXT(NAUTILUS_RT_ABI);

constexpr const char* NAME_IT =
    "give it external linkage, export the symbols of this program (-rdynamic) and install aot::linkSymbolNamer(), or "
    "name it with a SymbolTable and define that symbol in the application";

[[noreturn]] void fail(std::string code, std::string message, std::string hint = {}) {
	throw EmitError({{std::move(code), std::move(message), std::move(hint)}});
}

/// Whether an assembler and a linker take `name` as it is.
bool isLinkSymbol(std::string_view name) {
	const auto isDigit = [](char c) {
		return c >= '0' && c <= '9';
	};
	return !name.empty() && !isDigit(name.front()) && std::all_of(name.begin(), name.end(), [&](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || isDigit(c) || c == '_' || c == '.' || c == '$';
	});
}

std::string_view kindName(const nir::PointerRecord& pointer) {
	switch (static_cast<nir::PointerKind>(pointer.kind)) {
	case nir::PointerKind::Callee:
		return "the called function";
	case nir::PointerKind::Destructor:
		return "the destructor";
	case nir::PointerKind::ExtensionPayload:
		return "the address in an extension";
	default:
		return "the address";
	}
}

/// Where `module` uses the first entry of its pointer table that `matches`: ` in function 'f' at Kernel.cpp:12`.
template <class Predicate>
std::string firstUse(const nir::Module& module, const Predicate& matches) {
	for (uint32_t f = 0; f < module.functions.size(); ++f) {
		const auto& function = module.functions[f];
		for (uint32_t i = 0; i < function.instCount; ++i) {
			const auto& inst = module.insts[function.firstInst + i];
			uint32_t pointer = nir::NONE;
			switch (static_cast<nir::Op>(inst.op)) {
			case nir::Op::Call:
			case nir::Op::FuncAddr:
				if (const auto& callee = module.callees.at(inst.a);
				    callee.kind == static_cast<uint8_t>(nir::CalleeKind::External)) {
					pointer = callee.target;
				}
				break;
			case nir::Op::PtrConst:
				pointer = inst.a;
				break;
			default:
				break;
			}
			if (pointer == nir::NONE || !matches(module.pointers.at(pointer))) {
				continue;
			}
			auto text = " in function '" + std::string(module.name(function.nameId)) + "'";
			if (const auto location = module.locationOf(f, i); location != nir::NONE) {
				text += " at " + module.locationText(location);
			}
			return text;
		}
	}
	return {};
}

/// A module to emit, and what is known about where it comes from.
struct Source {
	/// Canonical and self-contained.
	std::shared_ptr<const nir::Module> module;
	/// The module of this process that it was made from, which has the source locations; null for an image.
	const nir::Module* traced = nullptr;
	engine::ModuleOptions options;
	std::string name;
};

/// The rules of 21-aot.md §4.2 that the module alone decides.
std::vector<Diagnostic> diagnose(const Source& source, const std::string& prefix) {
	const auto& module = *source.module;
	std::vector<Diagnostic> found;
	for (const auto& pointer : module.pointers) {
		if (pointer.kind == static_cast<uint8_t>(nir::PointerKind::CaptureThunk)) {
			continue; // for backends whose code cannot be unwound; an object calls the function itself
		}
		const auto mode = static_cast<nir::PointerMode>(pointer.mode);
		if (mode == nir::PointerMode::PortableByName) {
			if (const auto name = module.name(pointer.nameId); !isLinkSymbol(name)) {
				found.push_back({"NAUT-A004", "'" + std::string(name) + "' cannot be a symbol",
				                 "the namer has to give the mangled or extern \"C\" name"});
			}
			continue;
		}
		const auto same = [&](const nir::PointerRecord& other) {
			return other.mode == pointer.mode && other.address == pointer.address;
		};
		auto what = std::string(kindName(pointer));
		if (source.traced != nullptr) {
			void* address = mode == nir::PointerMode::ProcessLocal
			                    ? reinterpret_cast<void*>(pointer.address)
			                    : process::resolveInElf(module.name(pointer.nameId), pointer.address);
			if (address != nullptr) {
				what += " " + tracing::resolveFunctionName(address).demangled;
			}
		}
		what += firstUse(source.traced != nullptr ? *source.traced : module, same);
		if (mode == nir::PointerMode::ProcessLocal) {
			found.push_back({"NAUT-A001", what + " is an address of the tracing process and has no name", NAME_IT});
		} else {
			found.push_back({"NAUT-A002",
			                 what + " has no name but a build id and an offset, which only a loader understands",
			                 NAME_IT});
		}
	}

	// an image may come from another process, whose addresses mean nothing here
	const nir::EligibilityOptions scan {.encodedAddresses = source.traced != nullptr};
	for (const auto& issue : nir::scanEligibility(module, scan).issues) {
		if (!issue.code.starts_with("pointer.")) {
			found.push_back({"NAUT-A003", issue.detail, "pass the value as a parameter"});
		}
	}

	std::set<std::string_view> required;
	for (const auto& pointer : module.pointers) {
		if (pointer.mode == static_cast<uint8_t>(nir::PointerMode::PortableByName) &&
		    pointer.kind != static_cast<uint8_t>(nir::PointerKind::CaptureThunk)) {
			required.insert(module.name(pointer.nameId));
		}
	}
	for (const auto& function : module.functions) {
		if (function.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
			continue;
		}
		const auto symbol = prefix + std::string(module.name(function.nameId));
		if (!isCIdentifier(symbol)) {
			found.push_back({"NAUT-A004", "the exported function '" + symbol + "' cannot be declared in C",
			                 "register it under another name, or set EmitOptions::prefix"});
		} else if (required.contains(symbol) || symbol == RUNTIME_VERSION) {
			found.push_back({"NAUT-A004",
			                 "the exported function '" + symbol + "' has the name of a symbol it refers to",
			                 "set another EmitOptions::prefix"});
		}
		const auto& signature = module.signatures[function.signature];
		bool extension = nir::isExtension(nir::typeOf(signature.result));
		for (uint32_t i = 0; i < signature.paramCount; ++i) {
			extension = extension || nir::isExtension(nir::typeOf(module.paramType(signature, i)));
		}
		if (extension) {
			found.push_back({"NAUT-A006",
			                 "the exported function '" + std::string(module.name(function.nameId)) +
			                     "' takes or returns a value of an extension type, which C does not have",
			                 "pass it by pointer"});
		}
	}
	return found;
}

/// The library that defines `symbol` by its name: `nautilus-rt` for `nautilus_rt_*`, `nautilus-<plugin>-rt` for
/// `nautilus_<plugin>_rt_*`; otherwise empty.
std::string runtimeLibrary(std::string_view symbol) {
	constexpr std::string_view start = "nautilus_", end = "rt_";
	if (!symbol.starts_with(start)) {
		return {};
	}
	symbol.remove_prefix(start.size());
	if (symbol.starts_with(end)) {
		return "nautilus-rt";
	}
	const auto plugin = symbol.substr(0, symbol.find('_'));
	symbol.remove_prefix(std::min(plugin.size() + 1, symbol.size()));
	return symbol.starts_with(end) ? "nautilus-" + std::string(plugin) + "-rt" : std::string();
}

/// The error for a module that the backend refused.
[[noreturn]] void failFor(const compiler::nirbackend::LinkableResult& result, bool isSource) {
	if (result.reason == "intrinsics") {
		std::vector<Diagnostic> found;
		found.reserve(result.names.size());
		for (const auto& name : result.names) {
			found.push_back({"NAUT-A005",
			                 "the intrinsic " + name +
			                     " is a call of a function that has no link name: the backend has no code for it",
			                 "register it with a link name (IntrinsicInfo::linkName), or call a function with external "
			                 "linkage with invoke() instead"});
		}
		throw EmitError(std::move(found));
	}
	if (result.reason == "exports") {
		std::vector<Diagnostic> found;
		found.reserve(result.names.size());
		for (const auto& name : result.names) {
			found.push_back({"NAUT-A004", "the exported function '" + name + "' has the name of a library function",
			                 "set another EmitOptions::prefix"});
		}
		throw EmitError(std::move(found));
	}
	if (result.reason == "inlining") {
		fail("NAUT-A008", "the inlining plugin would put code of this process into the object",
		     "compile the module without mlir.inline_invoke_calls");
	}
	if (result.reason == "embeddedAddress" || result.reason == "resources") {
		fail("NAUT-A003", "a plugin put an address of this process into the code",
		     "do not use its operations in a module that is compiled ahead of time");
	}
	fail("NAUT-A007", result.reason == "target" ? "objects are made for ELF on x86-64 and AArch64 only"
	                  : isSource                ? "this build of Nautilus has no cpp backend"
	                                            : "this build of Nautilus has no MLIR backend");
}

/// Decides how the functions of `source` find their runtime bindings, and changes the module for that.
std::vector<Binding> bindingsOf(Source& source, const std::string& prefix, EmitOptions::Bindings mode) {
	const auto module = source.module;
	if (module->bindings.empty()) {
		return {};
	}
	auto context = passes::bindingsToContext(*module);
	auto bindings = describeBindings(*module, context.fields);
	if (mode == EmitOptions::Bindings::Symbols) {
		for (auto& binding : bindings) {
			binding.symbol = runtime_binding::symbolName(binding.identity);
		}
		return bindings;
	}
	std::vector<Diagnostic> found;
	found.reserve(context.refused.size());
	for (const auto f : context.refused) {
		found.push_back({"NAUT-A009",
		                 "the address of the function '" + std::string(module->name(module->functions[f].nameId)) +
		                     "' is taken, and it uses a runtime binding, which it would get as a parameter",
		                 "set EmitOptions::bindings to Symbols, or pass it what it needs"});
	}
	for (const auto& function : module->functions) {
		if (function.visibility == static_cast<uint8_t>(nir::Visibility::Exported) &&
		    module->name(function.nameId) == "bindings") {
			found.push_back({"NAUT-A004",
			                 "the exported function '" + prefix + "bindings' has the name of the struct of bindings",
			                 "register it under another name"});
		}
	}
	if (!found.empty()) {
		throw EmitError(std::move(found));
	}
	source.module = std::make_shared<const nir::Module>(std::move(context.module));
	return bindings;
}

Emitted emitSource(Source source, const EmitOptions& options) {
	const bool isSource = options.output == EmitOptions::Output::Source;
	const auto prefix = options.prefix.value_or(source.name.empty() ? std::string() : source.name + "_");
	if (auto found = diagnose(source, prefix); !found.empty()) {
		throw EmitError(std::move(found));
	}
	const auto bindings = bindingsOf(source, prefix, options.bindings);
	const auto& module = *source.module;
	if (options.targetCpu.empty()) {
		throw std::invalid_argument("aot::emit: EmitOptions::targetCpu is empty");
	}
	source.options.setOption("engine.mlir.targetCpu", options.targetCpu);
	// the object has no debug information yet, and these options turn the optimizer off for it
	for (const char* option : {"debug", "perf", "perf.sample"}) {
		source.options.setOption(option, false);
	}
	auto result = compiler::CompilationPipeline::compileLinkable(source.module, isSource ? "cpp" : "mlir",
	                                                             {prefix, RUNTIME_VERSION}, source.options);
	if (!result.reason.empty()) {
		failFor(result, isSource);
	}

	Emitted emitted;
	emitted.object = std::move(result.object);
	emitted.source = std::move(result.source);
	for (const auto& undefined : result.undefined) {
		auto provider = RequiredSymbol::Provider::System;
		std::string signature;
		auto library = runtimeLibrary(undefined.name);
		if (!library.empty()) {
			provider = RequiredSymbol::Provider::Runtime;
		} else if (undefined.cls == nir::ImportClass::Pointer || undefined.cls == nir::ImportClass::Binding) {
			provider = RequiredSymbol::Provider::Application;
			signature = undefined.cls == nir::ImportClass::Pointer ? callSignatures(module, undefined.name) : "";
		}
		emitted.requiredSymbols.push_back({undefined.name, provider, std::move(signature), std::move(library)});
	}
	emitted.header =
	    writeHeader(module, prefix, {result.triple, result.cpu, result.features}, emitted.requiredSymbols, bindings);
	return emitted;
}

/// The module of `image`, without looking for its names in this process.
std::shared_ptr<const nir::Module> readImage(std::span<const uint8_t> image) {
	nir::LoadOptions options;
	options.ignoreProcessToken = true; // the raw addresses that it stands for are reported one by one
	auto loaded = nir::loadImage(image, options);
	if (!loaded.ok()) {
		throw ImageError(std::string(nir::codeName(loaded.error->code)), loaded.error->message);
	}
	return std::make_shared<const nir::Module>(std::move(*loaded.module));
}

void writeFile(const std::filesystem::path& path, const char* data, size_t size) {
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(data, static_cast<std::streamsize>(size));
	file.close();
	if (!file) {
		throw RuntimeException("aot: cannot write " + path.string());
	}
}

std::string describe(const std::vector<Diagnostic>& diagnostics) {
	std::string text;
	for (const auto& d : diagnostics) {
		text += (text.empty() ? "" : "\n") + d.code + ": " + d.message + (d.hint.empty() ? "" : "; " + d.hint);
	}
	return text;
}

} // namespace

EmitError::EmitError(std::vector<Diagnostic> diagnostics)
    : std::runtime_error(describe(diagnostics)), diagnostics_(std::move(diagnostics)) {
	if (diagnostics_.empty()) {
		throw std::logic_error("aot: an EmitError without a diagnostic");
	}
}

void Emitted::writeTo(const std::filesystem::path& stem) const {
	const auto with = [&](const char* extension) {
		auto path = stem;
		path += extension; // `replace_extension` would cut a stem with a dot
		return path;
	};
	if (!source.empty()) {
		writeFile(with(".cpp"), source.data(), source.size());
	} else {
		writeFile(with(".o"), reinterpret_cast<const char*>(object.data()), object.size());
	}
	writeFile(with(".h"), header.data(), header.size());
}

Emitted emit(const engine::CompiledModule& compiled, const EmitOptions& options) {
	return emitChanged(compiled, options, [](nir::Module&) {});
}

Emitted emitChanged(const engine::CompiledModule& compiled, const EmitOptions& options,
                    const std::function<void(nir::Module&)>& change) {
	const auto state = compiled.getState();
	const auto& persistence = state->persistence;
	if (persistence == nullptr || persistence->module == nullptr) {
		fail("NAUT-A007", "the module has no NIR: it runs interpreted", "compile it with engine.compilation=true");
	}
	const auto handle = std::static_pointer_cast<link::ModuleHandle>(state->link);
	auto traced = persist::selfContained(*persistence->module, handle);
	change(traced);
	Source source;
	// by way of an image, so that a module gives the same object now and after it was saved
	source.module = readImage(persist::writeModule(traced, {}));
	source.traced = &traced;
	if (state->compileOptions != nullptr) {
		source.options = *state->compileOptions;
	}
	if (handle != nullptr) {
		source.name = handle->name();
	}
	return emitSource(std::move(source), options);
}

Emitted emit(std::span<const uint8_t> image, const EmitOptions& options) {
	nir::ReadArtifact container;
	if (nir::isArtifact(image)) {
		container = nir::readArtifact(image);
		if (!container.artifact) {
			throw ImageError("", "the artifact cannot be read: " + container.error);
		}
		image = container.artifact->image;
	}
	Source source;
	source.module = readImage(image);
	if (const auto name = source.module->module.nameId; name != nir::NONE) {
		source.name = source.module->name(name);
	}
	return emitSource(std::move(source), options);
}

} // namespace nautilus::aot
