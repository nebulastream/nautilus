// The vector types and operations of the plugin (vector/VectorOps.hpp) in MLIR: `arith` on vectors and the
// vector intrinsics of LLVM, so that the pipeline needs no other dialect.
#include "backends/VectorLowerings.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/nir/Operands.hpp"
#include "vector/VectorOps.hpp"
#include <algorithm>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinAttributes.h>
#include <string>

namespace nautilus::compiler::mlir {

namespace {

namespace M = ::mlir;
using nir::TypeId;
using simd::Reduction;
using simd::Shape;
using simd::VOp;

M::Type elementType(M::MLIRContext& context, TypeId t) {
	switch (t) {
	case TypeId::F32:
		return M::Float32Type::get(&context);
	case TypeId::F64:
		return M::Float64Type::get(&context);
	case TypeId::Bool:
		return M::IntegerType::get(&context, 1);
	default:
		return M::IntegerType::get(&context, nir::sizeOf(t) * 8);
	}
}

M::VectorType vectorType(M::MLIRContext& context, Shape s) {
	return M::VectorType::get({s.lanes}, elementType(context, s.elem));
}

/// Lowers one operation.
class Lowering {
public:
	Lowering(M::OpBuilder& builder, M::Location loc, const nir::Module& module, const nir::Inst& inst,
	         llvm::ArrayRef<M::Value> operands)
	    : b_(builder), loc_(loc), m_(module), inst_(inst), v_(operands) {
	}

	M::Value lower(VOp op) {
		const auto shape = simd::shapeOf(static_cast<TypeId>(inst_.type));
		const auto type = shape ? vectorType(*b_.getContext(), *shape) : M::VectorType();
		const bool isFloat = shape && nir::isFloat(shape->elem);
		switch (op) {
		case VOp::Splat:
			return splat(type, v_[0]);
		case VOp::Step: {
			llvm::SmallVector<llvm::APInt> steps;
			const auto bits = type.getElementTypeBitWidth();
			for (uint32_t k = 0; k < shape->lanes; ++k) {
				const auto step = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(inst_.b)));
				steps.emplace_back(64, step * k);
				steps.back() = steps.back().trunc(bits);
			}
			const M::Value offsets =
			    M::arith::ConstantOp::create(b_, loc_, M::DenseElementsAttr::get(type, llvm::ArrayRef(steps)));
			return M::arith::AddIOp::create(b_, loc_, splat(type, v_[0]), offsets);
		}
		case VOp::Add:
			return binary<M::arith::AddIOp, M::arith::AddFOp>(isFloat);
		case VOp::Sub:
			return binary<M::arith::SubIOp, M::arith::SubFOp>(isFloat);
		case VOp::Mul:
			return binary<M::arith::MulIOp, M::arith::MulFOp>(isFloat);
		case VOp::Div:
			return M::arith::DivFOp::create(b_, loc_, v_[0], v_[1]);
		case VOp::Fma:
			return M::LLVM::FMAOp::create(b_, loc_, v_[0], v_[1], v_[2]);
		case VOp::Shuffle: {
			const uint32_t* list = m_.extra.data() + inst_.c + 1;
			const llvm::SmallVector<int32_t> which(list, list + shape->lanes);
			return M::LLVM::ShuffleVectorOp::create(b_, loc_, v_[0], v_[1], which);
		}
		case VOp::BAnd:
			return M::arith::AndIOp::create(b_, loc_, v_[0], v_[1]);
		case VOp::BOr:
			return M::arith::OrIOp::create(b_, loc_, v_[0], v_[1]);
		case VOp::BXor:
			return M::arith::XOrIOp::create(b_, loc_, v_[0], v_[1]);
		case VOp::Shl:
		case VOp::Shr: {
			// the amount is taken modulo the bit width (D10)
			const auto width = type.getElementTypeBitWidth();
			const M::Value amount = M::arith::AndIOp::create(b_, loc_, v_[1], constant(type, width - 1));
			if (op == VOp::Shl) {
				return M::arith::ShLIOp::create(b_, loc_, v_[0], amount);
			}
			if (nir::hasUnsignedBit(inst_.flags)) {
				return M::arith::ShRUIOp::create(b_, loc_, v_[0], amount);
			}
			return M::arith::ShRSIOp::create(b_, loc_, v_[0], amount);
		}
		case VOp::FNeg:
			return M::arith::NegFOp::create(b_, loc_, v_[0]);
		case VOp::BNot:
			return M::arith::XOrIOp::create(b_, loc_, v_[0], constant(type, ~uint64_t(0)));
		case VOp::Cmp:
			return compare();
		case VOp::Select:
			return M::arith::SelectOp::create(b_, loc_, v_[0], v_[1], v_[2]);
		case VOp::Cast:
			return cast(type);
		case VOp::Load: {
			auto load = M::LLVM::LoadOp::create(b_, loc_, type, v_[0]);
			load.setAlignment(nir::sizeOf(shape->elem));
			return load;
		}
		case VOp::LoadMasked: {
			// LLVM 22 merges a `select` on the same mask with the load, and does the load where the `select` is, even
			// behind a store to the same memory. The `freeze` keeps them apart.
			auto load = M::LLVM::MaskedLoadOp::create(b_, loc_, type, v_[0], v_[1], constant(type, 0),
			                                          alignment(nir::sizeOf(shape->elem)));
			return M::LLVM::FreezeOp::create(b_, loc_, load);
		}
		case VOp::Store: {
			auto store = M::LLVM::StoreOp::create(b_, loc_, v_[1], v_[0]);
			store.setAlignment(elementBytes(v_[1]));
			return {};
		}
		case VOp::StoreMasked:
			M::LLVM::MaskedStoreOp::create(b_, loc_, v_[1], v_[0], v_[2], alignment(elementBytes(v_[1])));
			return {};
		case VOp::StorePacked:
			storePacked();
			return {};
		case VOp::Gather:
			return M::LLVM::masked_gather::create(b_, loc_, type, addresses(v_[0], v_[1], type.getElementType()), v_[2],
			                                      M::ValueRange {constant(type, 0)},
			                                      alignment(nir::sizeOf(shape->elem)));
		case VOp::Scatter:
			M::LLVM::masked_scatter::create(b_, loc_, v_[2], addresses(v_[0], v_[1], typeOf(v_[2]).getElementType()),
			                                v_[3], alignment(elementBytes(v_[2])));
			return {};
		case VOp::Count:
			return count(v_[0]);
		case VOp::Any:
			return M::LLVM::vector_reduce_or::create(b_, loc_, b_.getI1Type(), v_[0]);
		case VOp::Reduce:
			return reduce();
		case VOp::Extract:
			return M::LLVM::ExtractElementOp::create(b_, loc_, v_[0], index(inst_.b));
		case VOp::Insert:
			return M::LLVM::InsertElementOp::create(b_, loc_, v_[0], v_[1], index(inst_.c));
		case VOp::End:
			return {}; // LLVM clears the upper halves itself
		default:
			throw NotImplementedException("mlir: an unknown vector operation");
		}
	}

private:
	M::OpBuilder& b_;
	M::Location loc_;
	const nir::Module& m_;
	const nir::Inst& inst_;
	llvm::ArrayRef<M::Value> v_;

	static M::VectorType typeOf(M::Value v) {
		return M::cast<M::VectorType>(v.getType());
	}
	static uint32_t elementBytes(M::Value v) {
		return typeOf(v).getElementTypeBitWidth() / 8;
	}
	M::IntegerAttr alignment(uint32_t bytes) {
		return b_.getI32IntegerAttr(static_cast<int32_t>(bytes));
	}
	M::Value index(uint32_t lane) {
		return M::arith::ConstantOp::create(b_, loc_, b_.getI64IntegerAttr(lane));
	}
	M::Value constant(M::VectorType type, uint64_t bits) {
		if (M::isa<M::FloatType>(type.getElementType())) {
			return M::arith::ConstantOp::create(b_, loc_,
			                                    M::DenseElementsAttr::get(type, b_.getZeroAttr(type.getElementType())));
		}
		const llvm::APInt value = llvm::APInt(64, bits).trunc(type.getElementTypeBitWidth());
		return M::arith::ConstantOp::create(b_, loc_, M::DenseElementsAttr::get(type, value));
	}
	M::Value splat(M::VectorType type, M::Value scalar) {
		const M::Value undefined = M::LLVM::PoisonOp::create(b_, loc_, type);
		const M::Value one = M::LLVM::InsertElementOp::create(b_, loc_, undefined, scalar, index(0));
		const llvm::SmallVector<int32_t> zeros(static_cast<size_t>(type.getNumElements()), 0);
		return M::LLVM::ShuffleVectorOp::create(b_, loc_, one, undefined, zeros);
	}

	template <typename IntOp, typename FloatOp>
	M::Value binary(bool isFloat) {
		if (isFloat) {
			return FloatOp::create(b_, loc_, v_[0], v_[1]);
		}
		return IntOp::create(b_, loc_, v_[0], v_[1]);
	}

	M::Value intrinsic(const std::string& name, M::Type result, M::ValueRange args) {
		return M::LLVM::CallIntrinsicOp::create(b_, loc_, llvm::ArrayRef<M::Type> {result}, b_.getStringAttr(name),
		                                        args, M::LLVM::FastmathFlagsAttr {})
		    .getResult(0);
	}
	static std::string suffix(M::VectorType type) {
		return ".v" + std::to_string(type.getNumElements()) +
		       (M::isa<M::FloatType>(type.getElementType()) ? "f" : "i") +
		       std::to_string(type.getElementTypeBitWidth());
	}

	M::Value compare() {
		const unsigned predicate = nir::cmpPredicate(inst_.flags);
		if (M::isa<M::FloatType>(typeOf(v_[0]).getElementType())) {
			// ordered comparisons are false for NaN; `!=` is true for it, as in C++
			using P = M::arith::CmpFPredicate;
			static constexpr P PREDICATES[] = {P::OEQ, P::UNE, P::OLT, P::OLE, P::OGT, P::OGE};
			return M::arith::CmpFOp::create(b_, loc_, PREDICATES[predicate], v_[0], v_[1]);
		}
		using P = M::arith::CmpIPredicate;
		static constexpr P SIGNED[] = {P::eq, P::ne, P::slt, P::sle, P::sgt, P::sge};
		static constexpr P UNSIGNED[] = {P::eq, P::ne, P::ult, P::ule, P::ugt, P::uge};
		return M::arith::CmpIOp::create(b_, loc_, (nir::cmpIsUnsigned(inst_.flags) ? UNSIGNED : SIGNED)[predicate],
		                                v_[0], v_[1]);
	}

	M::Value cast(M::VectorType type) {
		const auto kind = nir::castKind(inst_.flags);
		switch (kind) {
		case nir::CastKind::Sext:
			return M::arith::ExtSIOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::Zext:
			return M::arith::ExtUIOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::Trunc:
			return M::arith::TruncIOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::SiToFp:
			return M::arith::SIToFPOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::UiToFp:
			return M::arith::UIToFPOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::FpToSi:
		case nir::CastKind::FpToUi: // these saturate, and NaN is 0 (D11)
			return intrinsic((kind == nir::CastKind::FpToSi ? "llvm.fptosi.sat" : "llvm.fptoui.sat") + suffix(type) +
			                     suffix(typeOf(v_[0])),
			                 type, M::ValueRange {v_[0]});
		case nir::CastKind::FpExt:
			return M::arith::ExtFOp::create(b_, loc_, type, v_[0]);
		case nir::CastKind::FpTrunc:
			return M::arith::TruncFOp::create(b_, loc_, type, v_[0]);
		default:
			return M::arith::BitcastOp::create(b_, loc_, type, v_[0]);
		}
	}

	/// The addresses of a gather or scatter: base plus i64 offsets in bytes, or plus i32 numbers of elements.
	M::Value addresses(M::Value base, M::Value offsets, M::Type element) {
		const bool indices = typeOf(offsets).getElementTypeBitWidth() == 32;
		const auto pointer = M::LLVM::LLVMPointerType::get(b_.getContext());
		const auto type = M::VectorType::get(typeOf(offsets).getShape(), pointer);
		if (isNullPointer(base)) {
			// the offsets are whole addresses: LLVM takes an access through `getelementptr null, x` for undefined
			if (indices) {
				const auto wide = M::VectorType::get(typeOf(offsets).getShape(), b_.getI64Type());
				offsets = M::arith::MulIOp::create(b_, loc_, M::arith::ExtSIOp::create(b_, loc_, wide, offsets),
				                                   constant(wide, element.getIntOrFloatBitWidth() / 8));
			}
			return M::LLVM::IntToPtrOp::create(b_, loc_, type, offsets);
		}
		return M::LLVM::GEPOp::create(b_, loc_, type, indices ? element : b_.getI8Type(), base,
		                              llvm::ArrayRef<M::LLVM::GEPArg> {offsets});
	}

	/// The lanes of a mask as the low bits of an integer.
	M::Value bits(M::Value mask) {
		const auto lanes = static_cast<unsigned>(typeOf(mask).getNumElements());
		return M::LLVM::BitcastOp::create(b_, loc_, b_.getIntegerType(lanes), mask);
	}
	M::Value count(M::Value mask) {
		M::Value n =
		    M::LLVM::CtPopOp::create(b_, loc_, M::arith::ExtUIOp::create(b_, loc_, b_.getI32Type(), bits(mask)));
		return M::arith::ExtUIOp::create(b_, loc_, b_.getI64Type(), n);
	}

	/// Lanes `from` to `from + count` of a vector or mask.
	M::Value lanes(M::Value v, uint32_t from, uint32_t count) {
		llvm::SmallVector<int32_t> which;
		for (uint32_t k = 0; k < count; ++k) {
			which.push_back(static_cast<int32_t>(from + k));
		}
		return M::LLVM::ShuffleVectorOp::create(b_, loc_, v, M::LLVM::PoisonOp::create(b_, loc_, v.getType()), which);
	}

	/// The lanes of the mask next to each other.
	void storePacked() {
		const auto type = typeOf(v_[1]);
		const auto all = static_cast<uint32_t>(type.getNumElements());
		uint32_t part = all;
#if defined(__aarch64__) || defined(_M_ARM64)
		// LLVM 22 packs a vector that needs more than one register wrong on CPUs with SVE: one register at a time
		part = std::min(part, 16 / std::max(type.getElementTypeBitWidth() / 8, 4u));
#endif
		M::Value to = v_[0];
		for (uint32_t from = 0; from < all; from += part) {
			const bool whole = part == all;
			const M::Value mask = whole ? v_[2] : lanes(v_[2], from, part);
			storePacked(to, whole ? v_[1] : lanes(v_[1], from, part), mask);
			if (from + part < all) {
				to = M::LLVM::GEPOp::create(b_, loc_, to.getType(), type.getElementType(), to,
				                            llvm::ArrayRef<M::LLVM::GEPArg> {count(mask)});
			}
		}
	}

	/// Compressed in a register and stored with a mask, because the compressing store is microcoded on some CPUs, and
	/// does not exist for narrow lanes before AVX-512 VBMI2. A padded one stores the whole register.
	void storePacked(M::Value to, M::Value value, M::Value mask) {
		const auto type = typeOf(value);
		const bool narrow = type.getElementTypeBitWidth() < 32;
		const auto wide = narrow ? M::VectorType::get(type.getShape(), b_.getI32Type()) : type;
		if (narrow) {
			value = M::arith::ExtUIOp::create(b_, loc_, wide, value);
		}
		const M::Value rest = M::LLVM::PoisonOp::create(b_, loc_, wide);
		value = intrinsic("llvm.experimental.vector.compress" + suffix(wide), wide, M::ValueRange {value, mask, rest});
		if (narrow) {
			value = M::arith::TruncIOp::create(b_, loc_, type, value);
		}
		if ((inst_.flags & 1) != 0) {
			auto store = M::LLVM::StoreOp::create(b_, loc_, value, to);
			store.setAlignment(elementBytes(value));
			return;
		}
		// the first `count` lanes
		const auto i32 = b_.getI32Type();
		const M::Value n = M::LLVM::CtPopOp::create(b_, loc_, M::arith::ExtUIOp::create(b_, loc_, i32, bits(mask)));
		const M::Value ones = M::arith::ConstantOp::create(b_, loc_, b_.getI32IntegerAttr(-1));
		const M::Value above = M::arith::ShLIOp::create(b_, loc_, ones, n);
		const M::Value below = M::arith::XOrIOp::create(b_, loc_, above, ones);
		const auto lanes = static_cast<unsigned>(type.getNumElements());
		const M::Value cut = M::arith::TruncIOp::create(b_, loc_, b_.getIntegerType(lanes), below);
		const M::Value first =
		    M::LLVM::BitcastOp::create(b_, loc_, M::VectorType::get(type.getShape(), b_.getI1Type()), cut);
		M::LLVM::MaskedStoreOp::create(b_, loc_, value, to, first, alignment(elementBytes(value)));
	}

	M::Value reduce() {
		const auto type = typeOf(v_[0]).getElementType();
		switch (static_cast<Reduction>(inst_.flags & 7)) {
		case Reduction::Add:
			return M::LLVM::vector_reduce_add::create(b_, loc_, type, v_[0]);
		case Reduction::SMin:
			return M::LLVM::vector_reduce_smin::create(b_, loc_, type, v_[0]);
		case Reduction::SMax:
			return M::LLVM::vector_reduce_smax::create(b_, loc_, type, v_[0]);
		case Reduction::UMin:
			return M::LLVM::vector_reduce_umin::create(b_, loc_, type, v_[0]);
		default:
			return M::LLVM::vector_reduce_umax::create(b_, loc_, type, v_[0]);
		}
	}
};

/// LLVM 22 writes four bytes for a masked store of 8- or 16-bit elements on x86-64 if the mask is a constant with one
/// lane on and the value one that it has narrowed from constants, as a packed store does. Such a store becomes the
/// store of an element. (Masks turn constant in the optimizer, so this comes after it.)
void rewriteStoresOfOneLane(llvm::Module& module) {
	for (auto& declaration : module) {
		if (declaration.getIntrinsicID() != llvm::Intrinsic::masked_store) {
			continue;
		}
		for (auto* user : llvm::make_early_inc_range(declaration.users())) {
			auto* store = llvm::cast<llvm::CallInst>(user);
			auto* value = store->getArgOperand(0);
			const auto* mask = llvm::dyn_cast<llvm::Constant>(store->getArgOperand(store->arg_size() - 1));
			const auto* type = llvm::dyn_cast<llvm::FixedVectorType>(value->getType());
			if (mask == nullptr || type == nullptr || type->getScalarSizeInBits() >= 32) {
				continue;
			}
			unsigned on = 0, lane = 0;
			for (unsigned k = 0; k < type->getNumElements(); ++k) {
				if (const auto* bit = mask->getAggregateElement(k); bit == nullptr || !bit->isNullValue()) {
					++on;
					lane = k;
				}
			}
			if (on == 1) {
				llvm::IRBuilder<> b(store);
				auto* to = b.CreateConstInBoundsGEP1_64(type->getElementType(), store->getArgOperand(1), lane);
				b.CreateAlignedStore(b.CreateExtractElement(value, lane), to, llvm::Align(1));
				store->eraseFromParent();
			}
		}
	}
}

} // namespace

void registerVectorLowerings() {
	getLLVMBackendHooks().postOptModuleTransform = rewriteStoresOfOneLane;
	auto& hooks = NirExtensionHooks::instance();
	for (unsigned t = 16; t < 256; ++t) {
		if (const auto shape = simd::shapeOf(static_cast<TypeId>(t))) {
			hooks.registerType(static_cast<TypeId>(t),
			                   [shape = *shape](M::MLIRContext& context) { return vectorType(context, shape); });
		}
	}
	for (uint16_t k = 0; k < static_cast<uint16_t>(VOp::Count_); ++k) {
		const auto op = static_cast<VOp>(k);
		hooks.registerOp(simd::opcodeOf(op), [op](M::OpBuilder& builder, M::Location loc, const nir::Module& module,
		                                          const nir::Inst& inst, llvm::ArrayRef<M::Value> operands) {
			return Lowering(builder, loc, module, inst, operands).lower(op);
		});
	}
}

} // namespace nautilus::compiler::mlir
