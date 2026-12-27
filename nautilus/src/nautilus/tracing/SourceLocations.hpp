#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/tracing/tag/Tag.hpp"
#include <vector>

namespace nautilus::tracing {

/// Turns the call stacks that the tracer recorded with `tracing.sourceLocations` into the locations of the
/// instructions: `debugInstLocations` of @p module holds an index in @p stacks when it comes from the tracer, and one
/// in `debugLocations`, or NONE, afterwards.
///
/// An instruction gets the innermost line outside nautilus and the system headers, the one a user wrote. That needs
/// line tables in the binaries and a build with ENABLE_STACKTRACE and one of the DWARF readers of backward-cpp; without
/// them no instruction has a location. It is a step of its own because reading the line tables takes far longer than
/// tracing, whose time the statistics report.
void resolveSourceLocations(nir::Module& module, const std::vector<std::vector<TagAddress>>& stacks);

} // namespace nautilus::tracing
