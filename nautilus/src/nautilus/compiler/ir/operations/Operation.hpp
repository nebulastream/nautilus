
#pragma once

#include "nautilus/common/Arena.hpp"
#include "nautilus/tracing/Types.hpp"
#include <algorithm>
#include <compare>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <string>

namespace nautilus::tracing {
template <typename T>
class TrieNode;
using TagAddress = uint64_t;
using Tag = TrieNode<TagAddress>;
} // namespace nautilus::tracing

namespace nautilus::compiler::ir {

/// Index into FunctionOperation::getRegionSpecs(). Operations that were not traced
/// inside a region() carry NO_REGION, and so do operations minted by passes rather
/// than by the trace-to-IR conversion.
///
/// Sixteen bits: the index has to fit the two bytes of padding Operation already
/// carries (see the field-order comment there), and the IR table holds one entry per
/// region() call site per enclosing chain rather than one per traced engagement, so it
/// stays orders of magnitude below the limit. Conversion refuses to grow the table past
/// it and leaves the overflow unattributed rather than aliasing a wrong region.
using RegionIndex = uint16_t;
inline constexpr RegionIndex NO_REGION = std::numeric_limits<RegionIndex>::max();

/// Everything the trace knows about where an operation came from: the call stack
/// captured at trace time, and the region() it was traced inside (docs/region.md).
/// Stamped as one unit onto every operation the trace-to-IR conversion mints.
struct OperationProvenance {
	const tracing::Tag* sourceTag = nullptr;
	RegionIndex region = NO_REGION;
};

class OperationIdentifier {
public:
	constexpr OperationIdentifier(uint32_t id) : id(id) {
	}

	constexpr auto operator<=>(const OperationIdentifier&) const = default;
	constexpr bool operator==(const OperationIdentifier&) const = default;

	[[nodiscard]] std::string toString() const;

	[[nodiscard]] constexpr uint32_t getId() const {
		return id;
	}

private:
	uint32_t id;
};

/**
 * @brief Base class for all IR operations.
 *
 * Operation inputs are stored as a `std::span<Operation*>` that points
 * into a buffer allocated from the surrounding `common::Arena`. The
 * buffer is stable for the arena's lifetime (the same lifetime the
 * Operation itself enjoys), so storing inputs out-of-line costs the IR
 * no extra cache pressure compared to a `std::vector` while removing
 * the per-operation heap allocation, capacity word, and dynamic
 * destruction the vector previously required.
 *
 * The vast majority of IR operations have a fixed arity — `AddOp` is
 * always binary, `CastOp` is always unary, `SelectOp` is always
 * ternary. The span is assigned once in the constructor and then only
 * the individual `Operation*` slots are mutated (by `setLeftInput` and
 * friends). Only `BasicBlockInvocation` (which grows via `addArgument`)
 * and `CallOperation::setInputArguments` ever re-seat the span
 * itself; they do so by re-assigning the protected `inputs` member to
 * a span over a freshly allocated arena buffer.
 *
 * Operation has a non-virtual destructor: every derived type knows its
 * own static type at construction time (the arena's `create<T>` call
 * captures it via the destroyThunk), so polymorphic deletion through
 * `Operation*` is never needed. Removing the virtual destructor lets
 * the simple, fixed-arity Operation subclasses (the vast majority:
 * Add, Sub, Cast, Load, Store, Const*, ...) become trivially
 * destructible — the arena then skips registering destructors for
 * them entirely, which both saves memory and accelerates `softReset`.
 */
class Operation {
public:
	enum class OperationType : uint8_t {
		AddOp,
		AndOp,
		NotOp,
		BasicBlockArgument,
		BlockInvocation,
		BranchOp,
		ConstIntOp,
		ConstBooleanOp,
		ConstPtrOp,
		ConstFloatOp,
		CastOp,
		CompareOp,
		DivOp,
		ModOp,
		FunctionOp,
		IfOp,
		LoadOp,
		MulOp,
		MLIR_YIELD,
		NegateOp,
		OrOp,
		CallOp,
		IndirectCallOp,
		ReturnOp,
		SelectOp,
		StoreOp,
		SubOp,
		BinaryComp,
		ShiftOp,
		AllocaOp,
		FunctionAddressOfOp,
	};

	/// Constructs an Operation that has no SSA inputs.
	Operation(OperationType opType, OperationIdentifier identifier, Type type) noexcept
	    : opType(opType), stamp(type), identifier(identifier), inputs() {
	}

	/// Convenience constructor (no identifier, no inputs).
	Operation(OperationType opType, Type type) noexcept : Operation(opType, OperationIdentifier {0}, type) {
	}

	/// Constructs an Operation whose inputs are copied into a freshly
	/// arena-allocated array.
	Operation(common::Arena& arena, OperationType opType, OperationIdentifier identifier, Type type,
	          std::initializer_list<Operation*> ins)
	    : opType(opType), stamp(type), identifier(identifier), inputs(allocateInputs(arena, ins)) {
	}

	/// Variable-length input constructor (used by call-like operations).
	Operation(common::Arena& arena, OperationType opType, OperationIdentifier identifier, Type type,
	          std::span<Operation* const> ins)
	    : opType(opType), stamp(type), identifier(identifier), inputs(allocateInputs(arena, ins)) {
	}

	/// Non-virtual destructor (see class comment).
	~Operation() = default;

	const OperationIdentifier& getIdentifier() const {
		return identifier;
	}

	OperationType getOperationType() const {
		return opType;
	}

	const Type& getStamp() const {
		return stamp;
	}

	bool isConstOperation() const;

	/// Returns a non-owning view over the SSA inputs of this operation.
	std::span<Operation* const> getInputs() const noexcept {
		return inputs;
	}

	/// Replaces the SSA input at @p index. Lets IR passes rewire value edges
	/// generically across every operation kind instead of via per-kind setters.
	void setInput(std::size_t index, Operation* newInput) noexcept {
		inputs[index] = newInput;
	}

	void setSourceTag(const tracing::Tag* tag) const noexcept {
		sourceTag = tag;
	}

	[[nodiscard]] const tracing::Tag* getSourceTag() const noexcept {
		return sourceTag;
	}

	/// The innermost region() this operation was traced inside; see docs/region.md.
	/// Indexes the region table of the FunctionOperation this operation belongs to.
	void setRegionIndex(RegionIndex index) noexcept {
		regionIndex = index;
	}

	[[nodiscard]] RegionIndex getRegionIndex() const noexcept {
		return regionIndex;
	}

	template <typename OP>
	const OP* dynCast() const {
		return OP::classof(this) ? static_cast<const OP*>(this) : nullptr;
	}

protected:
	/// Copies @p ins into a fresh arena-allocated buffer and returns a
	/// span over it.  Returns an empty span when @p ins is empty so the
	/// arena is not hit with a zero-length allocation.
	template <typename Range>
	static std::span<Operation*> allocateInputs(common::Arena& arena, const Range& ins) {
		const std::size_t count = std::size(ins);
		if (count == 0) {
			return {};
		}
		auto* buf = static_cast<Operation**>(arena.allocate(sizeof(Operation*) * count, alignof(Operation*)));
		std::copy(std::begin(ins), std::end(ins), buf);
		return {buf, count};
	}

	void setStamp(Type newStamp) noexcept {
		stamp = newStamp;
	}

	// Field order is chosen so the eight-byte sourceTag lands inside what
	// would otherwise be tail padding: opType (1B) + stamp (1B) pack
	// together, identifier (4B) follows in its natural 4-byte slot, and the
	// span occupies the next 16 bytes.  Total size is identical to the
	// pre-sourceTag layout (32 B on a 64-bit target).
	const OperationType opType;
	Type stamp;
	/// Region provenance (docs/region.md).  Occupies the two bytes of padding
	/// between the two one-byte fields above and the four-byte identifier, so
	/// carrying it costs the IR nothing.
	RegionIndex regionIndex = NO_REGION;
	const OperationIdentifier identifier;
	/// View into the arena-allocated inputs buffer. Fixed-arity ops leave
	/// this span untouched after construction and only mutate the pointers
	/// it refers to; the two re-sizing ops (BasicBlockInvocation,
	/// CallOperation::setInputArguments) re-seat it onto a fresh
	/// arena buffer.
	std::span<Operation*> inputs;
	/// Back-pointer into the tag trie owned by the tracing arena: the call
	/// stack captured at trace time.  Mutable so passes that hand out
	/// `const Operation*` (e.g. constant folding propagating provenance)
	/// can stamp it without leaking the const out.  Lives in what was
	/// previously tail padding, so it does not grow the struct.
	mutable const tracing::Tag* sourceTag = nullptr;
};

// The field reordering above keeps Operation at 32 B on 64-bit targets.
// Bump intentionally and update the layout if this fires.
static_assert(sizeof(Operation) <= 32, "Operation grew unexpectedly; check field packing");

/**
 * @brief LLVM-style tag-based type tests. Every Operation subclass must expose
 * `static bool classof(const Operation*)` returning true for the op types it
 * represents. These helpers then avoid RTTI / dynamic_cast entirely.
 */
template <typename T>
bool isa(const Operation* op) {
	return op != nullptr && T::classof(op);
}

template <typename T>
const T* dyn_cast(const Operation* op) {
	return isa<T>(op) ? static_cast<const T*>(op) : nullptr;
}

template <typename T>
T* dyn_cast(Operation* op) {
	return isa<T>(op) ? static_cast<T*>(op) : nullptr;
}

template <typename T>
const T* cast(const Operation* op) {
	return static_cast<const T*>(op);
}

template <typename T>
T* cast(Operation* op) {
	return static_cast<T*>(op);
}

template <typename T>
T* as(Operation* op) {
	return static_cast<T*>(op);
}

template <typename T>
const T* as(const Operation* op) {
	return static_cast<const T*>(op);
}

class BinaryOperation : public Operation {
public:
	BinaryOperation(common::Arena& arena, OperationType opType, OperationIdentifier identifier, Type type,
	                Operation* left, Operation* right);

	Operation* getLeftInput() const;

	Operation* getRightInput() const;

	void setLeftInput(Operation* newLeftInput);

	void setRightInput(Operation* newRightInput);

	static bool classof(const Operation* op);
};

} // namespace nautilus::compiler::ir

namespace std {
template <>
struct hash<nautilus::compiler::ir::OperationIdentifier> {
	std::size_t operator()(nautilus::compiler::ir::OperationIdentifier k) const noexcept {
		return std::hash<uint32_t> {}(k.getId());
	}
};
} // namespace std
