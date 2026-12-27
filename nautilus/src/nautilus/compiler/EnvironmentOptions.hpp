#pragma once

#include "nautilus/options.hpp"

namespace nautilus::engine {

/**
 * @brief Layers the options named in the NAUTILUS_OPTIONS environment variable
 * over @p options, so an embedding application's compilations can be
 * reconfigured (backend, passes, ...) without changing its code.
 *
 * NAUTILUS_OPTIONS holds `key=value` pairs separated by `;`; spaces around a key
 * and a value are ignored. An option of the registry (docs/options.md) is read as
 * its type, and a value of another type throws. For any other option `true` and
 * `false` set booleans, integers and decimals set int and double options, and any
 * other value sets a string option.
 */
Options applyEnvironmentOptions(const Options& options);

} // namespace nautilus::engine
