#pragma once

#include "nautilus/JITCompiler.hpp"
#include <memory>

namespace nautilus::nir {
class Module;
}
namespace nautilus::link {
class ImportLink;
}
namespace nautilus::persist {
struct Persistence;
}

namespace nautilus::compiler {

/**
 * @brief What the front end hands to the backends: one SSA-level NIR module and what belongs to it.
 *
 * The tiers of a module share one unit, also across threads, so nothing in it changes once the front end returned it:
 * a pass that changes the module of a compile makes a new unit.
 */
struct CompilationUnit {
	/// Names the dumps and the statistics of the compile that made the unit.
	CompilationUnitID id;
	std::shared_ptr<const nir::Module> module;
	/// The import slots of the module (13-nir-spec.md §4.4.2), or null for a module without imports. The unit keeps
	/// them alive for the compiles that read the slot addresses from them, tier 0 and the promotion alike.
	std::shared_ptr<const link::ImportLink> importLink;
	/// What `saveModule` and `explain()` need of the front end (07 §5). Null for a unit that a pass derived.
	std::shared_ptr<const persist::Persistence> persistence;
};

} // namespace nautilus::compiler
