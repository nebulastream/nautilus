#pragma once

#include "nautilus/aot/Emit.hpp"
#include "nautilus/nir/Module.hpp"
#include <functional>

namespace nautilus::aot {

/// `emit` for @p compiled after @p change of a copy of its module, for an API with functions of its own in the module.
Emitted emitChanged(const engine::CompiledModule& compiled, const EmitOptions& options,
                    const std::function<void(nir::Module&)>& change);

} // namespace nautilus::aot
