#include "nautilus/ModuleImage.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/compiler/PromotionService.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Diagnostics.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/passes/Bundle.hpp"
#include "nautilus/persist/ArtifactIO.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <deque>
#include <fmt/format.h>
#include <map>

// `saveModule`, `inspectModule` and `loadModule` (plan M5.4, M5.5; docs/plans/nautilus-0.4/07-serialization.md §2, 13
// §8).

namespace nautilus {

namespace {

// ---- saving ------------------------------------------------------------------------------------------------------

/// The exporters a module is linked to, as the bundler wants them (13 §8.5): the SSA modules of the compiled exporters
/// and, per module, the exporters of its own imports. The registry keeps both, and the importer pins them.
class ExporterGraph {
public:
	/// The node of the exporter `handle`, and of its exporters.
	const passes::BundleExporter* node(const std::shared_ptr<link::ModuleHandle>& handle) {
		if (const auto it = nodes_.find(handle.get()); it != nodes_.end()) {
			return it->second;
		}
		auto module = handle->module();
		if (module == nullptr) {
			throw ImageError("", "the module '" + handle->name() +
			                         "' that the module imports from keeps no NIR, so "
			                         "it cannot be bundled");
		}
		modules_.push_back(module);
		auto& entry = storage_.emplace_back();
		entry.module = module.get();
		nodes_.emplace(handle.get(), &entry);
		if (const auto link = handle->imports(); link != nullptr) {
			for (const auto& binding : link->bindings) {
				entry.imports.push_back(node(binding.exporter));
			}
		}
		return &entry;
	}

	std::vector<const passes::BundleExporter*> exportersOf(const link::ModuleHandle& importer) {
		std::vector<const passes::BundleExporter*> result;
		if (const auto link = importer.imports(); link != nullptr) {
			for (const auto& binding : link->bindings) {
				result.push_back(node(binding.exporter));
			}
		}
		return result;
	}

private:
	std::deque<passes::BundleExporter> storage_;
	std::map<const link::ModuleHandle*, passes::BundleExporter*> nodes_;
	std::vector<std::shared_ptr<const nir::Module>> modules_;
};

uint32_t constAlignOf(nir::TypeId type) {
	const auto* info = ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(type));
	return info != nullptr ? info->align : 1;
}

/// The payload for the canonical @p image of @p module, compiled now, or the reason why there is none.
compiler::nirbackend::PayloadResult compilePayload(std::span<const uint8_t> image, const persist::Persistence& source,
                                                   const engine::ModuleOptions& options) {
#if defined(ENABLE_COMPILER)
	if (!source.eligibility().eligible()) {
		return {nullptr, source.eligibility().reason()};
	}
	if (persist::coreBuildId().empty()) {
		return {nullptr, "buildId"}; // nobody could use it (07 §2.2)
	}
	// The payload refers to the tables of the image, so it is compiled from what a reader of the image gets.
	auto loaded = nir::loadImage(image, {});
	if (!loaded.ok()) {
		throw ImageError(std::string(nir::codeName(loaded.error->code)), loaded.error->message);
	}
	if (loaded.module->module.processToken != 0) {
		return {nullptr, "pointer.processLocal"};
	}
	return compiler::CompilationPipeline::compilePayload(std::make_shared<const nir::Module>(std::move(*loaded.module)),
	                                                     "mlir", options, nullptr);
#else
	(void) image;
	(void) source;
	(void) options;
	return {nullptr, "compiler"};
#endif
}

std::vector<uint8_t> saveImpl(const engine::CompiledModule& compiled, const SymbolNamer& namer) {
	const auto state = compiled.getState();
	const auto& persistence = state->persistence;
	if (persistence == nullptr || persistence->module == nullptr) {
		throw ImageError("", "the module has no NIR to save: it was compiled with the 0.3 pipeline "
		                     "(tracing.nirTracer=false) or runs interpreted");
	}
	return persist::writeModule(
	    persist::selfContained(*persistence->module, std::static_pointer_cast<link::ModuleHandle>(state->link)), namer);
}

// ---- inspecting --------------------------------------------------------------------------------------------------

std::string typeWordText(const nir::Module& m, nir::TypeWord word) {
	const auto type = nir::typeOf(word);
	std::string text;
	if (nir::isExtension(type)) {
		// an image refers to its extension types by the position of their entry of kind `type`
		uint32_t index = static_cast<uint32_t>(type) - static_cast<uint32_t>(nir::TypeId::FirstExtension);
		text = "ext#" + std::to_string(index);
		for (const auto& e : m.extensions) {
			if (e.kind == static_cast<uint8_t>(nir::ExtensionKind::Type) && index-- == 0) {
				text = std::string(m.name(e.nameId));
				break;
			}
		}
	} else {
		text = nir::typeName(type);
	}
	switch (nir::extKindOf(word)) {
	case nir::ExtKind::Zext:
		text += " zext";
		break;
	case nir::ExtKind::Sext:
		text += " sext";
		break;
	case nir::ExtKind::None:
		break;
	}
	return text;
}

std::string codeOf(const nir::LoadError& error) {
	return std::string(nir::codeName(error.code));
}

// ---- loading -----------------------------------------------------------------------------------------------------

#if defined(ENABLE_COMPILER)

/// The exported functions of a loaded module and their signatures, for the check of `getFunction<Signature>`.
std::function<void(const std::string&, const std::vector<uint32_t>&)>
makeSignatureCheck(std::shared_ptr<const nir::Module> module) {
	return [module = std::move(module)](const std::string& function, const std::vector<uint32_t>& requested) {
		for (const auto& f : module->functions) {
			if (module->name(f.nameId) != function) {
				continue;
			}
			const auto& signature = module->signatures[f.signature];
			std::vector<uint32_t> actual {signature.result};
			for (uint32_t i = 0; i < signature.paramCount; ++i) {
				actual.push_back(module->paramType(signature, i));
			}
			bool same = actual.size() == requested.size();
			for (size_t i = 0; same && i < actual.size(); ++i) {
				same = requested[i] == 0xFFFFFFFFu || requested[i] == actual[i];
			}
			if (same) {
				return;
			}
			const auto text = [&](const std::vector<uint32_t>& words) {
				std::string out = words.empty() ? "?" : typeWordText(*module, words[0]);
				out += " (";
				for (size_t i = 1; i < words.size(); ++i) {
					out += (i > 1 ? ", " : "") + typeWordText(*module, words[i]);
				}
				return out + ")";
			};
			throw ImageError("", "the function '" + function + "' of the image has the signature " + text(actual) +
			                         ", not " + text(requested) + " (width and extension of every type must match)");
		}
		throw ImageError("", "the image has no function '" + function + "'");
	};
}

std::string describeBinding(const nir::Module& m, const nir::BindingRecord& b) {
	return fmt::format("'{}' ({} bytes, align {})", m.name(b.nameId), b.size, b.align);
}

#endif // ENABLE_COMPILER

} // namespace

nir::Module persist::selfContained(const nir::Module& module, const std::shared_ptr<link::ModuleHandle>& link) {
	if (module.imports.empty()) {
		return module;
	}
	// the exporters are pinned by the importer's link
	if (link == nullptr) {
		throw ImageError("", "the module has imports but no link to its exporters");
	}
	try {
		ExporterGraph graph;
		const auto exporters = graph.exportersOf(*link);
		return passes::bundleImports(module, exporters);
	} catch (const passes::BundleError& e) {
		throw ImageError("", e.what());
	}
}

void persist::namePointers(nir::Module& module, const SymbolNamer& namer, bool buildId) {
	bool raw = false;
	for (auto& p : module.pointers) {
		if (p.mode != static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			continue;
		}
		const auto* address = reinterpret_cast<const void*>(p.address);
		std::optional<std::string> name;
		if (namer) {
			name = namer(address);
		}
		if (name && !name->empty()) {
			p.mode = static_cast<uint8_t>(nir::PointerMode::PortableByName);
			p.nameId = module.internName(*name);
			p.address = 0;
		} else if (const auto location = buildId ? process::locateInElf(address) : std::nullopt) {
			p.mode = static_cast<uint8_t>(nir::PointerMode::PortableBuildId);
			p.nameId = module.internName(location->buildId);
			p.address = location->offset;
		} else {
			raw = true;
			continue;
		}
		// a portable traced address is `Literal`; the other kinds carry no provenance (13 §4.7)
		p.provenance = static_cast<uint8_t>(nir::Provenance::Literal);
	}
	for (const auto& c : module.consts.records()) {
		raw = raw || c.provenance == static_cast<uint8_t>(nir::Provenance::RawProcessValue);
	}
	module.module.processToken = raw ? nir::currentProcessToken() : 0;
}

std::vector<uint8_t> persist::writeModule(nir::Module module, const SymbolNamer& namer) {
	if (namer) {
		namePointers(module, namer, false);
	}
	// Whether the image is process-local is decided by what survives the canonical form: it keeps this process's token
	// exactly when a raw address or a raw process value is left (13 §4.4).
	module.module.processToken = nir::currentProcessToken();
	nir::CanonOptions canon;
	canon.constAlign = constAlignOf;
	return nir::writeImage(nir::canonicalize(module, canon));
}

std::vector<uint8_t> saveModule(const engine::CompiledModule& module) {
	return saveImpl(module, {});
}

std::vector<uint8_t> saveModule(const engine::CompiledModule& module, const SymbolNamer& namer) {
	return saveImpl(module, namer);
}

SavedArtifact saveArtifact(const engine::CompiledModule& module, const ArtifactOptions& artifactOptions) {
	auto image = saveImpl(module, {});
	const auto state = module.getState();
	const auto& persistence = *state->persistence; // saveImpl has checked it
	if (persistence.artifact != nullptr && artifactOptions.targetCpu.empty()) {
		// nothing to compile: the module came with its payloads
		auto artifact = *persistence.artifact;
		artifact.image = std::move(image);
		return {nir::writeArtifact(artifact), {}};
	}
	auto options = state->compileOptions != nullptr ? *state->compileOptions : engine::ModuleOptions {};
	if (!artifactOptions.targetCpu.empty()) {
		options.setOption("engine.mlir.targetCpu", artifactOptions.targetCpu);
	}
	try {
		auto artifact = persist::makeArtifact(std::move(image), options);
		auto result = compilePayload(artifact.image, persistence, options);
		if (result.payload != nullptr) {
			artifact.payloads.push_back(*result.payload);
		}
		return {nir::writeArtifact(artifact), result.payload != nullptr ? std::string {} : std::move(result.reason)};
	} catch (const ImageError&) {
		throw;
	} catch (...) {
		throw ImageError("", "the native payload could not be made: " + compiler::describeCurrentException());
	}
}

namespace {

/// The image of @p bytes, which are one or an artifact with one; `container` gets the artifact.
std::span<const uint8_t> imageOf(std::span<const uint8_t> bytes, nir::ReadArtifact& container) {
	if (!nir::isArtifact(bytes)) {
		return bytes;
	}
	container = nir::readArtifact(bytes);
	if (!container.artifact) {
		throw ImageError("", "the artifact cannot be read: " + container.error);
	}
	return container.artifact->image;
}

} // namespace

ModuleInfo inspectModule(std::span<const uint8_t> bytes) {
	nir::ReadArtifact container;
	const auto image = imageOf(bytes, container);
	nir::LoadOptions options;
	options.ignoreProcessToken = true;
	options.allowPreSSA = true;
	options.verify = false;
	options.mapExtensions = false;
	auto result = nir::loadImage(image, options);
	if (!result.ok()) {
		throw ImageError(codeOf(*result.error), result.error->message);
	}
	const auto& m = *result.module;
	ModuleInfo info;
	info.artifact = container.artifact.has_value();
	info.artifactError = container.error;
	if (container.artifact) {
		if (const auto* version = container.artifact->get<std::string>(nir::DescriptorKey::CoreVersion)) {
			info.producerVersion = *version;
		}
		for (const auto& p : container.artifact->payloads) {
			info.payloads.push_back({p.backend, p.llvmVersion, p.triple, p.cpu, p.features, p.object.size()});
		}
	}
	info.major = result.header->major;
	info.minor = result.header->minor;
	info.size = image.size();
	info.processLocal = (result.header->incompatFeatures & nir::FEATURE_PROCESS_LOCAL) != 0;
	info.hasDebugData = (result.header->compatFeatures & nir::FEATURE_DEBUG_V1) != 0;
	// the names are in bounds only if the tables are consistent; inspection reports what it can read
	const auto nameOf = [&](uint32_t id) -> std::string {
		if (id >= m.names.size() ||
		    static_cast<uint64_t>(m.names[id].offset) + m.names[id].length > m.nameBytes.size()) {
			return "?";
		}
		return std::string(m.name(id));
	};
	if (m.module.nameId != nir::NONE) {
		info.name = nameOf(m.module.nameId);
	}
	for (const auto& f : m.functions) {
		ModuleInfo::Function function;
		function.name = nameOf(f.nameId);
		function.exported = f.visibility == static_cast<uint8_t>(nir::Visibility::Exported);
		if (f.signature < m.signatures.size()) {
			const auto& s = m.signatures[f.signature];
			if (static_cast<uint64_t>(s.paramTypes) + s.paramCount <= m.extra.size()) {
				function.signature.push_back(s.result);
				for (uint32_t i = 0; i < s.paramCount; ++i) {
					function.signature.push_back(m.paramType(s, i));
				}
				function.signatureText = typeWordText(m, s.result) + " (";
				for (uint32_t i = 0; i < s.paramCount; ++i) {
					function.signatureText += (i == 0 ? "" : ", ") + typeWordText(m, m.paramType(s, i));
				}
				function.signatureText += ")";
			}
		}
		info.functions.push_back(std::move(function));
	}
	for (const auto& b : m.bindings) {
		info.bindings.push_back({nameOf(b.nameId), b.size, b.align});
	}
	for (const auto& e : m.extensions) {
		info.extensions.push_back(nameOf(e.nameId));
	}
	for (const auto& i : m.imports) {
		info.imports.push_back(nameOf(i.moduleNameId) + "." + nameOf(i.functionNameId));
	}
	for (const auto& p : m.pointers) {
		switch (static_cast<nir::PointerMode>(p.mode)) {
		case nir::PointerMode::ProcessLocal:
			++info.pointersProcessLocal;
			break;
		case nir::PointerMode::PortableByName:
			++info.pointersByName;
			break;
		case nir::PointerMode::PortableBuildId:
			++info.pointersByBuildId;
			break;
		}
	}
	info.dataObjects = static_cast<uint32_t>(m.data.size());
	info.dataBytes = m.dataBytes.size();
	return info;
}

std::string ModuleInfo::toString() const {
	std::string out;
	out += fmt::format("image: NIR {}.{}, {} bytes\n", major, minor, size);
	out += fmt::format("module: {}\n", name.empty() ? "(anonymous)" : name);
	out +=
	    fmt::format("portable: {}\n", portable() ? "yes" : "no (process-local, loads in the producing process only)");
	for (const auto& f : functions) {
		out += fmt::format("function {}{}: {}\n", f.name, f.exported ? " (exported)" : "", f.signatureText);
	}
	out += fmt::format("pointers: {} raw, {} by name, {} by build id\n", pointersProcessLocal, pointersByName,
	                   pointersByBuildId);
	for (const auto& b : bindings) {
		out += fmt::format("binding '{}': {} bytes, align {}\n", b.name, b.size, b.align);
	}
	for (const auto& e : extensions) {
		out += fmt::format("extension {}\n", e);
	}
	for (const auto& i : imports) {
		out += fmt::format("import {}\n", i);
	}
	out += fmt::format("data: {} objects, {} bytes\n", dataObjects, dataBytes);
	if (hasDebugData) {
		out += "debug data: yes\n";
	}
	if (artifact) {
		out += fmt::format("artifact: {}\n", !artifactError.empty()    ? "unusable, " + artifactError
		                                     : producerVersion.empty() ? "unknown producer"
		                                                               : "written by nautilus " + producerVersion);
		for (const auto& p : payloads) {
			out += fmt::format("payload {} (LLVM {}): {}, cpu {}, {} bytes, features {}\n", p.backend, p.llvmVersion,
			                   p.triple, p.cpu, p.size, p.features.empty() ? "none" : p.features);
		}
	}
	return out;
}

#if defined(ENABLE_COMPILER)

void persist::checkEnvironment(const nir::Module& module, const engine::ModuleOptions& options, bool pointers) {
	const auto& entries = options.getRuntimeBindings().entries();
	for (const auto& b : module.bindings) {
		const auto name = std::string(module.name(b.nameId));
		const auto it = entries.find(name);
		if (it == entries.end()) {
			throw ImageError("", "the module needs the runtime binding " + describeBinding(module, b) +
			                         ", which is not provided");
		}
		if (it->second->size != b.size || it->second->align != b.align) {
			throw ImageError("",
			                 fmt::format("the runtime binding '{}' that is provided has {} bytes with alignment {}, "
			                             "the module needs {} bytes with alignment {}",
			                             name, it->second->size, it->second->align, b.size, b.align));
		}
	}
	if (!pointers) {
		return;
	}
	const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options);
	for (uint32_t i = 0; i < module.pointers.size(); ++i) {
		try {
			(void) compiler::nirbackend::resolvePointer(module, i, host);
		} catch (...) {
			throw ImageError("", compiler::describeCurrentException());
		}
	}
}

persist::OpenedImage persist::openImage(engine::NautilusEngine& engine, std::span<const uint8_t> bytes,
                                        const engine::ModuleOptions& overrides, const SymbolResolver& resolver) {
	auto options = engine.createModule(overrides).getOptions();
	if (!engine.isCompiled()) {
		throw ImageError("", "an engine with engine.compilation=false cannot load an image: it has no compiler");
	}
	// from the first load on, the engine's namer and resolver are fixed, as after its first compile (07 §3)
	if (const auto& symbols = options.symbolEnvironment(); symbols) {
		symbols->freeze();
	}
	if (resolver) {
		options.setSymbolEnvironment(withResolver(options.symbolEnvironment(), resolver));
	}

	const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options);
	nir::LoadOptions loadOptions;
	loadOptions.resolvePointer = [&host](const nir::Module& m, uint32_t index) -> std::string {
		try {
			(void) compiler::nirbackend::resolvePointer(m, index, host);
			return {};
		} catch (...) {
			return compiler::describeCurrentException();
		}
	};
	nir::ReadArtifact container;
	auto loaded = nir::loadImage(imageOf(bytes, container), loadOptions);
	if (!loaded.ok()) {
		throw ImageError(codeOf(*loaded.error), loaded.error->message);
	}
	// the runtime bindings of the image are bound to the objects of this load (07 §4)
	checkEnvironment(*loaded.module, options, false);
	OpenedImage opened {
	    std::make_shared<const nir::Module>(std::move(*loaded.module)), std::move(options), nullptr, {}};
	if (!container.ok()) {
		opened.payloadRejected = "container: " + container.error;
	} else if (container.artifact && !container.artifact->payloads.empty()) {
		opened.payloadRejected = checkDescriptor(*container.artifact);
		if (opened.payloadRejected.empty()) {
			container.artifact->image.clear(); // the module is what is kept of it
			opened.artifact = std::make_shared<const nir::Artifact>(std::move(*container.artifact));
		}
	}
	return opened;
}

engine::CompiledModule persist::compileImage(engine::NautilusEngine& engine, const OpenedImage& image,
                                             std::shared_ptr<const nir::Module> code) {
	auto persistence = std::make_shared<Persistence>();
	persistence->module = image.module;
	persistence->loaded = true;
	persistence->artifact = image.artifact;
	persistence->payloadRejected = image.payloadRejected;
	auto state = std::make_shared<engine::details::ModuleState>();
	state->signatureCheck = makeSignatureCheck(code);
	engine.getCompiler().compileLoaded(std::move(code), persistence, image.options, state);
	return engine::CompiledModule(std::move(state));
}

std::shared_ptr<engine::details::SymbolEnvironment>
persist::withResolver(const std::shared_ptr<engine::details::SymbolEnvironment>& engine,
                      const SymbolResolver& resolver) {
	auto symbols = std::make_shared<engine::details::SymbolEnvironment>();
	if (engine != nullptr) {
		symbols->setNamer(engine->namer());
	}
	symbols->setResolver(resolver);
	symbols->freeze();
	return symbols;
}

#endif // ENABLE_COMPILER

namespace {

engine::CompiledModule loadImpl(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                const RuntimeBindings& bindings, const SymbolResolver& resolver) {
#if defined(ENABLE_COMPILER)
	engine::ModuleOptions options;
	options.setRuntimeBindings(bindings);
	const auto opened = persist::openImage(engine, image, options, resolver);
	return persist::compileImage(engine, opened, opened.module);
#else
	(void) engine;
	(void) image;
	(void) bindings;
	(void) resolver;
	throw ImageError("", "this build has no compiler: an image cannot be loaded");
#endif
}

} // namespace

engine::CompiledModule loadModule(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                  const RuntimeBindings& bindings) {
	return loadImpl(engine, image, bindings, {});
}

engine::CompiledModule loadModule(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                  const RuntimeBindings& bindings, const SymbolResolver& resolver) {
	return loadImpl(engine, image, bindings, resolver);
}

} // namespace nautilus
