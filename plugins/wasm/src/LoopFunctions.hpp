#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <optional>

namespace nautilus::wasm::detail {

/// Makes a function of its own of each loop that a call may spend its time in. The function returns after some
/// iterations, twice as many each time, and is called again until the loop is over.
///
/// Engines start with code that was compiled fast and is slow, and replace it when a function has run for a while, but
/// only for calls that begin after that (V8 and SpiderMonkey have no on-stack replacement for WebAssembly). A loop over
/// all the rows would run in the slow code to its end, however long that takes. This way the next call of the loop is
/// one of the optimized code.
///
/// It takes the outermost loops, of functions that no loop of the module calls. A loop `i < n` gets a nearer end, which
/// costs no instruction in the loop. Another one counts its iterations. The values that the loop changes are kept in a
/// stack slot between two calls. Nothing means that there is no such loop.
///
/// The first call makes `firstIterations`: some microseconds, while the call itself takes nanoseconds. One of a loop
/// with loops in it makes fewer.
std::optional<nir::Module> outlineLoops(const nir::Module& module, uint64_t firstIterations = 1024);

} // namespace nautilus::wasm::detail
