#pragma once

#include "nautilus/nir/Hash.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

/// The artifact container `NART` (docs/plans/nautilus-0.4/07-serialization.md §2.2): the canonical NIR image of a
/// module together with native payloads and the descriptor that says who may use them. It shares the framing of the NIR
/// image
/// (`ImageHeader`, `SectionEntry`, 13-nir-spec.md §8.6). This file knows the encoding only: whether a payload fits the
/// receiver is decided by the backend that compiled it.
namespace nautilus::nir {

constexpr uint16_t ARTIFACT_MAJOR = 1;
constexpr uint16_t ARTIFACT_MINOR = 0;

/// The keys of the compatibility descriptor.
enum class DescriptorKey : uint16_t {
	CoreVersion = 1,        ///< string: the version of the library
	CoreBuildId = 2,        ///< bytes: the ELF build id of the object that holds the library
	CacheProviderBuild = 3, ///< bytes: the same of the cache provider
	NirVersion = 4,         ///< u64: `major << 16 | minor` of the embedded image
	OptionsBlock = 5,       ///< bytes: the code-affecting options (13 §7.2, item 2)
	StructuralHash = 6,     ///< bytes: 16, 13 §7.2
	CacheKey = 7,           ///< bytes: `engine.cache.key`, in L1 entries
	SemanticKey = 8,        ///< bytes: 16, the L1 key, in L1 entries
};

/// What a payload import refers to (07 §2.1).
enum class ImportClass : uint8_t {
	Pointer = 0,
	Binding = 1,
	Data = 2,
	Stub = 3,
	RuntimeHelper = 4,
	SystemSymbol = 5,
	Intrinsic = 6,
	IntrinsicThunk = 7,
	/// A symbol that a plugin of the backend registered by name, such as what inlined bitcode refers to.
	RegisteredSymbol = 8,
};

struct PayloadImport {
	std::string symbol;
	ImportClass cls = ImportClass::Pointer;
	/// An index in the tables of the embedded image; 0 for the classes that have none.
	uint32_t index = 0;
	bool operator==(const PayloadImport&) const = default;
};

/// One relocatable object and what it was compiled for.
struct NativePayload {
	std::string backend;
	uint32_t tier = 1;
	std::string llvmVersion;
	std::string triple;
	std::string dataLayout;
	std::string cpu;
	std::string features;
	/// XXH3-128 of the bitcode that was spliced into the code, if there was any.
	std::optional<std::vector<uint8_t>> inlinedBitcode;
	std::vector<PayloadImport> imports;
	std::vector<uint8_t> object;
	bool operator==(const NativePayload&) const = default;
};

using DescriptorValue = std::variant<uint64_t, std::string, std::vector<uint8_t>>;

struct Artifact {
	std::map<uint16_t, DescriptorValue> descriptor;
	std::vector<uint8_t> image;
	std::vector<NativePayload> payloads;

	void set(DescriptorKey key, DescriptorValue value) {
		descriptor[static_cast<uint16_t>(key)] = std::move(value);
	}
	/// The value of @p key if it is there with the type @p T.
	template <class T>
	[[nodiscard]] const T* get(DescriptorKey key) const {
		const auto it = descriptor.find(static_cast<uint16_t>(key));
		return it == descriptor.end() ? nullptr : std::get_if<T>(&it->second);
	}
};

/// True if @p bytes start with the magic of an artifact (which a NIR image does not).
bool isArtifact(std::span<const uint8_t> bytes);

/// The canonical bytes of @p artifact: equal artifacts give equal bytes, whatever the order of the payloads.
std::vector<uint8_t> writeArtifact(const Artifact& artifact);

/// What `readArtifact` found.
struct ReadArtifact {
	/// Set whenever the image could be located, also when the rest of the container cannot be used.
	std::optional<Artifact> artifact;
	/// Why the payloads and the descriptor cannot be trusted; empty if they can. The image has a checksum of its own,
	/// so a container that fails here is still good for its image (07 §2.2).
	std::string error;
	[[nodiscard]] bool ok() const {
		return error.empty();
	}
};

/// Reads an artifact. Every length and offset is checked against @p bytes before it is used. With a non-empty `error`
/// the result has no payloads, no descriptor and, if it could be located, the image.
ReadArtifact readArtifact(std::span<const uint8_t> bytes);

} // namespace nautilus::nir
