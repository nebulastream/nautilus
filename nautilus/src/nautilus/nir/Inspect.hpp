#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace nautilus::nir {

struct InspectOptions {
	/// Also dump every section as annotated hex: one line per record, the byte offset of the record first.
	bool hexDump = false;
	/// Also summarize what the image holds, read from the section bytes without materializing a module: how many
	/// pointers are raw addresses, symbols and build ids, whether it is process-local, and the sizes of the tables
	/// that matter for loading (functions, bindings, imports, extensions, data objects). Off by default: the hex dump
	/// of the conformance material is checked byte for byte.
	bool summary = false;
};

/// Describes an image without materializing a module: the header, the feature bits, the checksum status and the section
/// table (13-nir-spec.md §8.1). Malformed input is described as far as it can be read, never trusted.
std::string inspectImage(std::span<const uint8_t> image, const InspectOptions& options = {});

} // namespace nautilus::nir
