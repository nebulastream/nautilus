#include "Keys.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/link/LinkSession.hpp"
#include "nautilus/persist/ArtifactIO.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include <algorithm>
#include <stdexcept>

namespace nautilus::cache::detail {

namespace {

/// Length-prefixed little-endian fields, so that no two inputs have the same bytes.
class Input {
public:
	void u32(uint32_t value) {
		number(value, 4);
	}
	void u64(uint64_t value) {
		number(value, 8);
	}
	void text(std::string_view value) {
		u32(static_cast<uint32_t>(value.size()));
		bytes_.insert(bytes_.end(), value.begin(), value.end());
	}
	void words(const std::vector<uint32_t>& signature) {
		u32(signature.empty() ? 0 : signature[0]);
		u32(signature.empty() ? 0 : static_cast<uint32_t>(signature.size() - 1));
		for (size_t i = 1; i < signature.size(); ++i) {
			u32(signature[i]);
		}
	}
	void raw(std::span<const uint8_t> value) {
		bytes_.insert(bytes_.end(), value.begin(), value.end());
	}
	[[nodiscard]] nir::Hash128 hash() const {
		return nir::hashBytes(bytes_);
	}
	[[nodiscard]] std::vector<uint8_t> take() {
		return std::move(bytes_);
	}

private:
	void number(uint64_t value, int size) {
		for (int i = 0; i < size; ++i) {
			bytes_.push_back(static_cast<uint8_t>(value >> (8 * i)));
		}
	}
	std::vector<uint8_t> bytes_;
};

std::string textOf(const OptionValue& value) {
	if (const auto* b = std::get_if<bool>(&value)) {
		return *b ? "bool:true" : "bool:false";
	}
	if (const auto* i = std::get_if<int64_t>(&value)) {
		return "int:" + std::to_string(*i);
	}
	if (const auto* d = std::get_if<double>(&value)) {
		uint64_t bits;
		static_assert(sizeof(bits) == sizeof(*d));
		std::memcpy(&bits, d, sizeof(bits)); // every digit counts
		return "double:" + std::to_string(bits);
	}
	return "string:" + std::get<std::string>(value);
}

bool isRegistered(const std::string& name) {
	const auto& registry = optionRegistry();
	const auto& aliases = deprecatedAliases();
	return std::any_of(registry.begin(), registry.end(), [&](const auto& o) { return o.name == name; }) ||
	       std::any_of(aliases.begin(), aliases.end(), [&](const auto& a) { return a.name == name; });
}

/// The structure of an exporter with everything it imports itself (item 5 of the L1 key).
std::optional<nir::Hash128> exporterHash(const std::shared_ptr<link::ModuleHandle>& exporter) {
	const auto module = exporter == nullptr ? nullptr : exporter->module();
	if (module == nullptr) {
		return std::nullopt;
	}
	if (module->imports.empty()) {
		return exporter->structuralHash(); // computed once per exporter
	}
	return nir::structuralHash(persist::selfContained(*module, exporter), effectiveOptions({}));
}

} // namespace

OptionsKey::OptionsKey(const engine::Options& options) {
	const auto effective = persist::effectiveOptionsOf(options);
	affectingCode = encodeOptionsBlock(effective);
	std::vector<std::pair<std::string, std::string>> unknown;
	for (const auto& [name, value] : effective.values) { // a map: sorted
		if (!isRegistered(name)) {
			unknown.emplace_back(name, textOf(value));
		}
	}
	Input input;
	input.u32(static_cast<uint32_t>(unknown.size()));
	for (const auto& [name, value] : unknown) {
		input.text(name);
		input.text(value);
	}
	application = input.take();
}

std::string textOf(const engine::Options& options) {
	Input input;
	for (const auto& [name, value] : persist::setOptionsOf(options)) { // a map: sorted
		if (name != "engine.cache.key" && name != "engine.Blob.CacheKey") {
			input.text(name);
			input.text(textOf(value));
		}
	}
	const auto bytes = input.take();
	return {bytes.begin(), bytes.end()};
}

template <class OptionsType>
OptionsType normalized(const OptionsType& options) {
	const auto set = options.setOptions();
	auto result = options;
	for (const auto& [name, target] : {std::pair {"engine.Blob.CacheDir", "engine.cache.directory"},
	                                   std::pair {"engine.Blob.CacheKey", "engine.cache.key"}}) {
		const auto textAt = [&set](const char* option) -> std::optional<std::string> {
			const auto it = set.find(option);
			if (it == set.end()) {
				return std::nullopt;
			}
			const auto* text = std::get_if<std::string>(&it->second);
			if (text == nullptr) {
				throw std::invalid_argument("the option " + std::string(option) + " is a string");
			}
			return *text;
		};
		const auto value = textAt(target);
		const auto alias = textAt(name);
		if (alias && value && *alias != *value) {
			throw std::invalid_argument("the options " + std::string(target) + " and " + name +
			                            " (its deprecated alias) have different values");
		}
		if (alias && !value) {
			result.setOption(target, *alias);
		}
	}
	return result;
}

template engine::EngineOptions normalized(const engine::EngineOptions&);
template engine::ModuleOptions normalized(const engine::ModuleOptions&);

std::optional<nir::Hash128> semanticKey(const std::string& callerKey, const OptionsKey& options,
                                        const std::list<compiler::CompilableFunction>& functions) {
	// The caller's key names a query, not the functions that trace it: with another build of the application they may
	// trace something else.
	const auto code = process::tracedCodeIdentity();
	if (!code) {
		return std::nullopt;
	}
	Input input;
	input.text(*code);
	input.text(callerKey);
	input.raw(options.affectingCode);
	input.raw(options.application);

	auto* session = engine::details::LinkSession::current();
	std::vector<std::pair<std::string, std::vector<uint32_t>>> exports;
	for (const auto& function : functions) {
		if (function.getSignature() == nullptr) {
			return std::nullopt;
		}
		auto words = function.getSignature()();
		if (session != nullptr) {
			// what an export promises its importers is in the image, and it is not part of its type
			for (const auto& declared : link::exportsOf(*session)) {
				if (declared.name == function.getName()) {
					words.push_back(engine::details::attributeBits(declared.attributes));
				}
			}
		}
		exports.emplace_back(function.getName(), std::move(words));
	}
	std::sort(exports.begin(), exports.end());
	input.u32(static_cast<uint32_t>(exports.size()));
	for (const auto& [name, signature] : exports) {
		input.text(name);
		input.words(signature);
	}

	struct Import {
		std::string module, function;
		std::vector<uint32_t> signature;
		nir::Hash128 exporter;
	};
	std::vector<Import> imports;
	if (session != nullptr) {
		for (const auto& declared : link::importsOf(*session)) {
			const auto hash = exporterHash(link::exporterOf(*session, declared.module));
			if (!hash) {
				return std::nullopt;
			}
			imports.push_back({declared.module, declared.function, declared.signature, *hash});
		}
	}
	std::sort(imports.begin(), imports.end(), [](const Import& a, const Import& b) {
		return std::tie(a.module, a.function) < std::tie(b.module, b.function);
	});
	input.u32(static_cast<uint32_t>(imports.size()));
	for (const auto& i : imports) {
		input.text(i.module);
		input.text(i.function);
		input.words(i.signature);
		input.raw(i.exporter.bytes());
	}
	// the name of the module is in the image that is stored
	input.text(session != nullptr ? link::nameOf(*session) : std::string {});
	return input.hash();
}

nir::Hash128 inProcessKey(const nir::Module& module, const nir::Hash128& structure,
                          const engine::ModuleOptions& options, const std::string& tier0, const std::string& tier1) {
	Input input;
	input.raw(structure.bytes());
	input.text(tier0);
	input.text(tier1);
	const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options);
	input.u32(static_cast<uint32_t>(module.bindings.size()));
	for (uint32_t i = 0; i < module.bindings.size(); ++i) {
		input.text(module.name(module.bindings[i].nameId));
		input.u64(reinterpret_cast<uintptr_t>(host.bindingAddress ? host.bindingAddress(module, i) : nullptr));
	}
	return input.hash();
}

nir::Hash128 structuralKey(const nir::Hash128& structure, const std::string& backend, const std::string& target) {
	Input input;
	input.raw(structure.bytes());
	input.text(backend);
	input.text(target);
	return input.hash();
}

} // namespace nautilus::cache::detail
