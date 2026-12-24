#include "nautilus/extensions/VectorOps.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Module.hpp"
#include <algorithm>
#include <array>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>

namespace nautilus::ext {

namespace {

using namespace vec;
using nir::Inst;
using nir::Module;
using nir::Ref;
using nir::TypeId;

/// The type of operand `r` of the module's instruction `inst`; the verifier has checked that it refers to a value.
TypeId operandType(const Module& m, const Inst& inst, Ref r) {
	if (r == nir::NONE || (nir::isConstRef(r) && nir::constIndexOf(r) >= m.consts.size())) {
		return TypeId::Void;
	}
	if (nir::isConstRef(r)) {
		return static_cast<TypeId>(m.consts.record(r).type);
	}
	const auto position = static_cast<uint32_t>(&inst - m.insts.data());
	const auto f = std::upper_bound(m.functions.begin(), m.functions.end(), position,
	                                [](uint32_t at, const nir::FunctionRecord& fn) { return at < fn.firstInst; });
	const auto& fn = *std::prev(f);
	return r < fn.instCount ? static_cast<TypeId>(m.insts[fn.firstInst + r].type) : TypeId::Void;
}

constexpr const char* PLAIN = "operands and result must be vectors of the same shape";

/// Checks an instruction whose shape and operand count the core verifier has accepted.
std::string check(VOp op, const Module& m, const Inst& inst) {
	const auto result = shapeOf(static_cast<TypeId>(inst.type));
	const auto type = [&](Ref r) {
		return operandType(m, inst, r);
	};
	const auto shape = [&](Ref r) {
		return shapeOf(type(r)).value_or(Shape {});
	};
	const auto isVector = [](const Shape& s) {
		return s.lanes != 0 && !s.isMask();
	};
	const auto isMaskOf = [&](Ref r, uint32_t lanes) {
		return type(r) == maskOf(lanes);
	};
	uint8_t allowedFlags = 0;
	switch (op) {
	case VOp::Shr:
	case VOp::Scatter:
	case VOp::StorePacked:
		allowedFlags = 1;
		break;
	case VOp::Cmp:
	case VOp::Cast:
		allowedFlags = 15;
		break;
	case VOp::Reduce:
		allowedFlags = 7;
		break;
	default:
		break;
	}
	if ((inst.flags & ~allowedFlags) != 0) {
		return "reserved flag bits are set";
	}
	switch (op) {
	case VOp::Splat:
		return result && type(inst.a) == result->elem ? "" : "the result must be a vector of the operand's type";
	case VOp::Step:
		return result && nir::isInteger(result->elem) && type(inst.a) == result->elem
		           ? ""
		           : "the result must be a vector of the operand's integer type";
	case VOp::Add:
	case VOp::Sub:
	case VOp::Mul:
		return result && isVector(*result) && shape(inst.a) == *result && shape(inst.b) == *result ? "" : PLAIN;
	case VOp::Div:
		return result && nir::isFloat(result->elem) && shape(inst.a) == *result && shape(inst.b) == *result
		           ? ""
		           : "operands and result must be float vectors of the same shape";
	case VOp::BAnd:
	case VOp::BOr:
	case VOp::BXor:
		return result && !nir::isFloat(result->elem) && shape(inst.a) == *result && shape(inst.b) == *result
		           ? ""
		           : "operands and result must be integer vectors or masks of the same shape";
	case VOp::Shl:
	case VOp::Shr:
		return result && nir::isInteger(result->elem) && shape(inst.a) == *result && shape(inst.b) == *result
		           ? ""
		           : "operands and result must be integer vectors of the same shape";
	case VOp::FNeg:
		return result && nir::isFloat(result->elem) && shape(inst.a) == *result ? "" : "the operand must be of floats";
	case VOp::BNot:
		return result && !nir::isFloat(result->elem) && shape(inst.a) == *result
		           ? ""
		           : "the operand must be an integer vector or a mask";
	case VOp::Cmp: {
		const auto a = shape(inst.a);
		if ((inst.flags & 7) > 5 || ((inst.flags & 8) != 0 && (nir::isFloat(a.elem) || (inst.flags & 7) < 2))) {
			return "invalid predicate";
		}
		return isVector(a) && shape(inst.b) == a && result && *result == Shape {TypeId::Bool, a.lanes}
		           ? ""
		           : "the operands must have one shape and the result must be a mask of their lanes";
	}
	case VOp::Select:
		return result && isVector(*result) && isMaskOf(inst.a, result->lanes) && shape(inst.b) == *result &&
		               shape(inst.c) == *result
		           ? ""
		           : "takes a mask and two vectors of the result's shape";
	case VOp::Cast: {
		const auto a = shape(inst.a);
		if (!isVector(a) || !result || !isVector(*result) || result->lanes != a.lanes) {
			return "operand and result must be vectors with the same number of lanes";
		}
		const auto from = a.elem, to = result->elem;
		const bool ints = nir::isInteger(from) && nir::isInteger(to);
		const auto fromSize = nir::sizeOf(from), toSize = nir::sizeOf(to);
		bool ok = false;
		switch (inst.flags & 15) {
		case 0: // sext
		case 1: // zext
			ok = ints && toSize > fromSize;
			break;
		case 2: // trunc
			ok = ints && toSize < fromSize;
			break;
		case 3: // sitofp
		case 4: // uitofp
			ok = nir::isInteger(from) && nir::isFloat(to);
			break;
		case 5: // fptosi
		case 6: // fptoui
			ok = nir::isFloat(from) && nir::isInteger(to);
			break;
		case 7: // fpext
			ok = from == TypeId::F32 && to == TypeId::F64;
			break;
		case 8: // fptrunc
			ok = from == TypeId::F64 && to == TypeId::F32;
			break;
		case 9: // bitcast
			ok = nir::isInteger(from) != nir::isInteger(to) && toSize == fromSize;
			break;
		default:
			break;
		}
		return ok ? "" : "invalid cast kind for these element types";
	}
	case VOp::Load:
	case VOp::LoadMasked:
		if (!result || !isVector(*result) || type(inst.a) != TypeId::Ptr) {
			return "loads a vector from a ptr";
		}
		return op == VOp::Load || isMaskOf(inst.b, result->lanes) ? "" : "the mask must have the lanes of the result";
	case VOp::Store:
	case VOp::StoreMasked:
	case VOp::StorePacked: {
		const auto b = shape(inst.b);
		if (type(inst.a) != TypeId::Ptr || !isVector(b)) {
			return "stores a vector to a ptr";
		}
		return op == VOp::Store || isMaskOf(inst.c, b.lanes) ? "" : "the mask must have the lanes of the vector";
	}
	case VOp::Gather:
		return result && isVector(*result) && type(inst.a) == TypeId::Ptr &&
		               shape(inst.b) == Shape {TypeId::I64, result->lanes} && isMaskOf(inst.c, result->lanes)
		           ? ""
		           : "takes a ptr, i64 offsets and a mask with the lanes of the result";
	case VOp::Scatter: {
		if (uint64_t(inst.c) + 5 > m.extra.size() || m.extra[inst.c] != 4) {
			return ""; // the core verifier has reported the payload
		}
		const uint32_t* list = m.extra.data() + inst.c + 1;
		const auto v = shape(list[2]);
		return type(list[0]) == TypeId::Ptr && isVector(v) && shape(list[1]) == Shape {TypeId::I64, v.lanes} &&
		               isMaskOf(list[3], v.lanes)
		           ? ""
		           : "takes a ptr, i64 offsets, a vector and a mask with the same number of lanes";
	}
	case VOp::Count:
	case VOp::Any:
		return shape(inst.a).isMask() ? "" : "the operand must be a mask";
	case VOp::Reduce: {
		const auto a = shape(inst.a);
		return (inst.flags & 7) <= 4 && nir::isInteger(a.elem) && static_cast<TypeId>(inst.type) == a.elem
		           ? ""
		           : "reduces an integer vector to its element type";
	}
	case VOp::Extract: {
		const auto a = shape(inst.a);
		return inst.b < a.lanes && static_cast<TypeId>(inst.type) == a.elem ? ""
		                                                                    : "the lane or the result type is wrong";
	}
	case VOp::Insert:
		return result && shape(inst.a) == *result && type(inst.b) == result->elem && inst.c < result->lanes
		           ? ""
		           : "the lane or an operand type is wrong";
	default:
		return "";
	}
}

} // namespace

/// Called by the registry's constructor before anything else is registered: vec::typeOf and vec::opcodeOf rely on it.
void registerVectorExtensions(const std::function<uint8_t(TypeInfo)>& type,
                              const std::function<uint16_t(ExtOpInfo)>& op) {
	for (uint32_t i = 0; i < TYPE_COUNT; ++i) {
		const auto id = static_cast<TypeId>(static_cast<uint32_t>(TypeId::FirstExtension) + i);
		const auto shape = *shapeOf(id);
		constexpr std::array<const char*, 9> NAMES {"void", "bool", "i8", "i16", "i32", "i64", "f32", "f64", "ptr"};
		TypeInfo info;
		info.name = shape.isMask() ? "core.mask<" + std::to_string(shape.lanes) + ">"
		                           : std::string("core.vec<") + NAMES[static_cast<size_t>(shape.elem)] + "," +
		                                 std::to_string(shape.lanes) + ">";
		info.size = static_cast<uint16_t>(shape.bytes());
		info.align = static_cast<uint16_t>(nir::sizeOf(shape.elem));
		info.regClass = RegClass::Vector;
		if (type(std::move(info)) != static_cast<uint8_t>(id)) {
			throw std::logic_error("the core's vector types must be registered first");
		}
	}
	struct Row {
		VOp op;
		const char* name;
		FieldKind a, b, c;
		TypeId result;
		uint8_t traits;
		EffectClass effects;
	};
	constexpr auto U = FieldKind::Unused, V = FieldKind::Value, I = FieldKind::Imm;
	constexpr auto ANY = Signature::ANY_RESULT, NOTHING = TypeId::Void;
	constexpr uint8_t P = TraitPure, PC = TraitPure | TraitCommutative;
	constexpr auto NO = EffectClass::None, RD = EffectClass::Read, WR = EffectClass::Write;
	const std::array<Row, OP_COUNT> rows {{
	    {VOp::Splat, "core.vsplat", V, U, U, ANY, P, NO},
	    {VOp::Step, "core.vstep", V, I, U, ANY, P, NO},
	    {VOp::Add, "core.vadd", V, V, U, ANY, PC, NO},
	    {VOp::Sub, "core.vsub", V, V, U, ANY, P, NO},
	    {VOp::Mul, "core.vmul", V, V, U, ANY, PC, NO},
	    {VOp::Div, "core.vdiv", V, V, U, ANY, P, NO},
	    {VOp::BAnd, "core.vband", V, V, U, ANY, PC, NO},
	    {VOp::BOr, "core.vbor", V, V, U, ANY, PC, NO},
	    {VOp::BXor, "core.vbxor", V, V, U, ANY, PC, NO},
	    {VOp::Shl, "core.vshl", V, V, U, ANY, P, NO},
	    {VOp::Shr, "core.vshr", V, V, U, ANY, P, NO},
	    {VOp::FNeg, "core.vfneg", V, U, U, ANY, P, NO},
	    {VOp::BNot, "core.vbnot", V, U, U, ANY, P, NO},
	    {VOp::Cmp, "core.vcmp", V, V, U, ANY, P, NO},
	    {VOp::Select, "core.vselect", V, V, V, ANY, P, NO},
	    {VOp::Cast, "core.vcast", V, U, U, ANY, P, NO},
	    {VOp::Load, "core.vload", V, U, U, ANY, 0, RD},
	    {VOp::LoadMasked, "core.vload_masked", V, V, U, ANY, 0, RD},
	    {VOp::Store, "core.vstore", V, V, U, NOTHING, 0, WR},
	    {VOp::StoreMasked, "core.vstore_masked", V, V, V, NOTHING, 0, WR},
	    {VOp::StorePacked, "core.vstore_packed", V, V, V, NOTHING, 0, WR},
	    {VOp::Gather, "core.vgather", V, V, V, ANY, 0, RD},
	    {VOp::Scatter, "core.vscatter", U, U, FieldKind::List, NOTHING, 0, EffectClass::ReadWrite},
	    {VOp::Count, "core.vcount", V, U, U, TypeId::I64, P, NO},
	    {VOp::Any, "core.vany", V, U, U, TypeId::Bool, P, NO},
	    {VOp::Reduce, "core.vreduce", V, U, U, ANY, P, NO},
	    {VOp::Extract, "core.vextract", V, I, U, ANY, P, NO},
	    {VOp::Insert, "core.vinsert", V, V, I, ANY, P, NO},
	    {VOp::End, "core.vend", U, U, U, NOTHING, 0, EffectClass::ReadWrite},
	}};
	for (const auto& row : rows) {
		ExtOpInfo info;
		info.name = row.name;
		info.shape.a = row.a;
		info.shape.b = row.b;
		info.shape.c = row.c;
		if (row.op == VOp::Scatter) {
			info.shape.prefix.assign(4, WordKind::Value);
			info.sig.operands = 4;
		} else {
			info.sig.operands = static_cast<uint8_t>((row.a == V) + (row.b == V) + (row.c == V));
		}
		info.sig.result = row.result;
		info.traits = row.traits;
		info.effects = row.effects;
		info.unsignedFlags = row.op == VOp::Shr ? 1 : row.op == VOp::Cmp ? 8 : 0;
		info.hasExpansion = true; // passes/LegalizeVectors.cpp
		info.verify = [which = row.op](const Module& m, const Inst& inst) {
			return check(which, m, inst);
		};
		if (op(std::move(info)) != opcodeOf(row.op)) {
			throw std::logic_error("the core's vector operations must be registered first");
		}
	}
}

} // namespace nautilus::ext
