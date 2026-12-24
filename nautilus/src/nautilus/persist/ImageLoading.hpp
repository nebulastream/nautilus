#pragma once

#include "nautilus/ModuleImage.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include <memory>
#include <span>
#include <string>
#include <vector>

/// The steps of `saveModule` and `loadModule` that the C API needs one by one.
namespace nautilus::link {
class ModuleHandle;
} // namespace nautilus::link

namespace nautilus::persist {

/// Names the `pointers` entries of @p module that are raw addresses (07 §3): with @p namer if it is set and knows the
/// address, else, with @p buildId, as an offset in the ELF object the address lies in. The process token is set as the
/// entries that are left need it.
void namePointers(nir::Module& module, const SymbolNamer& namer, bool buildId);

/// @p module with the bodies of what it imports in place of the imports (13 §8.5); a copy of it if it has none.
/// @p link is the handle through which the module is linked. Throws `ImageError` if an exporter keeps no NIR.
nir::Module selfContained(const nir::Module& module, const std::shared_ptr<link::ModuleHandle>& link);

/// The image of @p module, which has no imports: what `saveModule` writes. @p namer, if it is set, names the raw
/// addresses in the image.
std::vector<uint8_t> writeModule(nir::Module module, const SymbolNamer& namer);

/// Checks that @p options provide what @p module refers to: every runtime binding with the size and alignment that the
/// module records, and, with @p pointers, an address for every named pointer. Throws `ImageError` (without a code) for
/// the first that is missing or does not match.
void checkEnvironment(const nir::Module& module, const engine::ModuleOptions& options, bool pointers);

/// The symbol environment @p engine (may be null) with another resolver, for one compile or load; fixed.
std::shared_ptr<engine::details::SymbolEnvironment>
withResolver(const std::shared_ptr<engine::details::SymbolEnvironment>& engine, const SymbolResolver& resolver);

/// A verified image and the options it is to be compiled with.
struct OpenedImage {
	std::shared_ptr<const nir::Module> module;
	engine::ModuleOptions options;
	/// The descriptor and the payloads of the artifact that the image came in, if this build may use them, and
	/// otherwise the reason why not (empty if there was no artifact, or one without payloads).
	std::shared_ptr<const nir::Artifact> artifact;
	std::string payloadRejected;
};

/// Reads @p image, which may be an artifact, and makes every check of `loadModule`. @p options are layered on those of
/// the engine; @p resolver replaces the engine's if it is set. The namer and the resolver of the engine are fixed from
/// here on.
OpenedImage openImage(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                      const engine::ModuleOptions& options, const SymbolResolver& resolver);

/// Compiles @p code, which is the module of @p image or that module with more functions. The result keeps the module
/// of the image: saving it gives the image again.
engine::CompiledModule compileImage(engine::NautilusEngine& engine, const OpenedImage& image,
                                    std::shared_ptr<const nir::Module> code);

} // namespace nautilus::persist
