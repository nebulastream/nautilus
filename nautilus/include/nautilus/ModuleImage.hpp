#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/Symbols.hpp"
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

/**
 * @file ModuleImage.hpp
 * @brief Saving, inspecting and loading compiled modules (docs/plans/nautilus-0.4/07-serialization.md).
 *
 * A compiled module keeps its canonical NIR. `saveModule` writes it as a self-contained NIR image (every import of the
 * module is bundled into it, 13 §8.5), `inspectModule` describes an image without compiling it, and `loadModule`
 * compiles an image on an engine, with any backend and without tracing.
 *
 * @code
 * auto image = nautilus::saveModule(compiled);                 // save on one engine ...
 * nautilus::engine::NautilusEngine other(options);
 * auto loaded = nautilus::loadModule(other, image, bindings);  // ... load on another, with any backend
 * auto sum = loaded.getFunction<int64_t(int64_t*, int64_t)>("sum");
 * @endcode
 *
 * Native addresses in a module are `pointers` entries (07 §3). An entry that a `SymbolNamer` named (or that lies in an
 * ELF object with a build id) is `Portable`: the image loads in another process of the application, where the
 * `SymbolResolver` finds the name again. Any other entry is a raw address, and an image that has one is process-local:
 * it loads only in the process that wrote it (`ImageError` with code `NIR-L014` elsewhere).
 *
 * `saveArtifact` adds machine code: a container with the image and a native payload, which `loadModule` links instead
 * of compiling the image when it was made by the same build of the application for a CPU like this one.
 */
namespace nautilus {

/// An image that cannot be written or loaded. `code()` is the stable code of the NIR spec (`NIR-L014`, ...), or empty
/// when there is none (the module has no NIR, a binding is missing, ...).
class ImageError : public std::runtime_error {
public:
	ImageError(std::string code, const std::string& message)
	    : std::runtime_error(code.empty() ? message : code + ": " + message), code_(std::move(code)) {
	}
	[[nodiscard]] const std::string& code() const noexcept {
		return code_;
	}

private:
	std::string code_;
};

/**
 * @brief The NIR image of a compiled module (07 §2).
 *
 * The image is canonical: saving the same module again gives the same bytes. Every module the image imports from is
 * bundled into it as internal functions, so it loads without another module (13 §8.5). The image is `Portable` when
 * the module has no raw address (see `ModuleInfo::portable`); otherwise it is process-local.
 *
 * @throws ImageError if the module has no NIR (it was compiled with the 0.3 pipeline, or is interpreted), or two
 *         modules of the bundle bind one name with different schemas.
 */
[[nodiscard]] std::vector<uint8_t> saveModule(const engine::CompiledModule& module);

/**
 * @brief Like `saveModule`, naming the entries that are still raw addresses with @p namer first (07 §3).
 *
 * The namer sees only the `pointers` entries of mode 0 of the copy that is written; the module itself is unchanged. If
 * it names them all the image is `Portable`, even though the module was compiled with raw addresses.
 */
[[nodiscard]] std::vector<uint8_t> saveModule(const engine::CompiledModule& module, const SymbolNamer& namer);

/// How `saveArtifact` compiles the payload.
struct ArtifactOptions {
	/// The CPU to compile for, instead of the module's option `engine.mlir.targetCpu`: `host` (only this kind of CPU
	/// can use the payload), `generic` (every CPU of the architecture can) or an LLVM CPU name. Empty: the option.
	std::string targetCpu;
};

/// What `saveArtifact` made.
struct SavedArtifact {
	std::vector<uint8_t> bytes;
	/// Empty if `bytes` hold a native payload, else the reason why not: a short code (`pointer.processLocal`,
	/// `inlining`, `target`, ...), some with details after a colon. The artifact has the image in any case.
	std::string ineligibleReason;
	[[nodiscard]] bool hasPayload() const {
		return ineligibleReason.empty();
	}
};

/**
 * @brief The image of @p module together with native code for it (07 §2).
 *
 * The code is compiled by this call, with the `mlir` backend and the options the module was compiled with, unless the
 * module was itself loaded from an artifact: then its payload is written again. It holds no address of this process, so
 * another process can use it. A payload needs a module whose image is portable, the `mlir` backend and Linux on x86-64;
 * otherwise the artifact has the image alone and says why.
 *
 * Only the same build of the application on a CPU with the same features uses the payload. Every other receiver
 * compiles the image, without tracing, so an artifact is never worse than an image. Payloads are executable input:
 * load artifacts only from where you would load a shared library.
 *
 * @throws ImageError as `saveModule`
 */
[[nodiscard]] SavedArtifact saveArtifact(const engine::CompiledModule& module, const ArtifactOptions& options = {});

/// What `inspectModule` reads of an image.
struct ModuleInfo {
	/// A native payload of an artifact.
	struct Payload {
		std::string backend;
		std::string llvmVersion;
		std::string triple;
		std::string cpu;
		std::string features;
		uint64_t size = 0;
	};

	struct Function {
		std::string name;
		bool exported = false;
		/// The type words of the signature, the result first (13 §4.5.1), and the same as text: `i64 (ptr, i32 sext)`.
		std::vector<uint32_t> signature;
		std::string signatureText;
	};
	struct Binding {
		std::string name;
		uint32_t size = 0;
		uint32_t align = 1;
	};

	uint16_t major = 0, minor = 0;
	uint64_t size = 0;
	/// The module name, empty if it has none.
	std::string name;
	/// The functions in image order: the exported ones sorted by name first, then the internal ones.
	std::vector<Function> functions;
	/// The runtime bindings the image needs addresses for (`loadModule`'s `bindings` argument).
	std::vector<Binding> bindings;
	/// The extensions the image names, `name@version`.
	std::vector<std::string> extensions;
	/// Modules the image still imports from: empty for every image `saveModule` writes (13 §8.5).
	std::vector<std::string> imports;
	/// `pointers` entries by mode: raw addresses, named symbols, ELF build id plus offset.
	uint32_t pointersProcessLocal = 0, pointersByName = 0, pointersByBuildId = 0;
	uint32_t dataObjects = 0;
	uint64_t dataBytes = 0;
	/// The image carries the process token of its producer and loads in that process only.
	bool processLocal = false;
	/// The image has debug sections.
	bool hasDebugData = false;
	/// The bytes are an artifact (`saveArtifact`) and these its payloads, whether or not this process can use them.
	bool artifact = false;
	std::vector<Payload> payloads;
	/// The version of the library that wrote the artifact.
	std::string producerVersion;
	/// Why the container around the image cannot be used, if it cannot (a checksum that does not match, ...).
	std::string artifactError;

	/// True if the image can be loaded in another process (no raw address, no process token).
	[[nodiscard]] bool portable() const {
		return !processLocal;
	}
	/// One line per fact.
	[[nodiscard]] std::string toString() const;
};

/// Describes @p image, or the image and payloads of an artifact, without compiling it. Reads the header and the tables;
/// nothing is verified or resolved.
/// @throws ImageError if the framing is malformed (magic, version, size, checksum, section table).
[[nodiscard]] ModuleInfo inspectModule(std::span<const uint8_t> image);

/**
 * @brief Compiles the image on @p engine, with the backends of the engine and without tracing (07 §2).
 *
 * The checks run in the order of 13 §8.1 and fail with an `ImageError` that carries the `NIR-L` code: framing, process
 * token (a process-local image loads only in the process that wrote it), portable pointers (each named entry must
 * resolve through the engine's resolver), extensions, then the verifier. Then every runtime binding of the image must
 * be in @p bindings with the size and alignment the image records (`ImageError`, no code). The addresses of @p bindings
 * are those of this load: another load of the same image can bind other objects, concurrently.
 *
 * @p image may be an artifact. Its payload is linked, and nothing is compiled, if the engine's optimizing backend is
 * the one that made it, this is the build that made it, the CPU has every feature it uses and the object passes the
 * checks of 07 §2.1. Otherwise the image is compiled and the statistics say which check failed
 * (`cache.payloadRejected`).
 *
 * Request a function with `getFunction<Signature>(name)`: the width of the result and of every parameter, and for a
 * narrow integer its extension (none, zero- or sign-extended), must be those of the image's signature, else
 * `ImageError`; NIR records no other signedness, so `int64_t` and `uint64_t` are not told apart.
 */
[[nodiscard]] engine::CompiledModule loadModule(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                                const RuntimeBindings& bindings = {});

/// Like the above, resolving the named pointers with @p resolver instead of the one of the engine.
[[nodiscard]] engine::CompiledModule loadModule(engine::NautilusEngine& engine, std::span<const uint8_t> image,
                                                const RuntimeBindings& bindings, const SymbolResolver& resolver);

} // namespace nautilus
