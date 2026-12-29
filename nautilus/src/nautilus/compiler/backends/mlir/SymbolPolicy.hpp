#pragma once

#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <string>

/// The names in an object that does not depend on the process that compiled it: how the lowering calls what lies
/// outside the module, and what the module exports. Who resolves the names decides what they are.
namespace nautilus::compiler::mlir {

/// What an external symbol of the lowered module stands for.
struct SymbolReference {
	enum class Use : uint8_t {
		/// The target of a direct call.
		Call,
		/// An address that the code uses as a value.
		Address,
	};
	/// The table of the module and the entry in it: `Pointer`, `Binding`, `Data` or `Intrinsic`. The runtime helpers
	/// have the same name for every policy, except the personality routine.
	nir::ImportClass cls;
	uint32_t index;
	Use use;
	/// Numbers the declarations of an entry that is called with more than one signature or set of guarantees, from 0.
	uint32_t declaration = 0;
};

class SymbolPolicy {
public:
	virtual ~SymbolPolicy();

	/// The symbol for `reference`. Two references that differ get two names: the lowering declares each of them.
	[[nodiscard]] virtual std::string external(const nir::Module& module, const SymbolReference& reference) const = 0;

	/// The symbol of function `index` of the module.
	[[nodiscard]] virtual std::string function(const nir::Module& module, uint32_t index) const = 0;

	/// The personality routine of the functions with landing pads.
	[[nodiscard]] virtual const char* personality() const = 0;
};

/// The policy of a native payload (docs/plans/nautilus-0.4/07-serialization.md §2.1): a symbol says which entry of the
/// image it stands for (`__nautilus_ptr_<i>`), and the loader binds it through the import table. The names are part of
/// the code of a payload: another name is another object for the same module.
const SymbolPolicy& loaderSymbolPolicy();

} // namespace nautilus::compiler::mlir
