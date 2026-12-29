
#pragma once

#include "Block.hpp"
#include "ConstantBranches.hpp"
#include "TraceOperation.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "tag/TagRecorder.hpp"
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nautilus::tracing {

using Arena = common::Arena;

class ExecutionTrace;

/// One region (docs/region.md) recorded into a trace: what the region() call site said
/// about itself, and which region encloses it.
///
/// Metadata only. A region has no operation of its own and its blocks are ordinary
/// blocks, so nothing downstream has to know about this table -- it exists so a trace can
/// be read back against the source it came from, and so a malformed region can be
/// reported against its call site. The blocks that bounded the body while it was being
/// traced are deliberately not part of this: the tracer splices them out as soon as the
/// function is traced (ExecutionTrace::collapseRegionSeams), and the operations that came
/// out of the body keep pointing here.
struct RegionSpec {
	RegionAttributes attributes;
	/// The region this one was opened inside, or NO_REGION for a region opened directly
	/// in the function body.
	RegionIndex parent = NO_REGION;
};

/// Bundles a traced function's execution trace with its metadata.
struct TraceFunctionDefinition {
	std::string name;
	std::unique_ptr<ExecutionTrace> trace;
	std::unordered_map<std::string, std::string> attributes;
	/// Where this function was registered (docs/engine.md); unknown for a function traced
	/// without going through a registration entry point that captures one.
	SourceLocation location;
	/// Every identity that denotes this body. Usually one: the
	/// NautilusFunctionDefinition it was traced from, or nothing at all for a
	/// module-registered entry function.
	///
	/// It can be more than one. A NautilusFunction may share a name with a
	/// module-registered entry function -- the demo registers `factorial` both
	/// ways -- and the trace loop then traces the body once and skips the
	/// duplicate. Both identities still denote that single body, and all of
	/// them must resolve to one function-table entry, or a call site and the
	/// definition it targets end up under different names.
	std::vector<const void*> definitions;
};

/**
 * @brief Container for traced functions, each represented by a TraceFunctionDefinition.
 *
 * TraceModule manages a collection of function traces used to support tracing of nested
 * Nautilus functions, where the root "execute" function may call other Nautilus functions
 * that need to be traced and compiled separately.
 *
 * @note This class is move-only (copy operations are deleted)
 * @see ExecutionTrace
 * @see TraceContext::startTrace
 */
class TraceModule {
public:
	TraceModule() = default;
	~TraceModule() = default;

	TraceModule(const TraceModule&) = delete;
	TraceModule& operator=(const TraceModule&) = delete;
	TraceModule(TraceModule&&) = default;
	TraceModule& operator=(TraceModule&&) = default;

	/**
	 * @brief Creates and adds a new function trace to the module.
	 *
	 * Creates a new ExecutionTrace for the given function name that
	 * allocates its Blocks and TraceOperations from the supplied Arena.
	 * If a function with the same name already exists, it will be replaced.
	 *
	 * @param functionName Name of the function to trace.
	 * @param arena Arena backing the trace's allocations; must outlive
	 *              the returned trace and the enclosing TraceModule.
	 * @return Reference to the newly created ExecutionTrace.
	 */
	ExecutionTrace& addNewFunction(std::string_view functionName, Arena& arena);

	/// Associates generic attributes with a previously added function.
	void setFunctionAttributes(const std::string& functionName,
	                           const std::unordered_map<std::string, std::string>& attrs);

	/// Records where a previously added function was registered (docs/engine.md).
	void setFunctionLocation(const std::string& functionName, const SourceLocation& location);

	/// Records another identity that denotes @p functionName's body. Ignores
	/// nullptr (a module-registered entry has no definition object) and
	/// duplicates.
	void addFunctionDefinition(const std::string& functionName, const void* definition);

	/// Returns the TraceFunctionDefinition for a function, or nullptr if not found.
	TraceFunctionDefinition* getFunctionDefinition(const std::string& functionName);
	const TraceFunctionDefinition* getFunctionDefinition(const std::string& functionName) const;

	/// Convenience: returns the execution trace for a function, or nullptr.
	ExecutionTrace* getFunction(const std::string& functionName);
	const ExecutionTrace* getFunction(const std::string& functionName) const;

	/// Convenience: returns the attributes for a function (empty map if none).
	const std::unordered_map<std::string, std::string>& getFunctionAttributes(const std::string& functionName) const;

	/// Convenience: returns where a function was registered, or an unknown location if it
	/// has none or the function does not exist.
	SourceLocation getFunctionLocation(const std::string& functionName) const;

	bool hasFunction(const std::string& functionName) const;

	/// Returns all function names in sorted order.
	std::vector<std::string> getFunctionNames() const;

	std::string toString() const;

private:
	std::unordered_map<std::string, TraceFunctionDefinition> functions;
};

/**
 * @brief The execution trace captures the trace of a program.
 *
 * An ExecutionTrace allocates all of its Blocks and TraceOperations from an
 * externally provided Arena.  Callers (the trace contexts, the engine, etc.)
 * are responsible for the Arena's lifetime and may reuse a single Arena
 * across multiple trace/compile cycles to amortise allocation costs.
 */
class ExecutionTrace {
public:
	/**
	 * @brief Constructs a new execution trace that allocates its Blocks and
	 * TraceOperations from the supplied Arena.
	 *
	 * The Arena must outlive the ExecutionTrace.  Long-lived components
	 * (e.g. a JIT compiler or Engine) can keep a single Arena alive across
	 * many trace/compile cycles and call Arena::softReset() between them
	 * to reuse the memory.
	 *
	 * @param arena Non-owning reference to the Arena to allocate from.
	 */
	explicit ExecutionTrace(Arena& arena);

	/**
	 * Destroys the trace, including explicit destruction of all
	 * arena-allocated Blocks and TraceOperations.  The Arena itself is left
	 * untouched so the caller can softReset() and reuse it for the next
	 * trace.
	 */
	~ExecutionTrace();

	// ExecutionTrace is neither copyable nor movable: Block and TraceOperation
	// instances hold pointers into the Arena, and moving them would leave
	// those pointers dangling.  Callers that need ownership transfer should
	// heap-allocate the trace via std::unique_ptr<ExecutionTrace>, which
	// moves the pointer rather than the object.
	ExecutionTrace(const ExecutionTrace&) = delete;
	ExecutionTrace& operator=(const ExecutionTrace&) = delete;
	ExecutionTrace(ExecutionTrace&&) = delete;
	ExecutionTrace& operator=(ExecutionTrace&&) = delete;

	/**
	 * @brief Adds an operation with a result to the trace
	 * @param snapshot The current execution snapshot
	 * @param operation The operation to add
	 * @param resultType The type of the result value
	 * @param inputs The input operands for the operation
	 * @return TypedValueRef& Reference to the resulting value
	 */
	TypedValueRef& addOperationWithResult(Snapshot& snapshot, Op& operation, Type& resultType,
	                                      std::initializer_list<InputVariant> inputs);

	/**
	 * @brief Adds a comparison operation to the trace with branch probability
	 * @param snapshot The current execution snapshot
	 * @param inputs The input value to compare
	 * @param probability The branch probability for this comparison
	 */
	void addCmpOperation(Snapshot& snapshot, const TypedValueRef& inputs, const double probability);

	/**
	 * @brief Adds an assignment operation to the trace
	 * @param snapshot The current execution snapshot
	 * @param targetRef The target value reference
	 * @param srcRef The source value reference
	 * @param resultType The type of the result
	 * @return TypedValueRef& Reference to the resulting value
	 */
	TypedValueRef& addAssignmentOperation(Snapshot&, const TypedValueRef& targetRef, const TypedValueRef& srcRef,
	                                      Type resultType);

	/**
	 * @brief Appends a tagged unconditional jump to @p targetBlock.
	 *
	 * Unlike the jumps synthesised by processControlFlowMerge, this one carries a
	 * snapshot and is registered in the tag map, so re-reaching the same call site
	 * under an unchanged state is recognised as a control-flow re-entry by
	 * checkTag() and merged like any other repeated operation. Used to mark the
	 * boundaries of a region (docs/region.md) in the enclosing trace.
	 */
	void addJumpOperation(Snapshot& snapshot, uint32_t targetBlock);

	/**
	 * @brief Adds a return operation to the trace
	 * @param snapshot The current execution snapshot
	 * @param type The type of the return value
	 * @param ref The value reference being returned
	 */
	void addReturn(Snapshot&, Type type, const TypedValueRef& ref);

	/**
	 * @brief Checks if a tag exists for the given snapshot
	 * @param snapshot The snapshot to check
	 * @return bool True if the tag exists, false otherwise
	 */
	bool checkTag(Snapshot& snapshot);

	/// The block that the last control-flow merge (checkTag) moved the merged operations into
	uint32_t lastMergeBlock = 0;

	/**
	 * @brief Resets the execution state of the trace
	 */
	void resetExecution();

	/**
	 * @brief Advances to the next operation in the trace
	 */
	void nextOperation();

	/**
	 * @brief Adds arguments that are passed to the traced function
	 * @param argument
	 */
	TypedValueRef& setArgument(Type type, size_t index);

	/**
	 * @brief Returns all arguments of this trace.
	 * @return std::vector<ValueRef>
	 */
	const std::vector<TypedValueRef>& getArguments();

	/**
	 * @brief Creates a new block in the trace.
	 * @return
	 */
	uint32_t createBlock();

	/**
	 * @brief Returns the reference to a specific block
	 * @param blockIndex
	 * @return Block&
	 */
	Block& getBlock(uint32_t blockIndex);

	/**
	 * @brief Returns a reference to all blocks.
	 *
	 * Blocks are owned by the trace's Arena; the vector stores non-owning
	 * pointers whose target addresses are stable for the lifetime of the
	 * trace.
	 * @return std::vector<Block*>&
	 */
	std::vector<Block*>& getBlocks();

	/**
	 * @brief Returns a reference to the underlying arena used to allocate
	 * blocks and operations.  Phases that need to mint new TraceOperation /
	 * Block instances (e.g. during SSA construction) should use this arena
	 * instead of allocating on the heap directly.
	 */
	Arena& getArena();

	/**
	 * @brief Returns the index to the current block.
	 * @return uint32_t
	 */
	uint32_t getCurrentBlockIndex() const;

	/**
	 * @brief Adds an operation without a result to the trace
	 * @param snapshot The current execution snapshot
	 * @param operation The operation to add
	 * @param inputs The input operands for the operation
	 */
	void addOperation(Snapshot& snapshot, Op& operation, std::initializer_list<InputVariant> inputs);

	/**
	 * @brief Returns the current block
	 * @return Block&
	 */
	Block& getCurrentBlock();

	/**
	 * @brief Returns the current operation being traced
	 * @return TraceOperation& Reference to the current operation
	 */
	TraceOperation& getCurrentOperation();

	/**
	 * @brief Sets the current block
	 * @param index
	 */
	void setCurrentBlock(uint32_t index);

	/**
	 * @brief Processes a control flow merge
	 * @param blockIndex
	 * @param operationIndex
	 * @return Block&
	 */
	Block& processControlFlowMerge(operation_identifier oi);

	/**
	 * @brief Returns the return reference
	 * @return  std::shared_ptr<OperationRef>
	 */
	std::vector<operation_identifier> getReturn();

	/**
	 * @brief Converts the execution trace to a string representation
	 * @return std::string String representation of the trace
	 */
	std::string toString() const;

	/**
	 * @brief Gets the next available value reference identifier
	 * @return ValueRef The next value reference ID
	 */
	ValueRef getNextValueRef();

	/**
	 * @brief Records a region traced into this trace and marks its entry block. The
	 * region open at the time becomes the new region's parent.
	 * @return The new region's index in the region table.
	 */
	RegionIndex addRegion(const RegionAttributes& attributes, uint32_t entryBlock);

	/**
	 * @brief Returns every region recorded into this trace, in the order they were
	 * entered. Empty for a trace produced by a tracer that inlines region bodies.
	 */
	const std::vector<RegionSpec>& getRegions() const;

	/**
	 * @brief The innermost region containing both @p first and @p second: their nearest
	 * common ancestor in the nesting, or NO_REGION if they share none (either being
	 * NO_REGION included).
	 */
	RegionIndex commonRegionAncestor(RegionIndex first, RegionIndex second) const;

	/**
	 * @brief Splices the seam blocks region() leaves behind out of a fully traced
	 * function, so a region costs nothing in the trace whichever IR passes run later.
	 *
	 * Engaging a region records a jump from the enclosing block into a fresh entry block
	 * the body is traced in, and a jump from the end of the body into a fresh exit block
	 * the enclosing scope continues in (see TraceContext::traceRegion). Both are blocks
	 * whose single predecessor ends in an unconditional jump to them, and nothing else the
	 * tracer records has that shape: a control-flow merge always has two predecessors, and
	 * a branch arm is reached by a CMP. Each such block is merged into its predecessor --
	 * the jump goes, the block's operations follow the predecessor's -- and the merged
	 * block's region widens to the innermost region containing both, while every
	 * operation keeps naming its own region. The surviving blocks are then renumbered
	 * densely. Linear in the size of the trace, and a no-op for a trace without regions.
	 *
	 * A branch that foldDecidedBranches() turned into a jump leaves the same shape behind
	 * -- the block that was taken has the jump as its only way in -- together with the
	 * block of the direction that was never explored, which is dropped here.
	 *
	 * Only valid once tracing is complete: it invalidates the tag map and every recorded
	 * block index, so it must not run while a scope could still replay the trace.
	 */
	void collapseRegionSeams();

	/**
	 * @brief Replaces every CMP that was decided from a constant and not taken back
	 * (see ConstantBranches) by a jump to the direction that was explored.
	 *
	 * Only valid once tracing is complete, and followed by collapseRegionSeams(), which
	 * splices the jumps out and drops the blocks that were never entered.
	 */
	void foldDecidedBranches() {
		// Almost every trace has no decided branch, so that case stays inline.
		if (constantBranches.getDecisionCount() != 0) {
			foldRemainingDecisions();
		}
	}

	/**
	 * @brief Sets the region every operation recorded from now on belongs to, and
	 * returns the previous one so the caller can restore it when the region ends.
	 *
	 * The tracer brackets a region body with this; everything recorded in between --
	 * by this scope or by any nested one, since they all record into this trace --
	 * is stamped with @p regionIndex.
	 */
	RegionIndex setCurrentRegion(RegionIndex regionIndex);

private:
	/**
	 * @brief Adds a tag for the given snapshot
	 * @param snapshot The snapshot to tag
	 * @param identifier The operation identifier to associate with the tag
	 */
	void addTag(Snapshot& snapshot, operation_identifier& identifier);

public:
	/**
	 * @brief Non-owning pointer to the arena supplied at construction time
	 * that backs all Block and TraceOperation allocations for this trace.
	 * The pointed-to arena must outlive the ExecutionTrace.
	 */
	Arena* arena;
	uint32_t currentBlockIndex;
	ValueRef currentOperationIndex;
	/// Non-owning pointers to arena-allocated Block instances.
	std::vector<Block*> blocks;
	std::vector<operation_identifier> returnRefs;
	ValueRef lastValueRef = 0;
	std::unordered_map<Snapshot, operation_identifier> globalTagMap;

	/// The tag of every copy (TraceContext::traceCopy) recorded into this trace, in recording order. Only filled
	/// when `dump.copySites` is set, and only valid while the function is traced: a tag's root node belongs to the
	/// TagRecorder. materializeCopySites() turns them into copySites once the trace is complete.
	std::vector<const Tag*> copyTags;
	/// The call stack of every recorded copy, innermost return address first; see CopyAttribution.hpp.
	std::vector<std::vector<TagAddress>> copySites;
	void materializeCopySites();

	/// Per-function alloca table.  Each Op::ALLOCA trace operation carries an
	/// AllocaIndex pointing at an entry here.  Copied wholesale to the
	/// resulting FunctionOperation by TraceToIRConversionPhase so backends can
	/// emit one real alloca per entry in the function prologue.
	std::vector<AllocaSpec> allocaSpecs;

	/// Region table; see RegionSpec. Indexed by TraceOperation::regionIndex and by
	/// Block::regionIndex.
	std::vector<RegionSpec> regions;

	/// The region operations recorded right now belong to; see setCurrentRegion.
	RegionIndex currentRegion = NO_REGION;

	/// The constants of this trace and the branches decided from them (`engine.foldConstantBranches`).
	void foldRemainingDecisions();

	ConstantBranches constantBranches;

	/// Whether foldDecidedBranches() left jumps and unreachable blocks for collapseRegionSeams() to remove.
	bool hasFoldedBranches = false;

	/// Appends a new alloca to the table and returns its index.  Called from
	/// the trace contexts inside the tag-checked traceAlloca lambda, so it
	/// only fires for genuinely new alloca sites — re-traces that hit an
	/// existing tag short-circuit through control-flow merging and never
	/// invoke the lambda.
	AllocaIndex addAllocaSpec(size_t size, size_t align);

	/**
	 * @brief Gets the next available operation identifier
	 * @return operation_identifier The next operation identifier
	 */
	operation_identifier getNextOperationIdentifier();
};

// Defined inline (rather than in ExecutionTrace.cpp) so that callers in other
// translation units (TraceContext.cpp) can
// inline these accessors at their many hot call sites. See issue #432.
inline Block& ExecutionTrace::getCurrentBlock() {
	if (currentBlockIndex >= blocks.size()) {
		throw RuntimeException("Current block index out of bounds: " + std::to_string(currentBlockIndex));
	}
	return *blocks[currentBlockIndex];
}

inline void ExecutionTrace::setCurrentBlock(uint32_t index) {
	if (index >= blocks.size()) {
		throw RuntimeException("Cannot set current block to out of bounds index: " + std::to_string(index));
	}
	currentOperationIndex = 0;
	currentBlockIndex = index;
}

inline void ExecutionTrace::nextOperation() {
	this->currentOperationIndex++;
	auto& block = getCurrentBlock();
	if (currentOperationIndex >= block.operations.size()) {
		throw RuntimeException("Operation index out of bounds: " + std::to_string(currentOperationIndex));
	}
	auto* currentOp = block.operations[currentOperationIndex];
	if (currentOp->op == JMP) {
		auto* nextBlock = std::get<BlockRef*>(currentOp->input[0]);
		setCurrentBlock(nextBlock->block);
	}
}

inline TraceOperation& ExecutionTrace::getCurrentOperation() {
	if (currentOperationIndex >= getCurrentBlock().operations.size()) {
		throw RuntimeException("Current operation index out of bounds: " + std::to_string(currentOperationIndex));
	}
	while (getCurrentBlock().operations[currentOperationIndex]->op == JMP) {
		auto* nextBlock = std::get<BlockRef*>(getCurrentBlock().operations[currentOperationIndex]->input[0]);
		setCurrentBlock(nextBlock->block);
		if (currentOperationIndex >= getCurrentBlock().operations.size()) {
			throw RuntimeException("Current operation index out of bounds after JMP: " +
			                       std::to_string(currentOperationIndex));
		}
	}
	return *getCurrentBlock().operations[currentOperationIndex];
}

} // namespace nautilus::tracing
