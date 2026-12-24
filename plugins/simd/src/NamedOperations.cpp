#include "NamedOperations.hpp"
#include "VectorRecorder.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::simd {
namespace {

using nir::TypeId;
using tracing::Op;
using Ref = VectorRecorder::Ref;
using Operands = std::span<const Ref>;
using Binary = VectorRecorder::Binary;
using Compare = VectorRecorder::Compare;
using Reduce = VectorRecorder::Reduce;

Ref constant(const VectorRecorder& r, int32_t value) {
	return r.tracer.traceConstant(Type::i32, tracing::createConstLiteral(value));
}

Type scalarType(TypeId elem) {
	return elem == TypeId::F32   ? Type::f32
	       : elem == TypeId::F64 ? Type::f64
	       : elem == TypeId::I32 ? Type::i32
	                             : Type::i64;
}

/// The address of `bytes` behind `base`, an `i64`.
Ref behind(const VectorRecorder& r, const Ref& base, const Ref& bytes) {
	return r.tracer.traceBinaryOp(Op::ADD, Type::ptr, base, bytes);
}

/// The address of a lane in memory. The index is taken modulo the number of lanes.
Ref laneAt(const VectorRecorder& r, const Ref& slot, const Ref& index) {
	const Ref last = constant(r, static_cast<int32_t>(r.lanes - 1));
	const Ref lane = r.tracer.traceBinaryOp(Op::BAND, Type::i32, index, last);
	const Ref wide = r.tracer.traceUnaryOp(Op::CAST, Type::i64, lane);
	const Ref size = r.tracer.traceConstant(Type::i64, tracing::createConstLiteral(int64_t {nir::sizeOf(r.elem)}));
	return behind(r, slot, r.tracer.traceBinaryOp(Op::MUL, Type::i64, wide, size));
}

Ref extract(const VectorRecorder& r, Operands in) {
	const Ref slot = r.spilled(in[0]);
	return r.tracer.traceUnaryOp(Op::LOAD, scalarType(r.elem), laneAt(r, slot, in[1]));
}

Ref insert(const VectorRecorder& r, Operands in) {
	const Ref slot = r.spilled(in[0]);
	r.tracer.traceBinaryOp(Op::STORE, Type::v, laneAt(r, slot, in[2]), in[1]);
	return r.load(slot);
}

/// The indices are lanes of integers as wide as the elements. If they are constant, which is what CPUs are fast at,
/// they become a part of the instruction, else the lanes are read from memory. They are taken modulo twice the lanes.
Ref shuffle(const VectorRecorder& r, Operands in) {
	const uint32_t size = nir::sizeOf(r.elem), last = 2 * r.lanes - 1;
	const auto bytes = r.tracer.bytesOfConstant(in[2]);
	if (!bytes.empty()) {
		std::vector<uint32_t> from(r.lanes);
		for (uint32_t k = 0; k < r.lanes; ++k) {
			// (the low half says which lane it is, on the little-endian CPUs that there are backends for)
			std::memcpy(&from[k], bytes.data() + size_t {k} * size, sizeof(uint32_t));
			from[k] &= last;
		}
		return r.shuffle(in[0], in[1], from);
	}
	const Ref slot = r.tracer.traceAlloca(size_t {2} * r.lanes * size, 16);
	const Ref half = r.tracer.traceConstant(Type::i64, tracing::createConstLiteral(int64_t {r.lanes} * size));
	r.store(slot, in[0]);
	r.store(behind(r, slot, half), in[1]);
	Ref positions = r.emit(VOp::BAnd, r.integers(), {in[2], r.splatBits(last)});
	if (size == 8) {
		positions = r.emit(VOp::Shl, r.integers(), {positions, r.splatBits(3)}); // offsets in bytes
	}
	return r.emit(VOp::Gather, r.vectorType(), {slot, positions, r.all()});
}

/// The division of the core, lane by lane, with its checks: it may throw.
Ref divided(const VectorRecorder& r, Operands in) {
	Ref result = in[0];
	for (uint32_t lane = 0; lane < r.lanes; ++lane) {
		const Ref left = r.extract(in[0], lane);
		const Ref right = r.extract(in[1], lane);
		const Ref quotient = r.tracer.traceBinaryOp(Op::DIV, scalarType(r.elem), left, right);
		result = r.insert(result, quotient, lane);
	}
	return result;
}

void registerShape(TypeId elem, const char* elemName, uint32_t lanes) {
	const auto vec = typeOf(elem, lanes);
	const bool isFloat = elem == TypeId::F32 || elem == TypeId::F64;
	const auto integers = typeOf(nir::sizeOf(elem) == 4 ? TypeId::I32 : TypeId::I64, lanes);
	const auto suffix = std::string("_") + elemName + "x" + std::to_string(lanes);
	const auto add = [&](const std::string& name, TypeId result, std::vector<TypeId> operands, auto body,
	                     bool mayThrow = false) {
		ext::ComposedOpInfo info;
		info.name = "simd." + name + suffix;
		info.result = result;
		info.operandTypes = std::move(operands);
		info.mayThrow = mayThrow;
		info.record = [elem, lanes, body](tracing::TracingInterface& tracer, Operands in) -> Ref {
			return body(VectorRecorder {tracer, elem, lanes, false}, in);
		};
		ext::ExtensionRegistry::instance().registerComposedOp(std::move(info));
	};
	const auto binary = [&](const char* name, Binary op) {
		add(name, vec, {vec, vec}, [op](const VectorRecorder& r, Operands in) { return r.binary(op, in[0], in[1]); });
	};
	const auto compare = [&](const char* name, Compare how) {
		add(name, vec, {vec, vec},
		    [how](const VectorRecorder& r, Operands in) { return r.compare(how, in[0], in[1]); });
	};
	const auto reduce = [&](const char* name, Reduce how) {
		add(name, elem, {vec}, [how](const VectorRecorder& r, Operands in) { return r.reduce(how, in[0]); });
	};
	constexpr auto PTR = TypeId::Ptr, I32 = TypeId::I32, VOID = TypeId::Void;

	add("load", vec, {PTR}, [](const VectorRecorder& r, Operands in) { return r.load(in[0]); });
	add("store", VOID, {PTR, vec}, [](const VectorRecorder& r, Operands in) {
		r.store(in[0], in[1]);
		return Ref {};
	});
	add("broadcast", vec, {elem}, [](const VectorRecorder& r, Operands in) { return r.broadcast(in[0]); });
	add("gather", vec, {PTR, PTR}, [](const VectorRecorder& r, Operands in) { return r.gather(in[0], in[1]); });
	add("scatter", VOID, {PTR, PTR, vec}, [](const VectorRecorder& r, Operands in) {
		r.scatter(in[0], in[1], in[2]);
		return Ref {};
	});
	add("compress_store", I32, {PTR, vec, vec}, [](const VectorRecorder& r, Operands in) -> Ref {
		return r.tracer.traceUnaryOp(Op::CAST, Type::i32, r.compressStore(in[0], in[1], in[2]));
	});
	add("extract", elem, {vec, I32}, extract);
	add("insert", vec, {vec, elem, I32}, insert);
	add("shuffle", vec, {vec, vec, integers}, shuffle);

	binary("add", Binary::Add);
	binary("sub", Binary::Sub);
	binary("mul", Binary::Mul);
	binary("min", Binary::Min);
	binary("max", Binary::Max);
	binary("and", Binary::And);
	binary("or", Binary::Or);
	binary("xor", Binary::Xor);
	if (isFloat) {
		binary("div", Binary::Div);
		add("fma", vec, {vec, vec, vec},
		    [](const VectorRecorder& r, Operands in) { return r.fma(in[0], in[1], in[2]); });
	} else {
		binary("shl", Binary::Shl);
		binary("shr", Binary::Shr);
		binary("lshr", Binary::ShrLogical);
		add("div", vec, {vec, vec}, divided, true);
	}
	add("abs", vec, {vec}, [](const VectorRecorder& r, Operands in) { return r.abs(in[0]); });
	add("neg", vec, {vec}, [](const VectorRecorder& r, Operands in) { return r.negated(in[0]); });

	compare("eq", Compare::Eq);
	compare("ne", Compare::Ne);
	compare("lt", Compare::Lt);
	compare("le", Compare::Le);
	compare("gt", Compare::Gt);
	compare("ge", Compare::Ge);
	add("blend", vec, {vec, vec, vec},
	    [](const VectorRecorder& r, Operands in) { return r.blend(in[0], in[1], in[2]); });

	reduce("reduce_add", Reduce::Add);
	reduce("reduce_min", Reduce::Min);
	reduce("reduce_max", Reduce::Max);
}

} // namespace

void registerNamedOperations() {
	for (const uint32_t bytes : {16u, 32u, 64u}) {
		registerShape(TypeId::F32, "f32", bytes / 4);
		registerShape(TypeId::F64, "f64", bytes / 8);
		registerShape(TypeId::I32, "i32", bytes / 4);
		registerShape(TypeId::I64, "i64", bytes / 8);
	}
}

} // namespace nautilus::simd
