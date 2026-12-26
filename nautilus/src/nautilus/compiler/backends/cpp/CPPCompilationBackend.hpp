
#pragma once

#include "nautilus/compiler/backends/CompilationBackend.hpp"

namespace nautilus::compiler::cpp {

/**
 * @brief Compilation backend that generates cpp code and compiles it at runtime
 */
class CPPCompilationBackend : public CompilationBackend {
public:
	std::unique_ptr<Executable> compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
	                                    const engine::Options& options, CompilationStatistics* statistics = nullptr,
	                                    const nirbackend::CancellationToken* cancellation = nullptr) const override;

	[[nodiscard]] ExceptionPropagationMode getExceptionPropagationMode() const override {
		return ExceptionPropagationMode::CapturedHostRethrow;
	}
};

} // namespace nautilus::compiler::cpp
