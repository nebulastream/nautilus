#pragma once

#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Hash.hpp"
#include "nautilus/options.hpp"
#include <cstdint>
#include <string>
#include <vector>

/// The compatibility descriptor of artifacts (docs/plans/nautilus-0.4/07-serialization.md §2.2): what this build writes
/// into one and whether it may use the native payloads of one.
namespace nautilus::persist {

/// The identity of this build: the ELF build id of the object that holds the library. Empty if that object has none,
/// and then no payload is ever used.
const std::vector<uint8_t>& coreBuildId();

/// The options that are set, in the form of the option registry.
OptionMap setOptionsOf(const engine::Options& options);

/// The options of a module in the form of the option registry, with the defaults filled in. Throws
/// `std::invalid_argument` for an option with a value of the wrong type.
EffectiveOptions effectiveOptionsOf(const engine::Options& options);

/// An artifact with the canonical NIR @p image, the descriptor of this build for it and no payload.
nir::Artifact makeArtifact(std::vector<uint8_t> image, const engine::Options& options);

/// The same for a caller that knows the structural hash of the image and the options block (`encodeOptionsBlock`):
/// @p image is not looked at.
nir::Artifact makeArtifact(std::vector<uint8_t> image, std::vector<uint8_t> optionsBlock, const nir::Hash128& hash);

/// Whether this build may use the payloads of @p artifact: empty if so, else the check of 07 §2.2 that fails. The
/// backend checks the payloads themselves.
std::string checkDescriptor(const nir::Artifact& artifact);

} // namespace nautilus::persist
