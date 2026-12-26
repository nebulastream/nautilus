#pragma once

#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include "nautilus/compiler/backends/tbc/TBCVm.hpp"
#include <cstdint>
#include <memory>
#include <string>

// Copy-and-patch JIT execution mode for the tbc backend (tbc.mode=jit).
// Compiled only when ENABLE_TBC_JIT is on.

namespace nautilus::compiler::tbc::jit {

/// What a call of stitched code takes of the machine stack, and how much more of the VM stack it takes at least. The
/// code only checks the VM stack; `invokeJit` limits it so that the machine stack does not overflow first.
constexpr uint32_t kCallBytes = 16;
constexpr uint32_t kVmBytesPerMachineByte = 4;

/// True when this build can stitch AND execute copy-and-patch code:
/// a generated stencil table exists for the target, the host compiler can
/// call through a preserve_none function pointer (Clang 19+), and ASan is
/// off (same restriction as the interpreter's tail-call skin). False as well
/// when the system gives this process no executable memory.
bool jitRuntimeAvailable();

/// Whether the system gives this process executable memory: some never do (iOS, hardened sandboxes).
bool executableMemoryAvailable();

/// Stitch every function of `program` into one executable span. Returns
/// nullptr (and sets `whyNot`) when the program cannot be stitched — an
/// instruction has no stencil in a stale generated table, or there is no
/// executable memory (left); callers then leave the program to the interpreter. `program.functions`/`program.callsites`
/// must be final: their element addresses are patched into the code.
std::unique_ptr<TBCJitCode> stitchProgram(const TBCProgram& program, std::string* whyNot);

/// Execute `program.functions[functionIndex]` through its stitched entry.
/// Same contract as tbc::invoke (raw 64-bit argument/result slots); requires
/// `program.jit` to be set.
uint64_t invokeJit(const TBCProgram& program, uint32_t functionIndex, const uint64_t* args, size_t argCount);

} // namespace nautilus::compiler::tbc::jit

// Helpers of the stitched code with the C calling convention (TBCStencilHelpers.cpp). An exception cannot pass through
// stitched frames, so they record it in the context and the code leaves through the program's unwind stub.
extern "C" {
/// Initializes the constants and allocas of a frame.
void tbcJitInitFrame(uint64_t* fp, const nautilus::compiler::tbc::TBCFunction* fn) noexcept;
void tbcJitStackOverflow(nautilus::compiler::tbc::VMContext* ctx) noexcept;
/// Calls the target of a site, or `target`, through dyncall. Returns 0 if that failed.
uint64_t tbcJitExtCall(nautilus::compiler::tbc::VMContext* ctx, const nautilus::compiler::tbc::CallSite* site,
                       uint64_t* fp, uint64_t dstReg) noexcept;
uint64_t tbcJitIndCall(nautilus::compiler::tbc::VMContext* ctx, const nautilus::compiler::tbc::CallSite* site,
                       uint64_t* fp, uint64_t dstReg, void* target) noexcept;
}
