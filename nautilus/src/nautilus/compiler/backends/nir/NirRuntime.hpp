#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/rt/runtime.h"
#include <cstdint>
#include <string>
#include <unordered_set>

// The runtime helpers that every NIR backend may call (docs/plans/nautilus-0.4/06-semantics.md §4). They are functions
// of the library, never `pointers` entries of a module. Those with a name of the form `nautilus_rt_*` are C symbols of
// `nautilus-rt` (nautilus/rt/runtime.h), which code compiled ahead of time links by that name.

namespace nautilus::compiler::nirbackend {

/// Throws `nautilus::ArithmeticException`: the cold path of a failed `div`/`rem` check (13 §5.10).
using ::nautilus_rt_throw_arith;

/// `nautilus_rt_throw_arith` called through the capture thunk of its type, for backends that cannot unwind through
/// their own frames: the exception is stored in the current exception frame instead of being thrown.
void* throwArithThunk();
void* throwArithTarget();

/// Float `rem`: C++ `fmod` (13 §5.10).
using ::nautilus_rt_fmod_f32;
using ::nautilus_rt_fmod_f64;

/// The saturating conversions of `fptosi` and `fptoui` (13 §5.5, D11): NaN gives 0, a value outside the range of the
/// result gives its minimum or maximum. `signedResult` selects `fptosi`, `bits` is the width of the integer result and
/// `sourceBits` the width of the float. The helper takes the float and returns the integer of that width, signed or
/// unsigned.
void* floatToIntHelper(bool signedResult, unsigned bits, unsigned sourceBits);

/// The functions that must run under an exception frame: those with a call that may throw or a checked division, and
/// those that reach one through internal calls. Their entry points are reported as captured-host-rethrow.
std::unordered_set<std::string> functionsNeedingCapture(const nir::Module& module);

} // namespace nautilus::compiler::nirbackend
