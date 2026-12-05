#include "nautilus/ModuleImage.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/compiler/PromotionService.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Diagnostics.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/passes/Bundle.hpp"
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

/// Names the entries of `m` that are raw addresses with `namer` (07 §3). Returns how many it named.
size_t nameRawEntries(nir::Module& m, const SymbolNamer& namer) {
	size_t named = 0;
	for (auto& p : m.pointers) {
		if (p.mode != static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			continue;
		}
		const auto name = namer(reinterpret_cast<const void*>(p.address));
		if (!name || name->empty()) {
			continue;
		}
		p.mode = static_cast<uint8_t>(nir::PointerMode::PortableByName);
		p.nameId = m.internName(*name);
		p.address = 0;
		// a portable traced address is `Literal`; the other kinds carry no provenance (13 §4.7)
		p.provenance = static_cast<uint8_t>(nir::Provenance::Literal);
		++named;
	}
	return named;
}

std::vector<uint8_t> saveImpl(const engine::CompiledModule& compiled, const SymbolNamer* namer) {
	const auto state = compiled.getState();
	const auto& persistence = state->persistence;
	if (persistence == nullptr || persistence->module == nullptr) {
		throw ImageError("", "the module has no NIR to save: it was compiled with the 0.3 pipeline "
		                     "(tracing.nirTracer=false) or runs interpreted");
	}
	nir::Module copy = *persistence->module;
	try {
		if (!copy.imports.empty()) {
			// the exporters are pinned by the importer's link, so they are alive for as long as `state` is
			const auto handle = std::static_pointer_cast<link::ModuleHandle>(state->link);
			if (handle == nullptr) {
				throw ImageError("", "the module has imports but no link to its exporters");
			}
			ExporterGraph graph;
			const auto exporters = graph.exportersOf(*handle);
			copy = passes::bundleImports(copy, exporters);
		}
	} catch (const passes::BundleError& e) {
		throw ImageError("", e.what());
	}
	if (namer != nullptr && *namer) {
		nameRawEntries(copy, *namer);
	}
	// Whether the copy is process-local is decided by what survives the canonical form: it keeps this process's token
	// exactly when a raw address or a raw process value is left (13 §4.4).
	copy.module.processToken = nir::currentProcessToken();
	nir::CanonOptions canon;
	canon.constAlign = constAlignOf;
	const auto canonical = nir::canonicalize(copy, canon);
	return nir::writeImage(canonical);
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

std::vector<uint8_t> saveModule(const engine::CompiledModule& module) {
	return saveImpl(module, nullptr);
}

std::vector<uint8_t> saveModule(const engine::CompiledModule& module, const SymbolNamer& namer) {
	return saveImpl(module, &namer);
}

ModuleInfo inspectModule(std::span<const uint8_t> image) {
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
	return out;
}

namespace {

engine::CompiledModule loadImpl(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                const RuntimeBindings& bindings, const SymbolResolver* resolver) {
#if defined(ENABLE_COMPILER)
	auto module = engine.createModule();
	auto options = module.getOptions();
	if (!engine.isCompiled()) {
		throw ImageError("", "an engine with engine.Compilation=false cannot load an image: it has no compiler");
	}
	// from the first load on, the engine's namer and resolver are fixed, as after its first compile (07 §3)
	if (const auto& symbols = options.symbolEnvironment(); symbols) {
		symbols->freeze();
	}
	if (resolver != nullptr) {
		// the resolver of this load: the engine's namer stays, the resolver is replaced
		auto symbols = std::make_shared<engine::details::SymbolEnvironment>();
		if (const auto& engineSymbols = options.symbolEnvironment(); engineSymbols) {
			symbols->setNamer(engineSymbols->namer());
		}
		symbols->setResolver(*resolver);
		symbols->freeze();
		options.setSymbolEnvironment(std::move(symbols));
	}
	options.setRuntimeBindings(bindings);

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
	auto loaded = nir::loadImage(image, loadOptions);
	if (!loaded.ok()) {
		throw ImageError(codeOf(*loaded.error), loaded.error->message);
	}
	auto ssa = std::make_shared<const nir::Module>(std::move(*loaded.module));

	// the runtime bindings of the image are bound to the objects of this load (07 §4)
	for (const auto& b : ssa->bindings) {
		const auto name = std::string(ssa->name(b.nameId));
		const auto it = bindings.entries().find(name);
		if (it == bindings.entries().end()) {
			throw ImageError("", "the image needs the runtime binding " + describeBinding(*ssa, b) +
			                         ", which this load does not provide");
		}
		if (it->second->size != b.size || it->second->align != b.align) {
			throw ImageError("", fmt::format("the runtime binding '{}' of this load is {} bytes with alignment {}, "
			                                 "the image needs {} bytes with alignment {}",
			                                 name, it->second->size, it->second->align, b.size, b.align));
		}
	}

	auto persistence = std::make_shared<persist::Persistence>();
	persistence->module = ssa;
	persistence->loaded = true;
	auto state = std::make_shared<engine::details::ModuleState>();
	state->signatureCheck = makeSignatureCheck(ssa);
	engine.getCompiler().compileLoaded(ssa, persistence, options, state);
	return engine::CompiledModule(std::move(state));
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
	return loadImpl(engine, image, bindings, nullptr);
}

engine::CompiledModule loadModule(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                  const RuntimeBindings& bindings, const SymbolResolver& resolver) {
	return loadImpl(engine, image, bindings, &resolver);
}

} // namespace nautilus
