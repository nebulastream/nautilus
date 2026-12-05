#pragma once

#include "nautilus/nir/Module.hpp"
#include <span>
#include <stdexcept>
#include <vector>

namespace nautilus::passes {

/// A module that an exported image depends on, with the exporters of its own imports.
struct BundleExporter {
	/// The SSA-level module of the exporter, as it was compiled.
	const nir::Module* module = nullptr;
	/// The exporters of this module's imports, by import index (`module->imports`).
	std::vector<const BundleExporter*> imports;
};

/// What makes a module impossible to bundle: two bindings of one name with different schemas, an import whose exporter
/// has no such function, or a payload address of an extension instruction that the copy cannot remap.
class BundleError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// Self-contained export (13-nir-spec.md §8.5): a copy of the SSA-level module @p root in which the transitive closure
/// of its imports is part of the module.
///
///  1. Every imported function, and everything it calls in its own module and through its own imports, is copied as an
///     `internal` function named `<module>::<function>` (`#2`, `#3`, ... if the name is taken), with its function
///     string attributes.
///  2. Every callee of kind `imported` becomes an `internal` callee of the copy, with the attributes of the copy.
///  3. The tables are merged: constants, signatures, callees, data objects and pointers are interned (a `ProcessLocal`
///     pointer stays one), runtime bindings are merged by name (two bindings of a name with different schemas throw
///     `BundleError`), extensions are united (in memory they are process ids).
///  4. `imports` is empty.
///
/// @p exporters has one entry per import of @p root, in the order of `root.imports`. A module without imports comes
/// back unchanged. The result is not canonical: `canonicalize` it before it is hashed or written.
nir::Module bundleImports(const nir::Module& root, std::span<const BundleExporter* const> exporters);

} // namespace nautilus::passes
