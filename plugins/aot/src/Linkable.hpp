#pragma once

#include "nautilus/Module.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nautilus::aot {

/// How the object is tied to the program around it (docs/plans/nautilus-0.4/21-aot.md §4.3).
struct LinkableRequest {
	/// Exported function `f` of the module is the symbol `<prefix>f`.
	std::string prefix;
	/// A symbol that the object refers to, so that linking fails without the library that defines it.
	std::string runtimeVersion;
};

/// An object for another program, or the reason why there is none: `backend`, `target`, `resources`, `inlining`,
/// `embeddedAddress`, `intrinsics` or `exports`.
struct LinkableResult {
	struct Undefined {
		std::string name;
		/// `Pointer` for a name of the module, `Binding`, `Intrinsic`, `RuntimeHelper` or `SystemSymbol`.
		nir::ImportClass cls;
	};
	std::vector<uint8_t> object;
	/// What the linker has to find, sorted by name.
	std::vector<Undefined> undefined;
	std::string triple;
	std::string cpu;
	std::string features;
	std::string reason;
	/// For `intrinsics`: those whose fallback the code would have to call, which has no link name. For `exports`: the
	/// symbols of exported functions that are those of the C library or the runtime.
	std::vector<std::string> names;
};

/// Compiles @p module, the self-contained module of an image, which has no raw address, into an object for a linker.
/// The passes of a compile with the `mlir` backend run first, on a copy. A name of a `pointers` entry is the symbol
/// that the object refers to; for a binding it is `runtime_binding::symbolName`.
LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>& module, const LinkableRequest& request,
                               const engine::ModuleOptions& options);

} // namespace nautilus::aot
