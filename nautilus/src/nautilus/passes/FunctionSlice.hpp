#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>
#include <span>

namespace nautilus::passes {

/// A parameter of the root of a slice that is bound to a constant: the integer `value`, truncated to the width of the
/// parameter's type.
struct BoundParameter {
	uint32_t parameter = 0;
	int64_t value = 0;
};

/// What `sliceFunction` made.
struct SliceReport {
	/// The index of the root in the result.
	uint32_t root = 0;
	/// What binding the parameters decided in the root (`foldConstants`).
	uint64_t foldedValues = 0;
	uint64_t foldedBranches = 0;
};

/// The part of the SSA-level module @p in that one function needs (20-function-tiering.md §4.2): a copy that has the
/// function @p root and every internal function it reaches, and nothing else that has a body. It is what the
/// promotion of a single function compiles.
///
///  - The root keeps its name, signature and visibility, so the code of the slice is found under the same name as that
///    of the module. The functions it reaches become `internal` if they are not already.
///  - Every use of a parameter in @p bound is replaced by the constant, in the root only, and what the constants
///    decide is folded (`foldConstants`). The parameter itself stays: the signature does not change, and a caller
///    passes the argument as before. Nothing is bound in a root whose entry block is the target of a branch, where a
///    parameter is not one value.
///  - The other tables are those of @p in. A module with debug sections keeps every function, as those sections
///    refer to functions by index; only the binding of the parameters happens then.
///
/// Throws `std::invalid_argument` if @p root is not a function of @p in, a bound parameter is not an integer or bool
/// parameter of it, or @p in is not SSA-level.
nir::Module sliceFunction(const nir::Module& in, uint32_t root, std::span<const BoundParameter> bound = {},
                          SliceReport* report = nullptr);

} // namespace nautilus::passes
