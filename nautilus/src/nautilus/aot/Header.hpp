#pragma once

#include "nautilus/aot/Emit.hpp"
#include "nautilus/nir/Module.hpp"
#include <string>
#include <string_view>
#include <vector>

/// The C side of an emitted object (docs/plans/nautilus-0.4/21-aot.md §4.7).
namespace nautilus::aot {

/// Whether a function can be declared under @p name in C.
bool isCIdentifier(std::string_view name);

/// The C types with which @p module calls the function that its `pointers` entries of the name @p symbol stand for, as
/// in `RequiredSymbol::signature`.
std::string callSignatures(const nir::Module& module, std::string_view symbol);

struct Target {
	std::string triple;
	std::string cpu;
	std::string features;
};

/// The header for the exported functions of @p module.
std::string writeHeader(const nir::Module& module, const std::string& prefix, const Target& target,
                        const std::vector<RequiredSymbol>& requiredSymbols);

} // namespace nautilus::aot
