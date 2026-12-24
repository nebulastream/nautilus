#include "backends/VectorLowerings.hpp"
#include "nautilus/config.hpp"
#include "nautilus/simd/plugin.hpp"
#include "vector/VectorOps.hpp"
#ifdef ENABLE_MLIR_BACKEND
#include "MLIRVectorIntrinsics.hpp"
#endif
#ifdef ENABLE_ASMJIT_BACKEND
#include "AsmJitVectorIntrinsics.hpp"
#endif

namespace nautilus::simd {

void registerPlugin() {
	static const bool once = [] {
		registerVectorExtensions();
#ifdef ENABLE_MLIR_BACKEND
		compiler::mlir::registerVectorLowerings();
		compiler::mlir::RegisterMLIRVectorIntrinsicPlugin();
#endif
#ifdef ENABLE_ASMJIT_BACKEND
		compiler::asmjit::registerVectorLowerings();
		compiler::asmjit::RegisterAsmJitVectorIntrinsicPlugin();
#endif
		return true;
	}();
	static_cast<void>(once);
}

} // namespace nautilus::simd
