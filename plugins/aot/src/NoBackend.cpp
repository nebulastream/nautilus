// Instead of mlir/Linkable.cpp, in a build without the backend that makes objects.
#include "Linkable.hpp"

namespace nautilus::aot {

LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>&, const LinkableRequest&,
                               const engine::ModuleOptions&) {
	LinkableResult refused;
	refused.reason = "backend";
	return refused;
}

} // namespace nautilus::aot
