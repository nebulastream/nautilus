#include "backends/VectorLowerings.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "vector/VectorTarget.hpp"
#if defined(__x86_64__) || defined(_M_X64)
#include "backends/X64VectorLowering.hpp"
#else
#include "backends/A64VectorLowering.hpp"
#endif

namespace nautilus::compiler::asmjit {

void registerVectorLowerings() {
	ExtensionLowerings::instance().registerFactory({
	    .lowersOperation = &simd::isVectorOp,
	    .lowersType = [](nir::TypeId type) { return simd::shapeOf(type).has_value(); },
	    .create = [](const nir::Module& module, arch::Compiler& compiler, ExtensionOperands& operands,
	                 [[maybe_unused]] const engine::Options& options) -> std::unique_ptr<ExtensionLowering> {
#if defined(__x86_64__) || defined(_M_X64)
		    const bool avx512 = simd::vectorTargetOf("asmjit", options).isa == simd::VectorTarget::Isa::Avx512;
		    return std::make_unique<X64VectorLowering>(module, compiler, operands, avx512);
#else
		    return std::make_unique<A64VectorLowering>(module, compiler, operands);
#endif
	    },
	});
}

} // namespace nautilus::compiler::asmjit
