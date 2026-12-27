#include "nautilus/persist/ArtifactIO.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Hash.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include <cstring>
#include <stdexcept>

namespace nautilus::persist {

namespace {

template <class T>
OptionValue registryValue(const T& value) {
	if constexpr (std::is_same_v<T, int>) {
		return static_cast<int64_t>(value);
	} else {
		return value;
	}
}

} // namespace

const std::vector<uint8_t>& coreBuildId() {
	static const std::vector<uint8_t> id = [] {
		std::vector<uint8_t> bytes;
		const auto location = process::locateInElf(reinterpret_cast<const void*>(&coreBuildId));
		if (location) {
			for (size_t i = 0; i + 1 < location->buildId.size(); i += 2) {
				bytes.push_back(static_cast<uint8_t>(std::stoi(location->buildId.substr(i, 2), nullptr, 16)));
			}
		}
		return bytes;
	}();
	return id;
}

OptionMap setOptionsOf(const engine::Options& options) {
	OptionMap set;
	for (const auto& [name, value] : options.setOptions()) {
		set.emplace(name, std::visit([](const auto& v) { return registryValue(v); }, value));
	}
	return set;
}

EffectiveOptions effectiveOptionsOf(const engine::Options& options) {
	return effectiveOptions(setOptionsOf(options));
}

nir::Artifact makeArtifact(std::vector<uint8_t> image, const engine::Options& options) {
	const auto effective = effectiveOptionsOf(options);
	nir::LoadOptions load;
	load.ignoreProcessToken = true;
	const auto loaded = nir::loadImage(image, load);
	if (!loaded.ok()) {
		throw std::invalid_argument("makeArtifact: " + loaded.error->message);
	}
	return makeArtifact(std::move(image), encodeOptionsBlock(effective),
	                    nir::structuralHash(*loaded.module, effective));
}

nir::Artifact makeArtifact(std::vector<uint8_t> image, std::vector<uint8_t> optionsBlock, const nir::Hash128& hash) {
	nir::ImageHeader header {};
	if (image.size() < sizeof(header)) {
		throw std::invalid_argument("makeArtifact: not an image");
	}
	std::memcpy(&header, image.data(), sizeof(header));
	const auto hashBytes = hash.bytes();

	nir::Artifact artifact;
	artifact.set(nir::DescriptorKey::CoreVersion, std::string(NAUTILUS_VERSION));
	artifact.set(nir::DescriptorKey::CoreBuildId, coreBuildId());
	artifact.set(nir::DescriptorKey::NirVersion, uint64_t {header.major} << 16 | header.minor);
	artifact.set(nir::DescriptorKey::OptionsBlock, std::move(optionsBlock));
	artifact.set(nir::DescriptorKey::StructuralHash, std::vector<uint8_t>(hashBytes.begin(), hashBytes.end()));
	artifact.image = std::move(image);
	return artifact;
}

std::string checkDescriptor(const nir::Artifact& artifact) {
	using Bytes = std::vector<uint8_t>;
	using nir::DescriptorKey;
	const auto* build = artifact.get<Bytes>(DescriptorKey::CoreBuildId);
	const auto* hash = artifact.get<Bytes>(DescriptorKey::StructuralHash);
	if (build == nullptr || hash == nullptr || hash->size() != 16 ||
	    artifact.get<std::string>(DescriptorKey::CoreVersion) == nullptr ||
	    artifact.get<uint64_t>(DescriptorKey::NirVersion) == nullptr ||
	    artifact.get<Bytes>(DescriptorKey::OptionsBlock) == nullptr) {
		return "descriptor";
	}
	// two builds without an identity are not known to be the same one
	if (coreBuildId().empty() || *build != coreBuildId()) {
		return "buildId";
	}
	return {};
}

} // namespace nautilus::persist
