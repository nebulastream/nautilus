#pragma once

#include <asmjit/core/builder.h>

namespace nautilus::compiler {
class CompilationStatistics;
} // namespace nautilus::compiler

namespace nautilus::compiler::asmjit {

/// Post-register-allocation legalization of `tbz` / `tbnz` for the AsmJit AArch64 backend.
///
/// A branch on a bit reaches 32 KB, where the other conditional branches reach 1 MB, and AsmJit fails to encode one
/// whose target is further away. How far that is, is known only when the registers are allocated and the calls and
/// spills are in place. This pass bounds the distance of each one from above and rewrites those that may not reach:
///
///     tbnz x0, #2, L    ->    tbz x0, #2, skip; b L; skip:
///
/// It must be the last pass of a compile that emitted such a branch, whatever the options: the others move code. The
/// number of rewritten branches, if any, is recorded in @ref CompilationStatistics (if non-null) under
/// `asmjit.legalizedBranches`.
class A64BranchRangeLegalizationPass : public ::asmjit::Pass {
public:
	A64BranchRangeLegalizationPass(::asmjit::BaseBuilder& builder, CompilationStatistics* statistics) noexcept
	    : ::asmjit::Pass(builder, "A64BranchRangeLegalizationPass"), statistics_(statistics) {
	}

	::asmjit::Error run(::asmjit::axl::Arena& arena, ::asmjit::Logger* logger) override;

private:
	CompilationStatistics* statistics_ = nullptr;
};

} // namespace nautilus::compiler::asmjit
