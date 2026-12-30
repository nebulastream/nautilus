#include "vector/VectorOps.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/passes/Legalization.hpp"
#include "vector/VectorPasses.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <stdexcept>
#include <string>

namespace nautilus::simd {

namespace detail {
uint32_t firstType = UNREGISTERED, firstOp = UNREGISTERED;
} // namespace detail

namespace {

using namespace ext;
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
	const auto isPositions = [](const Shape& s, uint32_t lanes) {
		return s == Shape {TypeId::I64, lanes} || s == Shape {TypeId::I32, lanes};
	};
	uint8_t allowedFlags = 0;
	switch (op) {
	case VOp::Shr:
	case VOp::Min:
	case VOp::Max:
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
	case VOp::Fma:
		return result && nir::isFloat(result->elem) && shape(inst.a) == *result && shape(inst.b) == *result &&
		               shape(inst.c) == *result
		           ? ""
		           : "operands and result must be float vectors of the same shape";
	case VOp::Min:
	case VOp::Max:
		if (inst.flags != 0 && result && nir::isFloat(result->elem)) {
			return "floats have no unsigned order";
		}
		return result && isVector(*result) && shape(inst.a) == *result && shape(inst.b) == *result ? "" : PLAIN;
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
		if (nir::cmpPredicate(inst.flags) > nir::CMP_GE ||
		    (nir::cmpIsUnsigned(inst.flags) && (nir::isFloat(a.elem) || nir::cmpPredicate(inst.flags) < nir::CMP_LT))) {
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
	case VOp::Shuffle: {
		if (!result || !isVector(*result) || shape(inst.a) != *result || shape(inst.b) != *result) {
			return PLAIN;
		}
		if (inst.c >= m.extra.size() || uint64_t(inst.c) + 1 + m.extra[inst.c] > m.extra.size()) {
			return ""; // the core verifier has reported the payload
		}
		const auto lanes = std::span(m.extra).subspan(inst.c + 1, m.extra[inst.c]);
		return lanes.size() == result->lanes &&
		               std::all_of(lanes.begin(), lanes.end(), [&](uint32_t k) { return k < 2 * result->lanes; })
		           ? ""
		           : "names a lane of the two operands for each lane of the result";
	}
	case VOp::Cast: {
		const auto a = shape(inst.a);
		if (a.isMask() && result && nir::isInteger(result->elem) && result->lanes == a.lanes) {
			return inst.flags == 0 ? "" : "invalid cast kind for a mask";
		}
		if (!isVector(a) || !result || !isVector(*result) || result->lanes != a.lanes) {
			return "operand and result must be vectors with the same number of lanes";
		}
		const auto from = a.elem, to = result->elem;
		const bool ints = nir::isInteger(from) && nir::isInteger(to);
		const auto fromSize = nir::sizeOf(from), toSize = nir::sizeOf(to);
		bool ok = false;
		switch (nir::castKind(inst.flags)) {
		case nir::CastKind::Sext:
		case nir::CastKind::Zext:
			ok = ints && toSize > fromSize;
			break;
		case nir::CastKind::Trunc:
			ok = ints && toSize < fromSize;
			break;
		case nir::CastKind::SiToFp:
		case nir::CastKind::UiToFp:
			ok = nir::isInteger(from) && nir::isFloat(to);
			break;
		case nir::CastKind::FpToSi:
		case nir::CastKind::FpToUi:
			ok = nir::isFloat(from) && nir::isInteger(to);
			break;
		case nir::CastKind::FpExt:
			ok = from == TypeId::F32 && to == TypeId::F64;
			break;
		case nir::CastKind::FpTrunc:
			ok = from == TypeId::F64 && to == TypeId::F32;
			break;
		case nir::CastKind::Bitcast:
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
		               isPositions(shape(inst.b), result->lanes) && isMaskOf(inst.c, result->lanes)
		           ? ""
		           : "takes a ptr, i64 offsets or i32 indices and a mask with the lanes of the result";
	case VOp::Scatter: {
		if (uint64_t(inst.c) + 5 > m.extra.size() || m.extra[inst.c] != 4) {
			return ""; // the core verifier has reported the payload
		}
		const uint32_t* list = m.extra.data() + inst.c + 1;
		const auto v = shape(list[2]);
		return type(list[0]) == TypeId::Ptr && isVector(v) && isPositions(shape(list[1]), v.lanes) &&
		               isMaskOf(list[3], v.lanes)
		           ? ""
		           : "takes a ptr, i64 offsets or i32 indices, a vector and a mask with the same number of lanes";
	}
	case VOp::Count:
	case VOp::Any:
		return shape(inst.a).isMask() ? "" : "the operand must be a mask";
	case VOp::Reduce: {
		const auto a = shape(inst.a);
		return isVector(a) && inst.flags <= (nir::isFloat(a.elem) ? 2 : 4) && static_cast<TypeId>(inst.type) == a.elem
		           ? ""
		           : "reduces a vector to its element type; floats have no unsigned order";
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

std::optional<Module> runInEnvironment(passes::Pass& pass, const Module& in, const PassEnvironment& environment) {
	passes::PassContext context {environment.options};
	context.notes = environment.notes;
	auto result = pass.run(in, context);
	if (environment.changes != nullptr) {
		*environment.changes += context.changes;
	}
	return result;
}

void registerTypes(ExtensionRegistry& registry) {
	for (uint32_t i = 0; i < TYPE_COUNT; ++i) {
		const Shape shape {detail::ELEMS[i % detail::KINDS], 2u << (i / detail::KINDS)};
		constexpr std::array<const char*, 9> NAMES {"void", "bool", "i8", "i16", "i32", "i64", "f32", "f64", "ptr"};
		TypeInfo info;
		info.name = shape.isMask() ? "simd.mask<" + std::to_string(shape.lanes) + ">"
		                           : std::string("simd.vec<") + NAMES[static_cast<size_t>(shape.elem)] + "," +
		                                 std::to_string(shape.lanes) + ">";
		info.size = static_cast<uint16_t>(shape.bytes());
		info.align = shape.isMask() ? uint16_t {1} : info.size;
		info.regClass = RegClass::Vector;
		const uint32_t id = registry.registerType(std::move(info));
		if (i == 0) {
			detail::firstType = id;
		} else if (id != detail::firstType + i) {
			throw std::logic_error("the types of the SIMD plugin must be registered in one go");
		}
	}
}

void registerOperations(ExtensionRegistry& registry) {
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
	    {VOp::Splat, "simd.splat", V, U, U, ANY, P, NO},
	    {VOp::Step, "simd.step", V, I, U, ANY, P, NO},
	    {VOp::Add, "simd.add", V, V, U, ANY, PC, NO},
	    {VOp::Sub, "simd.sub", V, V, U, ANY, P, NO},
	    {VOp::Mul, "simd.mul", V, V, U, ANY, PC, NO},
	    {VOp::Div, "simd.div", V, V, U, ANY, P, NO},
	    {VOp::Fma, "simd.fma", V, V, V, ANY, P, NO},
	    {VOp::Min, "simd.min", V, V, U, ANY, P, NO},
	    {VOp::Max, "simd.max", V, V, U, ANY, P, NO},
	    {VOp::BAnd, "simd.band", V, V, U, ANY, PC, NO},
	    {VOp::BOr, "simd.bor", V, V, U, ANY, PC, NO},
	    {VOp::BXor, "simd.bxor", V, V, U, ANY, PC, NO},
	    {VOp::Shl, "simd.shl", V, V, U, ANY, P, NO},
	    {VOp::Shr, "simd.shr", V, V, U, ANY, P, NO},
	    {VOp::FNeg, "simd.fneg", V, U, U, ANY, P, NO},
	    {VOp::BNot, "simd.bnot", V, U, U, ANY, P, NO},
	    {VOp::Cmp, "simd.cmp", V, V, U, ANY, P, NO},
	    {VOp::Select, "simd.select", V, V, V, ANY, P, NO},
	    {VOp::Shuffle, "simd.shuffle", V, V, FieldKind::List, ANY, P, NO},
	    {VOp::Cast, "simd.cast", V, U, U, ANY, P, NO},
	    {VOp::Load, "simd.load", V, U, U, ANY, P, RD},
	    {VOp::LoadMasked, "simd.load_masked", V, V, U, ANY, P, RD},
	    {VOp::Store, "simd.store", V, V, U, NOTHING, 0, WR},
	    {VOp::StoreMasked, "simd.store_masked", V, V, V, NOTHING, 0, WR},
	    {VOp::StorePacked, "simd.store_packed", V, V, V, NOTHING, 0, WR},
	    {VOp::Gather, "simd.gather", V, V, V, ANY, P, RD},
	    {VOp::Scatter, "simd.scatter", U, U, FieldKind::List, NOTHING, 0, EffectClass::ReadWrite},
	    {VOp::Count, "simd.count", V, U, U, TypeId::I64, P, NO},
	    {VOp::Any, "simd.any", V, U, U, TypeId::Bool, P, NO},
	    {VOp::Reduce, "simd.reduce", V, U, U, ANY, P, NO},
	    {VOp::Extract, "simd.extract", V, I, U, ANY, P, NO},
	    {VOp::Insert, "simd.insert", V, V, I, ANY, P, NO},
	    {VOp::End, "simd.end", U, U, U, NOTHING, TraitEndsExtensionValues, EffectClass::ReadWrite},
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
			if (row.op == VOp::Shuffle) {
				info.shape.group.assign(1, WordKind::Imm);
			}
		}
		info.sig.result = row.result;
		info.traits = row.traits;
		info.effects = row.effects;
		info.unsignedFlags = row.op == VOp::Shr ? 1 : row.op == VOp::Cmp ? 8 : 0;
		info.legalizedByPass = true; // LegalizeVectors.cpp
		info.verify = [which = row.op](const Module& m, const Inst& inst) {
			return check(which, m, inst);
		};
		const uint32_t opcode = registry.registerOp(std::move(info));
		if (row.op == VOp::Splat) {
			detail::firstOp = opcode;
		} else if (opcode != opcodeOf(row.op)) {
			throw std::logic_error("the operations of the SIMD plugin must be registered in one go");
		}
	}
}

/// a[k] = a[k] * a[n + k] + a[2 * n + k], rounded once.
void fmaLanes(auto* a, int64_t n) {
	for (int64_t k = 0; k < n; ++k) {
		a[k] = std::fma(a[k], a[n + k], a[2 * n + k]);
	}
}

/// What the expansion to scalars calls: the core has no operation that multiplies and adds with one rounding. One call
/// for all lanes, which are in memory: a call from the bytecode interpreter costs more than the stores and loads.
void registerIntrinsics(ExtensionRegistry& registry) {
	// (`registerIntrinsicFor` needs the library with the exception transport)
	const auto add = [&](const char* name, auto function) {
		registry.registerIntrinsic(
		    ext::detail::makeIntrinsic<true>(name, function,
		                                     nir::AttrNoOtherRead | nir::AttrNoOtherWrite | nir::AttrWillReturn),
		    Owner::Plugin);
	};
	add("simd.fma_f32", +[](float* lanes, int64_t n) { fmaLanes(lanes, n); });
	add("simd.fma_f64", +[](double* lanes, int64_t n) { fmaLanes(lanes, n); });
}

bool usesVectors(const Module& in) {
	const auto isVector = [](uint8_t type) {
		return shapeOf(static_cast<TypeId>(type)).has_value();
	};
	const auto constants = in.consts.records();
	return std::any_of(in.insts.begin(), in.insts.end(),
	                   [&](const Inst& inst) { return isVectorOp(inst.op) || isVector(inst.type); }) ||
	       std::any_of(constants.begin(), constants.end(), [&](const auto& c) { return isVector(c.type); });
}

/// Whether a branch of the module goes back, which every loop has, or a loop could come from another module with a
/// function that is inlined.
bool mayHaveLoops(const Module& in) {
	for (uint32_t f = 0; f < in.functions.size(); ++f) {
		const auto blocks = in.functionBlocks(f);
		const auto insts = in.functionInsts(f);
		for (uint32_t b = 0; b < blocks.size(); ++b) {
			const auto& last = insts[blocks[b].first + blocks[b].count - 1];
			if (static_cast<nir::Op>(last.op) == nir::Op::Br && last.a <= b) {
				return true;
			}
			if (static_cast<nir::Op>(last.op) == nir::Op::CondBr) {
				const uint32_t* list = in.extra.data() + last.c;
				if (last.b <= b || nir::condBrList(list).falseBlock() <= b) {
					return true;
				}
			}
		}
	}
	return std::any_of(in.callees.begin(), in.callees.end(), [](const nir::CalleeRecord& callee) {
		return callee.kind == static_cast<uint8_t>(nir::CalleeKind::Imported);
	});
}

void registerPasses(ExtensionRegistry& registry) {
	// with the option every loop is a candidate, without it the loops whose author asked for vector code
	const auto vectorizes = [](const Module& in, const engine::Options& options) {
		if (options.getOptionOrDefault("simd.vectorize", false)) {
			return mayHaveLoops(in);
		}
		return std::any_of(in.blocks.begin(), in.blocks.end(), [](const nir::BlockRecord& block) {
			return (block.loop & nir::LOOP_VECTORIZE_MASK) == nir::LOOP_VECTORIZE;
		});
	};
	PassInfo vectorize;
	vectorize.name = "simd.vectorize";
	vectorize.point = PassPoint::AfterInlining;
	vectorize.requirement = PassRequirement::Optional;
	vectorize.applies = vectorizes;
	vectorize.run = [](const Module& in, const PassEnvironment& environment) {
		const auto& options = environment.options;
		VectorizeConfig config;
		config.target = vectorTargetOf(environment.backend, options);
		config.everyLoop = options.getOptionOrDefault("simd.vectorize", false);
		config.noOverlap = options.getOptionOrDefault("simd.vectorize.noOverlap", false);
		config.groupUpdates = options.getOptionOrDefault("simd.vectorize.groupUpdates", false);
		return runInEnvironment(*makeVectorizePass(config), in, environment);
	};
	registry.registerPass(std::move(vectorize));

	PassInfo legalize;
	legalize.name = "simd.legalize";
	legalize.point = PassPoint::Legalization;
	legalize.requirement = PassRequirement::Required;
	legalize.applies = [vectorizes](const Module& in, const engine::Options& options) {
		// (every compile asks: the first scan is the fast one, and finds nothing in a module without extensions)
		return vectorizes(in, options) || (passes::usesExtensions(in) && usesVectors(in));
	};
	legalize.run = [](const Module& in, const PassEnvironment& environment) {
		const auto target = vectorTargetOf(environment.backend, environment.options);
		return runInEnvironment(*makeLegalizeVectorsPass(target), in, environment);
	};
	registry.registerPass(std::move(legalize));
}

} // namespace

void registerVectorExtensions() {
	static const bool once = [] {
		auto& registry = ExtensionRegistry::instance();
		registerTypes(registry);
		registerOperations(registry);
		registerIntrinsics(registry);
		registerPasses(registry);
		return true;
	}();
	static_cast<void>(once);
}

} // namespace nautilus::simd
