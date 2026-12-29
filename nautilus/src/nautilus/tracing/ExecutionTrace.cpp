
#include "nautilus/tracing/ExecutionTrace.hpp"
#include "nautilus/tracing/FunctionNameCache.hpp"
#include <algorithm>
#include <fmt/format.h>
#include <nautilus/config.hpp>
#include <nautilus/exceptions/RuntimeException.hpp>
#include <nautilus/logging.hpp>

namespace nautilus::tracing {

ExecutionTrace& TraceModule::addNewFunction(std::string_view functionName, Arena& arena) {
	auto key = std::string(functionName);
	auto& def = functions[key];
	def.name = key;
	def.trace = std::make_unique<ExecutionTrace>(arena);
	return *def.trace;
}

void TraceModule::setFunctionAttributes(const std::string& functionName,
                                        const std::unordered_map<std::string, std::string>& attrs) {
	auto it = functions.find(functionName);
	if (it != functions.end()) {
		it->second.attributes = attrs;
	}
}

void TraceModule::setFunctionLocation(const std::string& functionName, const SourceLocation& location) {
	auto it = functions.find(functionName);
	if (it != functions.end()) {
		it->second.location = location;
	}
}

void TraceModule::addFunctionDefinition(const std::string& functionName, const void* definition) {
	if (definition == nullptr) {
		return;
	}
	auto it = functions.find(functionName);
	if (it == functions.end()) {
		return;
	}
	auto& definitions = it->second.definitions;
	if (std::find(definitions.begin(), definitions.end(), definition) == definitions.end()) {
		definitions.push_back(definition);
	}
}

TraceFunctionDefinition* TraceModule::getFunctionDefinition(const std::string& functionName) {
	auto it = functions.find(functionName);
	return it != functions.end() ? &it->second : nullptr;
}

const TraceFunctionDefinition* TraceModule::getFunctionDefinition(const std::string& functionName) const {
	auto it = functions.find(functionName);
	return it != functions.end() ? &it->second : nullptr;
}

ExecutionTrace* TraceModule::getFunction(const std::string& functionName) {
	auto it = functions.find(functionName);
	return it != functions.end() ? it->second.trace.get() : nullptr;
}

const ExecutionTrace* TraceModule::getFunction(const std::string& functionName) const {
	auto it = functions.find(functionName);
	return it != functions.end() ? it->second.trace.get() : nullptr;
}

const std::unordered_map<std::string, std::string>&
TraceModule::getFunctionAttributes(const std::string& functionName) const {
	static const std::unordered_map<std::string, std::string> empty;
	auto it = functions.find(functionName);
	return it != functions.end() ? it->second.attributes : empty;
}

SourceLocation TraceModule::getFunctionLocation(const std::string& functionName) const {
	auto it = functions.find(functionName);
	return it != functions.end() ? it->second.location : SourceLocation {};
}

std::string TraceModule::toString() const {
	auto sortedNames = getFunctionNames();
	std::string result;
	for (const auto& name : sortedNames) {
		std::string functionName = name;
		std::transform(functionName.begin(), functionName.end(), functionName.begin(),
		               [](unsigned char c) { return std::toupper(c); });
		result += functionName + ":\n";
		result += functions.at(name).trace->toString();
		result += "\n";
	}
	return result;
}

bool TraceModule::hasFunction(const std::string& functionName) const {
	return functions.find(functionName) != functions.end();
}

std::vector<std::string> TraceModule::getFunctionNames() const {
	std::vector<std::string> names;
	names.reserve(functions.size());
	for (const auto& [name, _] : functions) {
		names.push_back(name);
	}
	std::sort(names.begin(), names.end());
	return names;
}

ExecutionTrace::ExecutionTrace(Arena& arena)
    : arena(&arena), currentBlockIndex(0), currentOperationIndex(0), blocks(), constantBranches(arena) {
	// A typical short trace has only a handful of blocks; reserving a small
	// initial capacity eliminates the first few reallocations of the pointer
	// vector in the tracing hot path.
	blocks.reserve(8);
	globalTagMap.reserve(128);
	createBlock();
}

ExecutionTrace::~ExecutionTrace() {
	// Blocks and TraceOperations are arena-allocated via Arena::create
	// (which registers their destructors with the arena).  The arena runs
	// those destructors when it is softReset() or destroyed, so there is
	// nothing to do here.  Doing it explicitly would double-destruct any
	// operations that the SSA phase removed from a block (e.g. ASSIGN ops
	// erased from block.operations whose objects still live in the arena).
}

Block& ExecutionTrace::getBlock(uint32_t blockIndex) {
	if (blockIndex >= blocks.size()) {
		throw RuntimeException("Block index out of bounds: " + std::to_string(blockIndex));
	}
	return *blocks[blockIndex];
}

uint32_t ExecutionTrace::getCurrentBlockIndex() const {
	return currentBlockIndex;
}

std::vector<Block*>& ExecutionTrace::getBlocks() {
	return blocks;
}

Arena& ExecutionTrace::getArena() {
	return *arena;
}

bool ExecutionTrace::checkTag(Snapshot& snapshot) {
	// check if operation is in global map -> we have a repeating operation ->
	// this is a control-flow merge
	auto globalTabIter = globalTagMap.find(snapshot);
	if (globalTabIter != globalTagMap.end()) {
		auto& ref = globalTabIter->second;
		lastMergeBlock = processControlFlowMerge(ref).blockId;
		return false;
	}

	return true;
}

void ExecutionTrace::addJumpOperation(Snapshot& snapshot, uint32_t targetBlock) {
	if (blocks.empty()) {
		createBlock();
	}
	auto& operations = blocks[currentBlockIndex]->operations;
	auto op = Op::JMP;
	auto* jump =
	    makeTraceOp(*arena, snapshot, op, Type::v, TypedValueRef(0, Type::v), arena->create<BlockRef>(targetBlock));
	jump->regionIndex = currentRegion;
	operations.push_back(jump);
	auto operationIdentifier = getNextOperationIdentifier();
	addTag(snapshot, operationIdentifier);
}

void ExecutionTrace::addReturn(Snapshot& snapshot, Type resultType, const TypedValueRef& ref) {
	if (blocks.empty()) {
		createBlock();
	}
	auto& operations = blocks[currentBlockIndex]->operations;
	auto op = Op::RETURN;
	TraceOperation* newOp;
	if (ref.type == Type::v) {
		newOp = makeTraceOp(*arena, snapshot, op, resultType, TypedValueRef(0, Type::v));
	} else {
		newOp = makeTraceOp(*arena, snapshot, op, resultType, TypedValueRef(0, Type::v), ref);
	}
	newOp->regionIndex = currentRegion;
	operations.push_back(newOp);
	auto operationIdentifier = getNextOperationIdentifier();
	addTag(snapshot, operationIdentifier);

	returnRefs.emplace_back(operationIdentifier);
}

TypedValueRef& ExecutionTrace::addAssignmentOperation(Snapshot& snapshot, const TypedValueRef& targetRef,
                                                      const TypedValueRef& srcRef, Type resultType) {
	if (blocks.empty()) {
		createBlock();
	}
	auto& operations = blocks[currentBlockIndex]->operations;
	auto op = ASSIGN;
	auto* operation = makeTraceOp(*arena, snapshot, op, resultType, targetRef, srcRef);
	operation->regionIndex = currentRegion;
	operations.push_back(operation);
	auto operationIdentifier = getNextOperationIdentifier();
	addTag(snapshot, operationIdentifier);
	return operation->resultRef;
}

void ExecutionTrace::addOperation(Snapshot& snapshot, Op& operation, std::initializer_list<InputVariant> inputs) {
	if (blocks.empty()) {
		createBlock();
	}
	auto& operations = blocks[currentBlockIndex]->operations;
	auto* newOp = makeTraceOp(*arena, snapshot, operation, Type::v, TypedValueRef(0, Type::v), inputs);
	newOp->regionIndex = currentRegion;
	operations.push_back(newOp);
}

TypedValueRef& ExecutionTrace::addOperationWithResult(Snapshot& snapshot, Op& operation, Type& resultType,
                                                      std::initializer_list<InputVariant> inputs) {
	if (blocks.empty()) {
		createBlock();
	}

	auto& operations = blocks[currentBlockIndex]->operations;
	auto* to =
	    makeTraceOp(*arena, snapshot, operation, resultType, TypedValueRef(getNextValueRef(), resultType), inputs);
	to->regionIndex = currentRegion;
	operations.push_back(to);
	if (constantBranches.enabled) {
		constantBranches.define(to->resultRef.ref, to);
	}

	auto operationIdentifier = getNextOperationIdentifier();
	addTag(snapshot, operationIdentifier);
	return to->resultRef;
}

// Adds a comparison operation to the execution trace
// This consists of a snapshot, the comparison input, two blocks for true and false branches, and the branch probability
void ExecutionTrace::addCmpOperation(Snapshot& snapshot, const TypedValueRef& condition, const double probability) {
	if (blocks.empty()) {
		createBlock();
	}

	// create if and else blocks
	auto trueBlock = createBlock();
	getBlock(trueBlock).predecessors.emplace_back(getCurrentBlockIndex());
	auto falseBlock = createBlock();
	getBlock(falseBlock).predecessors.emplace_back(getCurrentBlockIndex());
	auto& operations = blocks[currentBlockIndex]->operations;
	auto* trueBlockRef = arena->create<BlockRef>(trueBlock);
	auto* falseBlockRef = arena->create<BlockRef>(falseBlock);
	auto* cmpOp = makeTraceOp(*arena, snapshot, CMP, Type::v, TypedValueRef(getNextValueRef(), Type::v), condition,
	                          trueBlockRef, falseBlockRef, probability);
	cmpOp->regionIndex = currentRegion;
	operations.push_back(cmpOp);
	auto operationIdentifier = getNextOperationIdentifier();
	addTag(snapshot, operationIdentifier);
}

uint32_t ExecutionTrace::createBlock() {
	auto blockId = static_cast<uint32_t>(blocks.size());
	auto* block = arena->create<Block>(blockId);
	// A block belongs to whichever region was open when it was created: the region's own
	// blocks, the blocks of the branches and loops inside it, and the merge blocks the
	// tracer synthesises along the way. The one exception is a region's entry block,
	// which is created by the enclosing scope and re-stamped by addRegion below. Once the
	// function is traced, collapseRegionSeams widens the blocks it merges code of more
	// than one region into.
	block->regionIndex = currentRegion;
	blocks.push_back(block);
	return block->blockId;
}

Block& ExecutionTrace::processControlFlowMerge(operation_identifier oi) {
	if (oi.blockIndex == currentBlockIndex) {
		throw RuntimeException("Invalid trace. This is maybe caused by a constant loop.");
	}

	// create new merge block
	auto mergedBlockId = createBlock();
	// perform a control flow merge and merge the current block with operations in
	// some other block.
	auto& referenceBlock = *blocks[oi.blockIndex];
	auto& currentBlock = *blocks[currentBlockIndex];

	auto& mergeBlock = getBlock(mergedBlockId);
	mergeBlock.type = Block::Type::ControlFlowMerge;

	// 1. move operation pointers to new block
	// Pointers are stable (arena-allocated), so we only move the entries in
	// the operations vector; the TraceOperation objects themselves stay put.
	for (uint32_t opIndex = oi.operationIndex; opIndex < referenceBlock.operations.size(); opIndex++) {
		auto* sourceOperation = referenceBlock.operations[opIndex];
		auto opType = sourceOperation->op;
		auto opTag = sourceOperation->tag;
		auto operationReference = mergeBlock.addOperation(sourceOperation);
		// Update the tag map after moving the operation.

		if (opType == RETURN) {
			for (auto& returnRef : returnRefs) {
				if (returnRef.blockIndex == referenceBlock.blockId && returnRef.operationIndex == opIndex) {
					returnRef = operationReference;
				}
			}
		} else {
			globalTagMap[opTag] = operationReference;
		}
	}

	// remove content beyond opID
	referenceBlock.operations.erase(referenceBlock.operations.begin() + oi.operationIndex,
	                                referenceBlock.operations.end());

	// add jump from referenced block to merge block.  Each JMP gets its own
	// arena-allocated BlockRef so that later phases (e.g. SSA construction)
	// can mutate the arguments lists independently.
	referenceBlock.addOperation(makeTraceOp(*arena, Op::JMP, arena->create<BlockRef>(mergedBlockId)));

	// add jump from current block to merge block
	currentBlock.addOperation(makeTraceOp(*arena, Op::JMP, arena->create<BlockRef>(mergedBlockId)));

	mergeBlock.predecessors.emplace_back(oi.blockIndex);
	mergeBlock.predecessors.emplace_back(currentBlockIndex);
	setCurrentBlock(mergedBlockId);

	// update predecessors of merge merge block
	auto* lastMergeOperation = mergeBlock.operations[mergeBlock.operations.size() - 1];
	if (lastMergeOperation->op == Op::CMP || lastMergeOperation->op == Op::JMP) {
		for (auto& input : lastMergeOperation->input) {
			if (auto* blockRefPtr = std::get_if<BlockRef*>(&input)) {
				auto& blockPredecessor = getBlock((*blockRefPtr)->block).predecessors;
				std::replace(blockPredecessor.begin(), blockPredecessor.end(), oi.blockIndex, mergedBlockId);
				std::replace(blockPredecessor.begin(), blockPredecessor.end(), currentBlockIndex, mergedBlockId);
			}
		}
	}
	return mergeBlock;
}

TypedValueRef& ExecutionTrace::setArgument(Type type, size_t index) {
	++lastValueRef;
	ValueRef argRef = index + 1;
	auto& arguments = blocks[0]->arguments;
	if (arguments.size() < argRef) {
		arguments.resize(argRef);
	}
	arguments[index] = TypedValueRef(argRef, type);
	return arguments[index];
}

std::vector<operation_identifier> ExecutionTrace::getReturn() {
	return returnRefs;
}

ValueRef ExecutionTrace::getNextValueRef() {
	return ++lastValueRef;
}

RegionIndex ExecutionTrace::addRegion(const RegionAttributes& attributes, uint32_t entryBlock) {
	auto regionIndex = static_cast<RegionIndex>(regions.size());
	// The region open at the moment this one is entered is its parent, which is what
	// makes a nested region's chain of enclosing regions recoverable from the table.
	regions.push_back(RegionSpec {attributes, currentRegion});
	// The entry block was created by the enclosing scope, but it is the first block of
	// the body -- it belongs to the new region. The exit block keeps the enclosing
	// region: that is where the enclosing scope continues.
	getBlock(entryBlock).regionIndex = regionIndex;
	return regionIndex;
}

const std::vector<RegionSpec>& ExecutionTrace::getRegions() const {
	return regions;
}

RegionIndex ExecutionTrace::commonRegionAncestor(RegionIndex first, RegionIndex second) const {
	// Walking `first`'s chain and testing each link against `second`'s costs at most
	// depth^2 comparisons on a nesting that is a handful of levels deep in practice.
	for (auto outer = first; outer != NO_REGION && outer < regions.size(); outer = regions[outer].parent) {
		for (auto inner = second; inner != NO_REGION && inner < regions.size(); inner = regions[inner].parent) {
			if (inner == outer) {
				return outer;
			}
		}
	}
	return NO_REGION;
}

namespace {

/// Renames the target of every block reference @p operation carries, if any; only a
/// terminator (JMP, CMP) carries one.
template <typename Rename>
void renameBlockTargets(TraceOperation& operation, Rename&& rename) {
	for (auto& input : operation.input) {
		if (auto* blockRef = std::get_if<BlockRef*>(&input)) {
			rename((*blockRef)->block);
		}
	}
}

} // namespace

void ExecutionTrace::foldRemainingDecisions() {
	// Often every decision was taken back, as in a loop over a constant bound: find that out before anything is
	// set up.
	const auto decisions = constantBranches.getDecisions();
	if (std::ranges::all_of(decisions, [](const auto& decision) { return decision.takenBack; })) {
		return;
	}
	std::unordered_map<const TraceOperation*, bool> directions;
	for (const auto& decision : decisions) {
		if (!decision.takenBack) {
			directions.emplace(decision.branch, decision.direction);
		}
	}
	for (auto* block : blocks) {
		// A block that was dropped below, as the direction of an earlier branch that was never explored.
		if (block == nullptr || block->operations.empty() || block->operations.back()->op != Op::CMP) {
			continue;
		}
		auto*& branch = block->operations.back();
		const auto decided = directions.find(branch);
		if (decided == directions.end()) {
			continue;
		}
		auto* taken = std::get<BlockRef*>(branch->input[decided->second ? 1 : 2]);
		auto* skipped = std::get<BlockRef*>(branch->input[decided->second ? 2 : 1]);
		if (!getBlock(skipped->block).operations.empty()) {
			throw RuntimeException(
			    "Invalid trace: a branch that was folded on a constant has operations on both sides.");
		}
		blocks[skipped->block] = nullptr;
		branch = makeTraceOp(*arena, Op::JMP, taken);
		hasFoldedBranches = true;
	}
}

void ExecutionTrace::collapseRegionSeams() {
	if (regions.empty() && !hasFoldedBranches) {
		return;
	}
	const auto blockCount = static_cast<uint32_t>(blocks.size());
	// The blocks foldDecidedBranches() dropped are gone already and have to be renumbered away.
	bool anyMerged = hasFoldedBranches;
	// One pass in index order is enough: along a chain of seams (a region opened first
	// thing in another region's body) every link is absorbed by whichever block its
	// predecessor has become, whether that one was itself absorbed before or is only
	// absorbed later.
	for (uint32_t index = 1; index < blockCount; index++) {
		auto* block = blocks[index];
		if (block == nullptr || block->predecessors.size() != 1) {
			continue;
		}
		const auto predecessorIndex = block->predecessors.front();
		if (predecessorIndex == index || predecessorIndex >= blockCount) {
			continue;
		}
		// The predecessor is live: absorbing a block renames it in its successors'
		// predecessor lists, so no block names an absorbed one.
		auto* predecessor = blocks[predecessorIndex];
		if (predecessor == nullptr || predecessor->operations.empty()) {
			continue;
		}
		auto* jump = predecessor->operations.back();
		if (jump->op != Op::JMP || jump->input.empty()) {
			continue;
		}
		auto* target = std::get_if<BlockRef*>(&jump->input[0]);
		// The jump carries no arguments yet -- SSA construction is what adds them -- so
		// the block's operations can follow the predecessor's as they are.
		if (target == nullptr || (*target)->block != index || !(*target)->arguments.empty()) {
			continue;
		}

		predecessor->operations.pop_back();
		const auto offset = static_cast<uint32_t>(predecessor->operations.size());
		predecessor->operations.insert(predecessor->operations.end(), block->operations.begin(),
		                               block->operations.end());
		for (auto& returnRef : returnRefs) {
			if (returnRef.blockIndex == index) {
				returnRef.blockIndex = predecessorIndex;
				returnRef.operationIndex += offset;
			}
		}
		if (!block->operations.empty()) {
			renameBlockTargets(*block->operations.back(), [&](uint32_t successor) {
				auto& successorPredecessors = getBlock(successor).predecessors;
				std::replace(successorPredecessors.begin(), successorPredecessors.end(), index, predecessorIndex);
			});
		}
		// The block now holds code of two regions -- the enclosing scope's and the
		// body's -- so it names the innermost region containing both. The operations
		// keep naming their own (docs/region.md).
		predecessor->regionIndex = commonRegionAncestor(predecessor->regionIndex, block->regionIndex);
		block->operations.clear();
		block->predecessors.clear();
		blocks[index] = nullptr;
		anyMerged = true;
	}
	if (!anyMerged) {
		return;
	}

	// Renumber the survivors densely, and everything that names a block with them.
	std::vector<uint32_t> renumbering(blockCount, 0);
	uint32_t next = 0;
	for (uint32_t index = 0; index < blockCount; index++) {
		if (blocks[index] != nullptr) {
			renumbering[index] = next++;
		}
	}
	const auto rename = [&renumbering](uint32_t& blockIndex) {
		blockIndex = renumbering[blockIndex];
	};
	for (auto* block : blocks) {
		if (block == nullptr) {
			continue;
		}
		rename(block->blockId);
		for (auto& predecessor : block->predecessors) {
			rename(predecessor);
		}
		if (!block->operations.empty()) {
			renameBlockTargets(*block->operations.back(), rename);
		}
	}
	for (auto& returnRef : returnRefs) {
		rename(returnRef.blockIndex);
	}
	blocks.erase(std::remove(blocks.begin(), blocks.end(), nullptr), blocks.end());
	// The absorbed blocks stay in the arena, like the operations SSA construction drops.
	// The tag map named operations by block and position; both are stale now, and no
	// scope replays this trace any more.
	globalTagMap.clear();
	currentBlockIndex = 0;
	currentOperationIndex = 0;
}

RegionIndex ExecutionTrace::setCurrentRegion(RegionIndex regionIndex) {
	auto previous = currentRegion;
	currentRegion = regionIndex;
	return previous;
}

operation_identifier ExecutionTrace::getNextOperationIdentifier() {
	currentOperationIndex = getCurrentBlock().operations.size() - 1;
	return {currentBlockIndex, currentOperationIndex};
}

void ExecutionTrace::resetExecution() {
	currentBlockIndex = 0;
	currentOperationIndex = 0;
}

const std::vector<TypedValueRef>& ExecutionTrace::getArguments() {
	return blocks[0]->arguments;
}

void ExecutionTrace::materializeCopySites() {
	copySites.reserve(copySites.size() + copyTags.size());
	for (const Tag* tag : copyTags) {
		auto& stack = copySites.emplace_back();
		for (const Tag* node = tag; node != nullptr && node->getParent() != nullptr; node = node->getParent()) {
			stack.push_back(node->getContent());
		}
		// The recorder appends frames innermost first, so a tag's leaf is its outermost frame.
		std::reverse(stack.begin(), stack.end());
	}
	copyTags.clear();
}

void ExecutionTrace::addTag(Snapshot& snapshot, operation_identifier& identifier) {
	globalTagMap[snapshot] = identifier;
}

AllocaIndex ExecutionTrace::addAllocaSpec(size_t size, size_t align) {
	auto index = static_cast<AllocaIndex>(allocaSpecs.size());
	allocaSpecs.push_back({size, align});
	return index;
}

} // namespace nautilus::tracing

namespace fmt {
template <>
struct formatter<nautilus::tracing::ExecutionTrace> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::ExecutionTrace& trace, format_context& ctx) -> format_context::iterator;
};

template <>
struct formatter<nautilus::tracing::Block> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::Block& trace, format_context& ctx) -> format_context::iterator;
};

template <>
struct formatter<nautilus::tracing::TraceOperation> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::TraceOperation& trace, format_context& ctx) -> format_context::iterator;
};

auto formatter<nautilus::tracing::ExecutionTrace>::format(const nautilus::tracing::ExecutionTrace& trace,
                                                          fmt::format_context& ctx) -> format_context::iterator {
	auto out = ctx.out();
	for (size_t i = 0; i < trace.blocks.size(); i++) {
		fmt::format_to(out, "B{}{}", i, *trace.blocks[i]);
	}
	// The region legend: what each `; region #N` above refers to (docs/region.md), printed
	// once at the end of the trace -- the same layout the nautilus IR dump uses for its
	// region legend (see IRGraph.cpp), rather than repeating a region's name in line every
	// time a block opens or re-enters it.
	const bool withLocation = nautilus::log::options::getLogSourceLocations();
	for (size_t i = 0; i < trace.regions.size(); i++) {
		const auto& region = trace.regions[i];
		fmt::format_to(out, "; region #{} = {}", i, region.attributes.toString(withLocation));
		if (region.parent != nautilus::tracing::NO_REGION) {
			fmt::format_to(out, ", nested in #{}", region.parent);
		}
		fmt::format_to(out, "\n");
	}
	return out;
}

auto formatter<nautilus::tracing::Block>::format(const nautilus::tracing::Block& block, format_context& ctx)
    -> format_context::iterator {
	auto out = ctx.out();
	fmt::format_to(out, "(");
	for (size_t i = 0; i < block.arguments.size(); i++) {
		if (i != 0) {
			fmt::format_to(out, ",");
		}
		fmt::format_to(out, "${}:{}", block.arguments[i].ref, toString(block.arguments[i].type));
	}
	fmt::format_to(out, ")");
	if (block.type == nautilus::tracing::Block::Type::ControlFlowMerge) {
		fmt::format_to(out, " ControlFlowMerge");
	}
	// Region reference: just the index, resolved against the legend the ExecutionTrace
	// formatter prints once at the end of the trace (mirrors the nautilus IR block header).
	if (block.regionIndex != nautilus::tracing::NO_REGION) {
		fmt::format_to(out, " ; region #{}", block.regionIndex);
	}
	fmt::format_to(out, "\n");
	for (const auto* operation : block.operations) {
		fmt::format_to(out, "{}\n", *operation);
	}
	return out;
}

template <>
struct formatter<nautilus::tracing::TypedValueRef> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::TypedValueRef& typeValRef, format_context& ctx)
	    -> format_context::iterator {
		auto out = ctx.out();
		fmt::format_to(out, "${}", typeValRef.ref);
		return out;
	}
};

template <>
struct formatter<nautilus::tracing::BlockRef> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::BlockRef& ref, format_context& ctx) -> format_context::iterator {
		auto out = ctx.out();
		fmt::format_to(out, "B{}(", ref.block);
		for (size_t i = 0; i < ref.arguments.size(); i++) {
			if (i != 0) {
				fmt::format_to(out, ",");
			}
			fmt::format_to(out, "{}", ref.arguments[i]);
		}
		fmt::format_to(out, ")");
		return out;
	}
};

template <>
struct formatter<nautilus::tracing::FunctionCall> : formatter<std::string_view> {
	// A native callee's name is resolved only once its function is fully traced
	// (TraceContext::resolveCalleeNames); a trace logged while tracing is still
	// in progress has to look it up itself.
	static std::string_view displayName(const std::string& functionName, void* ptr) {
		return functionName.empty() ? std::string_view(nautilus::tracing::resolveFunctionName(ptr).demangled)
		                            : std::string_view(functionName);
	}

	static auto format(const nautilus::tracing::FunctionCall& call, format_context& ctx) -> format_context::iterator {
		auto out = ctx.out();
		// An internal callee is named by the user -- a NautilusFunction is
		// constructed with its name -- so the spelling is deterministic and
		// safe to print into a checked-in reference dump. A native callee's
		// name comes from dladdr and is a stringified address wherever that
		// misses: different on every machine, so it stays behind the
		// address-logging flag, as the whole call did before.
		if (call.kind == nautilus::tracing::CalleeKind::Internal || nautilus::log::options::getLogAddresses()) {
			fmt::format_to(out, "{}(", displayName(call.functionName, call.ptr));
		} else {
			fmt::format_to(out, "func_*(");
		}

		for (size_t i = 0; i < call.arguments.size(); i++) {
			if (i != 0) {
				fmt::format_to(out, ",");
			}
			fmt::format_to(out, "{}", call.arguments[i]);
		}
		fmt::format_to(out, ")");
		if (!call.destructors.empty()) {
			fmt::format_to(out, " unwind[");
			for (size_t i = call.destructors.size(); i > 0; --i) {
				if (i != call.destructors.size()) {
					fmt::format_to(out, ",");
				}
				const auto& destructor = call.destructors[i - 1];
				if (nautilus::log::options::getLogAddresses()) {
					fmt::format_to(out, "{}({})", displayName(destructor.functionName, destructor.ptr),
					               destructor.address);
				} else {
					fmt::format_to(out, "dtor_*({})", destructor.address);
				}
			}
			fmt::format_to(out, "]");
		}
		return out;
	}
};

template <>
struct formatter<nautilus::ConstantLiteral> : formatter<std::string_view> {
	auto format(nautilus::ConstantLiteral c, format_context& ctx) const -> format_context::iterator;
};

auto formatter<nautilus::tracing::TraceOperation>::format(const nautilus::tracing::TraceOperation& operation,
                                                          format_context& ctx) -> format_context::iterator {
	auto out = ctx.out();
	fmt::format_to(out, "\t{}\t", toString(operation.op));
	fmt::format_to(out, "{}\t", operation.resultRef);
	for (const auto& opInput : operation.input) {
		if (auto inputRef = std::get_if<nautilus::tracing::TypedValueRef>(&opInput)) {
			fmt::format_to(out, "{}\t", *inputRef);
		} else if (auto blockRefPtr = std::get_if<nautilus::tracing::BlockRef*>(&opInput)) {
			fmt::format_to(out, "{}\t", **blockRefPtr);
		} else if (auto fCallPtr = std::get_if<nautilus::tracing::FunctionCall*>(&opInput)) {
			fmt::format_to(out, "{}\t", **fCallPtr);
		} else if (auto constant = std::get_if<nautilus::ConstantLiteral>(&opInput)) {
			fmt::format_to(out, "{}", *constant);
		}
	}
	fmt::format_to(out, ":{}", toString(operation.resultType));
	return out;
}

} // namespace fmt

std::string nautilus::tracing::ExecutionTrace::toString() const {
	return fmt::to_string(*this);
}
