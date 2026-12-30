#pragma once

#include "WasmWriter.hpp"
#include "nautilus/nir/Module.hpp"
#include <functional>
#include <optional>
#include <span>
#include <vector>
#ifdef NAUTILUS_WASM_VECTORS
#include "vector/VectorOps.hpp"
#endif

namespace nautilus::wasm::detail {

/// Writes the vector operations of the SIMD plugin (`simd.*`) as instructions on `v128`.
///
/// A vector is one local for each 16 bytes, its parts, the first lanes in the first one. A vector of fewer bytes is in
/// the lower ones of its local, and what is above them means nothing. A mask is a vector of integers as well, 0 or all
/// ones: its lanes are as wide as what was compared, so that a `select` of values of that width needs no conversion,
/// but never so narrow that they fill less than a local.
class VectorWriter {
public:
	/// What the writer needs of the function around it.
	struct Host {
		std::function<void(nir::Ref)> value;          ///< puts a scalar on the operand stack
		std::function<void(nir::Ref)> address;        ///< puts a `ptr` on it, as an address of the memory
		std::function<uint32_t(nir::Ref)> firstLocal; ///< of a vector: the others follow it
		std::function<uint32_t(ValType)> newLocal;
	};

	/// What the writer may use of the memory.
	struct Memory {
		bool memory64 = false;
		uint64_t packTable = 0;    ///< the address of `PACK_TABLE`, 0 if it is not there
		bool readableNull = false; ///< the first bytes can be read
	};

	VectorWriter(const nir::Module& module, Bytes& code, Host host, Memory memory);

	/// Goes on with another function.
	void begin(std::span<const nir::Inst> insts);

	/// Whether a value is a vector or a mask, and how many locals it has.
	static bool isVector(nir::TypeId type);
	uint32_t partsOf(uint32_t id) const;
	/// The locals of a type in a signature and as the parameter of a block.
	static uint32_t partsOf(nir::TypeId type);

	/// Whether the operation is one of those that `write` takes.
	static bool writes(uint16_t op);
	static bool writesMemory(uint16_t op);
	/// The bytes of a vector in memory, 0 for a mask, which has no form there, and for a scalar; and the operations
	/// that load and store it there.
	static uint32_t memoryBytes(nir::TypeId type);
	static uint16_t loadOperation();
	static uint16_t storeOperation();
	static uint16_t splatOperation();
	/// The factors of a product whose operands are integers of at most 32 bits that were extended to 64 bits.
	struct ExtendedFactors {
		nir::Ref a, b;
		bool isSigned;
	};
	/// Those factors, which the code reads instead of the operands, if there is an instruction for the product.
	std::optional<ExtendedFactors> extendedFactors(const nir::Inst& inst) const;
	/// Calls `f(ref, isAddress, severalTimes)` for the operands that are scalars; the last one says that the code
	/// for the operation reads the operand more than once, so that it has to be in a local.
	void forEachScalar(const nir::Inst& inst, const std::function<void(nir::Ref, bool, bool)>& f) const;

	/// Writes instruction `id`. A scalar result is left on the operand stack, a vector goes into `result` and the
	/// locals after it.
	void write(uint32_t id, uint32_t result);
	/// Puts a vector on the operand stack as the locals of `id`, the parameter of a block, hold it.
	void pushFor(nir::Ref ref, uint32_t id);
	/// Puts a vector on the operand stack as an argument or a result: a mask as one part.
	void push(nir::Ref ref);
	/// Takes the parts of a vector from the operand stack into locals.
	void set(uint32_t first, uint32_t parts);

#ifdef NAUTILUS_WASM_VECTORS
private:
	using Shape = simd::Shape;
	using TypeId = nir::TypeId;
	using Ref = nir::Ref;
	using Push = std::function<void(uint32_t part)>;

	const nir::Module& m_;
	Bytes& code_;
	Host host_;
	const bool memory64_;
	const uint64_t packTable_;
	const bool readableNull_;
	std::span<const nir::Inst> insts_;
	std::vector<uint8_t> maskBytes_; ///< by id: the bytes of a lane of a mask
	std::vector<std::pair<ValType, uint32_t>> temporaries_;

	Shape shapeOf(Ref ref) const;
	TypeId typeOf(Ref ref) const;
	uint32_t temporary(ValType type, uint32_t which = 0);
	const nir::Inst* definition(Ref ref) const;

	void op(uint8_t code) {
		code_.u8(code);
	}
	void simdOp(uint32_t code) {
		code_.u8(0xFD);
		code_.u32(code);
	}
	void localGet(uint32_t local);
	void localSet(uint32_t local);
	void localTee(uint32_t local);
	void i32(uint32_t bits);
	void i64(uint64_t bits);
	void v128(uint64_t low, uint64_t high);
	void shuffle(const uint8_t (&lanes)[16]);
	/// `low + offset` as an address constant or addend.
	void addressConst(uint64_t address);
	void addressOp(op::IntOp operation);

	void part(Ref ref, uint32_t p);
	/// Whether all bytes of a vector are 0.
	bool isZero(Ref ref) const;
	void repeated(TypeId elem, uint64_t bits);
	static uint32_t maskWidth(uint32_t lanes) {
		return 16 / lanes;
	}
	uint32_t bytesOfMask(Ref ref) const;
	/// Part `p` of the integers that `source` gives with lanes of `from` bytes, as lanes of `to` bytes.
	void resize(uint32_t from, uint32_t to, uint32_t p, uint32_t sourceParts, bool isSigned, bool saturates,
	            const Push& source);
	/// Part `p` of a mask with lanes of `bytes` bytes.
	void mask(Ref ref, uint32_t bytes, uint32_t p);
	/// The lanes of a mask as the bits of an `i32`.
	void bits(Ref ref);
	bool isAllOn(Ref ref) const;

	void laneOf(TypeId elem, uint32_t lane);               ///< v128 -> the lane, an integer zero-extended
	void replaceLane(TypeId elem, uint32_t lane);          ///< v128, scalar -> v128
	void splat(TypeId elem);                               ///< scalar -> v128
	void lanes(Shape shape, uint32_t p, const Push& lane); ///< one lane after the other
	void loadPart(Ref address, Shape shape, uint32_t p);
	void storePart(Ref address, Shape shape, uint32_t p, const std::function<void()>& value);
	void memoryLane(bool store, uint32_t bytes, uint32_t offset, uint32_t lane);
	/// Replaces the address on the operand stack by whether the memory has `bytes` bytes from it on.
	void spaceBefore(uint32_t bytes);

	void binary(const nir::Inst& inst, Shape shape, uint32_t p);
	void shift(const nir::Inst& inst, Shape shape, uint32_t p);
	void compare(const nir::Inst& inst, uint32_t p);
	void cast(const nir::Inst& inst, Shape to, uint32_t p);
	void shuffleLanes(const nir::Inst& inst, Shape shape, uint32_t p);
	void step(const nir::Inst& inst, Shape shape, uint32_t p);
	void loadMasked(const nir::Inst& inst, Shape shape, uint32_t result);
	void storeMasked(const nir::Inst& inst);
	void storePacked(const nir::Inst& inst);
	void gather(const nir::Inst& inst, Shape shape, uint32_t result);
	void reduce(const nir::Inst& inst);
#endif
};

} // namespace nautilus::wasm::detail
