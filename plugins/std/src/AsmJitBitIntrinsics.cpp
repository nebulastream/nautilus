// AsmJit bit intrinsic plugin: the bit operations of nautilus/std/bit.h as instructions. Without it each is a call,
// which costs a hash function in a loop the call and every caller-saved register that is live across it.
//
// The arguments and results of narrow operations are zero-extended (bit.cpp). Rotations of 8 and 16 bits have no
// instruction on AArch64 and stay calls on both architectures.

#include "AsmJitBitIntrinsics.hpp"
#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"
#include <cstdint>

// Defined in bit.cpp
extern "C" {
uint8_t countl_zero_u8_impl(uint8_t) noexcept;
uint16_t countl_zero_u16_impl(uint16_t) noexcept;
uint32_t countl_zero_u32_impl(uint32_t) noexcept;
uint64_t countl_zero_u64_impl(uint64_t) noexcept;

uint8_t countr_zero_u8_impl(uint8_t) noexcept;
uint16_t countr_zero_u16_impl(uint16_t) noexcept;
uint32_t countr_zero_u32_impl(uint32_t) noexcept;
uint64_t countr_zero_u64_impl(uint64_t) noexcept;

uint8_t popcount_u8_impl(uint8_t) noexcept;
uint16_t popcount_u16_impl(uint16_t) noexcept;
uint32_t popcount_u32_impl(uint32_t) noexcept;
uint64_t popcount_u64_impl(uint64_t) noexcept;

uint32_t rotl_u32_impl(uint32_t, uint32_t) noexcept;
uint64_t rotl_u64_impl(uint64_t, uint64_t) noexcept;
uint32_t rotr_u32_impl(uint32_t, uint32_t) noexcept;
uint64_t rotr_u64_impl(uint64_t, uint64_t) noexcept;

uint16_t byteswap_u16_impl(uint16_t) noexcept;
uint32_t byteswap_u32_impl(uint32_t) noexcept;
uint64_t byteswap_u64_impl(uint64_t) noexcept;
}

namespace nautilus::compiler::asmjit {
namespace {

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)

using namespace ::asmjit;
using namespace ::asmjit::x86;

template <unsigned Bits>
Gp sized(const Gp& reg) {
	if constexpr (Bits == 64) {
		return reg.r64();
	} else {
		return reg.r32();
	}
}
template <unsigned Bits>
Gp argument(IntrinsicCallContext& ctx, size_t index) {
	return sized<Bits>(std::get<Gp>(ctx.args[index]));
}
/// A result register for `lzcnt`, `tzcnt` and `popcnt`, which wait for the old value of their destination on many
/// cores.
Gp zeroed(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	ctx.cc.xor_(result.r32(), result.r32());
	return result;
}

// Older cores decode `lzcnt` as `bsr` and `tzcnt` as `bsf`, and `popcnt` is not in the baseline either: a host without
// the instruction gets the call.
const CpuFeatures::X86& features() {
	return CpuInfo::host().features().x86();
}

template <unsigned Bits>
bool handleCountLeadingZeros(IntrinsicCallContext& ctx) {
	if (!features().hasLZCNT()) {
		return false;
	}
	const Gp result = zeroed(ctx);
	ctx.cc.lzcnt(sized<Bits>(result), argument<Bits>(ctx, 0));
	if constexpr (Bits < 32) {
		ctx.cc.sub(result.r32(), 32 - Bits);
	}
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handleCountTrailingZeros(IntrinsicCallContext& ctx) {
	if (!features().hasBMI()) {
		return false;
	}
	Gp source = argument<Bits>(ctx, 0);
	if constexpr (Bits < 32) {
		// a zero has as many trailing zeros as the type has bits
		const Gp guarded = ctx.cc.newInt64();
		ctx.cc.mov(guarded.r32(), source);
		ctx.cc.or_(guarded.r32(), 1 << Bits);
		source = guarded.r32();
	}
	const Gp result = zeroed(ctx);
	ctx.cc.tzcnt(sized<Bits>(result), source);
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handlePopcount(IntrinsicCallContext& ctx) {
	if (!features().hasPOPCNT()) {
		return false;
	}
	const Gp result = zeroed(ctx);
	ctx.cc.popcnt(sized<Bits>(result), argument<Bits>(ctx, 0));
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits, bool Left>
bool handleRotate(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	ctx.cc.mov(sized<Bits>(result), argument<Bits>(ctx, 0));
	const auto rotate = [&](const auto& amount) {
		if constexpr (Left) {
			ctx.cc.rol(sized<Bits>(result), amount);
		} else {
			ctx.cc.ror(sized<Bits>(result), amount);
		}
	};
	if (const auto amount = ctx.immediate(1)) {
		if (const auto bits = *amount & (Bits - 1)) {
			rotate(Imm(bits));
		}
	} else {
		rotate(std::get<Gp>(ctx.args[1]).r8());
	}
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handleByteswap(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	ctx.cc.mov(sized<Bits>(result), argument<Bits>(ctx, 0));
	ctx.cc.bswap(sized<Bits>(result));
	if constexpr (Bits == 16) {
		ctx.cc.shr(result.r32(), 16);
	}
	ctx.result = AsmReg(result);
	return true;
}

#else // AArch64

using namespace ::asmjit;
using namespace ::asmjit::a64;

template <unsigned Bits>
Gp sized(const Gp& reg) {
	if constexpr (Bits == 64) {
		return reg.x();
	} else {
		return reg.w();
	}
}
template <unsigned Bits>
Gp argument(IntrinsicCallContext& ctx, size_t index) {
	return sized<Bits>(std::get<Gp>(ctx.args[index]));
}

template <unsigned Bits>
bool handleCountLeadingZeros(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	ctx.cc.clz(sized<Bits>(result), argument<Bits>(ctx, 0));
	if constexpr (Bits < 32) {
		ctx.cc.sub(result.w(), result.w(), 32 - Bits);
	}
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handleCountTrailingZeros(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	if constexpr (Bits < 32) {
		// a zero has as many trailing zeros as the type has bits
		ctx.cc.orr(result.w(), argument<Bits>(ctx, 0), 1 << Bits);
		ctx.cc.rbit(result.w(), result.w());
	} else {
		ctx.cc.rbit(sized<Bits>(result), argument<Bits>(ctx, 0));
	}
	ctx.cc.clz(sized<Bits>(result), sized<Bits>(result));
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handlePopcount(IntrinsicCallContext& ctx) {
	// only vector registers count bits: per byte, then the sum of the eight
	const Vec bytes = ctx.cc.newVecD();
	if constexpr (Bits == 64) {
		ctx.cc.fmov(bytes.d(), argument<Bits>(ctx, 0));
	} else {
		ctx.cc.fmov(bytes.s(), argument<Bits>(ctx, 0));
	}
	ctx.cc.cnt(bytes.b8(), bytes.b8());
	ctx.cc.addv(bytes.b(), bytes.b8());
	const Gp result = ctx.cc.newInt64();
	ctx.cc.fmov(result.w(), bytes.s());
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits, bool Left>
bool handleRotate(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	const Gp source = argument<Bits>(ctx, 0);
	if (const auto amount = ctx.immediate(1)) {
		// there is only a rotation to the right
		const auto right = (Left ? 0 - *amount : *amount) & (Bits - 1);
		if (right == 0) {
			ctx.cc.mov(sized<Bits>(result), source);
		} else {
			ctx.cc.ror(sized<Bits>(result), source, Imm(right));
		}
	} else if constexpr (Left) {
		ctx.cc.neg(result.w(), argument<32>(ctx, 1));
		ctx.cc.ror(sized<Bits>(result), source, sized<Bits>(result));
	} else {
		ctx.cc.ror(sized<Bits>(result), source, argument<Bits>(ctx, 1));
	}
	ctx.result = AsmReg(result);
	return true;
}

template <unsigned Bits>
bool handleByteswap(IntrinsicCallContext& ctx) {
	const Gp result = ctx.cc.newInt64();
	if constexpr (Bits == 16) {
		ctx.cc.rev16(result.w(), argument<Bits>(ctx, 0));
	} else {
		ctx.cc.rev(sized<Bits>(result), argument<Bits>(ctx, 0));
	}
	ctx.result = AsmReg(result);
	return true;
}

#endif

class AsmJitBitIntrinsicPlugin final : public AsmJitIntrinsicPlugin {
public:
	void registerIntrinsics(AsmJitIntrinsicManager& manager) override {
		const auto add = [&](auto* function, AsmJitIntrinsicFunction handler, uint32_t immediateOperands = 0) {
			manager.addIntrinsic(reinterpret_cast<void*>(function), std::move(handler), immediateOperands);
		};
		add(&countl_zero_u8_impl, handleCountLeadingZeros<8>);
		add(&countl_zero_u16_impl, handleCountLeadingZeros<16>);
		add(&countl_zero_u32_impl, handleCountLeadingZeros<32>);
		add(&countl_zero_u64_impl, handleCountLeadingZeros<64>);

		add(&countr_zero_u8_impl, handleCountTrailingZeros<8>);
		add(&countr_zero_u16_impl, handleCountTrailingZeros<16>);
		add(&countr_zero_u32_impl, handleCountTrailingZeros<32>);
		add(&countr_zero_u64_impl, handleCountTrailingZeros<64>);

		add(&popcount_u8_impl, handlePopcount<8>);
		add(&popcount_u16_impl, handlePopcount<16>);
		add(&popcount_u32_impl, handlePopcount<32>);
		add(&popcount_u64_impl, handlePopcount<64>);

		constexpr uint32_t amount = 1u << 1;
		add(&rotl_u32_impl, handleRotate<32, true>, amount);
		add(&rotl_u64_impl, handleRotate<64, true>, amount);
		add(&rotr_u32_impl, handleRotate<32, false>, amount);
		add(&rotr_u64_impl, handleRotate<64, false>, amount);

		add(&byteswap_u16_impl, handleByteswap<16>);
		add(&byteswap_u32_impl, handleByteswap<32>);
		add(&byteswap_u64_impl, handleByteswap<64>);
	}
};

} // namespace

void RegisterAsmJitBitIntrinsicPlugin() {
	AsmJitIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<AsmJitBitIntrinsicPlugin>());
}

} // namespace nautilus::compiler::asmjit
