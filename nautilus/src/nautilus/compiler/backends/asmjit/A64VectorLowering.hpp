#pragma once

// The vector types and operations of the core (nautilus/extensions/VectorOps.hpp) on AArch64: NEON, with every vector
// in a `q` register and masks as vectors whose lanes fill one. The counterpart of X64VectorLowering.hpp; what NEON has
// no instruction for (masked loads and stores, gathers) is expanded before it gets here (`VectorTarget::legal`).

#include "nautilus/extensions/VectorOps.hpp"
#include "nautilus/nir/Module.hpp"
#include <asmjit/a64.h>
#include <optional>

namespace nautilus::compiler::asmjit {

/// How the lowering reads the operands of an instruction, implemented by the function lowering. An integer of less
/// than 64 bits has garbage above its width.
class A64VectorOperands {
public:
	virtual ~A64VectorOperands() = default;
	virtual ::asmjit::a64::Gp gpOperand(nir::Ref r) = 0;
	virtual ::asmjit::a64::Vec floatOperand(nir::Ref r) = 0;
	virtual const ::asmjit::BaseReg& vectorOperand(nir::Ref r) = 0;
	[[nodiscard]] virtual std::optional<uint64_t> constantOperand(nir::Ref r) const = 0;
	[[nodiscard]] virtual nir::TypeId operandType(nir::Ref r) const = 0;
};

class A64VectorLowering {
public:
	A64VectorLowering(::asmjit::a64::Compiler& compiler, A64VectorOperands& operands) : cc(compiler), in_(operands) {
	}

	/// Forgets what belongs to the last function.
	void startFunction() {
		sink_.reset();
	}
	/// A register for a value of vector or mask type `t`.
	::asmjit::BaseReg newRegister(nir::TypeId t);
	/// Whether `r` is a `q` register, which `move` copies and nothing else does.
	static bool isWide(const ::asmjit::BaseReg& r) {
		return r.isVec() && r.size() > 8;
	}
	void move(const ::asmjit::BaseReg& dst, const ::asmjit::BaseReg& src);
	/// Makes the calls after `first` clobber all vector registers: a callee preserves only the lower halves of v8-v15.
	static void clobberVectorsInCalls(::asmjit::BaseNode* first);

	/// Emits the vector instruction; returns the register of its result, invalid if it has none.
	::asmjit::BaseReg lower(const nir::Inst& inst);

private:
	using Gp = ::asmjit::a64::Gp;
	using Vec = ::asmjit::a64::Vec;
	using Mem = ::asmjit::a64::Mem;
	using Shape = ext::vec::Shape;
	using TypeId = nir::TypeId;
	using Ref = nir::Ref;

	::asmjit::a64::Compiler& cc;
	A64VectorOperands& in_;
	std::optional<Mem> sink_; ///< a slot of the frame that takes the lanes a packed store leaves out

	Vec vec(Ref r) {
		return in_.vectorOperand(r).as<Vec>();
	}
	[[nodiscard]] Shape shapeOf(Ref r) const {
		return *ext::vec::shapeOf(in_.operandType(r));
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
	::asmjit::BaseReg arithmetic(ext::vec::VOp op, const nir::Inst& inst, Shape s);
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
