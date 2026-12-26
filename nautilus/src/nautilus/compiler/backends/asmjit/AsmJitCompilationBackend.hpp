
#pragma once

#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirLowering.hpp"

namespace nautilus::compiler::asmjit {

/**
 * @brief Compilation backend that JIT-compiles IR to native machine code using AsmJit
 */
class AsmJitCompilationBackend : public CompilationBackend {
public:
	std::unique_ptr<Executable> compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
	                                    const engine::Options& options, CompilationStatistics* statistics = nullptr,
	                                    const nirbackend::CancellationToken* cancellation = nullptr) const override;

	[[nodiscard]] ExceptionPropagationMode getExceptionPropagationMode() const override {
		return ExceptionPropagationMode::CapturedHostRethrow;
	}
};

} // namespace nautilus::compiler::asmjit
