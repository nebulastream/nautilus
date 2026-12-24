#pragma once

// The vector types and operations of the plugin (vector/VectorOps.hpp) on x86-64: AVX-512 (F, BW, DQ, VL)
// with masks in `k` registers, or AVX2 with masks as vectors whose lanes fill a `ymm` register. The operations an
// instruction set lacks do not get here: vector/LegalizeVectors.cpp expands them (`VectorTarget::legal`).

#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "vector/VectorOps.hpp"
#include <asmjit/x86.h>
#include <optional>
#include <unordered_map>

namespace nautilus::compiler::asmjit {

class X64VectorLowering final : public ExtensionLowering {
public:
	X64VectorLowering(const nir::Module& module, ::asmjit::x86::Compiler& compiler, ExtensionOperands& operands,
	                  bool avx512)
	    : cc(compiler), m_(module), in_(operands), avx512_(avx512) {
	}

	void beginBlock() override {
		packs_.clear();
	}
	/// A register for a value of vector or mask type `t`.
	::asmjit::BaseReg newRegister(nir::TypeId t) override;
	static bool isMask(const ::asmjit::BaseReg& r) {
		return r.isGroup(::asmjit::RegGroup::kMask);
	}
	/// Whether `r` holds a mask or more than an `xmm` register, which `move` copies and nothing else does.
	[[nodiscard]] bool ownsRegister(const ::asmjit::BaseReg& r) const override {
		return isMask(r) || (r.isVec() && r.size() > 16);
	}
	::asmjit::BaseReg newRegisterLike(const ::asmjit::BaseReg& r) override;
	void move(const ::asmjit::BaseReg& dst, const ::asmjit::BaseReg& src) override;

	/// Gives the scalar float instructions after `first` their VEX form. In the legacy form each would keep, and wait
	/// for, the upper half that a vector instruction has written to its register, or switch the state of the unit.
	static void useVexForScalars(::asmjit::BaseNode* first);

	[[nodiscard]] bool lowersOperation(uint16_t opcode) const override {
		return simd::isVectorOp(opcode);
	}
	[[nodiscard]] bool lowersType(nir::TypeId type) const override {
		return simd::shapeOf(type).has_value();
	}
	[[nodiscard]] bool accessesMemoryAtFirstOperand(uint16_t opcode) const override;
	void beginFunction(::asmjit::FuncNode* function, std::span<const nir::Inst> insts) override;
	void endFunction(::asmjit::FuncNode* function) override;

	/// Emits the vector instruction; returns the register of its result, invalid if it has none.
	::asmjit::BaseReg lower(const nir::Inst& inst) override;

private:
	using Gp = ::asmjit::x86::Gp;
	using Vec = ::asmjit::x86::Vec;
	using KReg = ::asmjit::x86::KReg;
	using Mem = ::asmjit::x86::Mem;
	using Shape = simd::Shape;
	using TypeId = nir::TypeId;
	using Ref = nir::Ref;

	::asmjit::x86::Compiler& cc;
	const nir::Module& m_;
	ExtensionOperands& in_;
	bool avx512_;

	/// The number of lanes of a mask and the mask of so many first lanes, for the packed stores of a block.
	struct Pack {
		Gp count;
		std::optional<KReg> first {}; ///< AVX-512, once a store needs it
	};
	std::unordered_map<Ref, Pack> packs_;

	Vec newVec(uint32_t bytes);
	Vec vec(Ref r) {
		return in_.extensionOperand(r).as<Vec>();
	}
	KReg mask(Ref r) {
		return in_.extensionOperand(r).as<KReg>();
	}
	[[nodiscard]] Shape shapeOf(Ref r) const {
		return *simd::shapeOf(in_.operandType(r));
	}
	/// The bytes of a mask lane of AVX2, and of the mask: it fills a register of 32 bytes, or of 16 for 2 lanes.
	static uint32_t maskLane(uint32_t lanes) {
		return lanes == 2 ? 8 : 32 / lanes;
	}
	static uint32_t maskBytes(uint32_t lanes) {
		return lanes == 2 ? 16 : 32;
	}

	/// The mask of the first lanes.
	KReg firstLanes(uint32_t lanes);
	Mem constant(const void* data, uint32_t size);
	void broadcastConstant(const Vec& dst, uint64_t bits, uint32_t elemBytes);
	void zero(const Vec& dst);
	void ones(const Vec& dst);
	void bitXor(const Vec& dst, const Vec& a, const Vec& b);
	void loadPlain(const Vec& dst, const Mem& mem);
	void storePlain(const Mem& mem, const Vec& src);

	::asmjit::BaseReg splat(const nir::Inst& inst, Shape s);
	void broadcast(const Vec& dst, const Gp& scalar, uint32_t elemBytes);
	::asmjit::BaseReg step(const nir::Inst& inst, Shape s);
	::asmjit::BaseReg arithmetic(simd::VOp op, const nir::Inst& inst, Shape s);
	::asmjit::BaseReg fma(const nir::Inst& inst, Shape s);
	/// The smaller (reduction `SMin`, `UMin`) or larger lane of a and b, a if they are equal or not ordered.
	void extremum(uint8_t reduction, TypeId elem, const Vec& dst, const Vec& a, const Vec& b);
	::asmjit::BaseReg shuffle(const nir::Inst& inst, Shape s);
	void multiply64(const Vec& dst, const Vec& a, const Vec& b);
	::asmjit::BaseReg bitwise(simd::VOp op, const nir::Inst& inst, Shape s);
	::asmjit::BaseReg shift(bool left, const nir::Inst& inst, Shape s);
	::asmjit::BaseReg compare(const nir::Inst& inst);
	void compareIntegers(const Vec& dst, const Vec& a, const Vec& b, uint8_t flags, uint32_t elemBytes);
	::asmjit::BaseReg select(const nir::Inst& inst, Shape s);
	::asmjit::BaseReg cast(const nir::Inst& inst, Shape to);
	void extend(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, bool sign);
	void truncate(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, uint32_t lanes);
	::asmjit::BaseReg floatToInt(const Vec& src, Shape from, Shape to, bool isSigned);
	/// The mask in AVX2 form with lanes of `elemBytes`.
	Vec maskFor(Ref r, uint32_t elemBytes);

	::asmjit::BaseReg loadMasked(const nir::Inst& inst, Shape s);
	void storeMasked(const nir::Inst& inst);
	void maskedStore(const Mem& mem, const Vec& value, const ::asmjit::BaseReg& on, uint32_t elemBytes);
	Pack& packOf(Ref mask);
	void storePacked(const nir::Inst& inst);
	::asmjit::BaseReg gather(const nir::Inst& inst, Shape s);
	void scatter(const nir::Inst& inst);
	Gp maskBits(Ref r);
	::asmjit::BaseReg reduce(const nir::Inst& inst);
	void fold(uint8_t reduction, uint32_t elemBytes, const Vec& dst, const Vec& a, const Vec& b);
	::asmjit::BaseReg extract(const nir::Inst& inst);
	::asmjit::BaseReg insert(const nir::Inst& inst, Shape s);
};

} // namespace nautilus::compiler::asmjit
