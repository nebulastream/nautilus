#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>

/// The lowering of extension types and operations to what a backend supports (docs/plans/nautilus-0.4/03 §4, 04 §3.3).
namespace nautilus::passes {

/// What a backend does with extensions itself. The default target supports nothing: every value of an extension type is
/// lowered, and every operation is expanded or calls its native fallback.
struct ExtensionTarget {
	/// Whether the backend keeps values of the type (moves them through block arguments, `select`, `load`, `store` and
	/// internal calls). Any other type is lowered: a multi-part type to its 64-bit parts, the others to stack slots.
	std::function<bool(nir::TypeId)> keepsType;
	/// Whether the backend lowers the operation itself; asked only when it keeps every extension type in it.
	std::function<bool(uint16_t opcode)> lowersOp;
	/// Whether the backend expands calls of the native function at this address inline. Such a fallback is preferred to
	/// the expansion of the operation.
	std::function<bool(const void* function)> expandsCall;
	/// Off: an operation with a native fallback calls it even if it has an expansion as well (`ir.expandExtensions`).
	bool useExpansions = true;
};

/// A use of an extension that the backend cannot be given in any form.
class UnsupportedExtension : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// Whether the module has an extension operation or a value of an extension type (one pass over the instructions, no
/// lookups). A module that has none needs no legalization.
[[nodiscard]] bool usesExtensions(const nir::Module& module);

/// The module without the extension operations and types the target does not support:
///
/// - a value of a multi-part type becomes its parts, 64-bit integers;
/// - a value of any other type lives in a stack slot of the function, and a phi of one in a slot that the incoming
///   edges copy into;
/// - an operation becomes its expansion, or a call of the native fallback in the pointer convention (04 §3.3): operands
///   and the result of extension types through pointers to slots that never alias;
/// - an intrinsic with extension types in its signature is called in the same convention, and so are the internal
///   functions that have such parameters or results.
///
/// Throws UnsupportedExtension for a value that crosses a native boundary by value (an exported function, an
/// external or an indirect call) in a type the backend does not keep.
[[nodiscard]] nir::Module legalizeExtensions(const nir::Module& module, const ExtensionTarget& target);

/// Whether the target supports every extension operation and type of the module, so that `legalizeExtensions` would only
/// copy it. One pass over the instructions.
[[nodiscard]] bool supportsExtensions(const nir::Module& module, const ExtensionTarget& target);

/// `module` itself if it uses no extensions that need it, else the legalized copy.
[[nodiscard]] inline std::shared_ptr<const nir::Module> legalizedFor(std::shared_ptr<const nir::Module> module,
                                                                     const ExtensionTarget& target) {
	if (!usesExtensions(*module) || supportsExtensions(*module, target)) [[likely]] {
		return module;
	}
	return std::make_shared<const nir::Module>(legalizeExtensions(*module, target));
}

} // namespace nautilus::passes
