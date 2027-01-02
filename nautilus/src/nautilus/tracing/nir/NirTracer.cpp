#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/tracing/nir/ScopeTracerParts.hpp"
#include <memory>
#include <utility>
#ifdef ENABLE_IMPLICIT_TRACING
#include "nautilus/tracing/nir/ImplicitTracer.hpp"
#endif

// Traces the functions of a session, each with the tracer that its control flow needs.

namespace nautilus::tracing::nirtrace {

namespace {

// Kept by the thread: their tables survive from one function to the next.
thread_local ExplicitTracer explicitTracer;
#ifdef ENABLE_IMPLICIT_TRACING
thread_local ImplicitTracer implicitTracer;
using Recording = ReplayTrace;
#else
using Recording = FlatTrace;
#endif

/// Runs @p body with the tracer that it needs, which records it into @p trace.
void recordFunction(TracingSession& session, Recording& trace, std::function<void()>& body) {
#ifdef ENABLE_IMPLICIT_TRACING
	if (session.options.requireExplicit) {
		explicitTracer.recordFunction(session, trace, body);
	} else {
		implicitTracer.recordFunction(session, trace, body);
	}
	if (session.options.checkPaths) {
		implicitTracer.checkFunction(session, trace, body);
	}
#else
	explicitTracer.recordFunction(session, trace, body);
#endif
}

/// Fails with NAUT-T011: the right operand of the `&&` or `||` with the marker @p marker makes a value that is used
/// behind the operator (`FlatTrace::operandThatIsUsedLater`).
[[noreturn]] void failUseAfterOperand(const TracingSession& session, uint32_t marker, const FlatTrace& trace) {
	const Snapshot key = trace.tags.keyOf(marker);
	session.fail("NAUT-T011", "value of a skipped operand",
	             "a value made in the right operand of a && or || is used after the operator, by the destructor of "
	             "a temporary object for example, but tracing.shortCircuit skips that operand where the left one "
	             "decides",
	             "make the object before the && or ||, or in an If on the left operand", nullptr, key.getTag());
}

/// Traces @p function into the module of the session, unless it was traced already.
void traceFunction(TracingSession& session, const compiler::CompilableFunction& function, bool exported) {
	const auto index = session.indexOf(function.getName());
	if (std::exchange(session.functionStates[index].traced, true)) {
		log::debug("Function '{}' already traced, skipping.", function.getName());
		return;
	}
	session.startFunction(function);

	// kept by the thread, as the tracers are
	static thread_local Recording trace(session.module);
	trace.reset(session.module);

	auto body = function.getFunction();
	recordFunction(session, trace, body);
	if (const auto marker = trace.operandThatIsUsedLater(); marker != 0) [[unlikely]] {
		failUseAfterOperand(session, marker, trace);
	}
	if (session.options.sourceLocations) {
		session.noteSourceStacks(trace);
	}
	trace.collapseRegionSeams();
	session.statistics.operations += trace.recs.size() - 1;
	session.emitFunction(index, function.getName(), trace, exported);
}

} // namespace

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
                                common::Arena& arena) {
	log::debug("Initialize NIR tracing");
	const auto owner = std::make_unique<TracingSession>(options, arena);
	auto& session = *owner;
	ActiveTracerGuard activeTracerGuard;
	// engine.checkDeclarations: declared callees are traced through the checking thunks of DeclarationChecks.hpp
	compiler::setDeclarationChecksActive(options.getOptionOrDefault("engine.checkDeclarations", false));
	const OnExit declarationChecksGuard([] { compiler::setDeclarationChecksActive(false); });
	setFoldStaticConstants(options.getOptionOrDefault("engine.foldStaticConstants", true));

	// The functions of the list have the first indices, the entry index 0; the others are numbered as they are met.
	for (const auto& function : functions) {
		session.indexOf(function.getName());
	}
	// Every function the caller registered is an export of the module (13 §4.5), not only the first: a saved image
	// keeps exactly its exports and what they reach. The functions traced on demand are internal.
	for (const auto& function : functions) {
		traceFunction(session, function, true);
	}
	while (!session.functionsToTrace.empty()) {
		// adds the functions it calls to the list
		traceFunction(session, session.functionsToTrace.front(), false);
		session.functionsToTrace.pop_front();
	}
	session.finish();

	NirTraceResult result {
	    std::move(session.module), session.statistics, session.warnings(), {}, std::move(session.sourceStacks)};
	for (const Tag* tag : session.copyTags) {
		result.copySites.push_back(addressesOf(tag));
	}
	for (const auto& warning : result.diagnostics) {
		reportDiagnostic(warning, session.options.diagnostics);
	}
	return result;
}

} // namespace nautilus::tracing::nirtrace
