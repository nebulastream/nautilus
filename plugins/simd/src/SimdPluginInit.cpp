#include "backends/VectorLowerings.hpp"
#include "nautilus/config.hpp"
#include "nautilus/simd/plugin.hpp"
#ifdef ENABLE_TRACING
#include "NamedOperations.hpp"
#endif
#include "vector/VectorOps.hpp"
#ifdef ENABLE_TBC_BACKEND
#include "nautilus/compiler/backends/tbc/TBCProgramSetup.hpp"
#include "vector/VectorTarget.hpp"
#endif

namespace nautilus::simd {

void registerPlugin() {
	static const bool once = [] {
#ifdef ENABLE_TBC_BACKEND
		tbcStitchesCode = &compiler::tbc::stitchesCode;
#endif
		registerVectorExtensions();
#ifdef ENABLE_TRACING
		registerNamedOperations();
#endif
#ifdef ENABLE_MLIR_BACKEND
		compiler::mlir::registerVectorLowerings();
#endif
#ifdef ENABLE_ASMJIT_BACKEND
		compiler::asmjit::registerVectorLowerings();
#endif
		return true;
	}();
	static_cast<void>(once);
}

} // namespace nautilus::simd
