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

/// How the header presents a runtime binding.
struct Binding {
	std::string identity;
	/// A C identifier, unique among the bindings.
	std::string field;
	uint32_t size;
	uint32_t align;
	/// The symbol of the object; empty if its address is a field of the struct of bindings.
	std::string symbol;
};

/// The bindings of @p module that the entries @p order of its table stand for, without symbols.
std::vector<Binding> describeBindings(const nir::Module& module, const std::vector<uint32_t>& order);

/// Without a triple for C++ source.
struct Target {
	std::string triple;
	std::string cpu;
	std::string features;
};

/// The header for the exported functions of @p module. Without symbols, @p bindings are the fields of the struct that
/// the first parameter of each function points to.
std::string writeHeader(const nir::Module& module, const std::string& prefix, const Target& target,
                        const std::vector<RequiredSymbol>& requiredSymbols, const std::vector<Binding>& bindings);

} // namespace nautilus::aot
