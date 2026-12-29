#include "backends/X64VectorLowering.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using nir::isFloat;
using nir::sizeOf;
using simd::Reduction;
using simd::VOp;

namespace {

/// The tables of the AVX2 forms of a packed store, which generated code reads by address.
struct PackTables {
	/// For each mask of 8 lanes the lanes that are set, first ones first, as bytes.
	alignas(64) std::array<std::array<uint8_t, 8>, 256> eight {};
	/// For each mask of 4 lanes the same as indices of 32-bit lanes, for lanes of 8 and of 4 bytes.
	alignas(64) std::array<std::array<uint32_t, 8>, 16> fourWide {};
	alignas(64) std::array<std::array<uint32_t, 4>, 16> four {};
	/// 8 set lanes and 8 clear ones: a window over it is a mask of the first n lanes.
	alignas(64) std::array<int32_t, 16> window {-1, -1, -1, -1, -1, -1, -1, -1};

	PackTables() {
		for (uint32_t m = 0; m < 256; ++m) {
			uint32_t n = 0;
			for (uint32_t k = 0; k < 8; ++k) {
				if ((m >> k & 1) != 0) {
					eight[m][n++] = static_cast<uint8_t>(k);
				}
			}
		}
		for (uint32_t m = 0; m < 16; ++m) {
			uint32_t n = 0;
			for (uint32_t k = 0; k < 4; ++k) {
				if ((m >> k & 1) != 0) {
					fourWide[m][2 * n] = 2 * k;
					fourWide[m][2 * n + 1] = 2 * k + 1;
					four[m][n++] = k;
				}
			}
		}
	}
};

const PackTables& packTables() {
	static const PackTables tables;
	return tables;
}

x86::Vec sized(const x86::Vec& r, uint32_t bytes) {
	if (bytes > 32) {
		return r.zmm();
	}
	if (bytes > 16) {
		return r.ymm();
	}
	return r.xmm();
}

} // namespace

// ---- registers
// -------------------------------------------------------------------------------------------------------

x86::Vec X64VectorLowering::newVec(uint32_t bytes) {
	if (bytes > 32) {
		return cc.newZmm();
	}
	if (bytes > 16) {
		return cc.newYmm();
	}
	return cc.newXmm();
}

BaseReg X64VectorLowering::newRegister(TypeId t) {
	const auto shape = simd::shapeOf(t);
	if (!shape) {
		throw NotImplementedException("asmjit: values of this extension type are not supported");
	}
	if (shape->isMask()) {
		return avx512_ ? BaseReg(cc.newKw()) : BaseReg(newVec(maskBytes(shape->lanes)));
	}
	return newVec(shape->bytes());
}

BaseReg X64VectorLowering::newRegisterLike(const BaseReg& r) {
	return isMask(r) ? BaseReg(cc.newKw()) : BaseReg(newVec(r.size()));
}

void X64VectorLowering::move(const BaseReg& dst, const BaseReg& src) {
	if (isMask(dst)) {
		cc.kmovw(dst.as<KReg>(), src.as<KReg>());
	} else {
		cc.vmovaps(dst.as<Vec>(), src.as<Vec>());
	}
}

bool X64VectorLowering::accessesMemoryAtFirstOperand(uint16_t opcode) const {
	const auto op = simd::vopOf(opcode);
	return op == VOp::Load || op == VOp::LoadMasked || op == VOp::Store || op == VOp::StoreMasked ||
	       op == VOp::StorePacked;
}

void X64VectorLowering::beginFunction(FuncNode* function, std::span<const nir::Inst> insts) {
	// register moves in VEX or EVEX form, and all 32 registers
	function->frame().setAvxEnabled();
	if (avx512_) {
		function->frame().setAvx512Enabled();
	}
	const bool ends =
	    std::any_of(insts.begin(), insts.end(), [](const auto& inst) { return inst.op == simd::opcodeOf(VOp::End); });
	if (!ends) {
		function->frame().setAvxCleanup(); // `vzeroupper` in the epilog
	}
}

void X64VectorLowering::endFunction(FuncNode* function) {
	useVexForScalars(function);
}

void X64VectorLowering::useVexForScalars(BaseNode* first) {
	namespace I = ::asmjit::x86::Inst;
	struct Form {
		InstId legacy, vex;
		bool threeOperands;
	};
	static constexpr Form FORMS[] = {
	    {I::kIdAddss, I::kIdVaddss, true},
	    {I::kIdAddsd, I::kIdVaddsd, true},
	    {I::kIdSubss, I::kIdVsubss, true},
	    {I::kIdSubsd, I::kIdVsubsd, true},
	    {I::kIdMulss, I::kIdVmulss, true},
	    {I::kIdMulsd, I::kIdVmulsd, true},
	    {I::kIdDivss, I::kIdVdivss, true},
	    {I::kIdDivsd, I::kIdVdivsd, true},
	    {I::kIdMinss, I::kIdVminss, true},
	    {I::kIdMinsd, I::kIdVminsd, true},
	    {I::kIdMaxss, I::kIdVmaxss, true},
	    {I::kIdMaxsd, I::kIdVmaxsd, true},
	    {I::kIdXorps, I::kIdVxorps, true},
	    {I::kIdXorpd, I::kIdVxorpd, true},
	    {I::kIdAndps, I::kIdVandps, true},
	    {I::kIdAndnps, I::kIdVandnps, true},
	    {I::kIdOrps, I::kIdVorps, true},
	    {I::kIdCvtss2sd, I::kIdVcvtss2sd, true},
	    {I::kIdCvtsd2ss, I::kIdVcvtsd2ss, true},
	    {I::kIdCvtsi2ss, I::kIdVcvtsi2ss, true},
	    {I::kIdCvtsi2sd, I::kIdVcvtsi2sd, true},
	    {I::kIdCvttss2si, I::kIdVcvttss2si, false},
	    {I::kIdCvttsd2si, I::kIdVcvttsd2si, false},
	    {I::kIdUcomiss, I::kIdVucomiss, false},
	    {I::kIdUcomisd, I::kIdVucomisd, false},
	    {I::kIdMovaps, I::kIdVmovaps, false},
	    {I::kIdMovss, I::kIdVmovss, false},
	    {I::kIdMovsd, I::kIdVmovsd, false},
	    {I::kIdMovd, I::kIdVmovd, false},
	    {I::kIdMovq, I::kIdVmovq, false},
	};
	for (BaseNode* node = first; node != nullptr; node = node->next()) {
		if (!node->isInst()) {
			continue;
		}
		auto* inst = node->as<InstNode>();
		if (inst->opCount() != 2) {
			continue;
		}
		for (const auto& form : FORMS) {
			if (form.legacy != inst->id()) {
				continue;
			}
			const bool registers = inst->op(0).isReg() && inst->op(1).isReg();
			if (registers && (form.legacy == I::kIdMovss || form.legacy == I::kIdMovsd)) {
				break; // merges two registers
			}
			inst->setId(form.vex);
			if (form.threeOperands) {
				const Operand source = inst->op(1);
				inst->setOpCount(3);
				inst->setOp(1, inst->op(0));
				inst->setOp(2, source);
			}
			break;
		}
	}
}

// ---- constants and moves
// ---------------------------------------------------------------------------------------------

x86::KReg X64VectorLowering::firstLanes(uint32_t lanes) {
	const KReg k = cc.newKw();
	const Gp bits = cc.newInt32();
	cc.mov(bits, Imm((1u << lanes) - 1));
	cc.kmovw(k, bits);
	return k;
}

x86::Mem X64VectorLowering::constant(const void* data, uint32_t size) {
	return cc.newConst(ConstPoolScope::kLocal, data, size);
}

void X64VectorLowering::broadcastConstant(const Vec& dst, uint64_t bits, uint32_t elemBytes) {
	if (bits == 0) {
		zero(dst);
		return;
	}
	const auto mem = constant(&bits, elemBytes);
	switch (elemBytes) {
	case 1:
		cc.vpbroadcastb(dst, mem);
		return;
	case 2:
		cc.vpbroadcastw(dst, mem);
		return;
	case 4:
		cc.vpbroadcastd(dst, mem);
		return;
	default:
		cc.vpbroadcastq(dst, mem);
		return;
	}
}

void X64VectorLowering::zero(const Vec& dst) {
	if (avx512_) {
		cc.vpxord(dst, dst, dst);
	} else {
		cc.vpxor(dst, dst, dst);
	}
}

void X64VectorLowering::ones(const Vec& dst) {
	if (avx512_) {
		cc.vpternlogd(dst, dst, dst, Imm(0xFF));
	} else {
		cc.vpcmpeqd(dst, dst, dst);
	}
}

void X64VectorLowering::bitXor(const Vec& dst, const Vec& a, const Vec& b) {
	if (avx512_) {
		cc.vpxord(dst, a, b);
	} else {
		cc.vpxor(dst, a, b);
	}
}

void X64VectorLowering::loadPlain(const Vec& dst, const Mem& mem) {
	if (mem.size() == 4) {
		cc.vmovd(dst.xmm(), mem);
	} else if (mem.size() == 8) {
		cc.vmovq(dst.xmm(), mem);
	} else {
		cc.vmovups(dst, mem);
	}
}

void X64VectorLowering::storePlain(const Mem& mem, const Vec& src) {
	if (mem.size() == 4) {
		cc.vmovd(mem, src.xmm());
	} else if (mem.size() == 8) {
		cc.vmovq(mem, src.xmm());
	} else {
		cc.vmovups(mem, src);
	}
}

// ---- operations
// ------------------------------------------------------------------------------------------------------

BaseReg X64VectorLowering::lower(const nir::Inst& inst) {
	const auto op = simd::vopOf(inst.op);
	const auto s = simd::shapeOf(static_cast<TypeId>(inst.type)).value_or(Shape {});
	switch (op) {
	case VOp::Splat:
		return splat(inst, s);
	case VOp::Step:
		return step(inst, s);
	case VOp::Add:
	case VOp::Sub:
	case VOp::Mul:
	case VOp::Div:
		return arithmetic(op, inst, s);
	case VOp::Fma:
		return fma(inst, s);
	case VOp::Min:
	case VOp::Max: {
		const auto how = op == VOp::Min ? (inst.flags != 0 ? Reduction::UMin : Reduction::SMin)
		                                : (inst.flags != 0 ? Reduction::UMax : Reduction::SMax);
		const Vec d = newVec(s.bytes());
		extremum(static_cast<uint8_t>(how), s.elem, d, vec(inst.a), vec(inst.b));
		return d;
	}
	case VOp::Shuffle:
		return shuffle(inst, s);
	case VOp::BAnd:
	case VOp::BOr:
	case VOp::BXor:
		return bitwise(op, inst, s);
	case VOp::Shl:
	case VOp::Shr:
		return shift(op == VOp::Shl, inst, s);
	case VOp::FNeg: {
		const Vec d = newVec(s.bytes()), sign = newVec(s.bytes());
		broadcastConstant(sign, uint64_t(1) << (sizeOf(s.elem) * 8 - 1), sizeOf(s.elem));
		bitXor(d, vec(inst.a), sign);
		return d;
	}
	case VOp::BNot: {
		if (s.isMask() && avx512_) {
			const KReg d = cc.newKw();
			if (s.lanes < 8) {
				cc.kxorw(d, mask(inst.a), firstLanes(s.lanes)); // (nothing may be set behind the lanes)
			} else {
				s.lanes == 8 ? cc.knotb(d, mask(inst.a)) : cc.knotw(d, mask(inst.a));
			}
			return d;
		}
		const uint32_t bytes = s.isMask() ? maskBytes(s.lanes) : s.bytes();
		const Vec d = newVec(bytes), all = newVec(bytes);
		ones(all);
		bitXor(d, vec(inst.a), all);
		return d;
	}
	case VOp::Cmp:
		return compare(inst);
	case VOp::Select:
		return select(inst, s);
	case VOp::Cast:
		return cast(inst, s);
	case VOp::Load: {
		const Vec d = newVec(s.bytes());
		loadPlain(d, in_.addressOperand(inst.a, s.bytes()));
		return d;
	}
	case VOp::LoadMasked:
		return loadMasked(inst, s);
	case VOp::Store:
		storePlain(in_.addressOperand(inst.a, shapeOf(inst.b).bytes()), vec(inst.b));
		return {};
	case VOp::StoreMasked:
		storeMasked(inst);
		return {};
	case VOp::StorePacked:
		storePacked(inst);
		return {};
	case VOp::Gather:
		return gather(inst, s);
	case VOp::Scatter:
		scatter(inst);
		return {};
	case VOp::Count: {
		const Gp d = cc.newInt64();
		cc.mov(d, packOf(inst.a).count);
		return d;
	}
	case VOp::Any: {
		const Gp d = cc.newInt64();
		cc.xor_(d.r32(), d.r32());
		if (avx512_) {
			cc.kortestw(mask(inst.a), mask(inst.a));
		} else {
			cc.vptest(vec(inst.a), vec(inst.a));
		}
		cc.setnz(d.r8());
		return d;
	}
	case VOp::Reduce:
		return reduce(inst);
	case VOp::Extract:
		return extract(inst);
	case VOp::Insert:
		return insert(inst, s);
	case VOp::End:
		// (no vector value lives here; scalar floats are in the low halves)
		cc.vzeroupper();
		return {};
	default:
		throw NotImplementedException("asmjit: an unknown vector operation");
	}
}

void X64VectorLowering::broadcast(const Vec& dst, const Gp& scalar, uint32_t elemBytes) {
	if (avx512_) {
		switch (elemBytes) {
		case 1:
			cc.vpbroadcastb(dst, scalar.r32());
			return;
		case 2:
			cc.vpbroadcastw(dst, scalar.r32());
			return;
		case 4:
			cc.vpbroadcastd(dst, scalar.r32());
			return;
		default:
			cc.vpbroadcastq(dst, scalar.r64());
			return;
		}
	}
	const auto x = cc.newXmm();
	if (elemBytes == 8) {
		cc.vmovq(x, scalar.r64());
		cc.vpbroadcastq(dst, x);
		return;
	}
	cc.vmovd(x, scalar.r32());
	switch (elemBytes) {
	case 1:
		cc.vpbroadcastb(dst, x);
		return;
	case 2:
		cc.vpbroadcastw(dst, x);
		return;
	default:
		cc.vpbroadcastd(dst, x);
		return;
	}
}

BaseReg X64VectorLowering::splat(const nir::Inst& inst, Shape s) {
	const auto bits = in_.constantOperand(inst.a);
	if (s.isMask()) {
		if (avx512_) {
			const KReg d = cc.newKw();
			const Gp all = cc.newInt32();
			if (bits) {
				cc.mov(all, Imm(*bits != 0 ? (1 << s.lanes) - 1 : 0));
			} else {
				cc.movzx(all, in_.gpOperand(inst.a).r8());
				cc.neg(all);
				if (s.lanes < 8) {
					cc.and_(all, Imm((1 << s.lanes) - 1));
				}
			}
			s.lanes == 16 ? cc.kmovw(d, all) : cc.kmovb(d, all);
			return d;
		}
		const Vec d = newVec(maskBytes(s.lanes));
		if (bits) {
			*bits != 0 ? ones(d) : zero(d);
		} else {
			const Gp all = cc.newInt32();
			cc.movzx(all, in_.gpOperand(inst.a).r8());
			cc.neg(all);
			broadcast(d, all, 4);
		}
		return d;
	}
	const Vec d = newVec(s.bytes());
	if (bits) {
		broadcastConstant(d, *bits, sizeOf(s.elem));
	} else if (s.elem == TypeId::F64) {
		const auto x = in_.floatOperand(inst.a).xmm();
		s.lanes == 2 ? cc.vmovddup(d, x) : cc.vbroadcastsd(d, x); // (which has no form for 16 bytes)
	} else if (s.elem == TypeId::F32) {
		cc.vbroadcastss(d, in_.floatOperand(inst.a).xmm());
	} else {
		broadcast(d, in_.gpOperand(inst.a), sizeOf(s.elem));
	}
	return d;
}

BaseReg X64VectorLowering::step(const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	std::array<uint8_t, 64> steps {};
	for (uint32_t k = 0; k < s.lanes; ++k) {
		const uint64_t v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(inst.b))) * k;
		std::memcpy(steps.data() + size_t(k) * size, &v, size);
	}
	const Vec d = newVec(s.bytes()), offsets = newVec(s.bytes());
	if (const auto first = in_.constantOperand(inst.a)) {
		broadcastConstant(d, *first, size);
	} else {
		broadcast(d, in_.gpOperand(inst.a), size);
	}
	loadPlain(offsets, constant(steps.data(), s.bytes()));
	fold(static_cast<uint8_t>(Reduction::Add), size, d, d, offsets);
	return d;
}

BaseReg X64VectorLowering::arithmetic(VOp op, const nir::Inst& inst, Shape s) {
	const Vec a = vec(inst.a), b = vec(inst.b), d = newVec(s.bytes());
	const uint32_t size = sizeOf(s.elem);
	if (isFloat(s.elem)) {
		const bool wide = s.elem == TypeId::F64;
		switch (op) {
		case VOp::Add:
			wide ? cc.vaddpd(d, a, b) : cc.vaddps(d, a, b);
			break;
		case VOp::Sub:
			wide ? cc.vsubpd(d, a, b) : cc.vsubps(d, a, b);
			break;
		case VOp::Mul:
			wide ? cc.vmulpd(d, a, b) : cc.vmulps(d, a, b);
			break;
		default:
			wide ? cc.vdivpd(d, a, b) : cc.vdivps(d, a, b);
			break;
		}
		return d;
	}
	if (op == VOp::Add) {
		fold(static_cast<uint8_t>(Reduction::Add), size, d, a, b);
		return d;
	}
	if (op == VOp::Sub) {
		switch (size) {
		case 1:
			cc.vpsubb(d, a, b);
			break;
		case 2:
			cc.vpsubw(d, a, b);
			break;
		case 4:
			cc.vpsubd(d, a, b);
			break;
		default:
			cc.vpsubq(d, a, b);
			break;
		}
		return d;
	}
	switch (size) {
	case 2:
		cc.vpmullw(d, a, b);
		break;
	case 4:
		cc.vpmulld(d, a, b);
		break;
	default:
		avx512_ ? static_cast<void>(cc.vpmullq(d, a, b)) : multiply64(d, a, b);
		break;
	}
	return d;
}

BaseReg X64VectorLowering::fma(const nir::Inst& inst, Shape s) {
	const Vec d = newVec(s.bytes());
	cc.vmovaps(d, vec(inst.a));
	s.elem == TypeId::F64 ? cc.vfmadd213pd(d, vec(inst.b), vec(inst.c)) : cc.vfmadd213ps(d, vec(inst.b), vec(inst.c));
	return d;
}

void X64VectorLowering::extremum(uint8_t reduction, TypeId elem, const Vec& dst, const Vec& a, const Vec& b) {
	if (!isFloat(elem)) {
		fold(reduction, sizeOf(elem), dst, a, b);
		return;
	}
	// (the instructions give the second operand if the first one is not smaller or larger)
	const bool wide = elem == TypeId::F64;
	if (static_cast<Reduction>(reduction) == Reduction::SMin) {
		wide ? cc.vminpd(dst, b, a) : cc.vminps(dst, b, a);
	} else {
		wide ? cc.vmaxpd(dst, b, a) : cc.vmaxps(dst, b, a);
	}
}

BaseReg X64VectorLowering::shuffle(const nir::Inst& inst, Shape s) {
	// in lanes of 32 bits for AVX2, which has no instruction for the wider ones
	const uint32_t size = avx512_ ? sizeOf(s.elem) : 4, parts = sizeOf(s.elem) / size;
	const uint32_t bytes = std::max(s.bytes(), 16u), lanes = s.bytes() / size;
	std::array<uint8_t, 64> which {};
	uint32_t fromB = 0;
	const uint32_t* list = m_.extra.data() + inst.c + 1;
	for (uint32_t k = 0; k < lanes; ++k) {
		uint64_t lane = uint64_t(list[k / parts]) * parts + k % parts;
		if (lane >= lanes) {
			fromB |= 1u << k;
			lane = lane - lanes + (avx512_ ? bytes / size : 0); // (b starts behind the whole register)
		}
		std::memcpy(which.data() + size_t(k) * size, &lane, size);
	}
	const Vec a = vec(inst.a), d = newVec(bytes);
	const Mem order = constant(which.data(), bytes);
	if (avx512_) {
		cc.vmovups(d, order);
		size == 8 ? cc.vpermi2q(d, a, vec(inst.b)) : cc.vpermi2d(d, a, vec(inst.b));
		return d;
	}
	const Vec index = newVec(bytes);
	const auto permute = [&](const Vec& to, const Vec& from) {
		bytes == 32 ? cc.vpermd(to, index, from) : cc.vpermilps(to, from, index);
	};
	cc.vmovups(index, order);
	permute(d, a);
	if (fromB != 0) {
		const Vec other = newVec(bytes);
		permute(other, vec(inst.b));
		cc.vpblendd(d, d, other, Imm(fromB));
	}
	return d;
}

/// The low 64 bits of the products, which AVX2 has no instruction for.
void X64VectorLowering::multiply64(const Vec& dst, const Vec& a, const Vec& b) {
	const Vec x = newVec(dst.size()), y = newVec(dst.size()), low = newVec(dst.size());
	cc.vpsrlq(x, a, Imm(32));
	cc.vpmuludq(x, x, b);
	cc.vpsrlq(y, b, Imm(32));
	cc.vpmuludq(y, y, a);
	cc.vpaddq(x, x, y);
	cc.vpsllq(x, x, Imm(32));
	cc.vpmuludq(low, a, b);
	cc.vpaddq(dst, low, x);
}

BaseReg X64VectorLowering::bitwise(VOp op, const nir::Inst& inst, Shape s) {
	if (s.isMask() && avx512_) {
		const KReg d = cc.newKw();
		if (op == VOp::BAnd) {
			cc.kandw(d, mask(inst.a), mask(inst.b));
		} else if (op == VOp::BOr) {
			cc.korw(d, mask(inst.a), mask(inst.b));
		} else {
			cc.kxorw(d, mask(inst.a), mask(inst.b));
		}
		return d;
	}
	const Vec a = vec(inst.a), b = vec(inst.b), d = newVec(s.isMask() ? maskBytes(s.lanes) : s.bytes());
	if (op == VOp::BXor) {
		bitXor(d, a, b);
	} else if (op == VOp::BAnd) {
		avx512_ ? cc.vpandd(d, a, b) : cc.vpand(d, a, b);
	} else {
		avx512_ ? cc.vpord(d, a, b) : cc.vpor(d, a, b);
	}
	return d;
}

BaseReg X64VectorLowering::shift(bool left, const nir::Inst& inst, Shape s) {
	// the amount is taken modulo the bit width (D10); the instructions do not
	const uint32_t size = sizeOf(s.elem);
	const bool wide = size == 8, isUnsigned = nir::hasUnsignedBit(inst.flags);
	const Vec a = vec(inst.a), d = newVec(s.bytes()), amount = newVec(s.bytes()), limit = newVec(s.bytes());
	broadcastConstant(limit, size * 8 - 1, size);
	avx512_ ? cc.vpandd(amount, vec(inst.b), limit) : cc.vpand(amount, vec(inst.b), limit);
	if (left) {
		wide ? cc.vpsllvq(d, a, amount) : cc.vpsllvd(d, a, amount);
	} else if (isUnsigned) {
		wide ? cc.vpsrlvq(d, a, amount) : cc.vpsrlvd(d, a, amount);
	} else {
		wide ? cc.vpsravq(d, a, amount) : cc.vpsravd(d, a, amount);
	}
	return d;
}

// ---- masks
// -----------------------------------------------------------------------------------------------------------

BaseReg X64VectorLowering::compare(const nir::Inst& inst) {
	const auto s = shapeOf(inst.a);
	const uint32_t size = sizeOf(s.elem);
	const unsigned predicate = nir::cmpPredicate(inst.flags);
	const Vec a = vec(inst.a), b = vec(inst.b);
	if (isFloat(s.elem)) {
		// ordered and quiet or signalling as in C++: false for NaN, except `!=`
		static constexpr std::array<uint8_t, 6> IMMEDIATE {0x00, 0x04, 0x11, 0x12, 0x1E, 0x1D};
		const Imm imm(IMMEDIATE[predicate]);
		const bool wide = s.elem == TypeId::F64;
		if (avx512_) {
			const KReg d = cc.newKw();
			wide ? cc.vcmppd(d, a, b, imm) : cc.vcmpps(d, a, b, imm);
			if (s.bytes() < 16) {
				cc.kandw(d, d, firstLanes(s.lanes));
			}
			return d;
		}
		const Vec d = newVec(s.bytes());
		wide ? cc.vcmppd(d, a, b, imm) : cc.vcmpps(d, a, b, imm);
		if (size == maskLane(s.lanes)) {
			return d;
		}
		const Vec full = newVec(maskBytes(s.lanes));
		extend(full, d, size, maskLane(s.lanes), true);
		return full;
	}
	if (avx512_) {
		static constexpr std::array<uint8_t, 6> IMMEDIATE {0, 4, 1, 2, 6, 5};
		const Imm imm(IMMEDIATE[predicate]);
		const bool isUnsigned = nir::cmpIsUnsigned(inst.flags);
		const KReg d = cc.newKw();
		switch (size) {
		case 1:
			isUnsigned ? cc.vpcmpub(d, a, b, imm) : cc.vpcmpb(d, a, b, imm);
			break;
		case 2:
			isUnsigned ? cc.vpcmpuw(d, a, b, imm) : cc.vpcmpw(d, a, b, imm);
			break;
		case 4:
			isUnsigned ? cc.vpcmpud(d, a, b, imm) : cc.vpcmpd(d, a, b, imm);
			break;
		default:
			isUnsigned ? cc.vpcmpuq(d, a, b, imm) : cc.vpcmpq(d, a, b, imm);
			break;
		}
		if (s.bytes() < 16) {
			// the compare also saw the unused part of the register
			s.lanes < 8 ? cc.kandw(d, d, firstLanes(s.lanes)) : cc.kmovb(d, d);
		}
		return d;
	}
	const Vec d = newVec(s.bytes());
	compareIntegers(d, a, b, inst.flags, size);
	if (size == maskLane(s.lanes)) {
		return d;
	}
	const Vec full = newVec(maskBytes(s.lanes));
	extend(full, d, size, maskLane(s.lanes), true);
	return full;
}

/// AVX2 has `==` and signed `>` only.
void X64VectorLowering::compareIntegers(const Vec& dst, const Vec& left, const Vec& right, uint8_t flags,
                                        uint32_t elemBytes) {
	const unsigned predicate = nir::cmpPredicate(flags);
	Vec a = left, b = right;
	if (predicate < nir::CMP_LT) {
		switch (elemBytes) {
		case 1:
			cc.vpcmpeqb(dst, a, b);
			break;
		case 2:
			cc.vpcmpeqw(dst, a, b);
			break;
		case 4:
			cc.vpcmpeqd(dst, a, b);
			break;
		default:
			cc.vpcmpeqq(dst, a, b);
			break;
		}
	} else {
		if (nir::cmpIsUnsigned(flags)) {
			const Vec sign = newVec(dst.size()), x = newVec(dst.size()), y = newVec(dst.size());
			broadcastConstant(sign, uint64_t(1) << (elemBytes * 8 - 1), elemBytes);
			cc.vpxor(x, a, sign);
			cc.vpxor(y, b, sign);
			a = x;
			b = y;
		}
		if (predicate == 2 || predicate == 5) { // a < b, a >= b
			std::swap(a, b);
		}
		switch (elemBytes) {
		case 1:
			cc.vpcmpgtb(dst, a, b);
			break;
		case 2:
			cc.vpcmpgtw(dst, a, b);
			break;
		case 4:
			cc.vpcmpgtd(dst, a, b);
			break;
		default:
			cc.vpcmpgtq(dst, a, b);
			break;
		}
	}
	if (predicate == 1 || predicate == 3 || predicate == 5) {
		const Vec all = newVec(dst.size());
		ones(all);
		cc.vpxor(dst, dst, all);
	}
}

x86::Vec X64VectorLowering::maskFor(Ref r, uint32_t elemBytes) {
	const uint32_t lanes = shapeOf(r).lanes;
	if (elemBytes == maskLane(lanes)) {
		return vec(r);
	}
	const Vec d = newVec(elemBytes * lanes);
	truncate(d, vec(r), maskLane(lanes), elemBytes, lanes);
	return d;
}

BaseReg X64VectorLowering::select(const nir::Inst& inst, Shape s) {
	const Vec yes = vec(inst.b), no = vec(inst.c), d = newVec(s.bytes());
	const uint32_t size = sizeOf(s.elem);
	if (!avx512_) {
		cc.vpblendvb(d, no, yes, maskFor(inst.a, size));
		return d;
	}
	const KReg on = mask(inst.a);
	switch (size) {
	case 1:
		cc.k(on).vpblendmb(d, no, yes);
		break;
	case 2:
		cc.k(on).vpblendmw(d, no, yes);
		break;
	case 4:
		cc.k(on).vpblendmd(d, no, yes);
		break;
	default:
		cc.k(on).vpblendmq(d, no, yes);
		break;
	}
	return d;
}

x86::Gp X64VectorLowering::maskBits(Ref r) {
	const Gp bits = cc.newInt32();
	if (avx512_) {
		cc.kmovw(bits, mask(r));
	} else if (shapeOf(r).lanes <= 4) {
		cc.vmovmskpd(bits, vec(r));
	} else {
		cc.vmovmskps(bits, vec(r));
	}
	return bits;
}

// ---- casts
// -----------------------------------------------------------------------------------------------------------

void X64VectorLowering::extend(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, bool sign) {
	const Vec narrow = sized(src, dst.size() / (to / from));
	if (from == 1) {
		if (to == 2) {
			sign ? cc.vpmovsxbw(dst, narrow) : cc.vpmovzxbw(dst, narrow);
		} else if (to == 4) {
			sign ? cc.vpmovsxbd(dst, narrow) : cc.vpmovzxbd(dst, narrow);
		} else {
			sign ? cc.vpmovsxbq(dst, narrow) : cc.vpmovzxbq(dst, narrow);
		}
	} else if (from == 2) {
		if (to == 4) {
			sign ? cc.vpmovsxwd(dst, narrow) : cc.vpmovzxwd(dst, narrow);
		} else {
			sign ? cc.vpmovsxwq(dst, narrow) : cc.vpmovzxwq(dst, narrow);
		}
	} else {
		sign ? cc.vpmovsxdq(dst, narrow) : cc.vpmovzxdq(dst, narrow);
	}
}

void X64VectorLowering::truncate(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, uint32_t lanes) {
	if (avx512_) {
		if (from == 8) {
			to == 4 ? cc.vpmovqd(dst, src) : to == 2 ? cc.vpmovqw(dst, src) : cc.vpmovqb(dst, src);
		} else if (from == 4) {
			to == 2 ? cc.vpmovdw(dst, src) : cc.vpmovdb(dst, src);
		} else {
			cc.vpmovwb(dst, src);
		}
		return;
	}
	const bool halves = from * lanes == 32;
	if (from == 8 && halves) {
		// the low words of both halves next to each other, then on from 32 bits
		const auto high = cc.newXmm();
		cc.vextracti128(high, src.ymm(), Imm(1));
		cc.vshufps(dst.xmm(), src.xmm(), high, Imm(0x88));
		if (to != 4) {
			truncate(dst, dst, 4, to, lanes);
		}
		return;
	}
	std::array<uint8_t, 32> pattern {};
	pattern.fill(0x80);
	for (uint32_t half = 0; half < 2; ++half) {
		for (uint32_t i = 0; i < 16 / from; ++i) {
			for (uint32_t k = 0; k < to; ++k) {
				pattern[half * 16 + i * to + k] = static_cast<uint8_t>(i * from + k);
			}
		}
	}
	if (!halves) {
		cc.vpshufb(dst.xmm(), src.xmm(), constant(pattern.data(), 16));
		return;
	}
	const Vec low = cc.newYmm();
	const auto high = cc.newXmm();
	cc.vpshufb(low, src.ymm(), constant(pattern.data(), 32));
	cc.vextracti128(high, low, Imm(1));
	if (16 / from * to == 8) {
		cc.vpunpcklqdq(dst.xmm(), low.xmm(), high);
	} else {
		cc.vpunpckldq(dst.xmm(), low.xmm(), high);
	}
}

BaseReg X64VectorLowering::cast(const nir::Inst& inst, Shape to) {
	const auto from = shapeOf(inst.a);
	if (from.isMask()) {
		const Vec d = newVec(to.bytes());
		const uint32_t size = sizeOf(to.elem);
		if (!avx512_) {
			cc.vmovaps(d, maskFor(inst.a, size));
			return d;
		}
		const KReg m = mask(inst.a);
		switch (size) {
		case 1:
			cc.vpmovm2b(d, m);
			break;
		case 2:
			cc.vpmovm2w(d, m);
			break;
		case 4:
			cc.vpmovm2d(d, m);
			break;
		default:
			cc.vpmovm2q(d, m);
			break;
		}
		return d;
	}
	const Vec src = vec(inst.a);
	const auto kind = nir::castKind(inst.flags);
	const uint32_t fromSize = sizeOf(from.elem), toSize = sizeOf(to.elem);
	if (kind == nir::CastKind::FpToSi || kind == nir::CastKind::FpToUi) {
		return floatToInt(src, from, to, kind == nir::CastKind::FpToSi);
	}
	const Vec d = newVec(to.bytes());
	switch (kind) {
	case nir::CastKind::Sext:
	case nir::CastKind::Zext:
		extend(d, src, fromSize, toSize, kind == nir::CastKind::Sext);
		break;
	case nir::CastKind::Trunc:
		truncate(d, src, fromSize, toSize, to.lanes);
		break;
	case nir::CastKind::SiToFp:
		if (fromSize == 4) {
			toSize == 4 ? cc.vcvtdq2ps(d, src) : cc.vcvtdq2pd(d, src);
		} else {
			toSize == 4 ? cc.vcvtqq2ps(d, src) : cc.vcvtqq2pd(d, src);
		}
		break;
	case nir::CastKind::UiToFp:
		if (fromSize == 4) {
			toSize == 4 ? cc.vcvtudq2ps(d, src) : cc.vcvtudq2pd(d, src);
		} else {
			toSize == 4 ? cc.vcvtuqq2ps(d, src) : cc.vcvtuqq2pd(d, src);
		}
		break;
	case nir::CastKind::FpExt:
		cc.vcvtps2pd(d, src);
		break;
	case nir::CastKind::FpTrunc:
		cc.vcvtpd2ps(d, src);
		break;
	default:
		cc.vmovaps(d, src);
		break;
	}
	return d;
}

/// AVX-512 only. Out of range the instructions give the smallest signed or the largest unsigned number, and so they do
/// for NaN; the conversion saturates and gives 0 for NaN (D11).
BaseReg X64VectorLowering::floatToInt(const Vec& src, Shape from, Shape to, bool isSigned) {
	const bool fromWide = from.elem == TypeId::F64, toWide = to.elem == TypeId::I64;
	const uint32_t fromSize = sizeOf(from.elem), toSize = sizeOf(to.elem);
	const auto bitsOf = [&](double v) {
		return fromWide ? std::bit_cast<uint64_t>(v) : std::bit_cast<uint32_t>(static_cast<float>(v));
	};
	const Vec d = newVec(to.bytes()), bound = newVec(from.bytes());
	const KReg valid = cc.newKw();
	const auto test = [&](const KReg& k, const Vec& with, uint8_t predicate) {
		fromWide ? cc.vcmppd(k, src, with, Imm(predicate)) : cc.vcmpps(k, src, with, Imm(predicate));
	};
	if (isSigned) {
		test(valid, src, 0x07); // ordered
		cc.k(valid).z();
		if (fromWide) {
			toWide ? cc.vcvttpd2qq(d, src) : cc.vcvttpd2dq(d, src);
		} else {
			toWide ? cc.vcvttps2qq(d, src) : cc.vcvttps2dq(d, src);
		}
		const KReg high = cc.newKw();
		const Vec largest = newVec(to.bytes());
		broadcastConstant(bound, bitsOf(toWide ? 0x1p63 : 0x1p31), fromSize);
		test(high, bound, 0x1D); // >=
		broadcastConstant(largest, toWide ? INT64_MAX : INT32_MAX, toSize);
		cc.k(high);
		toWide ? cc.vmovdqa64(d, largest) : cc.vmovdqa32(d, largest);
		return d;
	}
	// what is not above -1 is 0
	broadcastConstant(bound, bitsOf(-1.0), fromSize);
	test(valid, bound, 0x1E); // >
	cc.k(valid).z();
	if (fromWide) {
		toWide ? cc.vcvttpd2uqq(d, src) : cc.vcvttpd2udq(d, src);
	} else {
		toWide ? cc.vcvttps2uqq(d, src) : cc.vcvttps2udq(d, src);
	}
	return d;
}

// ---- memory
// ----------------------------------------------------------------------------------------------------------

BaseReg X64VectorLowering::loadMasked(const nir::Inst& inst, Shape s) {
	const Vec d = newVec(s.bytes());
	const uint32_t size = sizeOf(s.elem);
	const Mem mem = in_.addressOperand(inst.a, std::max(s.bytes(), 16u));
	if (!avx512_) {
		const Vec on = maskFor(inst.b, size);
		size == 4 ? cc.vpmaskmovd(d, on, mem) : cc.vpmaskmovq(d, on, mem);
		return d;
	}
	cc.k(mask(inst.b)).z();
	switch (size) {
	case 1:
		cc.vmovdqu8(d, mem);
		break;
	case 2:
		cc.vmovdqu16(d, mem);
		break;
	case 4:
		cc.vmovdqu32(d, mem);
		break;
	default:
		cc.vmovdqu64(d, mem);
		break;
	}
	return d;
}

void X64VectorLowering::maskedStore(const Mem& mem, const Vec& value, const BaseReg& on, uint32_t elemBytes) {
	if (!avx512_) {
		elemBytes == 4 ? cc.vpmaskmovd(mem, on.as<Vec>(), value) : cc.vpmaskmovq(mem, on.as<Vec>(), value);
		return;
	}
	cc.k(on.as<KReg>());
	switch (elemBytes) {
	case 1:
		cc.vmovdqu8(mem, value);
		break;
	case 2:
		cc.vmovdqu16(mem, value);
		break;
	case 4:
		cc.vmovdqu32(mem, value);
		break;
	default:
		cc.vmovdqu64(mem, value);
		break;
	}
}

void X64VectorLowering::storeMasked(const nir::Inst& inst) {
	const auto s = shapeOf(inst.b);
	const uint32_t size = sizeOf(s.elem);
	const BaseReg on = avx512_ ? BaseReg(mask(inst.c)) : BaseReg(maskFor(inst.c, size));
	maskedStore(in_.addressOperand(inst.a, std::max(s.bytes(), 16u)), vec(inst.b), on, size);
}

X64VectorLowering::Pack& X64VectorLowering::packOf(Ref r) {
	const auto [it, fresh] = packs_.try_emplace(r);
	auto& pack = it->second;
	if (fresh) {
		pack.count = cc.newInt64();
		cc.popcnt(pack.count.r32(), maskBits(r).r32());
	}
	return pack;
}

/// The lanes of the mask next to each other. They are packed in a register and stored under a mask: a compressing
/// store is microcoded on some CPUs. A padded one stores the whole register.
void X64VectorLowering::storePacked(const nir::Inst& inst) {
	const auto s = shapeOf(inst.b);
	const uint32_t size = sizeOf(s.elem);
	const bool padded = (inst.flags & 1) != 0;
	auto& pack = packOf(inst.c);
	const Vec value = vec(inst.b);
	const auto to = [&] {
		return in_.addressOperand(inst.a, padded ? s.bytes() : std::max(s.bytes(), 16u));
	};
	if (avx512_) {
		if (!pack.first && !padded) {
			const Gp bits = cc.newInt32();
			pack.first = cc.newKw();
			cc.mov(bits, Imm(-1));
			cc.bzhi(bits, bits, pack.count.r32());
			s.lanes == 8 ? cc.kmovb(*pack.first, bits) : cc.kmovw(*pack.first, bits);
		}
		if (size >= 4) {
			const Vec packed = newVec(s.bytes());
			cc.k(mask(inst.c)).z();
			size == 4 ? cc.vpcompressd(packed, value) : cc.vpcompressq(packed, value);
			padded ? storePlain(to(), packed) : maskedStore(to(), packed, *pack.first, size);
			return;
		}
		// 32-bit lanes for the way: packing narrow ones needs AVX-512 VBMI2
		const Vec wide = newVec(4 * s.lanes), narrow = newVec(s.bytes());
		extend(wide, value, size, 4, false);
		cc.k(mask(inst.c)).z().vpcompressd(wide, wide);
		truncate(narrow, wide, 4, size, s.lanes);
		padded ? storePlain(to(), narrow) : maskedStore(to(), narrow, *pack.first, size);
		return;
	}
	const auto& tables = packTables();
	const Gp bits = maskBits(inst.c).r64(), table = cc.newInt64();
	const Vec order = newVec(s.bytes()), packed = newVec(s.bytes()), first = newVec(s.bytes());
	if (s.lanes == 8) {
		cc.mov(table, Imm(reinterpret_cast<uintptr_t>(tables.eight.data())));
		cc.vpmovzxbd(order, x86::qword_ptr(table, bits, 3));
		cc.vpermd(packed, order, value);
	} else if (size == 8 && s.lanes == 2) {
		cc.mov(table, Imm(reinterpret_cast<uintptr_t>(tables.fourWide.data())));
		cc.shl(bits, Imm(5));
		cc.vpermilps(packed, value, x86::xmmword_ptr(table, bits));
	} else if (size == 8) {
		cc.mov(table, Imm(reinterpret_cast<uintptr_t>(tables.fourWide.data())));
		cc.shl(bits, Imm(5));
		cc.vmovdqu(order, x86::ymmword_ptr(table, bits));
		cc.vpermd(packed, order, value);
	} else {
		cc.mov(table, Imm(reinterpret_cast<uintptr_t>(tables.four.data())));
		cc.shl(bits, Imm(4));
		cc.vpermilps(packed, value, x86::xmmword_ptr(table, bits));
	}
	if (padded) {
		storePlain(to(), packed);
		return;
	}
	// the window starts so many lanes before the end of the set ones
	const Gp from = cc.newInt64();
	cc.mov(table, Imm(reinterpret_cast<uintptr_t>(tables.window.data() + 8)));
	cc.mov(from, pack.count);
	cc.neg(from);
	auto window = x86::ptr(table, from, size == 8 ? 3 : 2);
	window.setSize(std::max(s.bytes(), 16u));
	cc.vmovdqu(first, window);
	maskedStore(to(), packed, first, size);
}

BaseReg X64VectorLowering::gather(const nir::Inst& inst, Shape s) {
	const Vec d = newVec(s.bytes()), offsets = vec(inst.b);
	const uint32_t size = sizeOf(s.elem);
	// i64 offsets in bytes, or i32 numbers of elements
	const bool narrow = shapeOf(inst.b).elem == TypeId::I32;
	const auto mem = x86::ptr(in_.gpOperand(inst.a).r64(), offsets, narrow ? (size == 8 ? 3 : 2) : 0);
	const auto load = [&](const auto&... rest) {
		if (narrow) {
			size == 8 ? cc.vpgatherdq(d, mem, rest...) : cc.vpgatherdd(d, mem, rest...);
		} else {
			size == 8 ? cc.vpgatherqq(d, mem, rest...) : cc.vpgatherqd(d, mem, rest...);
		}
	};
	zero(d);
	// the instruction clears its mask
	if (avx512_) {
		const KReg on = cc.newKw();
		cc.kmovw(on, mask(inst.c));
		cc.k(on);
		load();
		return d;
	}
	const Vec on = newVec(s.bytes());
	cc.vmovaps(on, maskFor(inst.c, size));
	load(on);
	return d;
}

void X64VectorLowering::scatter(const nir::Inst& inst) {
	const uint32_t* list = m_.extra.data() + inst.c + 1;
	const Vec offsets = vec(list[1]), value = vec(list[2]);
	const bool narrow = shapeOf(list[1]).elem == TypeId::I32, wide = sizeOf(shapeOf(list[2]).elem) == 8;
	const auto mem = x86::ptr(in_.gpOperand(list[0]).r64(), offsets, narrow ? (wide ? 3 : 2) : 0);
	const KReg on = cc.newKw();
	cc.kmovw(on, mask(list[3]));
	cc.k(on);
	if (narrow) {
		wide ? cc.vpscatterdq(mem, value) : cc.vpscatterdd(mem, value);
	} else {
		wide ? cc.vpscatterqq(mem, value) : cc.vpscatterqd(mem, value);
	}
}

// ---- lanes
// -----------------------------------------------------------------------------------------------------------

void X64VectorLowering::fold(uint8_t reduction, uint32_t elemBytes, const Vec& dst, const Vec& a, const Vec& b) {
	const bool wide = elemBytes == 8;
	switch (static_cast<Reduction>(reduction)) {
	case Reduction::SMin:
		wide ? cc.vpminsq(dst, a, b) : cc.vpminsd(dst, a, b);
		return;
	case Reduction::SMax:
		wide ? cc.vpmaxsq(dst, a, b) : cc.vpmaxsd(dst, a, b);
		return;
	case Reduction::UMin:
		wide ? cc.vpminuq(dst, a, b) : cc.vpminud(dst, a, b);
		return;
	case Reduction::UMax:
		wide ? cc.vpmaxuq(dst, a, b) : cc.vpmaxud(dst, a, b);
		return;
	default:
		break;
	}
	switch (elemBytes) {
	case 1:
		cc.vpaddb(dst, a, b);
		return;
	case 2:
		cc.vpaddw(dst, a, b);
		return;
	case 4:
		cc.vpaddd(dst, a, b);
		return;
	default:
		cc.vpaddq(dst, a, b);
		return;
	}
}

BaseReg X64VectorLowering::reduce(const nir::Inst& inst) {
	const auto s = shapeOf(inst.a);
	const uint32_t size = sizeOf(s.elem);
	const uint8_t how = inst.flags;
	const bool floats = isFloat(s.elem), wide = size == 8;
	// joins the lower half of the lanes that are left, a, with the upper one
	const auto join = [&](const Vec& dst, const Vec& a, const Vec& b) {
		if (!floats) {
			fold(how, size, dst, a, b);
		} else if (static_cast<Reduction>(how) != Reduction::Add) {
			extremum(how, s.elem, dst, a, b);
		} else {
			wide ? cc.vaddpd(dst, a, b) : cc.vaddps(dst, a, b);
		}
	};
	Vec v = vec(inst.a);
	if (s.bytes() == 64) {
		const Vec high = cc.newYmm(), half = cc.newYmm();
		cc.vextracti64x4(high, v, Imm(1));
		join(half, v.ymm(), high);
		v = half;
	}
	if (s.bytes() >= 32) {
		const Vec high = cc.newXmm(), half = cc.newXmm();
		avx512_ ? cc.vextracti32x4(high, v, Imm(1)) : cc.vextracti128(high, v, Imm(1));
		join(half, v.xmm(), high);
		v = half;
	}
	const Vec x = cc.newXmm(), sum = floats ? Vec(wide ? cc.newXmmSd() : cc.newXmmSs()) : Vec(cc.newXmm());
	v = v.xmm();
	if (s.bytes() >= 16) {
		cc.vpshufd(x, v, Imm(0x4E));
		join(sum.xmm(), v, x);
		v = sum.xmm();
	}
	if (size == 4) {
		cc.vpshufd(x, v, Imm(0xB1));
		join(sum.xmm(), v, x);
	}
	if (floats) {
		return sum;
	}
	const Gp d = cc.newInt64();
	wide ? cc.vmovq(d, sum.xmm()) : cc.vmovd(d.r32(), sum.xmm());
	return d;
}

BaseReg X64VectorLowering::extract(const nir::Inst& inst) {
	const auto s = shapeOf(inst.a);
	if (s.isMask()) {
		const Gp bits = maskBits(inst.a).r64(), d = cc.newInt64();
		cc.mov(d, bits);
		if (inst.b != 0) {
			cc.shr(d.r32(), Imm(inst.b));
		}
		cc.and_(d.r32(), Imm(1));
		return d;
	}
	const uint32_t size = sizeOf(s.elem), part = inst.b * size / 16, lane = inst.b % (16 / size);
	x86::Xmm x = vec(inst.a).xmm();
	if (part != 0) {
		const auto high = cc.newXmm();
		avx512_ ? cc.vextracti32x4(high, vec(inst.a), Imm(part)) : cc.vextracti128(high, vec(inst.a), Imm(1));
		x = high;
	}
	if (isFloat(s.elem)) {
		const auto d = s.elem == TypeId::F64 ? cc.newXmmSd() : cc.newXmmSs();
		if (lane == 0) {
			cc.vmovaps(d.xmm(), x);
		} else if (size == 8) {
			cc.vpermilpd(d.xmm(), x, Imm(1));
		} else {
			cc.vpermilps(d.xmm(), x, Imm(lane));
		}
		return d;
	}
	const Gp d = cc.newInt64();
	switch (size) {
	case 1:
		cc.vpextrb(d.r32(), x, Imm(lane));
		break;
	case 2:
		cc.vpextrw(d.r32(), x, Imm(lane));
		break;
	case 4:
		lane == 0 ? cc.vmovd(d.r32(), x) : cc.vpextrd(d.r32(), x, Imm(lane));
		break;
	default:
		lane == 0 ? cc.vmovq(d, x) : cc.vpextrq(d, x, Imm(lane));
		break;
	}
	return d;
}

BaseReg X64VectorLowering::insert(const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	const Vec d = newVec(s.bytes());
	if (avx512_) {
		const KReg on = cc.newKw();
		const Gp bit = cc.newInt32();
		cc.mov(bit, Imm(1u << inst.c));
		cc.kmovw(on, bit);
		cc.vmovaps(d, vec(inst.a));
		if (isFloat(s.elem)) {
			const auto x = in_.floatOperand(inst.b).xmm();
			cc.k(on);
			size == 4 ? cc.vbroadcastss(d, x) : s.lanes == 2 ? cc.vmovddup(d, x) : cc.vbroadcastsd(d, x);
			return d;
		}
		const Gp x = in_.gpOperand(inst.b);
		cc.k(on);
		broadcast(d, x, size);
		return d;
	}
	const uint32_t part = inst.c * size / 16, lane = inst.c % (16 / size);
	const auto low = cc.newXmm();
	part == 0 ? cc.vmovaps(low, vec(inst.a).xmm()) : cc.vextracti128(low, vec(inst.a).ymm(), Imm(1));
	if (isFloat(s.elem)) {
		const auto x = in_.floatOperand(inst.b).xmm();
		if (size == 4) {
			cc.vinsertps(low, low, x, Imm(lane << 4));
		} else if (lane == 0) {
			cc.vmovsd(low, low, x);
		} else {
			cc.vunpcklpd(low, low, x);
		}
	} else {
		const Gp x = in_.gpOperand(inst.b);
		switch (size) {
		case 1:
			cc.vpinsrb(low, low, x.r32(), Imm(lane));
			break;
		case 2:
			cc.vpinsrw(low, low, x.r32(), Imm(lane));
			break;
		case 4:
			cc.vpinsrd(low, low, x.r32(), Imm(lane));
			break;
		default:
			cc.vpinsrq(low, low, x.r64(), Imm(lane));
			break;
		}
	}
	if (s.bytes() <= 16) {
		cc.vmovaps(d.xmm(), low);
	} else {
		cc.vinserti128(d, vec(inst.a).ymm(), low, Imm(part));
	}
	return d;
}

} // namespace nautilus::compiler::asmjit
