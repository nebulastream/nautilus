#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <optional>

namespace nautilus::wasm::detail {

/// Where a load or a store of a side goes if the condition does not hold.
struct SpareMemory {
	bool readableNull = false; ///< 8 bytes at the address 0 can be read, as in every memory that is not empty
	void* scratch = nullptr;   ///< 8 bytes of this process that nobody reads
};

/// Replaces an `if` whose sides do nothing but compute a few values with `select`s: both sides are computed, and the
/// condition chooses what the block where they join gets. A branch on data that does not repeat costs a misprediction
/// every other time, which is more than ten such operations, and the compilers of WebAssembly engines keep the
/// branches of the binary. Nothing means that there is no such `if`.
///
/// `if (c) s = s + x;` chooses the summand, `s + (c ? x : 0)`, so that no `select` is between one `s` and the next one
/// of a loop. That is also the only form in which a float is chosen, through its bits: engines make a branch of a
/// `select` of floats.
///
/// `memory` says whether a side may load and store. The module must not have extension types and operations.
std::optional<nir::Module> convertIfs(const nir::Module& module, const SpareMemory& memory);

} // namespace nautilus::wasm::detail
