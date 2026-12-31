
#include "MLIRBitIntrinsics.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "rt/StdRuntime.hpp"
#include <bit>
#include <cstdint>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/Dialect/LLVMIR/LLVMTypes.h>

namespace nautilus::compiler::mlir {

// Compiler intrinsic for bit manipulation operations
class MLIRBitIntrinsicPlugin : public MLIRIntrinsicPlugin {
public:
	void registerIntrinsics(MLIRIntrinsicManager& manager) override;
	~MLIRBitIntrinsicPlugin() override = default;
};

// ============================================================================
// Helper Templates for Intrinsic Registration
// ============================================================================

/// Generic helper for unary bit operations
template <typename MLIROp>
bool replaceWithUnaryBitIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto inputArg = call.args[0];
	auto result = MLIROp::create(*builder, builder->getUnknownLoc(), inputArg.getType(), inputArg);
	call.result = result;
	return true;
}

/// Generic helper for binary bit operations
template <typename MLIROp>
bool replaceWithBinaryBitIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto arg1 = call.args[0];
	auto arg2 = call.args[1];
	auto result = MLIROp::create(*builder, builder->getUnknownLoc(), arg1.getType(), arg1, arg2);
	call.result = result;
	return true;
}

/// Helper for CTLZ intrinsic (count leading zeros)
/// LLVM CTLZ takes a second boolean argument indicating if zero is undefined
bool replaceWithCtlzIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto inputArg = call.args[0];
	// Second argument: is_zero_undef = false (zero is defined)
	auto isZeroUndefAttr = builder->getBoolAttr(false);
	auto result = ::mlir::LLVM::CountLeadingZerosOp::create(*builder, builder->getUnknownLoc(), inputArg.getType(),
	                                                        inputArg, isZeroUndefAttr);
	call.result = result;
	return true;
}

/// Helper for CTTZ intrinsic (count trailing zeros)
/// LLVM CTTZ takes a second boolean argument indicating if zero is undefined
bool replaceWithCttzIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto inputArg = call.args[0];
	// Second argument: is_zero_undef = false (zero is defined)
	auto isZeroUndefAttr = builder->getBoolAttr(false);
	auto result = ::mlir::LLVM::CountTrailingZerosOp::create(*builder, builder->getUnknownLoc(), inputArg.getType(),
	                                                         inputArg, isZeroUndefAttr);
	call.result = result;
	return true;
}

/// Helper for rotate left using funnel shift
/// rotl(x, s) = fshl(x, x, s)
bool replaceWithRotlIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto x = call.args[0];
	auto s = call.args[1];
	// fshl(x, x, s) performs a rotate left
	auto result = ::mlir::LLVM::FshlOp::create(*builder, builder->getUnknownLoc(), x.getType(), x, x, s);
	call.result = result;
	return true;
}

/// Helper for rotate right using funnel shift
/// rotr(x, s) = fshr(x, x, s)
bool replaceWithRotrIntrinsic(NirIntrinsicCall& call) {
	[[maybe_unused]] auto& builder = call.builder;
	auto x = call.args[0];
	auto s = call.args[1];
	// fshr(x, x, s) performs a rotate right
	auto result = ::mlir::LLVM::FshrOp::create(*builder, builder->getUnknownLoc(), x.getType(), x, x, s);
	call.result = result;
	return true;
}

// ============================================================================
// Intrinsic Registration
// ============================================================================

void MLIRBitIntrinsicPlugin::registerIntrinsics(MLIRIntrinsicManager& manager) {
	// ========================================================================
	// Count leading zeros (ctlz)
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countl_zero_u8), replaceWithCtlzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countl_zero_u16), replaceWithCtlzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countl_zero_u32), replaceWithCtlzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countl_zero_u64), replaceWithCtlzIntrinsic);

	// ========================================================================
	// Count trailing zeros (cttz)
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countr_zero_u8), replaceWithCttzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countr_zero_u16), replaceWithCttzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countr_zero_u32), replaceWithCttzIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_countr_zero_u64), replaceWithCttzIntrinsic);

	// ========================================================================
	// Population count (ctpop)
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_popcount_u8),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::CtPopOp>);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_popcount_u16),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::CtPopOp>);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_popcount_u32),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::CtPopOp>);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_popcount_u64),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::CtPopOp>);

	// ========================================================================
	// Rotate left (rotl) - using funnel shift left
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotl_u8), replaceWithRotlIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotl_u16), replaceWithRotlIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotl_u32), replaceWithRotlIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotl_u64), replaceWithRotlIntrinsic);

	// ========================================================================
	// Rotate right (rotr) - using funnel shift right
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotr_u8), replaceWithRotrIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotr_u16), replaceWithRotrIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotr_u32), replaceWithRotrIntrinsic);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_rotr_u64), replaceWithRotrIntrinsic);

	// ========================================================================
	// Byte swap (bswap)
	// ========================================================================
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_byteswap_u16),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::ByteSwapOp>);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_byteswap_u32),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::ByteSwapOp>);
	manager.addIntrinsic(reinterpret_cast<void*>(nautilus_std_rt_byteswap_u64),
	                     replaceWithUnaryBitIntrinsic<::mlir::LLVM::ByteSwapOp>);

	// Note: The following bit operations don't have direct LLVM intrinsics:
	// - countl_one, countr_one: Can be implemented as countl_zero(~x), countr_zero(~x)
	// - has_single_bit: Can be implemented as popcount(x) == 1
	// - bit_width: Can be implemented as bitwidth - countl_zero(x)
	// - bit_ceil, bit_floor: Complex operations without direct intrinsics
	// These will use the runtime library functions instead
}

void RegisterMLIRBitIntrinsicPlugin() {
	MLIRIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<MLIRBitIntrinsicPlugin>());
}

} // namespace nautilus::compiler::mlir
