#include "VectorWriter.hpp"
#ifdef NAUTILUS_WASM_VECTORS
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace nautilus::wasm::detail {

using nir::CastKind;
using nir::Ref;
using nir::TypeId;
using simd::Shape;
using simd::VOp;

namespace {

// the instructions on `v128` (WebAssembly Core Specification 3.0, §5.4.9), as far as they are used by name
namespace v {
enum : uint32_t {
	LOAD = 0,
	STORE = 11,
	CONST = 12,
	SHUFFLE = 13,
	SWIZZLE = 14,
	SPLAT = 15,       // i8x16, i16x8, i32x4, i64x2, f32x4, f64x2
	EXTRACT8_U = 22,  // for the others see `laneOf`
	COMPARE8 = 35,    // eq ne lt_s lt_u gt_s gt_u le_s le_u ge_s ge_u, then for i16x8 and i32x4
	COMPARE_F32 = 65, // eq ne lt gt le ge, then for f64x2
	NOT = 77,
	AND = 78,
	OR = 80,
	XOR = 81,
	BITSELECT = 82,
	ANY_TRUE = 83,
	LOAD_LANE = 84,  // 8, 16, 32, 64 bits
	STORE_LANE = 88, // the same
	LOAD32_ZERO = 92,
	LOAD64_ZERO = 93,
	DEMOTE = 94,
	PROMOTE_LOW = 95,
	NARROW16_S = 101,
	NARROW16_U = 102,
	NARROW32_S = 133,
	NARROW32_U = 134,
	EXTMUL_LOW_I8 = 156,  // low_s high_s
	EXTMUL_LOW_I32 = 220, // low_s high_s low_u high_u
	COMPARE64 = 214,      // eq ne lt_s gt_s le_s ge_s
	TRUNC_F32_S = 248,
	CONVERT_I32_F32_S = 250,
	TRUNC_F64_S_ZERO = 252,
	CONVERT_LOW_I32_F64_S = 254,
};
/// The first of the operations on integers with lanes of 1, 2, 4 and 8 bytes. The numbers after it mean the same.
constexpr uint32_t INTEGERS[] = {96, 128, 160, 192};
enum IntegerOp : uint32_t {
	BITMASK = 4,
	EXTEND_LOW_S = 7, // from half the width: low_s high_s low_u high_u
	SHL = 11,         // shl shr_s shr_u
	ADD = 14,
	SUB = 17,
	MUL = 21,
	MIN_S = 22, // min_s min_u max_s max_u
};
constexpr uint32_t FLOATS32 = 224, FLOATS64 = 236;
enum FloatOp : uint32_t { FNEG = 1, FADD = 4, FSUB = 5, FMUL = 6, FDIV = 7, PMIN = 10, PMAX = 11 };
} // namespace v

uint32_t logOf(uint32_t bytes) {
	return static_cast<uint32_t>(std::countr_zero(bytes));
}
uint32_t integers(TypeId elem) {
	return v::INTEGERS[logOf(nir::sizeOf(elem))];
}
/// The number of lanes in one part.
uint32_t lanesPerPart(Shape shape) {
	return std::min(shape.lanes, 16 / nir::sizeOf(shape.elem));
}
uint32_t partsOfShape(Shape shape) {
	return shape.isMask() ? 1 : std::max(1u, shape.bytes() / 16);
}
TypeId integerOf(uint32_t bytes) {
	return bytes == 1 ? TypeId::I8 : bytes == 2 ? TypeId::I16 : bytes == 4 ? TypeId::I32 : TypeId::I64;
}
[[noreturn]] void broken(const char* what) {
	throw std::logic_error(std::string("wasm: ") + what);
}

} // namespace

VectorWriter::VectorWriter(const nir::Module& module, Bytes& code, Host host, Memory memory)
    : m_(module), code_(code), host_(std::move(host)), memory64_(memory.memory64), packTable_(memory.packTable),
      readableNull_(memory.readableNull) {
}

void VectorWriter::begin(std::span<const nir::Inst> insts) {
	insts_ = insts;
	temporaries_.clear();
	maskBytes_.assign(insts.size(), 0);
	for (uint32_t i = 0; i < insts.size(); ++i) {
		const auto shape = simd::shapeOf(static_cast<TypeId>(insts[i].type));
		if (!shape || !shape->isMask()) {
			continue;
		}
		const uint32_t least = maskWidth(shape->lanes);
		maskBytes_[i] = static_cast<uint8_t>(least);
		if (!simd::isVectorOp(insts[i].op)) {
			continue; // the parameter of a block
		}
		// (the operand of a mask may come later in this order: its width is 0 here then)
		switch (simd::vopOf(insts[i].op)) {
		case VOp::Cmp:
			maskBytes_[i] = static_cast<uint8_t>(std::max(least, nir::sizeOf(shapeOf(insts[i].a).elem)));
			break;
		case VOp::BAnd:
		case VOp::BOr:
		case VOp::BXor:
			maskBytes_[i] =
			    static_cast<uint8_t>(std::max(least, std::min(bytesOfMask(insts[i].a), bytesOfMask(insts[i].b))));
			break;
		case VOp::BNot:
			maskBytes_[i] = static_cast<uint8_t>(std::max(least, bytesOfMask(insts[i].a)));
			break;
		default:
			break;
		}
	}
}

bool VectorWriter::isVector(TypeId type) {
	return simd::shapeOf(type).has_value();
}
uint32_t VectorWriter::partsOf(TypeId type) {
	return partsOfShape(*simd::shapeOf(type));
}
uint32_t VectorWriter::partsOf(uint32_t id) const {
	const Shape shape = shapeOf(id);
	return shape.isMask() ? maskBytes_[id] / maskWidth(shape.lanes) : partsOfShape(shape);
}
bool VectorWriter::writes(uint16_t opcode) {
	return simd::isVectorOp(opcode);
}
uint32_t VectorWriter::memoryBytes(TypeId type) {
	const auto shape = simd::shapeOf(type);
	return shape && !shape->isMask() ? shape->bytes() : 0;
}
uint16_t VectorWriter::loadOperation() {
	return simd::opcodeOf(VOp::Load);
}
uint16_t VectorWriter::storeOperation() {
	return simd::opcodeOf(VOp::Store);
}
uint16_t VectorWriter::splatOperation() {
	return simd::opcodeOf(VOp::Splat);
}
void VectorWriter::forEachScalar(const nir::Inst& inst, const std::function<void(nir::Ref, bool, bool)>& f) const {
	if (!simd::isVectorOp(inst.op)) {
		return;
	}
	const uint32_t parts = isVector(static_cast<TypeId>(inst.type)) ? partsOf(static_cast<TypeId>(inst.type)) : 1;
	switch (simd::vopOf(inst.op)) {
	case VOp::Splat:
	case VOp::Step:
		f(inst.a, false, parts > 1);
		return;
	case VOp::Load:
		f(inst.a, true, parts > 1);
		return;
	case VOp::Store:
		f(inst.a, true, partsOf(typeOf(inst.b)) > 1);
		return;
	case VOp::LoadMasked:
	case VOp::StoreMasked:
	case VOp::Gather:
		f(inst.a, true, true);
		return;
	case VOp::StorePacked:
		f(inst.a, true, false);
		return;
	case VOp::Insert:
		f(inst.b, false, false);
		return;
	default:
		return;
	}
}
bool VectorWriter::writesMemory(uint16_t opcode) {
	if (!simd::isVectorOp(opcode)) {
		return false;
	}
	const auto which = simd::vopOf(opcode);
	return which == VOp::Store || which == VOp::StoreMasked || which == VOp::StorePacked;
}

TypeId VectorWriter::typeOf(Ref ref) const {
	return static_cast<TypeId>(nir::isConstRef(ref) ? m_.consts.record(ref).type : insts_[ref].type);
}
Shape VectorWriter::shapeOf(Ref ref) const {
	return simd::shapeOf(typeOf(ref)).value_or(Shape {});
}
const nir::Inst* VectorWriter::definition(Ref ref) const {
	return nir::isValueRef(ref) && simd::isVectorOp(insts_[ref].op) ? &insts_[ref] : nullptr;
}
uint32_t VectorWriter::temporary(ValType type, uint32_t which) {
	for (const auto& [known, local] : temporaries_) {
		if (known == type && which-- == 0) {
			return local;
		}
	}
	do {
		temporaries_.emplace_back(type, host_.newLocal(type));
	} while (which-- != 0);
	return temporaries_.back().second;
}

// ---- instructions --------------------------------------------------------------------------------------------------

void VectorWriter::localGet(uint32_t local) {
	op(op::LOCAL_GET);
	code_.u32(local);
}
void VectorWriter::localSet(uint32_t local) {
	op(op::LOCAL_SET);
	code_.u32(local);
}
void VectorWriter::localTee(uint32_t local) {
	op(op::LOCAL_TEE);
	code_.u32(local);
}
void VectorWriter::i32(uint32_t bits) {
	op(op::I32_CONST);
	code_.s64(static_cast<int32_t>(bits));
}
void VectorWriter::i64(uint64_t bits) {
	op(op::I64_CONST);
	code_.s64(static_cast<int64_t>(bits));
}
void VectorWriter::v128(uint64_t low, uint64_t high) {
	simdOp(v::CONST);
	code_.fixed64(low);
	code_.fixed64(high);
}
void VectorWriter::shuffle(const uint8_t (&lanes)[16]) {
	simdOp(v::SHUFFLE);
	for (const uint8_t lane : lanes) {
		op(lane);
	}
}
void VectorWriter::addressConst(uint64_t address) {
	if (memory64_) {
		i64(address);
	} else {
		i32(static_cast<uint32_t>(address));
	}
}
void VectorWriter::addressOp(op::IntOp operation) {
	op(static_cast<uint8_t>((memory64_ ? op::I64_CLZ : op::I32_CLZ) + operation));
}

void VectorWriter::repeated(TypeId elem, uint64_t bits) {
	const uint32_t width = 8 * nir::sizeOf(elem);
	uint64_t all = 0;
	for (uint32_t at = 0; at < 64; at += width) {
		all |= (width == 64 ? bits : bits & ((uint64_t {1} << width) - 1)) << at;
	}
	v128(all, all);
}
void VectorWriter::part(Ref ref, uint32_t p) {
	if (!nir::isConstRef(ref)) {
		localGet(host_.firstLocal(ref) + p);
		return;
	}
	const auto& record = m_.consts.record(ref);
	const Shape shape = shapeOf(ref);
	if (shape.isMask()) {
		broken("a constant that is a mask");
	}
	uint64_t words[2] = {0, 0};
	const auto bytes = m_.consts.wideBytes(record, shape.bytes());
	const size_t from = 16 * size_t {p};
	std::memcpy(words, bytes.data() + from, std::min<size_t>(16, bytes.size() - from));
	v128(words[0], words[1]);
}

void VectorWriter::laneOf(TypeId elem, uint32_t lane) {
	switch (elem) {
	case TypeId::I8:
		simdOp(v::EXTRACT8_U);
		break;
	case TypeId::I16:
		simdOp(25);
		break;
	case TypeId::I32:
		simdOp(27);
		break;
	case TypeId::I64:
		simdOp(29);
		break;
	case TypeId::F32:
		simdOp(31);
		break;
	default:
		simdOp(33);
		break;
	}
	op(static_cast<uint8_t>(lane));
}
void VectorWriter::replaceLane(TypeId elem, uint32_t lane) {
	simdOp(elem == TypeId::I8    ? 23
	       : elem == TypeId::I16 ? 26
	       : elem == TypeId::I32 ? 28
	       : elem == TypeId::I64 ? 30
	       : elem == TypeId::F32 ? 32
	                             : 34);
	op(static_cast<uint8_t>(lane));
}
void VectorWriter::splat(TypeId elem) {
	simdOp(v::SPLAT + (elem == TypeId::F32 ? 4 : elem == TypeId::F64 ? 5 : logOf(nir::sizeOf(elem))));
}
void VectorWriter::lanes(Shape shape, uint32_t p, const Push& lane) {
	const uint32_t count = lanesPerPart(shape);
	lane(p * count);
	splat(shape.elem);
	for (uint32_t k = 1; k < count; ++k) {
		lane(p * count + k);
		replaceLane(shape.elem, k);
	}
}

// ---- integers of another width, masks
// --------------------------------------------------------------------------------

void VectorWriter::resize(uint32_t from, uint32_t to, uint32_t p, uint32_t sourceParts, bool isSigned, bool saturates,
                          const Push& source) {
	if (from == to) {
		source(p);
		return;
	}
	if (from < to) {
		resize(from, to / 2, p / 2, sourceParts, isSigned, saturates, source);
		simdOp(v::INTEGERS[logOf(to)] + v::EXTEND_LOW_S + (isSigned ? 0 : 2) + p % 2);
		return;
	}
	// two parts with lanes that are twice as wide become one; the second one may not be there
	const uint32_t half = 2 * to;
	const uint32_t wide = std::max(1u, sourceParts * half / from); // the parts with lanes of `half` bytes
	for (const uint32_t which : {2 * p, 2 * p + 1}) {
		resize(from, half, which < wide ? which : 2 * p, sourceParts, isSigned, saturates, source);
		if (!saturates && to < 4) { // what is cut off must not saturate
			repeated(integerOf(half), to == 1 ? 0xFF : 0xFFFF);
			simdOp(v::AND);
		}
	}
	if (to == 4) {
		static constexpr uint8_t LOWER_HALVES[16] = {0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27};
		shuffle(LOWER_HALVES);
	} else if (to == 2) {
		simdOp(saturates ? v::NARROW32_S : v::NARROW32_U);
	} else {
		simdOp(saturates ? v::NARROW16_S : v::NARROW16_U);
	}
}

uint32_t VectorWriter::bytesOfMask(Ref ref) const {
	return maskBytes_[ref];
}
void VectorWriter::mask(Ref ref, uint32_t bytes, uint32_t p) {
	resize(bytesOfMask(ref), bytes, p, partsOf(ref), true, true, [&](uint32_t q) { part(ref, q); });
}
void VectorWriter::bits(Ref ref) {
	const uint32_t bytes = maskWidth(shapeOf(ref).lanes);
	mask(ref, bytes, 0);
	simdOp(v::INTEGERS[logOf(bytes)] + v::BITMASK);
}
std::optional<VectorWriter::ExtendedFactors> VectorWriter::extendedFactors(const nir::Inst& inst) const {
	const auto extension = [&](Ref ref) -> const nir::Inst* {
		const auto* cast = definition(ref);
		return cast != nullptr && simd::vopOf(cast->op) == VOp::Cast &&
		               nir::isIntegerExtension(nir::castKind(cast->flags)) && !shapeOf(cast->a).isMask() &&
		               nir::sizeOf(shapeOf(cast->a).elem) <= 4
		           ? cast
		           : nullptr;
	};
	if (simd::vopOf(inst.op) != VOp::Mul || simd::shapeOf(static_cast<TypeId>(inst.type))->elem != TypeId::I64) {
		return std::nullopt;
	}
	const auto *a = extension(inst.a), *b = extension(inst.b);
	if (a == nullptr || b == nullptr || nir::castKind(a->flags) != nir::castKind(b->flags)) {
		return std::nullopt;
	}
	return ExtendedFactors {a->a, b->a, nir::castKind(a->flags) == CastKind::Sext};
}
bool VectorWriter::isZero(Ref ref) const {
	const auto* inst = definition(ref);
	return inst != nullptr && simd::vopOf(inst->op) == VOp::Splat && nir::isConstRef(inst->a) &&
	       m_.consts.record(inst->a).bits == 0;
}
bool VectorWriter::isAllOn(Ref ref) const {
	const auto* inst = definition(ref);
	return inst != nullptr && simd::vopOf(inst->op) == VOp::Splat && nir::isConstRef(inst->a) &&
	       m_.consts.record(inst->a).bits != 0;
}

// ---- memory
// ------------------------------------------------------------------------------------------------------------

void VectorWriter::memoryLane(bool store, uint32_t bytes, uint32_t offset, uint32_t lane) {
	simdOp((store ? v::STORE_LANE : v::LOAD_LANE) + logOf(bytes));
	code_.u32(logOf(bytes));
	code_.u32(offset);
	op(static_cast<uint8_t>(lane));
}
void VectorWriter::loadPart(Ref address, Shape shape, uint32_t p) {
	const uint32_t bytes = shape.bytes();
	host_.address(address);
	if (bytes >= 16) {
		simdOp(v::LOAD);
		code_.u32(logOf(nir::sizeOf(shape.elem)));
		code_.u32(16 * p);
	} else if (bytes >= 4) {
		simdOp(bytes == 8 ? v::LOAD64_ZERO : v::LOAD32_ZERO);
		code_.u32(logOf(nir::sizeOf(shape.elem)));
		code_.u32(0);
	} else {
		v128(0, 0);
		memoryLane(false, bytes, 0, 0);
	}
}
void VectorWriter::storePart(Ref address, Shape shape, uint32_t p, const std::function<void()>& value) {
	host_.address(address);
	value();
	if (shape.bytes() >= 16) {
		simdOp(v::STORE);
		code_.u32(logOf(nir::sizeOf(shape.elem)));
		code_.u32(16 * p);
	} else {
		memoryLane(true, shape.bytes(), 0, 0);
	}
}
void VectorWriter::spaceBefore(uint32_t bytes) {
	// address <= size - bytes; the size of a 32-bit memory of 4 GB is 0 here, and the difference is right
	op(0x3F); // memory.size
	op(0);
	addressConst(16);
	addressOp(op::SHL);
	addressConst(bytes);
	addressOp(op::SUB);
	op(memory64_ ? op::I64_EQ + 7 : op::I32_EQ + 7); // le_u
}

void VectorWriter::loadMasked(const nir::Inst& inst, Shape shape, uint32_t result) {
	// Reading what the caller did not ask for is harmless inside the memory. Behind its end it would trap.
	const uint32_t parts = partsOfShape(shape), size = nir::sizeOf(shape.elem);
	host_.address(inst.a);
	spaceBefore(shape.bytes());
	op(op::IF);
	op(BLOCK_VOID);
	for (uint32_t p = 0; p < parts; ++p) {
		loadPart(inst.a, shape, p);
		mask(inst.b, size, p);
		simdOp(v::AND);
	}
	set(result, parts);
	op(op::ELSE);
	const uint32_t on = temporary(ValType::I32);
	bits(inst.b);
	localSet(on);
	for (uint32_t p = 0; p < parts; ++p) {
		v128(0, 0);
	}
	set(result, parts);
	for (uint32_t k = 0; k < shape.lanes; ++k) {
		const uint32_t local = result + k / lanesPerPart(shape);
		localGet(on);
		i32(1u << k);
		op(op::I32_AND);
		op(op::IF);
		op(BLOCK_VOID);
		host_.address(inst.a);
		localGet(local);
		memoryLane(false, size, k * size, k % lanesPerPart(shape));
		localSet(local);
		op(op::END);
	}
	op(op::END);
}

void VectorWriter::storeMasked(const nir::Inst& inst) {
	const Shape shape = shapeOf(inst.b);
	const uint32_t parts = partsOfShape(shape), size = nir::sizeOf(shape.elem);
	host_.address(inst.a);
	spaceBefore(shape.bytes());
	op(op::IF);
	op(BLOCK_VOID);
	for (uint32_t p = 0; p < parts; ++p) {
		storePart(inst.a, shape, p, [&] {
			part(inst.b, p);
			loadPart(inst.a, shape, p);
			mask(inst.c, size, p);
			simdOp(v::BITSELECT);
		});
	}
	op(op::ELSE);
	const uint32_t on = temporary(ValType::I32);
	bits(inst.c);
	localSet(on);
	for (uint32_t k = 0; k < shape.lanes; ++k) {
		localGet(on);
		i32(1u << k);
		op(op::I32_AND);
		op(op::IF);
		op(BLOCK_VOID);
		host_.address(inst.a);
		part(inst.b, k / lanesPerPart(shape));
		memoryLane(true, size, k * size, k % lanesPerPart(shape));
		op(op::END);
	}
	op(op::END);
}

void VectorWriter::storePacked(const nir::Inst& inst) {
	// Nothing behind the last lane that is on may change. But it may be written if it is put back afterwards, unless
	// the memory ends there: then each lane is stored if it is on.
	const Shape shape = shapeOf(inst.b);
	const uint32_t size = nir::sizeOf(shape.elem), perPart = lanesPerPart(shape), parts = partsOfShape(shape);
	const ValType pointer = memory64_ ? ValType::I64 : ValType::I32;
	const bool byTable = packTable_ != 0 && size == 4 && shape.bytes() >= 16; // (slower for 8 bytes)
	const uint32_t to = temporary(pointer);
	host_.address(inst.a);
	localSet(to);

	localGet(to);
	spaceBefore(shape.bytes() + (byTable ? 16 : size));
	op(op::IF);
	op(BLOCK_VOID);
	if (byTable) {
		// The lanes of a part that are on go to its front, by a table that has 4 bytes for each bit of its index.
		std::vector<uint32_t> index, at {to};
		for (uint32_t p = 0; p < parts; ++p) {
			index.push_back(temporary(pointer, 1 + 2 * p));
			at.push_back(temporary(pointer, 2 + 2 * p));
			mask(inst.c, size, p);
			simdOp(v::INTEGERS[2] + v::BITMASK);
			if (memory64_) {
				op(op::I64_EXTEND_I32_U);
			}
			localSet(index[p]);
			localGet(at[p]);
			localGet(index[p]);
			addressOp(op::POPCNT);
			addressConst(2);
			addressOp(op::SHL);
			addressOp(op::ADD);
			localSet(at[p + 1]);
		}
		const auto memory = [&](uint32_t operation, uint64_t offset) {
			simdOp(operation);
			code_.u32(0);
			code_.u32(offset);
		};
		const uint32_t behind = temporary(ValType::V128);
		localGet(at[parts]);
		memory(v::LOAD, 0);
		localSet(behind);
		for (uint32_t p = 0; p < parts; ++p) {
			localGet(at[p]);
			part(inst.b, p);
			localGet(index[p]);
			addressConst(4);
			addressOp(op::SHL);
			memory(v::LOAD, packTable_);
			simdOp(v::SWIZZLE);
			memory(v::STORE, 0);
		}
		localGet(at[parts]);
		localGet(behind);
		memory(v::STORE, 0);
	} else {
		// Every lane is stored, and the place moves on if it is on.
		const uint32_t on = temporary(pointer, 1), next = temporary(pointer, 2), end = temporary(pointer, 3);
		const uint32_t behind = temporary(ValType::V128);
		bits(inst.c);
		if (memory64_) {
			op(op::I64_EXTEND_I32_U);
		}
		addressConst(logOf(size));
		addressOp(op::SHL);
		localSet(on);
		localGet(to);
		localTee(next);
		localGet(on);
		addressOp(op::POPCNT);
		addressConst(logOf(size));
		addressOp(op::SHL);
		addressOp(op::ADD);
		localTee(end);
		v128(0, 0);
		memoryLane(false, size, 0, 0);
		localSet(behind);
		for (uint32_t k = 0; k < shape.lanes; ++k) {
			localGet(next);
			part(inst.b, k / perPart);
			memoryLane(true, size, 0, k % perPart);
			if (k + 1 < shape.lanes) {
				localGet(next);
				localGet(on);
				if (k != 0) {
					addressConst(k);
					addressOp(op::SHR_U);
				}
				addressConst(size);
				addressOp(op::AND);
				addressOp(op::ADD);
				localSet(next);
			}
		}
		localGet(end);
		localGet(behind);
		memoryLane(true, size, 0, 0);
	}
	op(op::ELSE);
	const uint32_t bitsOn = temporary(ValType::I32, memory64_ ? 0 : 1);
	bits(inst.c);
	localSet(bitsOn);
	for (uint32_t k = 0; k < shape.lanes; ++k) {
		localGet(bitsOn);
		i32(1u << k);
		op(op::I32_AND);
		op(op::IF);
		op(BLOCK_VOID);
		localGet(to);
		part(inst.b, k / perPart);
		memoryLane(true, size, 0, k % perPart);
		localGet(to);
		addressConst(size);
		addressOp(op::ADD);
		localSet(to);
		op(op::END);
	}
	op(op::END);
}

void VectorWriter::gather(const nir::Inst& inst, Shape shape, uint32_t result) {
	const Shape positions = shapeOf(inst.b);
	const uint32_t size = nir::sizeOf(shape.elem), parts = partsOfShape(shape), perPart = lanesPerPart(shape);
	const bool every = isAllOn(inst.c);
	const uint32_t on = temporary(ValType::I32);
	if (!every) {
		bits(inst.c);
		localSet(on);
	}
	const auto address = [&](uint32_t k) {
		host_.address(inst.a);
		part(inst.b, k / lanesPerPart(positions));
		laneOf(positions.elem, k % lanesPerPart(positions));
		if (positions.elem == TypeId::I64) {
			if (!memory64_) {
				op(op::I32_WRAP_I64);
			}
		} else {
			if (memory64_) {
				op(op::I64_EXTEND_I32_S);
			}
			addressConst(logOf(size));
			addressOp(op::SHL);
		}
		addressOp(op::ADD);
	};
	// the parts are made one after the other, in locals that no operand shares
	for (uint32_t p = 0; p < parts; ++p) {
		const uint32_t local = temporary(ValType::V128, p);
		if (!every && !readableNull_) {
			v128(0, 0);
			localSet(local);
		}
		for (uint32_t i = 0; i < perPart; ++i) {
			const uint32_t k = p * perPart + i;
			const auto isOn = [&] {
				localGet(on);
				i32(1u << k);
				op(op::I32_AND);
			};
			if (every) {
				address(k);
			} else if (readableNull_) {
				address(k); // or the first bytes of the memory, which are cleared below
				addressConst(0);
				isOn();
				op(op::SELECT);
			} else {
				isOn();
				op(op::IF);
				op(BLOCK_VOID);
				address(k);
			}
			if (i == 0 && (every || readableNull_)) {
				v128(0, 0);
			} else {
				localGet(local);
			}
			memoryLane(false, size, 0, i);
			localSet(local);
			if (!every && !readableNull_) {
				op(op::END);
			}
		}
	}
	for (uint32_t p = 0; p < parts; ++p) {
		localGet(temporary(ValType::V128, p));
		if (!every && readableNull_) {
			mask(inst.c, size, p);
			simdOp(v::AND);
		}
	}
	set(result, parts);
}

// ---- arithmetic
// -------------------------------------------------------------------------------------------------------

void VectorWriter::binary(const nir::Inst& inst, Shape shape, uint32_t p) {
	const auto which = simd::vopOf(inst.op);
	const bool isUnsigned = nir::hasUnsignedBit(inst.flags), isFloat = nir::isFloat(shape.elem);
	const uint32_t base = isFloat ? (shape.elem == TypeId::F32 ? v::FLOATS32 : v::FLOATS64) : integers(shape.elem);
	if (!isFloat && shape.elem == TypeId::I64 && (which == VOp::Min || which == VOp::Max)) {
		// a compare and a choice
		part(inst.a, p);
		part(inst.b, p);
		for (const Ref ref : {inst.a, inst.b}) {
			part(ref, p);
			if (isUnsigned) {
				repeated(TypeId::I64, uint64_t {1} << 63);
				simdOp(v::XOR);
			}
		}
		simdOp(v::COMPARE64 + (which == VOp::Min ? 2 : 3)); // lt_s, gt_s
		simdOp(v::BITSELECT);
		return;
	}
	part(inst.a, p);
	part(inst.b, p);
	switch (which) {
	case VOp::Add:
		simdOp(base + (isFloat ? uint32_t {v::FADD} : uint32_t {v::ADD}));
		return;
	case VOp::Sub:
		simdOp(base + (isFloat ? uint32_t {v::FSUB} : uint32_t {v::SUB}));
		return;
	case VOp::Mul:
		simdOp(base + (isFloat ? uint32_t {v::FMUL} : uint32_t {v::MUL}));
		return;
	case VOp::Div:
		simdOp(base + v::FDIV);
		return;
	case VOp::Min:
		// pmin(a, b) is b < a ? b : a, and pmax(a, b) is a < b ? b : a
		simdOp(base + (isFloat ? uint32_t {v::PMIN} : v::MIN_S + (isUnsigned ? 1 : 0)));
		return;
	case VOp::Max:
		simdOp(base + (isFloat ? uint32_t {v::PMAX} : v::MIN_S + 2 + (isUnsigned ? 1 : 0)));
		return;
	case VOp::BAnd:
		simdOp(v::AND);
		return;
	case VOp::BOr:
		simdOp(v::OR);
		return;
	default:
		simdOp(v::XOR);
		return;
	}
}

void VectorWriter::shift(const nir::Inst& inst, Shape shape, uint32_t p) {
	const bool left = simd::vopOf(inst.op) == VOp::Shl, isUnsigned = nir::hasUnsignedBit(inst.flags);
	const uint32_t width = 8 * nir::sizeOf(shape.elem);
	if (const auto* by = definition(inst.b);
	    by != nullptr && simd::vopOf(by->op) == VOp::Splat && nir::isConstRef(by->a)) {
		part(inst.a, p);
		i32(static_cast<uint32_t>(m_.consts.record(by->a).bits) & (width - 1));
		simdOp(integers(shape.elem) + v::SHL + (left ? 0 : isUnsigned ? 2 : 1));
		return;
	}
	const bool wide = shape.elem == TypeId::I64;
	const uint32_t perPart = lanesPerPart(shape);
	lanes(shape, p, [&](uint32_t k) {
		part(inst.a, k / perPart);
		laneOf(shape.elem, k % perPart);
		if (!left && !isUnsigned && width < 32) {
			op(width == 8 ? op::I32_EXTEND8_S : op::I32_EXTEND16_S);
		}
		part(inst.b, k / perPart);
		laneOf(shape.elem, k % perPart);
		if (width < 32) {
			i32(width - 1);
			op(op::I32_AND);
		}
		op(static_cast<uint8_t>((wide ? op::I64_CLZ : op::I32_CLZ) + (left         ? op::SHL
		                                                              : isUnsigned ? op::SHR_U
		                                                                           : op::SHR_S)));
	});
}

void VectorWriter::compare(const nir::Inst& inst, uint32_t p) {
	const TypeId elem = shapeOf(inst.a).elem;
	const uint32_t predicate = nir::cmpPredicate(inst.flags);
	const bool isUnsigned = nir::isOrder(predicate) && nir::cmpIsUnsigned(inst.flags);
	for (const Ref ref : {inst.a, inst.b}) {
		part(ref, p);
		if (elem == TypeId::I64 && isUnsigned) {
			repeated(TypeId::I64, uint64_t {1} << 63);
			simdOp(v::XOR);
		}
	}
	static constexpr uint8_t WITH_BOTH_ORDERS[] = {0, 1, 2, 6, 4, 8}; // eq ne lt le gt ge -> eq ne lt gt le ge
	static constexpr uint8_t WITH_ONE_ORDER[] = {0, 1, 2, 4, 3, 5};
	if (nir::isFloat(elem)) {
		simdOp(v::COMPARE_F32 + (elem == TypeId::F64 ? 6 : 0) + WITH_ONE_ORDER[predicate]);
	} else if (elem == TypeId::I64) {
		simdOp(v::COMPARE64 + WITH_ONE_ORDER[predicate]);
	} else {
		simdOp(v::COMPARE8 + 10 * logOf(nir::sizeOf(elem)) + WITH_BOTH_ORDERS[predicate] + (isUnsigned ? 1 : 0));
	}
}

void VectorWriter::cast(const nir::Inst& inst, Shape to, uint32_t p) {
	const Shape from = shapeOf(inst.a);
	const uint32_t toBytes = nir::sizeOf(to.elem);
	if (from.isMask()) {
		mask(inst.a, toBytes, p);
		return;
	}
	const uint32_t fromBytes = nir::sizeOf(from.elem), fromParts = partsOfShape(from), perPart = lanesPerPart(from);
	const Push source = [&](uint32_t q) {
		part(inst.a, q);
	};
	const auto kind = nir::castKind(inst.flags);
	static constexpr uint8_t UPPER_HALF[16] = {8, 9, 10, 11, 12, 13, 14, 15, 8, 9, 10, 11, 12, 13, 14, 15};
	static constexpr uint8_t LOWER_HALVES[16] = {0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23};
	switch (kind) {
	case CastKind::Bitcast:
		part(inst.a, p);
		return;
	case CastKind::Sext:
	case CastKind::Zext:
	case CastKind::Trunc:
		resize(fromBytes, toBytes, p, fromParts, kind == CastKind::Sext, false, source);
		return;
	case CastKind::FpExt:
		part(inst.a, p / 2);
		if (p % 2 != 0) {
			localTee(temporary(ValType::V128));
			localGet(temporary(ValType::V128));
			shuffle(UPPER_HALF);
		}
		simdOp(v::PROMOTE_LOW);
		return;
	case CastKind::FpTrunc:
		part(inst.a, 2 * p);
		simdOp(v::DEMOTE);
		if (2 * p + 1 < fromParts) {
			part(inst.a, 2 * p + 1);
			simdOp(v::DEMOTE);
			shuffle(LOWER_HALVES);
		}
		return;
	case CastKind::SiToFp:
	case CastKind::UiToFp: {
		const bool isSigned = kind == CastKind::SiToFp;
		if (fromBytes == 8) {
			lanes(to, p, [&](uint32_t k) {
				part(inst.a, k / perPart);
				laneOf(from.elem, k % perPart);
				op(to.elem == TypeId::F64 ? (isSigned ? op::F64_CONVERT_I64_S : op::F64_CONVERT_I64_U)
				                          : (isSigned ? op::F32_CONVERT_I64_S : op::F32_CONVERT_I64_U));
			});
			return;
		}
		// by way of i32
		const uint32_t q = to.elem == TypeId::F64 ? p / 2 : p;
		resize(fromBytes, 4, q, fromParts, isSigned, false, source);
		if (to.elem == TypeId::F32) {
			simdOp(v::CONVERT_I32_F32_S + (isSigned ? 0 : 1));
			return;
		}
		if (p % 2 != 0) {
			localTee(temporary(ValType::V128));
			localGet(temporary(ValType::V128));
			shuffle(UPPER_HALF);
		}
		simdOp(v::CONVERT_LOW_I32_F64_S + (isSigned ? 0 : 1));
		return;
	}
	default: { // to integers of 4 or 8 bytes, saturating
		const bool isSigned = kind == CastKind::FpToSi;
		if (toBytes == 8) {
			lanes(to, p, [&](uint32_t k) {
				part(inst.a, k / perPart);
				laneOf(from.elem, k % perPart);
				op(op::PREFIX_FC);
				op(static_cast<uint8_t>(4 + (from.elem == TypeId::F64 ? 2 : 0) + (isSigned ? 0 : 1)));
			});
			return;
		}
		if (from.elem == TypeId::F32) {
			part(inst.a, p);
			simdOp(v::TRUNC_F32_S + (isSigned ? 0 : 1));
			return;
		}
		part(inst.a, 2 * p);
		simdOp(v::TRUNC_F64_S_ZERO + (isSigned ? 0 : 1));
		if (2 * p + 1 < fromParts) {
			part(inst.a, 2 * p + 1);
			simdOp(v::TRUNC_F64_S_ZERO + (isSigned ? 0 : 1));
			shuffle(LOWER_HALVES);
		}
		return;
	}
	}
}

void VectorWriter::shuffleLanes(const nir::Inst& inst, Shape shape, uint32_t p) {
	const uint32_t* list = m_.extra.data() + inst.c + 1;
	const uint32_t size = nir::sizeOf(shape.elem), perPart = lanesPerPart(shape);
	// the parts of (a, b) that lanes come from, one after the other: each brings its lanes to what is there already
	uint32_t source[16];
	for (uint32_t i = 0; i < perPart; ++i) {
		source[i] = list[p * perPart + i];
	}
	const auto partOf = [&](uint32_t lane) { // (the parts of b follow those of a)
		return lane < shape.lanes ? lane / perPart : partsOfShape(shape) + (lane - shape.lanes) / perPart;
	};
	const auto pushPart = [&](uint32_t which) {
		const uint32_t parts = partsOfShape(shape);
		part(which < parts ? inst.a : inst.b, which % parts);
	};
	std::vector<uint32_t> used;
	for (uint32_t i = 0; i < perPart; ++i) {
		if (std::find(used.begin(), used.end(), partOf(source[i])) == used.end()) {
			used.push_back(partOf(source[i]));
		}
	}
	pushPart(used[0]);
	for (size_t u = 1; u < std::max<size_t>(used.size(), 2); ++u) {
		const uint32_t next = used[std::min(u, used.size() - 1)];
		pushPart(next);
		uint8_t bytes[16];
		for (uint32_t i = 0; i < 16; ++i) {
			const uint32_t lane = i / size;
			bytes[i] = static_cast<uint8_t>(i);
			if (lane >= perPart) {
				continue;
			}
			const uint32_t from = partOf(source[lane]), at = (source[lane] % perPart) * size + i % size;
			if (u == 1 && from == used[0]) {
				bytes[i] = static_cast<uint8_t>(at);
			} else if (from == next) {
				bytes[i] = static_cast<uint8_t>(16 + at);
			}
		}
		shuffle(bytes);
	}
}

void VectorWriter::step(const nir::Inst& inst, Shape shape, uint32_t p) {
	const uint32_t perPart = lanesPerPart(shape), width = 8 * nir::sizeOf(shape.elem);
	const auto stride = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(inst.b)));
	uint64_t words[2] = {0, 0};
	for (uint32_t i = 0; i < perPart; ++i) {
		const uint64_t value = (p * perPart + i) * stride;
		words[i * width / 64] |= (width == 64 ? value : value & ((uint64_t {1} << width) - 1)) << (i * width % 64);
	}
	host_.value(inst.a);
	splat(shape.elem);
	v128(words[0], words[1]);
	simdOp(integers(shape.elem) + v::ADD);
}

void VectorWriter::reduce(const nir::Inst& inst) {
	const Shape shape = shapeOf(inst.a);
	const auto how = static_cast<simd::Reduction>(inst.flags);
	const uint32_t size = nir::sizeOf(shape.elem);
	const bool isFloat = nir::isFloat(shape.elem);
	uint32_t count = partsOfShape(shape);
	// a[k] with a[k + half], in halves: first the parts, then the lanes of the part that is left
	const auto combine = [&](uint32_t a, uint32_t b) {
		const uint32_t base = isFloat ? (shape.elem == TypeId::F32 ? v::FLOATS32 : v::FLOATS64) : integers(shape.elem);
		if (how == simd::Reduction::Add) {
			localGet(a);
			localGet(b);
			simdOp(base + (isFloat ? uint32_t {v::FADD} : uint32_t {v::ADD}));
			return;
		}
		const bool least = how == simd::Reduction::SMin || how == simd::Reduction::UMin;
		const bool isUnsigned = how == simd::Reduction::UMin || how == simd::Reduction::UMax;
		localGet(a);
		localGet(b);
		if (isFloat) {
			simdOp(base + (least ? v::PMIN : v::PMAX));
		} else if (shape.elem != TypeId::I64) {
			simdOp(base + v::MIN_S + (least ? 0 : 2) + (isUnsigned ? 1 : 0));
		} else {
			for (const uint32_t local : {a, b}) {
				localGet(local);
				if (isUnsigned) {
					repeated(TypeId::I64, uint64_t {1} << 63);
					simdOp(v::XOR);
				}
			}
			simdOp(v::COMPARE64 + (least ? 2 : 3));
			simdOp(v::BITSELECT);
		}
	};
	for (uint32_t p = 0; p < count; ++p) {
		part(inst.a, p);
		localSet(temporary(ValType::V128, p));
	}
	for (; count > 1; count /= 2) {
		for (uint32_t p = 0; p < count / 2; ++p) {
			combine(temporary(ValType::V128, p), temporary(ValType::V128, p + count / 2));
			localSet(temporary(ValType::V128, p));
		}
	}
	const uint32_t whole = temporary(ValType::V128, 0), half = temporary(ValType::V128, 1);
	for (uint32_t bytes = std::min(16u, shape.bytes()) / 2; bytes >= size; bytes /= 2) {
		uint8_t moved[16];
		for (uint32_t i = 0; i < 16; ++i) {
			moved[i] = static_cast<uint8_t>((i + bytes) % 16);
		}
		localGet(whole);
		localGet(whole);
		shuffle(moved);
		localSet(half);
		combine(whole, half);
		localSet(whole);
	}
	localGet(whole);
	laneOf(shape.elem, 0);
}

// ---- the operations
// ----------------------------------------------------------------------------------------------------

void VectorWriter::push(Ref ref) {
	if (const Shape shape = shapeOf(ref); shape.isMask()) {
		mask(ref, maskWidth(shape.lanes), 0);
		return;
	}
	for (uint32_t p = 0; p < partsOfShape(shapeOf(ref)); ++p) {
		part(ref, p);
	}
}
void VectorWriter::pushFor(Ref ref, uint32_t id) {
	const Shape shape = shapeOf(ref);
	for (uint32_t p = 0; p < partsOf(id); ++p) {
		if (shape.isMask()) {
			mask(ref, maskBytes_[id], p);
		} else {
			part(ref, p);
		}
	}
}
void VectorWriter::set(uint32_t first, uint32_t parts) {
	for (uint32_t p = parts; p-- > 0;) {
		localSet(first + p);
	}
}

void VectorWriter::write(uint32_t id, uint32_t result) {
	const nir::Inst& inst = insts_[id];
	const Shape shape = simd::shapeOf(static_cast<TypeId>(inst.type)).value_or(Shape {});
	const auto which = simd::vopOf(inst.op);
	const auto each = [&](const Push& write) {
		// all parts are read before one is written: the result may be in the locals of an operand
		const uint32_t parts = partsOf(id);
		for (uint32_t p = 0; p < parts; ++p) {
			write(p);
		}
		set(result, parts);
	};
	switch (which) {
	case VOp::Splat:
		if (nir::isConstRef(inst.a)) {
			const uint64_t value = m_.consts.record(inst.a).bits;
			each([&](uint32_t) {
				shape.isMask() ? repeated(TypeId::I64, value != 0 ? ~uint64_t {0} : 0) : repeated(shape.elem, value);
			});
			return;
		}
		each([&](uint32_t) {
			if (shape.isMask()) {
				i32(0);
				host_.value(inst.a);
				op(op::I32_SUB);
				splat(TypeId::I32);
			} else {
				host_.value(inst.a);
				splat(shape.elem);
			}
		});
		return;
	case VOp::Step:
		each([&](uint32_t p) { step(inst, shape, p); });
		return;
	case VOp::Mul:
		if (const auto factors = extendedFactors(inst)) {
			each([&](uint32_t p) {
				for (const Ref ref : {factors->a, factors->b}) {
					const Shape from = shapeOf(ref);
					resize(nir::sizeOf(from.elem), 4, p / 2, partsOfShape(from), factors->isSigned, false,
					       [&](uint32_t q) { part(ref, q); });
				}
				simdOp(v::EXTMUL_LOW_I32 + p % 2 + (factors->isSigned ? 0 : 2));
			});
			return;
		}
		if (shape.elem == TypeId::I8) {
			// the low bytes of the products of the lower and the upper lanes
			each([&](uint32_t p) {
				for (const uint32_t half : {uint32_t {v::EXTMUL_LOW_I8}, v::EXTMUL_LOW_I8 + 1}) {
					part(inst.a, p);
					part(inst.b, p);
					simdOp(half);
				}
				simdOp(v::SHUFFLE);
				for (uint8_t byte = 0; byte < 32; byte += 2) {
					op(byte);
				}
			});
			return;
		}
		each([&](uint32_t p) { binary(inst, shape, p); });
		return;
	case VOp::BAnd:
	case VOp::BOr:
	case VOp::BXor:
		if (shape.isMask()) {
			each([&](uint32_t p) {
				mask(inst.a, maskBytes_[id], p);
				mask(inst.b, maskBytes_[id], p);
				simdOp(which == VOp::BAnd ? v::AND : which == VOp::BOr ? v::OR : v::XOR);
			});
			return;
		}
		[[fallthrough]];
	case VOp::Add:
	case VOp::Sub:
	case VOp::Div:
	case VOp::Min:
	case VOp::Max:
		each([&](uint32_t p) { binary(inst, shape, p); });
		return;
	case VOp::Shl:
	case VOp::Shr:
		each([&](uint32_t p) { shift(inst, shape, p); });
		return;
	case VOp::FNeg:
		each([&](uint32_t p) {
			part(inst.a, p);
			simdOp((shape.elem == TypeId::F32 ? v::FLOATS32 : v::FLOATS64) + v::FNEG);
		});
		return;
	case VOp::BNot:
		each([&](uint32_t p) {
			if (shape.isMask()) {
				mask(inst.a, maskBytes_[id], p);
			} else {
				part(inst.a, p);
			}
			simdOp(v::NOT);
		});
		return;
	case VOp::Cmp: {
		// a vector of less than 16 bytes gives lanes of the least width
		const Shape operands = shapeOf(inst.a);
		const uint32_t size = nir::sizeOf(operands.elem);
		each([&](uint32_t p) {
			resize(size, maskBytes_[id], p, partsOfShape(operands), true, true, [&](uint32_t q) { compare(inst, q); });
		});
		return;
	}
	case VOp::Select:
		each([&](uint32_t p) {
			part(inst.b, p);
			if (const auto* load = definition(inst.b);
			    load != nullptr && isZero(inst.c) && simd::vopOf(load->op) == VOp::LoadMasked && load->b == inst.a) {
				return; // the lanes that are off are 0 already
			}
			if (isZero(inst.c)) {
				mask(inst.a, nir::sizeOf(shape.elem), p);
				simdOp(v::AND);
				return;
			}
			part(inst.c, p);
			mask(inst.a, nir::sizeOf(shape.elem), p);
			simdOp(v::BITSELECT);
		});
		return;
	case VOp::Shuffle:
		each([&](uint32_t p) { shuffleLanes(inst, shape, p); });
		return;
	case VOp::Cast:
		each([&](uint32_t p) { cast(inst, shape, p); });
		return;
	case VOp::Load:
		each([&](uint32_t p) { loadPart(inst.a, shape, p); });
		return;
	case VOp::LoadMasked:
		loadMasked(inst, shape, result);
		return;
	case VOp::Store:
		for (uint32_t p = 0; p < partsOfShape(shapeOf(inst.b)); ++p) {
			storePart(inst.a, shapeOf(inst.b), p, [&] { part(inst.b, p); });
		}
		return;
	case VOp::StoreMasked:
		storeMasked(inst);
		return;
	case VOp::StorePacked:
		storePacked(inst);
		return;
	case VOp::Gather:
		gather(inst, shape, result);
		return;
	case VOp::Count:
		bits(inst.a);
		op(op::I32_CLZ + op::POPCNT);
		op(op::I64_EXTEND_I32_U);
		return;
	case VOp::Any:
		mask(inst.a, maskWidth(shapeOf(inst.a).lanes), 0);
		simdOp(v::ANY_TRUE);
		return;
	case VOp::Reduce:
		reduce(inst);
		return;
	case VOp::Extract: {
		const Shape from = shapeOf(inst.a);
		if (from.isMask()) {
			bits(inst.a);
			i32(inst.b);
			op(op::I32_CLZ + op::SHR_U);
			i32(1);
			op(op::I32_AND);
		} else {
			part(inst.a, inst.b / lanesPerPart(from));
			laneOf(from.elem, inst.b % lanesPerPart(from));
		}
		return;
	}
	case VOp::Insert:
		each([&](uint32_t p) {
			part(inst.a, p);
			if (inst.c / lanesPerPart(shape) == p) {
				host_.value(inst.b);
				replaceLane(shape.elem, inst.c % lanesPerPart(shape));
			}
		});
		return;
	case VOp::End:
		return;
	default:
		broken("a vector operation that has to be expanded");
	}
}

} // namespace nautilus::wasm::detail

#else

namespace nautilus::wasm::detail {

VectorWriter::VectorWriter(const nir::Module&, Bytes&, Host, Memory) {
}
void VectorWriter::begin(std::span<const nir::Inst>) {
}
bool VectorWriter::isVector(nir::TypeId) {
	return false;
}
uint32_t VectorWriter::partsOf(nir::TypeId) {
	return 0;
}
uint32_t VectorWriter::partsOf(uint32_t) const {
	return 0;
}
bool VectorWriter::writes(uint16_t) {
	return false;
}
bool VectorWriter::writesMemory(uint16_t) {
	return false;
}
void VectorWriter::forEachScalar(const nir::Inst&, const std::function<void(nir::Ref, bool, bool)>&) const {
}
uint32_t VectorWriter::memoryBytes(nir::TypeId) {
	return 0;
}
uint16_t VectorWriter::loadOperation() {
	return 0;
}
uint16_t VectorWriter::storeOperation() {
	return 0;
}
uint16_t VectorWriter::splatOperation() {
	return 0;
}
std::optional<VectorWriter::ExtendedFactors> VectorWriter::extendedFactors(const nir::Inst&) const {
	return std::nullopt;
}
void VectorWriter::write(uint32_t, uint32_t) {
}
void VectorWriter::push(nir::Ref) {
}
void VectorWriter::pushFor(nir::Ref, uint32_t) {
}
void VectorWriter::set(uint32_t, uint32_t) {
}

} // namespace nautilus::wasm::detail
#endif
