#pragma once

#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "vector/VectorOps.hpp"
#include <initializer_list>
#include <nautilus/vector.hpp>
#include <span>

namespace nautilus::simd {

/// Records what an operation of `val<vec<T>>` does with operations of vector/VectorOps.hpp, for vectors of `lanes`
/// elements. The C API (`NamedOperations.cpp`) uses it too, so that both write the same.
///
/// A result of a compare is a vector whose lanes have all bits set or none, as in memory; the operations on masks see
/// through the conversions.
struct VectorRecorder {
	using Ref = tracing::TypedValueRef;
	using Binary = nautilus::detail::VectorBinary;
	using Compare = nautilus::detail::VectorCompare;
	using Reduce = nautilus::detail::VectorReduce;

	tracing::TracingInterface& tracer;
	nir::TypeId elem;
	uint32_t lanes;
	bool isUnsigned;

	[[nodiscard]] bool isFloat() const {
		return elem == nir::TypeId::F32 || elem == nir::TypeId::F64;
	}
	/// The types with the lanes of the vector: of the elements, of integers of their size, and the mask.
	[[nodiscard]] nir::TypeId vectorType() const {
		return typeOf(elem, lanes);
	}
	[[nodiscard]] nir::TypeId integers() const {
		return typeOf(nir::sizeOf(elem) == 4 ? nir::TypeId::I32 : nir::TypeId::I64, lanes);
	}
	[[nodiscard]] nir::TypeId mask() const {
		return maskOf(lanes);
	}

	Ref emit(VOp op, nir::TypeId type, std::initializer_list<Ref> inputs,
	         std::initializer_list<uint32_t> immediates = {}, uint8_t flags = 0) const {
		return tracer.traceExtOp(opcodeOf(op), static_cast<uint8_t>(type), std::span(inputs.begin(), inputs.size()),
		                         std::span(immediates.begin(), immediates.size()), flags);
	}
	/// Lanes of integers with these bits.
	[[nodiscard]] Ref splatBits(uint64_t bits) const {
		const Ref constant =
		    nir::sizeOf(elem) == 4
		        ? tracer.traceConstant(Type::i32, tracing::createConstLiteral(static_cast<int32_t>(bits)))
		        : tracer.traceConstant(Type::i64, tracing::createConstLiteral(static_cast<int64_t>(bits)));
		return emit(VOp::Splat, integers(), {constant});
	}
	/// The bits of the lanes as integers, and back.
	[[nodiscard]] Ref bits(const Ref& v) const {
		return isFloat() ? emit(VOp::Cast, integers(), {v}, {}, 9) : v;
	}
	[[nodiscard]] Ref lanesOf(const Ref& v) const {
		return isFloat() ? emit(VOp::Cast, vectorType(), {v}, {}, 9) : v;
	}
	/// Whether the bits of a lane are not all 0. The legalizer sees through this where the lanes come from compares.
	[[nodiscard]] Ref isSet(const Ref& v) const {
		return emit(VOp::Cmp, mask(), {bits(v), splatBits(0)}, {}, 1);
	}
	[[nodiscard]] Ref all() const {
		return emit(VOp::Splat, mask(), {Ref(tracer.traceConstant(Type::b, tracing::createConstLiteral(true)))});
	}

	[[nodiscard]] Ref load(const Ref& from) const {
		return emit(VOp::Load, vectorType(), {from});
	}
	void store(const Ref& to, const Ref& v) const {
		emit(VOp::Store, nir::TypeId::Void, {to, v});
	}
	[[nodiscard]] Ref broadcast(const Ref& scalar) const {
		return emit(VOp::Splat, vectorType(), {scalar});
	}
	/// `indices` is the address of as many `i32` as there are lanes.
	[[nodiscard]] Ref gather(const Ref& base, const Ref& indices) const {
		return emit(VOp::Gather, vectorType(), {base, loadIndices(indices), all()});
	}
	void scatter(const Ref& base, const Ref& indices, const Ref& v) const {
		emit(VOp::Scatter, nir::TypeId::Void, {base, loadIndices(indices), v, all()});
	}
	/// Returns the number of the lanes that it stores, an `i64`. A padded one may write every lane's element.
	[[nodiscard]] Ref compressStore(const Ref& to, const Ref& selected, const Ref& v, bool padded = false) const {
		const auto on = isSet(selected);
		emit(VOp::StorePacked, nir::TypeId::Void, {to, v, on}, {}, padded ? 1 : 0);
		return emit(VOp::Count, nir::TypeId::I64, {on});
	}
	[[nodiscard]] Ref shuffle(const Ref& a, const Ref& b, std::span<const uint32_t> from) const {
		const Ref vectors[] = {a, b};
		return tracer.traceExtOp(opcodeOf(VOp::Shuffle), static_cast<uint8_t>(vectorType()), vectors, from, 0);
	}
	[[nodiscard]] Ref extract(const Ref& v, uint32_t lane) const {
		return emit(VOp::Extract, elem, {v}, {lane});
	}
	[[nodiscard]] Ref insert(const Ref& v, const Ref& scalar, uint32_t lane) const {
		return emit(VOp::Insert, vectorType(), {v, scalar}, {lane});
	}
	/// Memory that holds the vector, for a lane that only the running code knows.
	[[nodiscard]] Ref spilled(const Ref& v) const {
		const Ref slot = tracer.traceAlloca(size_t {lanes} * nir::sizeOf(elem), 16);
		store(slot, v);
		return slot;
	}

	/// Not the division of integers, which no CPU has for vectors.
	[[nodiscard]] Ref binary(Binary op, const Ref& a, const Ref& b) const {
		const uint8_t sign = isUnsigned ? 1 : 0;
		switch (op) {
		case Binary::Add:
			return emit(VOp::Add, vectorType(), {a, b});
		case Binary::Sub:
			return emit(VOp::Sub, vectorType(), {a, b});
		case Binary::Mul:
			return emit(VOp::Mul, vectorType(), {a, b});
		case Binary::Div:
			return emit(VOp::Div, vectorType(), {a, b});
		case Binary::Min:
			return emit(VOp::Min, vectorType(), {a, b}, {}, sign);
		case Binary::Max:
			return emit(VOp::Max, vectorType(), {a, b}, {}, sign);
		case Binary::And:
			return lanesOf(emit(VOp::BAnd, integers(), {bits(a), bits(b)}));
		case Binary::Or:
			return lanesOf(emit(VOp::BOr, integers(), {bits(a), bits(b)}));
		case Binary::Xor:
			return lanesOf(emit(VOp::BXor, integers(), {bits(a), bits(b)}));
		case Binary::Shl:
			return emit(VOp::Shl, vectorType(), {a, b});
		case Binary::Shr:
			return emit(VOp::Shr, vectorType(), {a, b}, {}, sign);
		case Binary::ShrLogical:
			break;
		}
		return emit(VOp::Shr, vectorType(), {a, b}, {}, 1);
	}
	[[nodiscard]] Ref compare(Compare how, const Ref& a, const Ref& b) const {
		// (the predicates of `cmp` are in the order of VectorCompare; the unsigned order is a flag)
		const bool ordered = how != Compare::Eq && how != Compare::Ne;
		const auto flags = static_cast<uint8_t>(static_cast<uint8_t>(how) | (ordered && isUnsigned ? 8 : 0));
		const auto on = emit(VOp::Cmp, mask(), {a, b}, {}, flags);
		return lanesOf(emit(VOp::Cast, integers(), {on}));
	}
	[[nodiscard]] Ref fma(const Ref& a, const Ref& b, const Ref& c) const {
		return emit(VOp::Fma, vectorType(), {a, b, c});
	}
	[[nodiscard]] Ref blend(const Ref& selected, const Ref& a, const Ref& b) const {
		return emit(VOp::Select, vectorType(), {isSet(selected), a, b});
	}
	[[nodiscard]] Ref negated(const Ref& v) const {
		return isFloat() ? emit(VOp::FNeg, vectorType(), {v}) : emit(VOp::Sub, vectorType(), {splatBits(0), v});
	}
	[[nodiscard]] Ref abs(const Ref& v) const {
		if (isUnsigned) {
			return v;
		}
		if (!isFloat()) {
			return binary(Binary::Max, v, negated(v));
		}
		const uint64_t magnitude = nir::sizeOf(elem) == 4 ? 0x7FFFFFFFu : 0x7FFFFFFFFFFFFFFFu;
		return lanesOf(emit(VOp::BAnd, integers(), {bits(v), splatBits(magnitude)}));
	}
	[[nodiscard]] Ref reduce(Reduce how, const Ref& v) const {
		const auto min = isUnsigned ? Reduction::UMin : Reduction::SMin;
		const auto max = isUnsigned ? Reduction::UMax : Reduction::SMax;
		const auto flags = how == Reduce::Add ? Reduction::Add : how == Reduce::Min ? min : max;
		return emit(VOp::Reduce, elem, {v}, {}, static_cast<uint8_t>(flags));
	}

private:
	[[nodiscard]] Ref loadIndices(const Ref& from) const {
		return emit(VOp::Load, typeOf(nir::TypeId::I32, lanes), {from});
	}
};

} // namespace nautilus::simd
