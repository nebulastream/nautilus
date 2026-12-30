#pragma once

#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include <string>

namespace nautilus::compiler::mlir {

/// What the backend does with extensions, for their legalization (04 §3.3).
passes::ExtensionTarget mlirExtensionTarget();

/// The `mlir` backend on NIR (M4.5): lowers the SSA module to MLIR (`cf`, `arith`, `func`, `llvm`), runs the MLIR and
/// LLVM pipelines and links the result with ORC.
class MLIRNirBackend : public nirbackend::NirBackend {
public:
	MLIRNirBackend();

	std::unique_ptr<Executable> compile(std::shared_ptr<const nir::Module> module,
	                                    const nirbackend::CompileContext& context) const override;

	/// As `compile`, with the id of the compilation unit that names the code in profiles.
	std::unique_ptr<Executable> compileNamed(std::shared_ptr<const nir::Module> module,
	                                         const nirbackend::CompileContext& context, const std::string& unit) const;

	/// Native payloads (MLIRPayload.cpp): ELF x86-64 only.
	[[nodiscard]] nirbackend::PayloadResult compilePayload(const std::shared_ptr<const nir::Module>& module,
	                                                       const nirbackend::CompileContext& context) const override;
	/// Objects for a linker (MLIRLinkable.cpp), on the same platforms.
	[[nodiscard]] nirbackend::LinkableResult compileLinkable(const std::shared_ptr<const nir::Module>& module,
	                                                         const nirbackend::LinkableRequest& request,
	                                                         const nirbackend::CompileContext& context) const override;
	[[nodiscard]] std::string payloadTarget(const engine::Options& options) const override;
	[[nodiscard]] std::vector<std::string> payloadDependence(const std::vector<void*>& addresses,
	                                                         const engine::Options& options) const override;
	[[nodiscard]] nirbackend::LoadedPayload loadPayload(const std::shared_ptr<const nir::Module>& module,
	                                                    const nir::NativePayload& payload,
	                                                    const nirbackend::CompileContext& context) const override;
};

} // namespace nautilus::compiler::mlir
