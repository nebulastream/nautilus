#pragma once

// The vector types and operations of the plugin (vector/VectorOps.hpp) on AArch64: NEON, with every vector
// in a `q` register and masks as vectors whose lanes fill one. The counterpart of X64VectorLowering.hpp; what NEON has
// no instruction for (masked loads and stores, gathers) is expanded before it gets here (`VectorTarget::legal`).

#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "vector/VectorOps.hpp"
#include <asmjit/a64.h>
#include <optional>
#include <unordered_map>

namespace nautilus::compiler::asmjit {

class A64VectorLowering final : public ExtensionLowering {
public:
	A64VectorLowering(const nir::Module& module, ::asmjit::a64::Compiler& compiler, ExtensionOperands& operands)
	    : cc(compiler), m_(module), in_(operands) {
	}

	/// A register for a value of vector or mask type `t`.
	::asmjit::BaseReg newRegister(nir::TypeId t) override;
	/// Whether `r` is a `q` register, which `move` copies and nothing else does.
	[[nodiscard]] bool ownsRegister(const ::asmjit::BaseReg& r) const override {
		return r.isVec() && r.size() > 8;
	}
	::asmjit::BaseReg newRegisterLike(const ::asmjit::BaseReg& r) override;
	void move(const ::asmjit::BaseReg& dst, const ::asmjit::BaseReg& src) override;
	/// Makes the calls after `first` clobber all vector registers: a callee preserves only the lower halves of v8-v15.
	void clobberVectorsInCalls(::asmjit::BaseNode* first);

	[[nodiscard]] bool accessesMemoryAtFirstOperand(uint16_t opcode) const override;
	void beginFunction(::asmjit::FuncNode* function, std::span<const nir::Inst> insts) override;
	void endFunction(::asmjit::FuncNode* function) override;

	/// Emits the vector instruction; returns the register of its result, invalid if it has none.
	::asmjit::BaseReg lower(const nir::Inst& inst) override;

private:
	using Gp = ::asmjit::a64::Gp;
	using Vec = ::asmjit::a64::Vec;
	using Mem = ::asmjit::a64::Mem;
	using Shape = simd::Shape;
	using TypeId = nir::TypeId;
	using Ref = nir::Ref;

	::asmjit::a64::Compiler& cc;
	const nir::Module& m_;
	ExtensionOperands& in_;
	/// The calling conventions for `clobberVectorsInCalls`; the calls refer to them until the registers are allocated.
	std::unordered_map<const ::asmjit::FuncDetail*, ::asmjit::FuncDetail> clobberingDetails_;
	std::optional<Mem> sink_; ///< a slot of the frame that takes the lanes a packed store leaves out

	Vec vec(Ref r) {
		return in_.extensionOperand(r).as<Vec>();
	}
	[[nodiscard]] Shape shapeOf(Ref r) const {
		return *simd::shapeOf(in_.operandType(r));
	}
	/// The bytes of a mask lane.
	static uint32_t maskLane(uint32_t lanes) {
		return 16 / lanes;
	}

	void broadcastConstant(const Vec& dst, uint64_t bits, uint32_t elemBytes);
	void invert(const Vec& dst, const Vec& src);
	void extend(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, bool sign);
	void truncate(const Vec& dst, const Vec& src, uint32_t from, uint32_t to);

	::asmjit::BaseReg splat(const nir::Inst& inst, Shape s);
	::asmjit::BaseReg step(const nir::Inst& inst, Shape s);
	::asmjit::BaseReg arithmetic(simd::VOp op, const nir::Inst& inst, Shape s);
	::asmjit::BaseReg shuffle(const nir::Inst& inst, Shape s);
	/// Writes 16 bytes to a register.
	void constant(const Vec& dst, const void* data);
	::asmjit::BaseReg shift(bool left, const nir::Inst& inst, Shape s);
	::asmjit::BaseReg compare(const nir::Inst& inst);
	::asmjit::BaseReg select(const nir::Inst& inst, Shape s);
	::asmjit::BaseReg cast(const nir::Inst& inst, Shape to);
	void storePacked(const nir::Inst& inst);
	/// The sum of the lanes, of 4 or 8 bytes.
	Gp sum(const Vec& v, uint32_t elemBytes, uint32_t lanes);
	::asmjit::BaseReg extract(const nir::Inst& inst);
	::asmjit::BaseReg insert(const nir::Inst& inst, Shape s);
};

} // namespace nautilus::compiler::asmjit
