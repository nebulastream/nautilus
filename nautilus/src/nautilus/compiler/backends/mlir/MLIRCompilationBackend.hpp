#pragma once

#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirBackend.hpp"

namespace nautilus::compiler::mlir {

/**
 * @brief Compilation backend that uses MLIR.
 */
class MLIRCompilationBackend : public CompilationBackend {
public:
	std::unique_ptr<Executable> compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
	                                    const engine::Options& options, CompilationStatistics* statistics = nullptr,
	                                    const nirbackend::CancellationToken* cancellation = nullptr) const override;

	[[nodiscard]] ExceptionPropagationMode getExceptionPropagationMode() const override {
		return ExceptionPropagationMode::NativeUnwind;
	}

private:
	// a member, because its constructor registers LLVM's native target, which must not happen in concurrent compiles
	MLIRNirBackend backend_;
};

} // namespace nautilus::compiler::mlir
