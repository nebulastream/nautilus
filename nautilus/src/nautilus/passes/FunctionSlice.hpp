#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/passes/ConstantFold.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <cstdint>
#include <span>

namespace nautilus::passes {

/// What the code of a slice may rely on for a parameter of its root: the argument, as a signed integer of the
/// parameter's type, lies in [`low`, `high`]. With `low == high` the parameter is bound to that constant.
struct ParameterConstraint {
	uint32_t parameter = 0;
	int64_t low = 0;
	int64_t high = 0;

	[[nodiscard]] bool isConstant() const {
		return low == high;
	}
};

/// Folds what the ranges of some parameters decide in a function: @p ranges name parameters of @p root, whose entry
/// block declares them, and none of them is a constant. The core folds constants only (`foldConstants`); the assumption
/// pass of the specialization plugin, which knows ranges, registers itself here when the plugin is linked. Without one
/// a range constraint changes nothing.
using RangeFolder = FoldReport (*)(MutableFunction& root, nir::Module& out,
                                   std::span<const ParameterConstraint> ranges);
void setRangeFolder(RangeFolder folder) noexcept;
[[nodiscard]] RangeFolder rangeFolder() noexcept;

/// What `sliceFunction` made.
struct SliceReport {
	/// The index of the root in the result.
	uint32_t root = 0;
	/// What the constraints decided in the root.
	FoldReport folded;
};

/// The part of the SSA-level module @p in that one function needs (20-function-tiering.md §4.2): a copy that has the
/// function @p root and every internal function it reaches, and nothing else that has a body. It is what the
/// promotion of a single function compiles.
///
///  - The root keeps its name, signature and visibility, so the code of the slice is found under the same name as that
///    of the module. The functions it reaches become `internal` if they are not already.
///  - @p constraints specialize the root (20 §5.3): every use of a parameter that is bound to a constant is replaced
///    by the constant and what the constants decide is folded (`foldConstants`); the ranges of the other constraints
///    are folded by the `RangeFolder`, if there is one. The parameters themselves stay: the signature does not change,
///    and a caller passes the arguments as before, after it has checked them. Nothing is specialized in a root whose
///    entry block is the target of a branch, where a parameter is not one value, or that calls itself, directly or
///    through the functions it reaches (also by its address): those calls would enter the specialized code
///    unchecked.
///  - The other tables are those of @p in. A module with debug sections keeps every function, as those sections
///    refer to functions by index; only the specialization happens then.
///
/// Throws `std::invalid_argument` if @p root is not a function of @p in, a constraint does not name an integer or
/// bool parameter of it, or @p in is not SSA-level.
nir::Module sliceFunction(const nir::Module& in, uint32_t root, std::span<const ParameterConstraint> constraints = {},
                          SliceReport* report = nullptr);

/// Which of @p constraints steer @p root (20 §5.2): bit i is set if the folds decide less without constraint i than
/// with all of them (`FoldReport::decisions`). A parameter that had one value while it was profiled but is only data
/// (it is added, stored, passed on) decides nothing, and a variant that required its value would accept fewer calls
/// for no gain. Up to 32 constraints; one fold of the root per constraint and one more. Throws as `sliceFunction`.
uint32_t decisiveConstraints(const nir::Module& in, uint32_t root, std::span<const ParameterConstraint> constraints);

} // namespace nautilus::passes
