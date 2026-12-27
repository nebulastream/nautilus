#pragma once

// Tracing a function to NIR in a test, for tests that look at the module. A test of what a function computes, or of
// its whole trace, is a PROGRAM_TEST (ProgramTest.hpp).

#include "NirEval.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <functional>
#include <list>
#include <string>
#include <utility>

namespace nautilus::testing {

/// Traces the function that @p wrapper (engine::details::createFunctionWrapper) records, under the name "execute".
inline tracing::nirtrace::NirTraceResult traceFunction(std::function<void()> wrapper, common::Arena& arena,
                                                       const engine::Options& options = engine::Options()) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", std::move(wrapper));
	return tracing::nirtrace::NirTracer::Trace(functions, options, arena);
}

/// Its pre-SSA NIR.
inline nir::Module traceToNir(std::function<void()> wrapper, common::Arena& arena,
                              const engine::Options& options = engine::Options()) {
	return std::move(traceFunction(std::move(wrapper), arena, options).module);
}

/// Its SSA NIR.
inline nir::Module traceToSsa(std::function<void()> wrapper, const engine::Options& options = engine::Options()) {
	common::Arena arena;
	return conversion::convert(traceToNir(std::move(wrapper), arena, options));
}

/// What the verifier finds in @p module, followed by the module; "" for a valid one.
inline std::string nirProblems(const nir::Module& module) {
	std::string text;
	for (const auto& diagnostic : nir::verify(module)) {
		text += diagnostic.str() + "\n";
	}
	return text.empty() ? text : text + nir::print(module);
}

} // namespace nautilus::testing
