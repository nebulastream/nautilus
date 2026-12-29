// AsmJit overflow intrinsic plugin. The traced operation is the test alone, `(a, b) -> bool`; the wrapped result is a
// core instruction of its own (overflow.cpp). The test of a 64-bit product cannot be written in core operations, which
// have no 64 x 64 -> 128 multiplication: without a handler it is a call. Additions and subtractions have an expansion,
// but the flag of the CPU is shorter. A 32-bit product keeps its expansion, a comparison of the 64-bit product, which
// was faster than `imul` and `seto` where it was measured.

#include "AsmJitOverflowIntrinsics.hpp"
#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"
#include <nautilus/builtin/overflow/overflow.hpp>

namespace nautilus::compiler::asmjit {
namespace {

enum class Checked { Add, Sub, Mul };

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)

using namespace ::asmjit;
using namespace ::asmjit::x86;

Gp argGp(IntrinsicCallContext& ctx, size_t idx, unsigned bits) {
	const auto reg = std::get<Gp>(ctx.args[idx]);
	if (bits == 64) {
		return reg.r64();
	}
	return reg.r32();
}

template <Checked Op, unsigned Bits>
bool handleOverflows(IntrinsicCallContext& ctx) {
	auto& cc = ctx.cc;
	const Gp value = cc.newInt64(), flag = cc.newInt64();
	const Gp result = Bits == 64 ? Gp(value.r64()) : Gp(value.r32());
	const Gp b = argGp(ctx, 1, Bits);
	// `seto` writes the low byte only, and `xor` changes the flags: zero the register before the operation
	cc.xor_(flag.r32(), flag.r32());
	cc.mov(result, argGp(ctx, 0, Bits));
	if constexpr (Op == Checked::Add) {
		cc.add(result, b);
	} else if constexpr (Op == Checked::Sub) {
		cc.sub(result, b);
	} else {
		cc.imul(result, b);
	}
	cc.seto(flag.r8());
	ctx.result = AsmReg(flag);
	return true;
}

#else // AArch64

using namespace ::asmjit;
using namespace ::asmjit::a64;

Gp argGp(IntrinsicCallContext& ctx, size_t idx, unsigned bits) {
	const auto reg = std::get<Gp>(ctx.args[idx]);
	if (bits == 64) {
		return reg.x();
	}
	return reg.w();
}

template <Checked Op, unsigned Bits>
bool handleOverflows(IntrinsicCallContext& ctx) {
	auto& cc = ctx.cc;
	const Gp a = argGp(ctx, 0, Bits), b = argGp(ctx, 1, Bits);
	auto overflows = arm::CondCode::kVS;
	if constexpr (Op == Checked::Add) {
		cc.cmn(a, b);
	} else if constexpr (Op == Checked::Sub) {
		cc.cmp(a, b);
	} else {
		// a multiplication sets no flags: the product fits if its upper half is the sign of the lower one
		static_assert(Bits == 64);
		const Gp low = cc.newInt64(), high = cc.newInt64();
		cc.mul(low, a, b);
		cc.smulh(high, a, b);
		cc.cmp(high, low, arm::asr(63));
		overflows = arm::CondCode::kNE;
	}
	const Gp flag = cc.newInt64();
	cc.cset(flag.w(), Imm(static_cast<uint32_t>(overflows)));
	ctx.result = AsmReg(flag);
	return true;
}

#endif

class AsmJitOverflowIntrinsicPlugin final : public AsmJitIntrinsicPlugin {
public:
	void registerIntrinsics(AsmJitIntrinsicManager& manager) override {
		using namespace nautilus::builtin::detail;
		const auto add = [&](auto* function, AsmJitIntrinsicFunction handler) {
			manager.addIntrinsic(reinterpret_cast<void*>(function), std::move(handler));
		};
		add(&add_overflows_i32_impl, handleOverflows<Checked::Add, 32>);
		add(&sub_overflows_i32_impl, handleOverflows<Checked::Sub, 32>);
		add(&add_overflows_i64_impl, handleOverflows<Checked::Add, 64>);
		add(&sub_overflows_i64_impl, handleOverflows<Checked::Sub, 64>);
		add(&mul_overflows_i64_impl, handleOverflows<Checked::Mul, 64>);
	}
};

} // namespace

void RegisterAsmJitOverflowIntrinsicPlugin() {
	AsmJitIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<AsmJitOverflowIntrinsicPlugin>());
}

} // namespace nautilus::compiler::asmjit
