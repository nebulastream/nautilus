#pragma once

#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include "nautilus/nir/Module.hpp"

namespace nautilus::compiler::tbc {

/// Lowers one function of an SSA-level NIR module to the TBC flat bytecode (docs/plans/nautilus-0.4/05-backends.md §3,
/// M4.1). Near 1:1: one instruction per operation, except for the optimizations that keep the dispatches of a loop few:
///   - a small constant operand of an i32/i64 `add`/`sub`/`mul` folds into the immediate form;
///   - `ptr + constant` folds into the offset of the loads and stores that use it, and the cast and the multiplication
///     of an index into one indexed address (`ADDR_*`);
///   - an i32/i64 comparison (signed or unsigned) whose only user is the conditional branch behind it becomes one
///     compare-and-branch;
///   - a value that is defined and used inside one block takes its register from a free list and gives it back after
///     its last use (values that cross blocks keep a register of their own, so loops need no liveness analysis);
///   - a value that is only passed on to a block parameter is computed right into the parameter's register if nothing
///     needs the old value any more, so a loop-carried value costs no move;
///   - blocks that only branch on are skipped, a jump to a block that only compares and branches (a loop header)
///   repeats
///     the comparison instead, and a fused comparison branches on the opposite condition where that saves a jump;
/// and except where the defined arithmetic of D10 and D11 needs more:
///   - a checked integer `div`/`rem` compares the divisor (and, signed, the dividend against the minimum) and branches
///     to a cold block that calls `nautilus_rt_throw_arith` through its capture thunk;
///   - a shift amount is masked to the bit width;
///   - `fptosi` and `fptoui` call a saturating helper.
/// `program` already holds every function's signature and native closure, so calls and `funcaddr` of internal
/// functions resolve to the function index and the closure.
class TBCNirLowering {
public:
	static void lower(const nir::Module& module, uint32_t function, TBCProgram& program, TBCFunction& out,
	                  const compiler::nirbackend::HostEnvironment& host);
};

/// The `tbc` type of a type word of a signature: narrow integers become the signedness of their extension kind.
Type tbcTypeOfWord(nir::TypeWord word);

} // namespace nautilus::compiler::tbc
