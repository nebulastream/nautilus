#pragma once

#include "nautilus/nir/Module.hpp"

namespace nautilus::conversion {

/// What the pre-pass found, per module.
struct InferenceStatistics {
	/// Internal functions whose attributes were derived.
	uint32_t functions = 0;
	/// Of those: functions in a cycle of the call graph (all pessimistic) and functions that kept `noUnwind` /
	/// `willReturn`.
	uint32_t cyclic = 0;
	uint32_t noUnwind = 0;
	uint32_t willReturn = 0;
	/// Internal functions that carry a declaration (`AttrDeclared`): their bits are the declared ones, not derived.
	uint32_t declared = 0;
};

/// The attribute pre-pass of docs/plans/nautilus-0.4/03-conversion-and-passes.md §3.5, run over the pre-SSA bodies of
/// all functions of a module before any of them is converted. For every internal function it derives the guarantee bits
/// of 13 §4.6.2 (no read, no write of memory, `noUnwind`, `willReturn`) from the function's own instructions and from
/// the final bits of the functions it calls, in the order of the call graph's strongly connected components, and stores
/// them in the function record and in every callee record that names the function (13 §6.3: they must agree). The
/// module itself is not touched: `functions` and `callees` are copies of its two tables (the caller makes them) in
/// which the bits are stored.
///
/// - A function in a cycle of the call graph (direct or mutual recursion) gets no guarantee: an optimistic fixed point
///   would be more precise, but the bits must never be more optimistic than 0.3's, which treats every cycle this way.
/// - A loop makes a function not `willReturn`; an indirect call makes it fully pessimistic.
/// - A checked `div`/`rem` makes a function may-throw unless its divisor is a constant that makes every division safe
///   (non-zero, and not -1 when signed) or an unassigned variable that holds one.
/// - A function with a declaration (`AttrDeclared`: `NautilusFunction::declare<...>()`, 06 §3.3) keeps the declared
///   bits whatever its body does, and its callers see them; a wrong declaration is undefined (06 §7).
/// - Exported functions keep what the trace recorded: callers outside the module may rely on it.
InferenceStatistics inferAttributes(const nir::Module& preSSA, std::vector<nir::FunctionRecord>& functions,
                                    std::vector<nir::CalleeRecord>& callees);

} // namespace nautilus::conversion
