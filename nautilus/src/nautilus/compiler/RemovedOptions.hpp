#pragma once

namespace nautilus::engine {
class EngineOptions;
}

namespace nautilus::compiler {

/// Logs a warning for every removed option (`removedOptions`) that is set in @p options, once per process and option.
void warnRemovedOptions(const engine::EngineOptions& options);

} // namespace nautilus::compiler
