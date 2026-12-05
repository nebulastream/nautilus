#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>

namespace nautilus::conversion {

/// The exception handling of a module in numbers (docs/plans/nautilus-0.4/06-semantics.md §3.2, §6): how many call
/// sites there are and how many of them may unwind, have cleanup, and need a capture thunk. Works on a pre-SSA module
/// too, where it counts what the trace recorded, which is what 0.3 would have emitted: the conversion drops the unwind
/// entry of a call whose callee cannot throw.
struct ExceptionCensus {
	/// `call` and `call.indirect` instructions.
	uint32_t callSites = 0;
	/// Of those, the calls with an unwind entry: the exception continues at a pad, or propagates (`NO_CLEANUP`).
	uint32_t mayUnwind = 0;
	/// Of those, the calls with a landing pad: live owned values whose destructors run.
	uint32_t withCleanup = 0;
	/// The call sites that a backend without unwind tables (`tbc`, `asmjit`, `cpp`) makes through a capture thunk: the
	/// may-unwind calls of external callees, indirect calls and intrinsics. A call of another function of the module
	/// is made by the backend's own call and needs none.
	uint32_t captureThunks = 0;
	/// The call sites the MLIR lowering makes through a thunk: the may-unwind calls of functions of other modules
	/// (the frame thunk of an import). A call of an external callee without cleanup is a plain call, the exception
	/// propagates through the generated frame.
	uint32_t mlirThunks = 0;
	/// Integer `div`/`rem` that are checked (and may throw), and those with a landing pad.
	uint32_t checkedDivisions = 0;
	uint32_t checkedDivisionsWithCleanup = 0;
};

/// `preSSA` for a module before the conversion, whose unwind words are cleanup lists.
ExceptionCensus exceptionCensus(const nir::Module& module, bool preSSA = false);

} // namespace nautilus::conversion
