// Registers the backend intrinsics of the std plugin when its library is loaded. CMakeLists.txt compiles the handlers
// of the backends that are enabled.

#include "nautilus/config.hpp"

#ifdef ENABLE_MLIR_BACKEND
#include "MLIRAtomicIntrinsics.hpp"
#include "MLIRBitIntrinsics.hpp"
#include "MLIRMathIntrinsics.hpp"
#endif

#ifdef ENABLE_ASMJIT_BACKEND
#include "AsmJitBitIntrinsics.hpp"
#endif

namespace {
struct StdIntrinsicRegistrar {
	StdIntrinsicRegistrar() {
#ifdef ENABLE_MLIR_BACKEND
		nautilus::compiler::mlir::RegisterMLIRMathIntrinsicPlugin();
		nautilus::compiler::mlir::RegisterMLIRBitIntrinsicPlugin();
		nautilus::compiler::mlir::RegisterMLIRAtomicIntrinsicPlugin();
#endif
#ifdef ENABLE_ASMJIT_BACKEND
		nautilus::compiler::asmjit::RegisterAsmJitBitIntrinsicPlugin();
#endif
	}
};
static StdIntrinsicRegistrar registrar_;
} // namespace
