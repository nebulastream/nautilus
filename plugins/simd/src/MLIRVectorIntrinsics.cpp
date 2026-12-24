#include "MLIRVectorIntrinsics.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRExtensionLowering.hpp"
#include "nautilus/nir/Module.hpp"
#include "vector_impl.hpp"
#include <memory>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/Dialect/LLVMIR/LLVMTypes.h>
#include <mlir/Dialect/Math/IR/Math.h>
#include <mlir/IR/Types.h>
#include <vector>

// `simd.vec<T,N>` is the vector type `vector<NxT>` in this backend, and its operations are LLVM's vector operations,
// which LLVM selects native SIMD instructions for (SSE, AVX, NEON).

namespace nautilus::compiler::mlir {
namespace {

using ::mlir::Location;
using ::mlir::OpBuilder;
using ::mlir::Value;
using ::mlir::VectorType;
namespace L = ::mlir::LLVM;
using Operands = llvm::ArrayRef<Value>;

template <class T>
::mlir::Type laneType(OpBuilder& b) {
	if constexpr (std::is_same_v<T, float>) {
		return b.getF32Type();
	} else if constexpr (std::is_same_v<T, double>) {
		return b.getF64Type();
	} else {
		return b.getIntegerType(sizeof(T) * 8);
	}
}
template <class T, size_t N>
VectorType vectorType(OpBuilder& b) {
	return VectorType::get({static_cast<int64_t>(N)}, laneType<T>(b));
}
/// The vector of the integers that hold the bits of the lanes.
template <class T, size_t N>
VectorType bitsType(OpBuilder& b) {
	return VectorType::get({static_cast<int64_t>(N)}, b.getIntegerType(sizeof(T) * 8));
}
/// A vector as `bitsType`, and back.
template <class T, size_t N>
Value toBits(OpBuilder& b, Location loc, Value v) {
	return std::is_integral_v<T> ? v : Value(L::BitcastOp::create(b, loc, bitsType<T, N>(b), v));
}
template <class T, size_t N>
Value fromBits(OpBuilder& b, Location loc, Value v) {
	return std::is_integral_v<T> ? v : Value(L::BitcastOp::create(b, loc, vectorType<T, N>(b), v));
}
Value zeros(OpBuilder& b, Location loc, ::mlir::Type type) {
	return ::mlir::arith::ConstantOp::create(b, loc, type, b.getZeroAttr(type));
}

template <class Op>
Value unary(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, v[0]);
}
template <class Op>
Value binary(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, v[0], v[1]);
}
template <class Op>
Value ternary(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, v[0], v[1], v[2]);
}
template <class Op, class T, size_t N>
Value bitwise(OpBuilder& b, Location loc, Operands v) {
	const Value x = toBits<T, N>(b, loc, v[0]);
	const Value y = toBits<T, N>(b, loc, v[1]);
	return fromBits<T, N>(b, loc, Op::create(b, loc, x, y));
}

/// Shift of every lane by its own amount, masked to the lane width (`amount & (width - 1)`, D10): an LLVM shift by the
/// width or more is poison, and the fallback masks.
template <class Op, class T, size_t N>
Value shift(OpBuilder& b, Location loc, Operands v) {
	constexpr unsigned width = sizeof(T) * 8;
	const auto type = vectorType<T, N>(b);
	const auto mask = ::mlir::DenseElementsAttr::get(type, llvm::ArrayRef<llvm::APInt>(llvm::APInt(width, width - 1)));
	const Value amount = L::AndOp::create(b, loc, v[1], L::ConstantOp::create(b, loc, type, mask));
	return Op::create(b, loc, v[0], amount);
}
Value negateInteger(OpBuilder& b, Location loc, Operands v) {
	return L::SubOp::create(b, loc, zeros(b, loc, v[0].getType()), v[0]);
}

/// `std::min(a, b)` and `std::max(a, b)`, `b < a ? b : a` and `a < b ? b : a` also for a NaN: x86 has an instruction
/// for exactly that.
template <L::FCmpPredicate Predicate>
Value minMaxFloat(OpBuilder& b, Location loc, Operands v) {
	return L::SelectOp::create(b, loc, L::FCmpOp::create(b, loc, Predicate, v[1], v[0]), v[1], v[0]);
}

/// The memory operations take pointers that are aligned as the element is, not as the vector (user data from
/// `std::vector::data()`), so LLVM selects unaligned vector accesses.
template <class T, size_t N>
Value load(OpBuilder& b, Location loc, Operands v) {
	return L::LoadOp::create(b, loc, vectorType<T, N>(b), v[0], sizeof(T));
}
template <class T>
Value store(OpBuilder& b, Location loc, Operands v) {
	L::StoreOp::create(b, loc, v[1], v[0], sizeof(T));
	return {};
}

/// llvm.vector.reduce.fadd starting at 0. `reassoc` lets LLVM add the lanes pairwise.
template <class T>
Value reduceAddFloat(OpBuilder& b, Location loc, Operands v) {
	const auto type = laneType<T>(b);
	const Value zero = ::mlir::arith::ConstantOp::create(b, loc, type, b.getFloatAttr(type, 0.0));
	return L::vector_reduce_fadd::create(b, loc, type, zero, v[0], L::FastmathFlags::reassoc);
}
template <class Op, class T>
Value reduceFloat(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, laneType<T>(b), v[0], L::FastmathFlags::nnan);
}
template <class Op, class T>
Value reduceInteger(OpBuilder& b, Location loc, Operands v) {
	return Op::create(b, loc, laneType<T>(b), v[0]);
}

/// A comparison gives `i1` lanes; the mask of the operation has all bits of a lane set or none.
template <L::FCmpPredicate Predicate, class T, size_t N>
Value compareFloat(OpBuilder& b, Location loc, Operands v) {
	const Value set = L::FCmpOp::create(b, loc, Predicate, v[0], v[1]);
	return fromBits<T, N>(b, loc, L::SExtOp::create(b, loc, bitsType<T, N>(b), set));
}
template <L::ICmpPredicate Predicate, class T, size_t N>
Value compareInteger(OpBuilder& b, Location loc, Operands v) {
	const Value set = L::ICmpOp::create(b, loc, Predicate, v[0], v[1]);
	return L::SExtOp::create(b, loc, bitsType<T, N>(b), set);
}
/// The `i1` lanes of a mask: a lane is active when it is not zero.
template <class T, size_t N>
Value activeLanes(OpBuilder& b, Location loc, Value mask) {
	const Value bits = toBits<T, N>(b, loc, mask);
	return L::ICmpOp::create(b, loc, L::ICmpPredicate::ne, bits, zeros(b, loc, bits.getType()));
}
template <class T, size_t N>
Value blend(OpBuilder& b, Location loc, Operands v) {
	const Value active = activeLanes<T, N>(b, loc, v[0]);
	return L::SelectOp::create(b, loc, active, v[1], v[2]);
}

/// The scalar in lane 0 of an undefined vector, shuffled to all lanes.
template <class T, size_t N>
Value broadcast(OpBuilder& b, Location loc, Operands v) {
	const Value undef = L::UndefOp::create(b, loc, vectorType<T, N>(b));
	const Value zero = L::ConstantOp::create(b, loc, b.getI32Type(), b.getI32IntegerAttr(0));
	const Value inserted = L::InsertElementOp::create(b, loc, undef, v[0], zero);
	return L::ShuffleVectorOp::create(b, loc, inserted, undef, llvm::SmallVector<int32_t>(N, 0));
}
/// The lane number modulo the lane count, as the fallback takes it: LLVM's result for another is poison.
template <size_t N>
Value laneNumber(OpBuilder& b, Location loc, Value lane) {
	const Value mask = L::ConstantOp::create(b, loc, b.getI32Type(), b.getI32IntegerAttr(N - 1));
	return L::AndOp::create(b, loc, lane, mask);
}
template <size_t N>
Value extract(OpBuilder& b, Location loc, Operands v) {
	return L::ExtractElementOp::create(b, loc, v[0], laneNumber<N>(b, loc, v[1]));
}
template <size_t N>
Value insert(OpBuilder& b, Location loc, Operands v) {
	return L::InsertElementOp::create(b, loc, v[0], v[1], laneNumber<N>(b, loc, v[2]));
}

template <size_t N>
Value loadIndices(OpBuilder& b, Location loc, Value pointer) {
	return L::LoadOp::create(b, loc, vectorType<int32_t, N>(b), pointer, sizeof(int32_t));
}
/// One vector GEP (base + indices) and an unmasked llvm.masked.gather: LLVM selects the target's gather instruction
/// (AVX2 / AVX-512 vpgatherdd, SVE ld1) or scalarizes it where there is none.
template <class T, size_t N>
Value gather(OpBuilder& b, Location loc, Operands v) {
	const Value indices = loadIndices<N>(b, loc, v[1]);
	const auto pointers = VectorType::get({static_cast<int64_t>(N)}, L::LLVMPointerType::get(b.getContext()));
	const Value addresses =
	    L::GEPOp::create(b, loc, pointers, laneType<T>(b), v[0], llvm::ArrayRef<L::GEPArg> {indices});
	const auto lanes = VectorType::get({static_cast<int64_t>(N)}, b.getI1Type());
	const Value all = L::ConstantOp::create(b, loc, lanes, ::mlir::DenseElementsAttr::get(lanes, true));
	return L::masked_gather::create(b, loc, vectorType<T, N>(b), addresses, all, ::mlir::ValueRange {},
	                                b.getI32IntegerAttr(static_cast<int32_t>(sizeof(T))));
}
/// Element by element: the lanes are stored in order when two indices are equal.
template <class T, size_t N>
Value scatter(OpBuilder& b, Location loc, Operands v) {
	const Value indices = loadIndices<N>(b, loc, v[1]);
	const auto pointer = L::LLVMPointerType::get(b.getContext());
	for (size_t i = 0; i < N; ++i) {
		const Value lane = L::ConstantOp::create(b, loc, b.getI32Type(), b.getI32IntegerAttr(static_cast<int32_t>(i)));
		const Value index = L::ExtractElementOp::create(b, loc, indices, lane);
		const Value element = L::ExtractElementOp::create(b, loc, v[2], lane);
		const Value address =
		    L::GEPOp::create(b, loc, pointer, laneType<T>(b), v[0], llvm::ArrayRef<L::GEPArg> {index});
		L::StoreOp::create(b, loc, element, address);
	}
	return {};
}
/// llvm.masked.compressstore, which LLVM turns into AVX-512 vcompressps / vpcompressd where available and scalarizes
/// elsewhere; the result is the number of active lanes.
template <class T, size_t N>
Value compressStore(OpBuilder& b, Location loc, Operands v) {
	const Value active = activeLanes<T, N>(b, loc, v[1]);
	L::masked_compressstore::create(b, loc, v[2], v[0], active);
	const Value ones = L::ZExtOp::create(b, loc, vectorType<int32_t, N>(b), active);
	return L::vector_reduce_add::create(b, loc, b.getI32Type(), ones);
}

/// The lanes of a shuffle are a constant operand and become the constant mask of an LLVM shufflevector (x86: vpermt2d /
/// vpermi2d, AArch64: tbl).
template <class T, size_t N>
void registerShuffle(const simd::Operations<T, N>& ops) {
	NirExtensionHooks::instance().registerOp(
	    ops.shuffle.opcode,
	    [](OpBuilder& b, Location loc, const nir::Module& m, const nir::Inst& inst, Operands operands) -> Value {
		    vector_data<simd::LaneIndex<T>, N> lanes;
		    const auto bytes = m.consts.wideBytes(m.consts.record(inst.c), sizeof(lanes));
		    std::memcpy(&lanes, bytes.data(), sizeof(lanes));
		    llvm::SmallVector<int32_t, 16> mask;
		    for (size_t i = 0; i < N; ++i) {
			    mask.push_back(static_cast<int32_t>(static_cast<size_t>(lanes.data[i]) & (2 * N - 1)));
		    }
		    return L::ShuffleVectorOp::create(b, loc, operands[0], operands[1], mask);
	    });
}

template <class T, size_t N>
void registerInstance() {
	const auto& ops = simd::operations<T, N>();
	NirExtensionHooks::instance().registerType(static_cast<nir::TypeId>(ops.type), [](::mlir::MLIRContext& context) {
		OpBuilder b(&context);
		return ::mlir::Type(vectorType<T, N>(b));
	});
	registerShuffle<T, N>(ops);
	std::vector<ExtensionLowering> lowerings {
	    {ops.load.opcode, &load<T, N>},
	    {ops.store.opcode, &store<T>},
	    {ops.bitAnd.opcode, &bitwise<L::AndOp, T, N>},
	    {ops.bitOr.opcode, &bitwise<L::OrOp, T, N>},
	    {ops.bitXor.opcode, &bitwise<L::XOrOp, T, N>},
	    {ops.blend.opcode, &blend<T, N>},
	    {ops.broadcast.opcode, &broadcast<T, N>},
	    {ops.extract.opcode, &extract<N>},
	    {ops.insert.opcode, &insert<N>},
	    {ops.gather.opcode, &gather<T, N>},
	    {ops.scatter.opcode, &scatter<T, N>},
	    {ops.compressStore.opcode, &compressStore<T, N>},
	};
	if constexpr (std::is_integral_v<T>) {
		using P = L::ICmpPredicate;
		// no lowering for the division: it throws ArithmeticException for a zero divisor and the minimum divided by -1
		// (D10), so it is a call of the fallback
		lowerings.insert(lowerings.end(), {
		                                      {ops.add.opcode, &binary<L::AddOp>},
		                                      {ops.sub.opcode, &binary<L::SubOp>},
		                                      {ops.mul.opcode, &binary<L::MulOp>},
		                                      {ops.min.opcode, &binary<::mlir::arith::MinSIOp>},
		                                      {ops.max.opcode, &binary<::mlir::arith::MaxSIOp>},
		                                      {ops.abs.opcode, &unary<::mlir::math::AbsIOp>},
		                                      {ops.neg.opcode, &negateInteger},
		                                      {ops.reduceAdd.opcode, &reduceInteger<L::vector_reduce_add, T>},
		                                      {ops.reduceMin.opcode, &reduceInteger<L::vector_reduce_smin, T>},
		                                      {ops.reduceMax.opcode, &reduceInteger<L::vector_reduce_smax, T>},
		                                      {ops.eq.opcode, &compareInteger<P::eq, T, N>},
		                                      {ops.ne.opcode, &compareInteger<P::ne, T, N>},
		                                      {ops.lt.opcode, &compareInteger<P::slt, T, N>},
		                                      {ops.le.opcode, &compareInteger<P::sle, T, N>},
		                                      {ops.gt.opcode, &compareInteger<P::sgt, T, N>},
		                                      {ops.ge.opcode, &compareInteger<P::sge, T, N>},
		                                      {ops.shl.opcode, &shift<L::ShlOp, T, N>},
		                                      {ops.shr.opcode, &shift<L::AShrOp, T, N>},
		                                      {ops.lshr.opcode, &shift<L::LShrOp, T, N>},
		                                  });
	} else {
		using P = L::FCmpPredicate;
		lowerings.insert(lowerings.end(), {
		                                      {ops.add.opcode, &binary<L::FAddOp>},
		                                      {ops.sub.opcode, &binary<L::FSubOp>},
		                                      {ops.mul.opcode, &binary<L::FMulOp>},
		                                      {ops.div.opcode, &binary<L::FDivOp>},
		                                      {ops.min.opcode, &minMaxFloat<P::olt>},
		                                      {ops.max.opcode, &minMaxFloat<P::ogt>},
		                                      {ops.abs.opcode, &unary<::mlir::math::AbsFOp>},
		                                      {ops.neg.opcode, &unary<L::FNegOp>},
		                                      {ops.fma.opcode, &ternary<L::FMAOp>},
		                                      {ops.reduceAdd.opcode, &reduceAddFloat<T>},
		                                      {ops.reduceMin.opcode, &reduceFloat<L::vector_reduce_fmin, T>},
		                                      {ops.reduceMax.opcode, &reduceFloat<L::vector_reduce_fmax, T>},
		                                      {ops.eq.opcode, &compareFloat<P::oeq, T, N>},
		                                      // unordered, like C++'s !=: a NaN is not equal to anything
		                                      {ops.ne.opcode, &compareFloat<P::une, T, N>},
		                                      {ops.lt.opcode, &compareFloat<P::olt, T, N>},
		                                      {ops.le.opcode, &compareFloat<P::ole, T, N>},
		                                      {ops.gt.opcode, &compareFloat<P::ogt, T, N>},
		                                      {ops.ge.opcode, &compareFloat<P::oge, T, N>},
		                                  });
	}
	registerExtensionLowerings(lowerings);
}

/// Copies between the slots of vector values, which legalization makes where a value stays in memory.
template <size_t Bytes>
bool copy(NirIntrinsicCall& call) {
	auto& b = *call.builder;
	const auto type = vectorType<int64_t, Bytes / 8>(b);
	L::StoreOp::create(b, call.loc, L::LoadOp::create(b, call.loc, type, call.args[1], Bytes), call.args[0], Bytes);
	return true;
}
class CopyPlugin final : public MLIRIntrinsicPlugin {
public:
	void registerIntrinsics(MLIRIntrinsicManager& manager) override {
		manager.addIntrinsic(reinterpret_cast<void*>(&simd::copyVector<16>), NirIntrinsicFunction(copy<16>));
		manager.addIntrinsic(reinterpret_cast<void*>(&simd::copyVector<32>), NirIntrinsicFunction(copy<32>));
		manager.addIntrinsic(reinterpret_cast<void*>(&simd::copyVector<64>), NirIntrinsicFunction(copy<64>));
	}
};

template <class T>
void registerLaneType() {
	registerInstance<T, 16 / sizeof(T)>();
	registerInstance<T, 32 / sizeof(T)>();
	registerInstance<T, 64 / sizeof(T)>();
}

} // namespace

void RegisterMLIRVectorIntrinsicPlugin() {
	registerLaneType<float>();
	registerLaneType<double>();
	registerLaneType<int32_t>();
	registerLaneType<int64_t>();
	MLIRIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<CopyPlugin>());
}

} // namespace nautilus::compiler::mlir
