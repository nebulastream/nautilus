#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <vector>

namespace nautilus::passes {

/// A module whose functions get the addresses of its runtime bindings from their caller (docs/plans/nautilus-0.4/
/// 21-aot.md §4.4).
struct BindingContext {
	/// Without `bind.addr`. Every exported function has a first parameter more: the address of an array with the
	/// addresses of the bindings, in the order of `fields`. Internal functions have it if they need it.
	nir::Module module;
	/// The `bindings` entries of the module in the order of the array: by identity, so that the order does not depend
	/// on which code uses them.
	std::vector<uint32_t> fields;
	/// The functions of the input that use a binding, or call one that does, while their address is taken: who calls
	/// them through the address does not know about the parameter. `module` is empty if there are any.
	std::vector<uint32_t> refused;
};

/// The addresses are read once, at the entry of a function that uses them. @p in is an SSA-level module without
/// imports.
BindingContext bindingsToContext(const nir::Module& in);

} // namespace nautilus::passes
