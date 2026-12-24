#pragma once

// The operations of the SIMD plugin in the reference evaluator of the tests (nautilus/test/common/NirEval.hpp).
// Including this file registers the plugin's types and operations and the evaluation of them.

#include "../../../../nautilus/test/common/NirEval.hpp"
#include "vector/VectorOps.hpp"
#include <array>
#include <bit>
#include <cmath>

namespace nautilus::nir::test {

/// The operations of 13-nir-spec.md §5.12, lane by lane.
inline void evaluateVectorOp(Evaluator::ExtensionCall& call) {
	using simd::VOp;
	using Lanes = Evaluator::Parts;
	const auto& inst = call.inst;
	const auto shapeOf = [&](Ref r) {
		return simd::shapeOf(call.typeOf(r)).value_or(simd::Shape {});
	};
	const auto get = [&](Ref r) {
		return call.scalar(r);
	};
	const auto canon = [](uint64_t v, TypeId t) {
		return semantics::canon(v, t);
	};
	const auto readMemory = &Evaluator::readMemory;
	const auto writeMemory = &Evaluator::writeMemory;
	const auto op = simd::vopOf(inst.op);
	const auto result = simd::shapeOf(call.type).value_or(simd::Shape {});
	const uint32_t* list = call.module.extra.data() + inst.c + 1; // scatter, shuffle
	const auto* info = ext::ExtensionRegistry::instance().op(inst.op);
	const auto operand = [&](ext::FieldKind kind, Ref r) {
		return kind == ext::FieldKind::Value && shapeOf(r).lanes != 0 ? call.parts(r) : Lanes {};
	};
	const Lanes a = operand(info->shape.a, inst.a), b = operand(info->shape.b, inst.b),
	            c = operand(info->shape.c, inst.c);
	Lanes& out = call.resultParts;
	const auto each = [&](auto&& f) {
		for (uint32_t k = 0; k < result.lanes; ++k) {
			out[k] = canon(f(k), result.elem);
		}
	};
	const auto binary = [&](Op core, uint8_t flags = 0) {
		each([&](uint32_t k) { return *semantics::evalBinary(core, flags, result.elem, a[k], b[k]); });
	};
	// b < a ? b : a, or a < b ? b : a
	const auto joined = [&](bool smaller, bool isUnsigned, uint64_t x, uint64_t y, TypeId t) {
		const auto less = static_cast<uint8_t>(isUnsigned ? 2 | 8 : 2);
		return (smaller ? semantics::evalCompare(less, y, x, t) : semantics::evalCompare(less, x, y, t)) ? y : x;
	};
	// where the lane k of a gather or scatter is
	const auto position = [&](const Lanes& at, Ref r, uint32_t k, TypeId elem) {
		return shapeOf(r).elem == TypeId::I64 ? at[k] : uint64_t(int64_t(int32_t(at[k])) * sizeOf(elem));
	};
	const uint64_t size = result.lanes != 0 && !result.isMask() ? sizeOf(result.elem) : 0;
	switch (op) {
	case VOp::Splat:
		return each([&](uint32_t) { return get(inst.a); });
	case VOp::Step:
		return each([&](uint32_t k) { return get(inst.a) + uint64_t(int64_t(int32_t(inst.b))) * k; });
	case VOp::Add:
		return binary(Op::Add);
	case VOp::Sub:
		return binary(Op::Sub);
	case VOp::Mul:
		return binary(Op::Mul);
	case VOp::Div:
		return binary(Op::Div);
	case VOp::Fma:
		return each([&](uint32_t k) {
			if (result.elem == TypeId::F64) {
				return std::bit_cast<uint64_t>(
				    std::fma(std::bit_cast<double>(a[k]), std::bit_cast<double>(b[k]), std::bit_cast<double>(c[k])));
			}
			const auto f = [](uint64_t v) {
				return std::bit_cast<float>(static_cast<uint32_t>(v));
			};
			return uint64_t(std::bit_cast<uint32_t>(std::fma(f(a[k]), f(b[k]), f(c[k]))));
		});
	case VOp::Min:
	case VOp::Max:
		return each([&](uint32_t k) { return joined(op == VOp::Min, inst.flags != 0, a[k], b[k], result.elem); });
	case VOp::Shuffle:
		return each([&](uint32_t k) { return list[k] < result.lanes ? a[list[k]] : b[list[k] - result.lanes]; });
	case VOp::BAnd:
		return binary(Op::BAnd);
	case VOp::BOr:
		return binary(Op::BOr);
	case VOp::BXor:
		return binary(Op::BXor);
	case VOp::Shl:
		return binary(Op::Shl);
	case VOp::Shr:
		return binary(Op::Shr, inst.flags);
	case VOp::FNeg:
		return each([&](uint32_t k) { return *semantics::evalUnary(Op::FNeg, result.elem, a[k]); });
	case VOp::BNot:
		return each([&](uint32_t k) { return ~a[k]; });
	case VOp::Cmp:
		return each([&](uint32_t k) { return semantics::evalCompare(inst.flags, a[k], b[k], shapeOf(inst.a).elem); });
	case VOp::Select:
		return each([&](uint32_t k) { return a[k] != 0 ? b[k] : c[k]; });
	case VOp::Cast:
		if (shapeOf(inst.a).isMask()) {
			return each([&](uint32_t k) { return a[k] != 0 ? ~uint64_t {0} : 0; });
		}
		return each(
		    [&](uint32_t k) { return *semantics::evalCast(inst.flags, a[k], shapeOf(inst.a).elem, result.elem); });
	case VOp::Load:
		return each([&](uint32_t k) { return readMemory(get(inst.a) + k * size, result.elem); });
	case VOp::LoadMasked:
		return each([&](uint32_t k) { return b[k] ? readMemory(get(inst.a) + k * size, result.elem) : 0; });
	case VOp::Gather:
		return each([&](uint32_t k) {
			return c[k] ? readMemory(get(inst.a) + position(b, inst.b, k, result.elem), result.elem) : 0;
		});
	case VOp::Store:
	case VOp::StoreMasked:
	case VOp::StorePacked: {
		const auto v = shapeOf(inst.b);
		uint64_t next = get(inst.a);
		for (uint32_t k = 0; k < v.lanes; ++k) {
			const bool on = op == VOp::Store || c[k] != 0;
			if (on) {
				writeMemory(next, b[k], v.elem);
			}
			next += on || op != VOp::StorePacked ? sizeOf(v.elem) : 0;
		}
		if (op == VOp::StorePacked && inst.flags == simd::PACKED_SPARE) {
			// what is behind is undefined: something that a sum or a compare notices
			for (const uint64_t end = get(inst.a) + v.bytes(); next < end; next += sizeOf(v.elem)) {
				writeMemory(next, 0x4142434445464748, v.elem);
			}
		}
		return;
	}
	case VOp::Scatter: {
		const Lanes offset = call.parts(list[1]), v = call.parts(list[2]), on = call.parts(list[3]);
		const auto elem = shapeOf(list[2]).elem;
		for (uint32_t k = 0; k < shapeOf(list[2]).lanes; ++k) {
			if (on[k] != 0) {
				const uint64_t at = get(list[0]) + position(offset, list[1], k, elem);
				writeMemory(
				    at, inst.flags == 0 ? v[k] : *semantics::evalBinary(Op::Add, 0, elem, readMemory(at, elem), v[k]),
				    elem);
			}
		}
		return;
	}
	case VOp::Count:
	case VOp::Any: {
		uint64_t n = 0;
		for (uint32_t k = 0; k < shapeOf(inst.a).lanes; ++k) {
			n += a[k];
		}
		call.result = op == VOp::Any ? n != 0 : n;
		return;
	}
	case VOp::Reduce: {
		const auto v = shapeOf(inst.a);
		constexpr std::array<uint8_t, 5> KEEPS {0, 2, 4, 2 | 8, 4 | 8};
		if (isFloat(v.elem)) {
			Lanes x = a;
			for (uint32_t half = v.lanes / 2; half != 0; half /= 2) {
				for (uint32_t k = 0; k < half; ++k) {
					x[k] = inst.flags == 0 ? *semantics::evalBinary(Op::Add, 0, v.elem, x[k], x[k + half])
					                       : joined(inst.flags == 1, false, x[k], x[k + half], v.elem);
				}
			}
			call.result = x[0];
			return;
		}
		uint64_t r = a[0];
		for (uint32_t k = 1; k < v.lanes; ++k) {
			r = inst.flags == 0                                              ? canon(r + a[k], v.elem)
			    : semantics::evalCompare(KEEPS[inst.flags], r, a[k], v.elem) ? r
			                                                                 : a[k];
		}
		call.result = r;
		return;
	}
	case VOp::Extract:
		call.result = a[inst.b];
		return;
	case VOp::Insert:
		return each([&](uint32_t k) { return k == inst.c ? get(inst.b) : a[k]; });
	default:
		return; // End
	}
}

inline const bool vectorOpsEvaluated = [] {
	simd::registerVectorExtensions();
	Evaluator::extensions() = [](Evaluator::ExtensionCall& call) {
		if (!simd::isVectorOp(call.inst.op)) {
			return false;
		}
		evaluateVectorOp(call);
		return true;
	};
	return true;
}();

} // namespace nautilus::nir::test
