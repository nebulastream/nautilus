#pragma once

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/TracingDiagnostics.hpp"
#include "nautilus/tracing/TracingStatistics.hpp"
#include "nautilus/tracing/tag/Tag.hpp"
#include <list>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// What tracing a set of functions produced: a pre-SSA NIR module, and what the session counted.
struct NirTraceResult {
	::nautilus::nir::Module module;
	TracingStatistics statistics;
	/// The warnings of the session (NAUT-T002, NAUT-T003).
	std::vector<TracingDiagnostic> diagnostics;
	/// With `dump.copySites`: the call stack of every copy, innermost frame first (`formatCopySites`).
	std::vector<std::vector<TagAddress>> copySites;
	/// With `tracing.sourceLocations`: the call stacks that `module.debugInstLocations` refers to until
	/// `resolveSourceLocations` replaces them by lines, innermost frame first.
	std::vector<std::vector<TagAddress>> sourceStacks;
};

/**
 * @brief Traces functions into a pre-SSA NIR module (docs/plans/nautilus-0.4/01-tracing-frontend.md §6).
 *
 * Two tracers record them, which share the recording (`ScopeTracer`) and differ in how often they run a function. An
 * `ExplicitTracer` runs it once: that is enough if all its control flow is If, While and For of
 * `nautilus/control_flow.hpp`. An `ImplicitTracer` also has native branches, for which it runs the function once per
 * path; it takes every function that may have one.
 */
class NirTracer {
public:
	/// Traces all functions of the list, and the Nautilus functions they invoke, into one pre-SSA module: the first
	/// function is the exported entry, the others internal, in the order they were first seen. @p arena backs the
	/// tags and must outlive the call only.
	static NirTraceResult Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
	                            common::Arena& arena);
};

} // namespace nautilus::tracing::nirtrace
