#include "nautilus/ModuleImage.hpp"
#include "nautilus/api/c/CallAdapters.hpp"
#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/c/image.h"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include <span>

using namespace nautilus::capi;

struct NautilusOpaqueImageInfo {
	struct Function {
		std::string name;
		std::vector<NautilusType> signature; // the result first
	};
	nautilus::ModuleInfo info;
	std::vector<Function> functions;
};

namespace {

/// Reports the failures of @p body with an image as what they are.
template <typename F>
auto readingImage(F&& body) {
	try {
		return body();
	} catch (const nautilus::ImageError& e) {
		// a missing binding has no code, and NIR-L015 is a name that does not resolve: the image itself is fine
		const bool missing = e.code().empty() || e.code() == "NIR-L015";
		throw ApiError(missing ? NAUTILUS_ERROR_LINK_FAILED : NAUTILUS_ERROR_INVALID_IMAGE, e.what());
	}
}

std::span<const uint8_t> imageBytes(const void* image, size_t size) {
	require(image != nullptr, "image is NULL");
	return {static_cast<const uint8_t*>(image), size};
}

const NautilusOpaqueImageInfo::Function* functionOf(NautilusImageInfoRef info, size_t index) {
	return info != nullptr && index < info->functions.size() ? &info->functions[index] : nullptr;
}

constexpr NautilusStringRef EMPTY {"", 0};

/// The functions of @p info that the caller of the C API knows: exported, and no adapter of another one.
std::vector<NautilusOpaqueImageInfo::Function> functionsOf(const nautilus::ModuleInfo& info) {
	std::unordered_map<std::string, const nautilus::ModuleInfo::Function*> exported;
	for (const auto& f : info.functions) {
		if (f.exported && !f.signature.empty()) {
			exported.emplace(f.name, &f);
		}
	}
	const auto pointer = nautilus::nir::makeTypeWord(nautilus::nir::TypeId::Ptr);
	const std::vector<uint32_t> adapterSignature {nautilus::nir::makeTypeWord(nautilus::nir::TypeId::Void), pointer,
	                                              pointer};
	std::unordered_set<std::string> adapters;
	for (const auto& [name, f] : exported) {
		auto adapter = name + ADAPTER_SUFFIX;
		for (auto it = exported.find(adapter); it != exported.end(); it = exported.find(adapter)) {
			if (it->second->signature == adapterSignature) {
				adapters.insert(adapter);
				break;
			}
			adapter += "$";
		}
	}
	std::vector<NautilusOpaqueImageInfo::Function> result;
	for (const auto& f : info.functions) {
		if (!exported.contains(f.name) || adapters.contains(f.name)) {
			continue;
		}
		auto& function = result.emplace_back();
		function.name = f.name;
		for (const auto word : f.signature) {
			function.signature.push_back(typeOf(word));
		}
	}
	return result;
}

} // namespace

extern "C" {

NautilusStatus nautilus_executable_save(NautilusExecutableRef executable, NautilusSymbolNamer namer, void* user,
                                        NautilusBytes* out) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		require(out != nullptr, "out is NULL");
		const nautilus::engine::CompiledModule module(executable->state);
		*out = own(
		    reportAs(NAUTILUS_ERROR_UNAVAILABLE, [&] { return nautilus::saveModule(module, namerOf(namer, user)); }));
	});
}

NautilusExecutableRef nautilus_engine_load(NautilusEngineRef engine, const void* image, size_t size,
                                           NautilusOptionsRef overrides) {
	return guarded<NautilusExecutableRef>(nullptr, [&] {
		require(engine != nullptr, "engine is NULL");
		const auto bytes = imageBytes(image, size);
		const auto resolver = overrides != nullptr ? overrides->resolver : nautilus::SymbolResolver {};
		const auto opened = readingImage(
		    [&] { return nautilus::persist::openImage(engine->engine, bytes, optionsOf(overrides), resolver); });
		// the executable keeps the module of the image, without the adapters that are added here
		const auto callable = makeCallable(opened.module);
		return reportAs(NAUTILUS_ERROR_COMPILATION_FAILED, [&] {
			const auto compiled = nautilus::persist::compileImage(engine->engine, opened, callable.nir);
			waitForCompiledTier(compiled.getState());
			return new NautilusOpaqueExecutable(compiled.getState(), callable.functions);
		});
	});
}

NautilusImageInfoRef nautilus_image_inspect(const void* image, size_t size) {
	return guarded<NautilusImageInfoRef>(nullptr, [&] {
		const auto bytes = imageBytes(image, size);
		auto info = readingImage([&] { return nautilus::inspectModule(bytes); });
		auto functions = functionsOf(info);
		return new NautilusOpaqueImageInfo {std::move(info), std::move(functions)};
	});
}

void nautilus_image_info_dispose(NautilusImageInfoRef info) {
	delete info;
}

bool nautilus_image_info_is_portable(NautilusImageInfoRef info) {
	return info != nullptr && info->info.portable();
}

NautilusStringRef nautilus_image_info_module_name(NautilusImageInfoRef info) {
	return info != nullptr ? borrow(info->info.name) : EMPTY;
}

NautilusStatus nautilus_image_info_print(NautilusImageInfoRef info, NautilusString* out) {
	return status([&] {
		require(info != nullptr, "info is NULL");
		require(out != nullptr, "out is NULL");
		*out = own(info->info.toString());
	});
}

size_t nautilus_image_info_function_count(NautilusImageInfoRef info) {
	return info != nullptr ? info->functions.size() : 0;
}

NautilusStringRef nautilus_image_info_function_name(NautilusImageInfoRef info, size_t function) {
	const auto* f = functionOf(info, function);
	return f != nullptr ? borrow(f->name) : EMPTY;
}

NautilusType nautilus_image_info_function_result(NautilusImageInfoRef info, size_t function) {
	const auto* f = functionOf(info, function);
	return f != nullptr ? f->signature[0] : NautilusType {NAUTILUS_TYPE_VOID};
}

size_t nautilus_image_info_function_param_count(NautilusImageInfoRef info, size_t function) {
	const auto* f = functionOf(info, function);
	return f != nullptr ? f->signature.size() - 1 : 0;
}

NautilusType nautilus_image_info_function_param(NautilusImageInfoRef info, size_t function, size_t param) {
	const auto* f = functionOf(info, function);
	return f != nullptr && param + 1 < f->signature.size() ? f->signature[param + 1]
	                                                       : NautilusType {NAUTILUS_TYPE_VOID};
}

size_t nautilus_image_info_binding_count(NautilusImageInfoRef info) {
	return info != nullptr ? info->info.bindings.size() : 0;
}

NautilusStringRef nautilus_image_info_binding(NautilusImageInfoRef info, size_t binding, uint32_t* size,
                                              uint32_t* align) {
	if (info == nullptr || binding >= info->info.bindings.size()) {
		return EMPTY;
	}
	const auto& b = info->info.bindings[binding];
	if (size != nullptr) {
		*size = b.size;
	}
	if (align != nullptr) {
		*align = b.align;
	}
	return borrow(b.name);
}

} // extern "C"
