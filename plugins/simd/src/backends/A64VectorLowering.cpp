#include "backends/A64VectorLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitRegister.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include <array>
#include <cstring>

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using nir::isFloat;
using nir::sizeOf;
using simd::VOp;
using CC = arm::CondCode;

namespace {

/// The whole register as lanes of `size` bytes.
a64::Vec full(const a64::Vec& r, uint32_t size) {
	switch (size) {
	case 1:
		return r.b16();
	case 2:
		return r.h8();
	case 4:
		return r.s4();
	default:
		return r.d2();
	}
}

/// The lower half of the register as lanes of `size` bytes.
a64::Vec half(const a64::Vec& r, uint32_t size) {
	switch (size) {
	case 1:
		return r.b8();
	case 2:
		return r.h4();
	default:
		return r.s2();
	}
}

/// One lane of `size` bytes.
a64::Vec lane(const a64::Vec& r, uint32_t size, uint32_t k) {
	switch (size) {
	case 1:
		return r.b(k);
	case 2:
		return r.h(k);
	case 4:
		return r.s(k);
	default:
		return r.d(k);
	}
}

/// An integer register for a value of `size` bytes.
a64::Gp view(const a64::Gp& r, uint32_t size) {
	if (size == 8) {
		return r.x();
	}
	return r.w();
}

/// The register as it is loaded and stored.
a64::Vec sized(const a64::Vec& r, uint32_t bytes) {
	switch (bytes) {
	case 2:
		return r.h();
	case 4:
		return r.s();
	case 8:
		return r.d();
	default:
		return r.q();
	}
}

} // namespace

// ---- registers and constants ----

Reg A64VectorLowering::newRegister(TypeId t) {
	if (!simd::shapeOf(t)) {
		throw NotImplementedException("asmjit: values of this extension type are not supported");
	}
	return cc.new_vec_q();
}

void A64VectorLowering::move(const Reg& dst, const Reg& src) {
	cc.mov(dst.as<Vec>().b16(), src.as<Vec>().b16());
}

Reg A64VectorLowering::newRegisterLike(const Reg& /*r*/) {
	return cc.new_vec_q();
}

bool A64VectorLowering::accessesMemoryAtFirstOperand(uint16_t /*opcode*/) const {
	return false; // (none of these instructions adds an index)
}

void A64VectorLowering::beginFunction(FuncNode* /*function*/, std::span<const nir::Inst> /*insts*/) {
	sink_.reset(); // the slot belongs to the last function
}

void A64VectorLowering::endFunction(FuncNode* function) {
	clobberVectorsInCalls(function);
}

void A64VectorLowering::clobberVectorsInCalls(BaseNode* first) {
	for (BaseNode* node = first; node != nullptr; node = node->next()) {
		if (node->is_invoke()) {
			// (AsmJit shares the detail between the calls of a signature, of which the scalar functions need no other)
			auto* call = node->as<InvokeNode>();
			auto [detail, isNew] = clobberingDetails_.try_emplace(call->_func_detail, call->detail());
			if (isNew) {
				detail->second._call_conv.set_preserved_regs(RegGroup::kVec, 0);
			}
			call->_func_detail = &detail->second;
		}
	}
}

void A64VectorLowering::broadcastConstant(const Vec& dst, uint64_t bits, uint32_t elemBytes) {
	if (bits == 0) {
		cc.movi(dst.d2(), Imm(0));
		return;
	}
	const Gp g = newInt64(cc);
	cc.mov(g, Imm(bits));
	cc.dup(full(dst, elemBytes), view(g, elemBytes));
}

void A64VectorLowering::invert(const Vec& dst, const Vec& src) {
	cc.not_(dst.b16(), src.b16());
}

void A64VectorLowering::extend(const Vec& dst, const Vec& src, uint32_t from, uint32_t to, bool sign) {
	Vec v = src;
	for (uint32_t size = from; size < to; size *= 2) {
		sign ? cc.sxtl(full(dst, size * 2), half(v, size)) : cc.uxtl(full(dst, size * 2), half(v, size));
		v = dst;
	}
}

void A64VectorLowering::truncate(const Vec& dst, const Vec& src, uint32_t from, uint32_t to) {
	Vec v = src;
	for (uint32_t size = from; size > to; size /= 2) {
		cc.xtn(half(dst, size / 2), full(v, size));
		v = dst;
	}
}

// ---- operations ----

Reg A64VectorLowering::lower(const nir::Inst& inst) {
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
	case VOp::Fma: {
		const Vec d = cc.new_vec_q();
		const uint32_t size = sizeOf(s.elem);
		move(d, vec(inst.c));
		cc.fmla(full(d, size), full(vec(inst.a), size), full(vec(inst.b), size));
		return d;
	}
	case VOp::Shuffle:
		return shuffle(inst, s);
	case VOp::BAnd:
	case VOp::BOr:
	case VOp::BXor: {
		const Vec d = cc.new_vec_q(), a = vec(inst.a).b16(), b = vec(inst.b).b16();
		op == VOp::BAnd ? cc.and_(d.b16(), a, b) : op == VOp::BOr ? cc.orr(d.b16(), a, b) : cc.eor(d.b16(), a, b);
		return d;
	}
	case VOp::BNot: {
		const Vec d = cc.new_vec_q();
		invert(d, vec(inst.a));
		return d;
	}
	case VOp::FNeg: {
		const Vec d = cc.new_vec_q();
		cc.fneg(full(d, sizeOf(s.elem)), full(vec(inst.a), sizeOf(s.elem)));
		return d;
	}
	case VOp::Shl:
	case VOp::Shr:
		return shift(op == VOp::Shl, inst, s);
	case VOp::Cmp:
		return compare(inst);
	case VOp::Select:
		return select(inst, s);
	case VOp::Cast:
		return cast(inst, s);
	case VOp::Load: {
		const Vec d = cc.new_vec_q();
		cc.ldr(sized(d, s.bytes()), a64::ptr(in_.gpOperand(inst.a).x()));
		return d;
	}
	case VOp::Store:
		cc.str(sized(vec(inst.b), shapeOf(inst.b).bytes()), a64::ptr(in_.gpOperand(inst.a).x()));
		return {};
	case VOp::StorePacked:
		storePacked(inst);
		return {};
	case VOp::Count:
	case VOp::Any: {
		// a lane that is on is -1
		const uint32_t lanes = shapeOf(inst.a).lanes;
		const Gp d = sum(vec(inst.a), maskLane(lanes), lanes);
		if (op == VOp::Count) {
			cc.neg(d.x(), d.x());
		} else {
			cc.cmp(d.x(), Imm(0));
			cc.cset(d.x(), Imm(static_cast<uint32_t>(CC::kNE)));
		}
		return d;
	}
	case VOp::Reduce:
		return sum(vec(inst.a), sizeOf(shapeOf(inst.a).elem), shapeOf(inst.a).lanes);
	case VOp::Extract:
		return extract(inst);
	case VOp::Insert:
		return insert(inst, s);
	case VOp::End:
		return {};
	default:
		throw NotImplementedException("asmjit: a vector operation that NEON does not have");
	}
}

Reg A64VectorLowering::splat(const nir::Inst& inst, Shape s) {
	const Vec d = cc.new_vec_q();
	const auto bits = in_.constantOperand(inst.a);
	if (s.isMask()) {
		if (bits) {
			broadcastConstant(d, *bits != 0 ? ~uint64_t {0} : 0, 8);
		} else {
			const Gp all = newInt64(cc);
			cc.uxtb(all.w(), in_.gpOperand(inst.a).w());
			cc.neg(all.x(), all.x());
			cc.dup(d.d2(), all.x());
		}
		return d;
	}
	const uint32_t size = sizeOf(s.elem);
	if (bits) {
		broadcastConstant(d, *bits, size);
	} else if (isFloat(s.elem)) {
		cc.dup(full(d, size), lane(in_.floatOperand(inst.a), size, 0));
	} else {
		const Gp g = in_.gpOperand(inst.a);
		cc.dup(full(d, size), view(g, size));
	}
	return d;
}

Reg A64VectorLowering::step(const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	std::array<uint64_t, 2> steps {};
	for (uint32_t k = 0; k < s.lanes; ++k) {
		const uint64_t v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(inst.b))) * k;
		std::memcpy(reinterpret_cast<uint8_t*>(steps.data()) + size_t(k) * size, &v, size);
	}
	const Vec d = cc.new_vec_q(), offsets = cc.new_vec_q();
	const Gp first = in_.gpOperand(inst.a);
	cc.dup(full(d, size), view(first, size));
	constant(offsets, steps.data());
	cc.add(full(d, size), full(d, size), full(offsets, size));
	return d;
}

void A64VectorLowering::constant(const Vec& dst, const void* data) {
	std::array<uint64_t, 2> words {};
	std::memcpy(words.data(), data, 16);
	const Gp g = newInt64(cc);
	for (uint32_t k = 0; k < 2; ++k) {
		cc.mov(g, Imm(words[k]));
		cc.ins(dst.d(k), g.x());
	}
}

Reg A64VectorLowering::shuffle(const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	const uint32_t* list = m_.extra.data() + inst.c + 1;
	// the bytes of a and those of b; a byte that is not in a table gives 0
	std::array<uint8_t, 16> fromA {}, fromB {};
	fromA.fill(0xFF);
	fromB.fill(0xFF);
	bool usesB = false;
	for (uint32_t k = 0; k < s.lanes; ++k) {
		const bool second = list[k] >= s.lanes;
		usesB |= second;
		for (uint32_t i = 0; i < size; ++i) {
			(second ? fromB : fromA)[k * size + i] = static_cast<uint8_t>(list[k] % s.lanes * size + i);
		}
	}
	const Vec d = cc.new_vec_q(), order = cc.new_vec_q();
	constant(order, fromA.data());
	cc.tbl(d.b16(), vec(inst.a).b16(), order.b16());
	if (usesB) {
		const Vec orderB = cc.new_vec_q(), other = cc.new_vec_q();
		constant(orderB, fromB.data());
		cc.tbl(other.b16(), vec(inst.b).b16(), orderB.b16());
		cc.orr(d.b16(), d.b16(), other.b16());
	}
	return d;
}

Reg A64VectorLowering::arithmetic(VOp op, const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	const Vec result = cc.new_vec_q(), d = full(result, size), a = full(vec(inst.a), size), b = full(vec(inst.b), size);
	if (isFloat(s.elem)) {
		switch (op) {
		case VOp::Add:
			cc.fadd(d, a, b);
			break;
		case VOp::Sub:
			cc.fsub(d, a, b);
			break;
		case VOp::Mul:
			cc.fmul(d, a, b);
			break;
		default:
			cc.fdiv(d, a, b);
			break;
		}
	} else {
		op == VOp::Add ? cc.add(d, a, b) : op == VOp::Sub ? cc.sub(d, a, b) : cc.mul(d, a, b);
	}
	return result;
}

Reg A64VectorLowering::shift(bool left, const nir::Inst& inst, Shape s) {
	// the amount is taken modulo the bit width (D10); a negative one shifts to the right
	const uint32_t size = sizeOf(s.elem);
	const Vec result = cc.new_vec_q(), amount = cc.new_vec_q();
	broadcastConstant(amount, size * 8 - 1, size);
	cc.and_(amount.b16(), amount.b16(), vec(inst.b).b16());
	if (!left) {
		cc.neg(full(amount, size), full(amount, size));
	}
	const Vec d = full(result, size), a = full(vec(inst.a), size), by = full(amount, size);
	left || nir::hasUnsignedBit(inst.flags) ? cc.ushl(d, a, by) : cc.sshl(d, a, by);
	return result;
}

Reg A64VectorLowering::compare(const nir::Inst& inst) {
	const auto s = shapeOf(inst.a);
	const uint32_t size = sizeOf(s.elem);
	const unsigned predicate = nir::cmpPredicate(inst.flags);
	const Vec result = cc.new_vec_q(), d = full(result, size);
	Vec a = full(vec(inst.a), size), b = full(vec(inst.b), size);
	if (predicate == nir::CMP_LT || predicate == nir::CMP_LE) { // a < b, a <= b
		std::swap(a, b);
	}
	const bool isUnsigned = nir::cmpIsUnsigned(inst.flags),
	           orEqual = predicate == nir::CMP_LE || predicate == nir::CMP_GE;
	if (isFloat(s.elem)) {
		// false for NaN, except `!=`
		predicate < nir::CMP_LT ? cc.fcmeq(d, a, b) : orEqual ? cc.fcmge(d, a, b) : cc.fcmgt(d, a, b);
	} else if (predicate < nir::CMP_LT) {
		cc.cmeq(d, a, b);
	} else if (orEqual) {
		isUnsigned ? cc.cmhs(d, a, b) : cc.cmge(d, a, b);
	} else {
		isUnsigned ? cc.cmhi(d, a, b) : cc.cmgt(d, a, b);
	}
	if (predicate == nir::CMP_NE) {
		invert(result, result);
	}
	extend(result, result, size, maskLane(s.lanes), true);
	return result;
}

Reg A64VectorLowering::select(const nir::Inst& inst, Shape s) {
	const Vec d = cc.new_vec_q();
	const uint32_t size = sizeOf(s.elem), from = maskLane(s.lanes);
	if (size == from) {
		move(d, vec(inst.a));
	} else {
		truncate(d, vec(inst.a), from, size);
	}
	cc.bsl(d.b16(), vec(inst.b).b16(), vec(inst.c).b16());
	return d;
}

Reg A64VectorLowering::cast(const nir::Inst& inst, Shape to) {
	const auto from = shapeOf(inst.a);
	if (from.isMask()) {
		const Vec m = cc.new_vec_q();
		const uint32_t size = sizeOf(to.elem), wide = maskLane(to.lanes);
		size == wide ? move(m, vec(inst.a)) : truncate(m, vec(inst.a), wide, size);
		return m;
	}
	const uint32_t fromSize = sizeOf(from.elem), toSize = sizeOf(to.elem);
	const auto kind = nir::castKind(inst.flags);
	const Vec d = cc.new_vec_q();
	Vec v = vec(inst.a);
	switch (kind) {
	case nir::CastKind::Sext:
	case nir::CastKind::Zext:
		extend(d, v, fromSize, toSize, kind == nir::CastKind::Sext);
		break;
	case nir::CastKind::Trunc:
		truncate(d, v, fromSize, toSize);
		break;
	case nir::CastKind::SiToFp:
	case nir::CastKind::UiToFp:
		if (fromSize < toSize) {
			extend(d, v, fromSize, toSize, kind == nir::CastKind::SiToFp);
			v = d;
		}
		kind == nir::CastKind::SiToFp ? cc.scvtf(full(d, toSize), full(v, toSize))
		                              : cc.ucvtf(full(d, toSize), full(v, toSize));
		break;
	case nir::CastKind::FpToSi:
	case nir::CastKind::FpToUi:
		// the instructions saturate and give 0 for NaN, as the operation does (D11)
		if (fromSize < toSize) {
			cc.fcvtl(d.d2(), v.s2());
			v = d;
		}
		if (const uint32_t at = std::max(fromSize, toSize); kind == nir::CastKind::FpToSi) {
			cc.fcvtzs(full(d, at), full(v, at));
		} else {
			cc.fcvtzu(full(d, at), full(v, at));
		}
		if (fromSize > toSize) {
			kind == nir::CastKind::FpToSi ? cc.sqxtn(d.s2(), d.d2()) : cc.uqxtn(d.s2(), d.d2());
		}
		break;
	case nir::CastKind::FpExt:
		cc.fcvtl(d.d2(), v.s2());
		break;
	case nir::CastKind::FpTrunc:
		cc.fcvtn(d.s2(), v.d2());
		break;
	default:
		move(d, v);
		break;
	}
	return d;
}

// ---- memory and lanes ----

namespace {

/// The bytes that `tbl` takes to move the set lanes of a vector of `lanes` lanes of 16 / `lanes` bytes to the front,
/// one row of 16 for each combination of set lanes; the bytes past them are out of range, which `tbl` makes 0.
template <uint32_t lanes>
const std::array<std::array<uint8_t, 16>, size_t(1) << lanes>& packOrders() {
	static const auto orders = [] {
		std::array<std::array<uint8_t, 16>, size_t(1) << lanes> rows {};
		constexpr uint32_t size = 16 / lanes;
		for (uint32_t set = 0; set < rows.size(); ++set) {
			rows[set].fill(0xFF);
			uint32_t to = 0;
			for (uint32_t k = 0; k < lanes; ++k) {
				if ((set >> k & 1) != 0) {
					for (uint32_t byte = 0; byte < size; ++byte) {
						rows[set][to * size + byte] = static_cast<uint8_t>(k * size + byte);
					}
					++to;
				}
			}
		}
		return rows;
	}();
	return orders;
}

} // namespace

/// Every lane is stored: one that is on to the next place, the others to a slot of the frame. A padded one of four
/// 32-bit or two 64-bit lanes moves the set lanes to the front with one table lookup and stores the whole register.
void A64VectorLowering::storePacked(const nir::Inst& inst) {
	const auto s = shapeOf(inst.b);
	const uint32_t size = sizeOf(s.elem);
	const Vec value = vec(inst.b), on = vec(inst.c);
	if ((inst.flags & 1) != 0 && s.lanes * size == 16 && (s.lanes == 4 || s.lanes == 2)) {
		// lane k of the mask (all ones or zero) gives bit k of the row's number
		const std::array<uint32_t, 4> fourBits {1, 2, 4, 8};
		const std::array<uint64_t, 2> twoBits {1, 2};
		const Vec bits = cc.new_vec_q(), order = cc.new_vec_q(), packed = cc.new_vec_q();
		constant(bits, s.lanes == 4 ? static_cast<const void*>(fourBits.data()) : twoBits.data());
		cc.and_(bits.b16(), on.b16(), bits.b16());
		const Gp row = newInt64(cc), table = newInt64(cc);
		if (s.lanes == 4) {
			cc.addv(bits.s(), bits.s4());
			cc.umov(row.w(), bits.s(0));
		} else {
			cc.addp(bits.d(), bits.d2());
			cc.umov(row.x(), bits.d(0));
		}
		const void* rows = s.lanes == 4 ? static_cast<const void*>(packOrders<4>().data()) : packOrders<2>().data();
		cc.mov(table.x(), Imm(reinterpret_cast<uintptr_t>(rows)));
		cc.add(table.x(), table.x(), row.x(), a64::lsl(4));
		cc.ldr(order.q(), a64::ptr(table.x()));
		cc.tbl(packed.b16(), value.b16(), order.b16());
		cc.str(packed.q(), a64::ptr(in_.gpOperand(inst.a).x()));
		return;
	}
	if (!sink_) {
		sink_ = cc.new_stack(8, 8);
	}
	const Gp next = newInt64(cc), nowhere = newInt64(cc), to = newInt64(cc), isOn = newInt64(cc);
	cc.mov(next.x(), in_.gpOperand(inst.a).x());
	cc.load_address_of(nowhere, *sink_);
	for (uint32_t k = 0; k < s.lanes; ++k) {
		s.lanes == 2 ? cc.umov(isOn.x(), on.d(k)) : cc.smov(isOn.x(), on.s(k));
		cc.cmp(isOn.x(), Imm(0));
		cc.csel(to.x(), next.x(), nowhere.x(), Imm(static_cast<uint32_t>(CC::kNE)));
		cc.st1(lane(value, size, k), a64::ptr(to.x()));
		if (k + 1 < s.lanes) {
			cc.sub(next.x(), next.x(), isOn.x(), a64::lsl(size == 8 ? 3 : 2)); // (on is -1)
		}
	}
}

a64::Gp A64VectorLowering::sum(const Vec& v, uint32_t elemBytes, uint32_t lanes) {
	const Vec total = cc.new_vec_q();
	const Gp d = newInt64(cc);
	if (elemBytes == 8) {
		cc.addp(total.d(), v.d2());
		cc.umov(d.x(), total.d(0));
		return d;
	}
	lanes == 4 ? cc.addv(total.s(), v.s4()) : cc.addp(total.s2(), v.s2(), v.s2());
	cc.smov(d.x(), total.s(0));
	return d;
}

Reg A64VectorLowering::extract(const nir::Inst& inst) {
	const auto s = shapeOf(inst.a);
	const Vec v = vec(inst.a);
	const uint32_t size = s.isMask() ? maskLane(s.lanes) : sizeOf(s.elem);
	if (!s.isMask() && isFloat(s.elem)) {
		const Vec d = size == 8 ? cc.new_vec_d() : cc.new_vec_s();
		cc.dup(d, lane(v, size, inst.b));
		return d;
	}
	const Gp d = newInt64(cc);
	cc.umov(view(d, size), lane(v, size, inst.b));
	if (s.isMask()) {
		cc.and_(d.w(), d.w(), Imm(1));
	}
	return d;
}

Reg A64VectorLowering::insert(const nir::Inst& inst, Shape s) {
	const uint32_t size = sizeOf(s.elem);
	const Vec d = cc.new_vec_q();
	move(d, vec(inst.a));
	if (isFloat(s.elem)) {
		cc.ins(lane(d, size, inst.c), lane(in_.floatOperand(inst.b), size, 0));
	} else {
		const Gp g = in_.gpOperand(inst.b);
		cc.ins(lane(d, size, inst.c), view(g, size));
	}
	return d;
}

} // namespace nautilus::compiler::asmjit
