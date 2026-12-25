#include "backends/VectorLowerings.hpp"
#include "nautilus/config.hpp"
#include "nautilus/simd/plugin.hpp"
#ifdef ENABLE_TRACING
#include "NamedOperations.hpp"
#endif
#include "vector/VectorOps.hpp"

namespace nautilus::simd {

void registerPlugin() {
	static const bool once = [] {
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
