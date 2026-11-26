#include "nautilus/compiler/ir/passes/CoroSplitPass.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/compiler/CoroRuntime.hpp"
#include "nautilus/compiler/ir/blocks/BasicBlock.hpp"
#include "nautilus/compiler/ir/blocks/BasicBlockArgument.hpp"
#include "nautilus/compiler/ir/operations/AllocaOperation.hpp"
#include "nautilus/compiler/ir/operations/ArithmeticOperations/AddOperation.hpp"
#include "nautilus/compiler/ir/operations/BranchOperation.hpp"
#include "nautilus/compiler/ir/operations/CallOperation.hpp"
#include "nautilus/compiler/ir/operations/ConstBooleanOperation.hpp"
#include "nautilus/compiler/ir/operations/ConstFloatOperation.hpp"
#include "nautilus/compiler/ir/operations/ConstIntOperation.hpp"
#include "nautilus/compiler/ir/operations/ConstPtrOperation.hpp"
#include "nautilus/compiler/ir/operations/DestructorOperands.hpp"
#include "nautilus/compiler/ir/operations/FunctionOperation.hpp"
#include "nautilus/compiler/ir/operations/IfOperation.hpp"
#include "nautilus/compiler/ir/operations/IndirectCallOperation.hpp"
#include "nautilus/compiler/ir/operations/LoadOperation.hpp"
#include "nautilus/compiler/ir/operations/LogicalOperations/CompareOperation.hpp"
#include "nautilus/compiler/ir/operations/ReturnOperation.hpp"
#include "nautilus/compiler/ir/operations/StoreOperation.hpp"
#include "nautilus/compiler/ir/passes/Dominators.hpp"
#include "nautilus/compiler/ir/util/ControlFlowUtil.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nautilus::compiler::ir {

namespace {

size_t alignUp(size_t value, size_t alignment) noexcept {
	assert(alignment != 0 && (alignment & (alignment - 1)) == 0);
	return (value + alignment - 1) & ~(alignment - 1);
}

size_t typeByteSize(Type t) noexcept {
	const int8_t bits = getBitWith(t);
	return bits > 0 ? static_cast<size_t>(bits / 8) : 0;
}

bool isRematerializableConstant(const Operation* op) noexcept {
	if (op == nullptr) {
		return false;
	}
	switch (op->getOperationType()) {
	case Operation::OperationType::ConstIntOp:
	case Operation::OperationType::ConstFloatOp:
	case Operation::OperationType::ConstBooleanOp:
	case Operation::OperationType::ConstPtrOp:
		return true;
	default:
		return false;
	}
}

Operation* rematerializeConstant(common::Arena& arena, OperationIdentifier id, const Operation* def) {
	if (const auto* ci = dyn_cast<ConstIntOperation>(def)) {
		return arena.create<ConstIntOperation>(arena, id, ci->getValue(), ci->getStamp());
	}
	if (const auto* cf = dyn_cast<ConstFloatOperation>(def)) {
		return arena.create<ConstFloatOperation>(arena, id, cf->getValue(), cf->getStamp());
	}
	if (const auto* cb = dyn_cast<ConstBooleanOperation>(def)) {
		return arena.create<ConstBooleanOperation>(arena, id, cb->getValue());
	}
	if (const auto* cp = dyn_cast<ConstPtrOperation>(def)) {
		return arena.create<ConstPtrOperation>(arena, id, cp->getValue());
	}
	return nullptr;
}

void rewriteAllOperandsInBlock(BasicBlock& block, const std::unordered_map<const Operation*, Operation*>& repl) {
	if (repl.empty()) {
		return;
	}
	for (auto* op : block.getOperations()) {
		const auto inputs = op->getInputs();
		for (size_t i = 0; i < inputs.size(); ++i) {
			if (auto it = repl.find(inputs[i]); it != repl.end()) {
				op->setInput(i, it->second);
			}
		}
		for (size_t d = 0; d < getDestructorOperandCount(*op); ++d) {
			if (auto it = repl.find(getDestructorOperand(*op, d)); it != repl.end()) {
				setDestructorOperand(*op, d, it->second);
			}
		}
		for (auto* inv : getSuccessorInvocations(*op)) {
			const auto invArgs = inv->getArguments();
			for (size_t a = 0; a < invArgs.size(); ++a) {
				if (auto it = repl.find(invArgs[a]); it != repl.end()) {
					inv->setInput(a, it->second);
				}
			}
		}
	}
}

struct DefLocation {
	BasicBlock* block = nullptr;
	int index = -1; // -1 for BasicBlockArgument, >= 0 for block operation index
};

void transformCoroutineFunction(IRGraph& ir, FunctionOperation& fn) {
	common::Arena& arena = ir.getArena();

	uint32_t nextOpId = 1;
	uint32_t nextBlockId = 1;
	for (const auto* block : fn.getBasicBlocks()) {
		nextBlockId = std::max(nextBlockId, block->getIdentifier().getId() + 1);
		for (const auto* arg : block->getArguments()) {
			nextOpId = std::max(nextOpId, arg->getIdentifier().getId() + 1);
		}
		for (const auto* op : block->getOperations()) {
			nextOpId = std::max(nextOpId, op->getIdentifier().getId() + 1);
		}
	}
	auto freshOpId = [&]() {
		return OperationIdentifier {nextOpId++};
	};
	auto freshBlockId = [&]() {
		return BlockIdentifier {nextBlockId++};
	};

	const Type origReturnType = fn.getOutputArg();
	BasicBlock* origEntry = fn.getEntryBlock();
	assert(origEntry != nullptr);

	const std::vector<BasicBlockArgument*> origEntryArgs = origEntry->getArguments();
	while (!origEntry->getArguments().empty()) {
		origEntry->removeArgument(origEntry->getArguments().size() - 1);
	}

	auto* entryFrameArg = arena.create<BasicBlockArgument>(freshOpId(), Type::ptr);
	auto* dispatchEntry =
	    arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {entryFrameArg});

	const auto framePtrIntrinsic = static_cast<IntrinsicId>(getCoroFramePtrIntrinsicRawId());
	const auto suspendIfIntrinsic = static_cast<IntrinsicId>(getCoroSuspendIfIntrinsicRawId());

	// 1. Lay out fixed coroutine frame sections: Header [0..40), Result [40..), User Args, Promoted Allocas.
	size_t cursor = CoroFrameHeader::kHeaderSize;
	if (origReturnType != Type::v) {
		cursor += typeByteSize(origReturnType);
		cursor = alignUp(cursor, 8);
	}

	std::vector<size_t> argOffsets(origEntryArgs.size(), 0);
	for (size_t i = 0; i < origEntryArgs.size(); ++i) {
		const size_t sz = typeByteSize(origEntryArgs[i]->getStamp());
		cursor = alignUp(cursor, sz);
		argOffsets[i] = cursor;
		cursor += sz;
	}

	const auto& origAllocas = fn.getAllocaSpecs();
	std::vector<Operation*> promotedAllocaPtrs(origAllocas.size(), nullptr);
	for (size_t a = 0; a < origAllocas.size(); ++a) {
		const size_t rawAlign = std::max<size_t>(1, std::min<size_t>(origAllocas[a].align, 8));
		// Round non-power-of-two alignments defensively to next power of two <= 8.
		size_t al = 1;
		while (al < rawAlign && al < 8) {
			al <<= 1;
		}
		cursor = alignUp(cursor, al);
		const size_t offset = cursor;
		cursor += std::max<size_t>(1, origAllocas[a].size);

		// Materialize promoted alloca addresses in dispatchEntry so they dominate 100% of blocks
		// (including all Resume_k blocks and exception landing pads) with zero spill slots.
		auto* offConst =
		    dispatchEntry->addOperation<ConstIntOperation>(freshOpId(), static_cast<int64_t>(offset), Type::ui64);
		promotedAllocaPtrs[a] = dispatchEntry->addOperation<AddOperation>(freshOpId(), entryFrameArg, offConst);
	}

	// 2. Replace AllocaOperation and __nautilus_coro_frame_ptr() across all blocks.
	std::unordered_map<const Operation*, Operation*> directReplacements;
	std::unordered_set<const Operation*> opsToRemove;
	const auto& fnTable = ir.getFunctionTable();

	for (auto* block : fn.getBasicBlocks()) {
		for (auto* op : block->getOperations()) {
			if (auto* allocaOp = dyn_cast<AllocaOperation>(op)) {
				directReplacements[allocaOp] = promotedAllocaPtrs.at(allocaOp->getIndex());
				opsToRemove.insert(allocaOp);
			} else if (auto* callOp = dyn_cast<CallOperation>(op)) {
				const auto calleeId = callOp->getCalleeId();
				if (calleeId != INVALID_FUNCTION_ID && fnTable.contains(calleeId) &&
				    fnTable.get(calleeId).getIntrinsic() == framePtrIntrinsic) {
					directReplacements[callOp] = entryFrameArg;
					opsToRemove.insert(callOp);
				}
			}
		}
	}

	for (auto* block : fn.getBasicBlocks()) {
		rewriteAllOperandsInBlock(*block, directReplacements);
		if (!opsToRemove.empty()) {
			block->removeOperationsIf([&](const Operation* op) { return opsToRemove.contains(op); });
		}
	}

	// 3. Split blocks at every __nautilus_coro_suspend_if(cond) call.
	std::vector<BasicBlock*> bodyBlocks = fn.getBasicBlocks();
	std::vector<BasicBlock*> resumeBlocks;
	std::unordered_set<const BasicBlock*> helperReturnBlocks;

	for (size_t bIdx = 0; bIdx < bodyBlocks.size(); ++bIdx) {
		BasicBlock* cur = bodyBlocks[bIdx];
		const auto& ops = cur->getOperations();
		size_t splitIdx = ops.size();
		CallOperation* suspendCall = nullptr;
		for (size_t i = 0; i < ops.size(); ++i) {
			if (auto* callOp = dyn_cast<CallOperation>(ops[i])) {
				const auto calleeId = callOp->getCalleeId();
				if (calleeId != INVALID_FUNCTION_ID && fnTable.contains(calleeId) &&
				    fnTable.get(calleeId).getIntrinsic() == suspendIfIntrinsic) {
					splitIdx = i;
					suspendCall = callOp;
					break;
				}
			}
		}
		if (suspendCall == nullptr) {
			continue;
		}

		const auto stateIndex = static_cast<uint32_t>(resumeBlocks.size() + 1);
		Operation* condOp = suspendCall->getInputArguments()[0];

		auto* resumeBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
		resumeBlock->setRegionIndex(cur->getRegionIndex());

		std::vector<Operation*> tailOps(ops.begin() + static_cast<std::ptrdiff_t>(splitIdx + 1), ops.end());
		std::unordered_set<const Operation*> movedOrRemoved(ops.begin() + static_cast<std::ptrdiff_t>(splitIdx),
		                                                    ops.end());
		cur->removeOperationsIf([&](const Operation* op) { return movedOrRemoved.contains(op); });
		for (auto* tailOp : tailOps) {
			resumeBlock->addOperation(tailOp);
		}

		auto* suspendRetBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
		auto* stateOff = suspendRetBlock->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kStateOffset), Type::ui64);
		auto* stateAddr = suspendRetBlock->addOperation<AddOperation>(freshOpId(), entryFrameArg, stateOff);
		auto* stateVal =
		    suspendRetBlock->addOperation<ConstIntOperation>(freshOpId(), static_cast<int64_t>(stateIndex), Type::ui32);
		suspendRetBlock->addOperation<StoreOperation>(stateVal, stateAddr);
		suspendRetBlock->addOperation<ReturnOperation>();
		helperReturnBlocks.insert(suspendRetBlock);

		auto* ifOp = cur->addOperation<IfOperation>(condOp, 0.5);
		ifOp->setTrueBlockInvocation(suspendRetBlock);
		ifOp->setFalseBlockInvocation(resumeBlock);

		resumeBlocks.push_back(resumeBlock);
		bodyBlocks.push_back(suspendRetBlock);
		bodyBlocks.push_back(resumeBlock);
	}

	// 4. Shared completion epilogue: null out resumeFn, set state = kDoneState, invoke onComplete if non-null.
	auto* doneDispatchBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
	auto* invokeCbBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
	auto* finalRetBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
	helperReturnBlocks.insert(finalRetBlock);

	{
		// frame->resumeFn = nullptr (offset 0)
		auto* nullPtr = doneDispatchBlock->addOperation<ConstPtrOperation>(freshOpId(), nullptr);
		doneDispatchBlock->addOperation<StoreOperation>(nullPtr, entryFrameArg);

		// frame->state = kDoneState (offset 32)
		auto* stateOff = doneDispatchBlock->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kStateOffset), Type::ui64);
		auto* stateAddr = doneDispatchBlock->addOperation<AddOperation>(freshOpId(), entryFrameArg, stateOff);
		auto* doneVal = doneDispatchBlock->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kDoneState), Type::ui32);
		doneDispatchBlock->addOperation<StoreOperation>(doneVal, stateAddr);

		// cb = frame->onComplete (offset 16)
		auto* cbOff = doneDispatchBlock->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kOnCompleteOffset), Type::ui64);
		auto* cbAddr = doneDispatchBlock->addOperation<AddOperation>(freshOpId(), entryFrameArg, cbOff);
		auto* cbPtr = doneDispatchBlock->addOperation<LoadOperation>(freshOpId(), cbAddr, Type::ptr);
		auto* isNull = doneDispatchBlock->addOperation<CompareOperation>(freshOpId(), cbPtr, nullPtr,
		                                                                 CompareOperation::Comparator::EQ);
		auto* cbIf = doneDispatchBlock->addOperation<IfOperation>(isNull, 0.5);
		cbIf->setTrueBlockInvocation(finalRetBlock);
		cbIf->setFalseBlockInvocation(invokeCbBlock);

		// invokeCbBlock: cb(frame->userCtx, frame)
		auto* ctxOff = invokeCbBlock->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kUserCtxOffset), Type::ui64);
		auto* ctxAddr = invokeCbBlock->addOperation<AddOperation>(freshOpId(), entryFrameArg, ctxOff);
		auto* ctxPtr = invokeCbBlock->addOperation<LoadOperation>(freshOpId(), ctxAddr, Type::ptr);
		FunctionAttributes cbAttrs;
		cbAttrs.noUnwind = true;
		std::array<Operation*, 2> cbArgs = {ctxPtr, entryFrameArg};
		invokeCbBlock->addOperation<IndirectCallOperation>(freshOpId(), cbPtr, std::span<Operation* const>(cbArgs),
		                                                   Type::v, cbAttrs);
		invokeCbBlock->addNextBlock(finalRetBlock, {});

		finalRetBlock->addOperation<ReturnOperation>();
	}

	// Rewrite all original coroutine ReturnOperations to store result (if non-void) and jump to doneDispatchBlock.
	for (auto* block : bodyBlocks) {
		if (helperReturnBlocks.contains(block) || block->getOperations().empty()) {
			continue;
		}
		auto* term = block->getTerminatorOp();
		auto* retOp = dyn_cast<ReturnOperation>(term);
		if (retOp == nullptr) {
			continue;
		}
		if (origReturnType != Type::v && retOp->hasReturnValue()) {
			auto* resOff = arena.create<ConstIntOperation>(
			    arena, freshOpId(), static_cast<int64_t>(CoroFrameHeader::kResultOffset), Type::ui64);
			auto* resAddr = arena.create<AddOperation>(arena, freshOpId(), entryFrameArg, resOff);
			auto* resStore = arena.create<StoreOperation>(arena, retOp->getReturnValue(), resAddr);
			block->addOperationBefore(retOp, resOff);
			block->addOperationBefore(retOp, resAddr);
			block->addOperationBefore(retOp, resStore);
		}
		auto* br = arena.create<BranchOperation>();
		br->getNextBlockInvocation().setBlock(doneDispatchBlock);
		block->replaceTerminatorOperation(br);
	}

	// 5. Build state dispatch tree from dispatchEntry -> origEntry (0) / resumeBlocks[k-1] (k = 1..K).
	std::vector<BasicBlock*> dispatchBlocks;
	dispatchBlocks.push_back(dispatchEntry);

	if (resumeBlocks.empty()) {
		dispatchEntry->addNextBlock(origEntry, {});
	} else {
		auto* stateOff = dispatchEntry->addOperation<ConstIntOperation>(
		    freshOpId(), static_cast<int64_t>(CoroFrameHeader::kStateOffset), Type::ui64);
		auto* stateAddr = dispatchEntry->addOperation<AddOperation>(freshOpId(), entryFrameArg, stateOff);
		auto* curState = dispatchEntry->addOperation<LoadOperation>(freshOpId(), stateAddr, Type::ui32);

		auto* checkZero = dispatchEntry->addOperation<ConstIntOperation>(freshOpId(), 0, Type::ui32);
		auto* isZero = dispatchEntry->addOperation<CompareOperation>(freshOpId(), curState, checkZero,
		                                                             CompareOperation::Comparator::EQ);

		auto* nextCheckBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
		dispatchBlocks.push_back(nextCheckBlock);

		auto* entryIf = dispatchEntry->addOperation<IfOperation>(isZero, 0.5);
		entryIf->setTrueBlockInvocation(origEntry);
		entryIf->setFalseBlockInvocation(nextCheckBlock);

		for (size_t k = 1; k <= resumeBlocks.size(); ++k) {
			BasicBlock* checkBlock = nextCheckBlock;
			auto* kVal = checkBlock->addOperation<ConstIntOperation>(freshOpId(), static_cast<int64_t>(k), Type::ui32);
			auto* isK = checkBlock->addOperation<CompareOperation>(freshOpId(), curState, kVal,
			                                                       CompareOperation::Comparator::EQ);

			BasicBlock* falseTarget = finalRetBlock;
			if (k < resumeBlocks.size()) {
				nextCheckBlock = arena.create<BasicBlock>(arena, freshBlockId(), std::vector<BasicBlockArgument*> {});
				dispatchBlocks.push_back(nextCheckBlock);
				falseTarget = nextCheckBlock;
			}
			auto* kIf = checkBlock->addOperation<IfOperation>(isK, 0.5);
			kIf->setTrueBlockInvocation(resumeBlocks[k - 1]);
			kIf->setFalseBlockInvocation(falseTarget);
		}
	}

	// Assemble complete block list with dispatchEntry at index 0.
	std::vector<BasicBlock*> finalBlocks;
	finalBlocks.reserve(dispatchBlocks.size() + bodyBlocks.size() + 3);
	for (auto* b : dispatchBlocks) {
		finalBlocks.push_back(b);
	}
	for (auto* b : bodyBlocks) {
		finalBlocks.push_back(b);
	}
	finalBlocks.push_back(doneDispatchBlock);
	finalBlocks.push_back(invokeCbBlock);
	finalBlocks.push_back(finalRetBlock);

	fn.rewriteCoroutineSignature(std::move(finalBlocks), {}, {}, Type::v, {});
	fn.setAttribute("coroutine", "split");

	if (const auto fnId = ir.getFunctionTable().findByDefinition(&fn); fnId != INVALID_FUNCTION_ID) {
		ir.getFunctionTableMut().getMut(fnId).setDerivedAttributes(FunctionAttributes {});
	}

	rebuildPredecessorLists(ir);

	// 6. Post-split dominance analysis: spill exact minimal set S of SSA values whose uses are
	// no longer dominated by their definition after adding dispatchEntry -> Resume_k edges.
	const Dominators dom(fn);

	std::unordered_map<const Operation*, DefLocation> defLocs;
	for (auto* block : fn.getBasicBlocks()) {
		for (auto* arg : block->getArguments()) {
			defLocs[arg] = {block, -1};
		}
		const auto& ops = block->getOperations();
		for (size_t i = 0; i < ops.size(); ++i) {
			defLocs[ops[i]] = {block, static_cast<int>(i)};
		}
	}

	std::unordered_map<const Operation*, size_t> spillOffsets;
	std::unordered_set<const Operation*> prePopulatedArgs;
	for (size_t i = 0; i < origEntryArgs.size(); ++i) {
		spillOffsets[origEntryArgs[i]] = argOffsets[i];
		prePopulatedArgs.insert(origEntryArgs[i]);
	}

	// Deterministic spill list & per-block reload list so generated IR is 100% reproducible.
	std::vector<Operation*> defsNeedingStore;
	std::unordered_map<BasicBlock*, std::vector<const Operation*>> blockReloadOrder;
	std::unordered_map<BasicBlock*, std::unordered_set<const Operation*>> blockReloadSet;

	auto noteUse = [&](BasicBlock* useBlock, int useIdx, Operation* usedVal) {
		if (usedVal == nullptr || usedVal == entryFrameArg) {
			return;
		}
		bool dominated = false;
		auto defIt = defLocs.find(usedVal);
		if (defIt != defLocs.end()) {
			const DefLocation& dl = defIt->second;
			if (dom.isReachable(useBlock)) {
				dominated = (dl.block == useBlock) ? (dl.index < useIdx) : dom.dominates(dl.block, useBlock);
			} else {
				dominated = (dl.block == useBlock && dl.index < useIdx);
			}
		}
		if (dominated) {
			return;
		}

		if (!isRematerializableConstant(usedVal) && !spillOffsets.contains(usedVal)) {
			const size_t sz = typeByteSize(usedVal->getStamp());
			assert(sz > 0 && "cannot spill void-typed operation");
			cursor = alignUp(cursor, sz);
			spillOffsets[usedVal] = cursor;
			cursor += sz;
			defsNeedingStore.push_back(usedVal);
		}
		if (blockReloadSet[useBlock].insert(usedVal).second) {
			blockReloadOrder[useBlock].push_back(usedVal);
		}
	};

	for (auto* block : fn.getBasicBlocks()) {
		const auto& ops = block->getOperations();
		for (size_t i = 0; i < ops.size(); ++i) {
			Operation* op = ops[i];
			const int useIdx = static_cast<int>(i);
			for (auto* in : op->getInputs()) {
				noteUse(block, useIdx, in);
			}
			for (size_t d = 0; d < getDestructorOperandCount(*op); ++d) {
				noteUse(block, useIdx, getDestructorOperand(*op, d));
			}
			for (auto* inv : getSuccessorInvocations(*op)) {
				for (auto* arg : inv->getArguments()) {
					noteUse(block, useIdx, arg);
				}
			}
		}
	}

	// Capture original first operation of every block BEFORE inserting stores/reloads so
	// block-top reloads are always placed ahead of all original block operations.
	std::unordered_map<BasicBlock*, Operation*> originalFirstOp;
	for (auto* block : fn.getBasicBlocks()) {
		assert(!block->getOperations().empty());
		originalFirstOp[block] = block->getOperations().front();
	}

	// 6a. Emit spill stores immediately after each spilled SSA value's definition.
	for (Operation* def : defsNeedingStore) {
		if (prePopulatedArgs.contains(def)) {
			continue;
		}
		const auto locIt = defLocs.find(def);
		assert(locIt != defLocs.end());
		BasicBlock* defBlock = locIt->second.block;
		const size_t offset = spillOffsets.at(def);

		auto* offConst = arena.create<ConstIntOperation>(arena, freshOpId(), static_cast<int64_t>(offset), Type::ui64);
		auto* addrOp = arena.create<AddOperation>(arena, freshOpId(), entryFrameArg, offConst);
		auto* storeOp = arena.create<StoreOperation>(arena, def, addrOp);

		if (locIt->second.index < 0) {
			// BasicBlockArgument: store at the very start of defBlock.
			Operation* anchor = originalFirstOp.at(defBlock);
			defBlock->addOperationBefore(anchor, offConst);
			defBlock->addOperationBefore(anchor, addrOp);
			defBlock->addOperationBefore(anchor, storeOp);
		} else {
			// Operation in defBlock: insert immediately after `def`.
			const auto& ops = defBlock->getOperations();
			auto posIt = std::find(ops.begin(), ops.end(), def);
			assert(posIt != ops.end() && (posIt + 1) != ops.end() && "spilled op cannot be a terminator");
			Operation* afterDef = *(posIt + 1);
			defBlock->addOperationBefore(afterDef, offConst);
			defBlock->addOperationBefore(afterDef, addrOp);
			defBlock->addOperationBefore(afterDef, storeOp);
		}
	}

	// 6b. Emit block-top reloads (or constant rematerializations) and rewrite non-dominated uses in each block.
	for (auto* block : fn.getBasicBlocks()) {
		auto orderIt = blockReloadOrder.find(block);
		if (orderIt == blockReloadOrder.end() || orderIt->second.empty()) {
			continue;
		}
		Operation* anchor = originalFirstOp.at(block);
		std::unordered_map<const Operation*, Operation*> localReloads;
		for (const Operation* def : orderIt->second) {
			if (Operation* remat = rematerializeConstant(arena, freshOpId(), def); remat != nullptr) {
				block->addOperationBefore(anchor, remat);
				localReloads[def] = remat;
				continue;
			}
			const size_t offset = spillOffsets.at(def);
			auto* offConst =
			    arena.create<ConstIntOperation>(arena, freshOpId(), static_cast<int64_t>(offset), Type::ui64);
			auto* addrOp = arena.create<AddOperation>(arena, freshOpId(), entryFrameArg, offConst);
			auto* loadOp = arena.create<LoadOperation>(arena, freshOpId(), addrOp, def->getStamp());
			block->addOperationBefore(anchor, offConst);
			block->addOperationBefore(anchor, addrOp);
			block->addOperationBefore(anchor, loadOp);
			localReloads[def] = loadOp;
		}

		// Rewrite all non-dominated uses of `def` in `block` (skipping any spill store we just emitted for `block`'s
		// own args!).
		const auto& ops = block->getOperations();
		bool reachedOriginalOps = false;
		for (size_t i = 0; i < ops.size(); ++i) {
			Operation* op = ops[i];
			if (op == anchor) {
				reachedOriginalOps = true;
			}
			if (!reachedOriginalOps) {
				continue;
			}
			const auto inputs = op->getInputs();
			for (size_t k = 0; k < inputs.size(); ++k) {
				auto rlIt = localReloads.find(inputs[k]);
				if (rlIt == localReloads.end()) {
					continue;
				}
				// Only rewrite if this specific use wasn't dominated (e.g. if `def` is defined later in `block`?
				// Impossible in SSA!).
				auto dlIt = defLocs.find(inputs[k]);
				if (dlIt != defLocs.end() && dlIt->second.block == block) {
					continue;
				}
				op->setInput(k, rlIt->second);
			}
			for (size_t d = 0; d < getDestructorOperandCount(*op); ++d) {
				Operation* dAddr = getDestructorOperand(*op, d);
				auto rlIt = localReloads.find(dAddr);
				if (rlIt == localReloads.end()) {
					continue;
				}
				auto dlIt = defLocs.find(dAddr);
				if (dlIt != defLocs.end() && dlIt->second.block == block) {
					continue;
				}
				setDestructorOperand(*op, d, rlIt->second);
			}
			for (auto* inv : getSuccessorInvocations(*op)) {
				const auto invArgs = inv->getArguments();
				for (size_t a = 0; a < invArgs.size(); ++a) {
					auto rlIt = localReloads.find(invArgs[a]);
					if (rlIt == localReloads.end()) {
						continue;
					}
					auto dlIt = defLocs.find(invArgs[a]);
					if (dlIt != defLocs.end() && dlIt->second.block == block) {
						continue;
					}
					inv->setInput(a, rlIt->second);
				}
			}
		}
	}

	cursor = alignUp(cursor, 8);

	CoroutineMetadata meta;
	meta.lowering = CoroutineMetadata::Lowering::IRStateMachine;
	meta.frameSize = cursor;
	meta.resultOffset = CoroFrameHeader::kResultOffset;
	meta.argOffsets = std::move(argOffsets);
	meta.emissionName = ir.getEmissionName(&fn);
	ir.setCoroutineMetadata(fn.getName(), std::move(meta));
}

} // namespace

bool CoroSplitPass::apply(IRGraph& ir) {
	bool changed = false;
	for (auto* fn : ir.getFunctionOperations()) {
		if (fn == nullptr) {
			continue;
		}
		const auto attr = fn->getAttribute("coroutine");
		if (attr.has_value() && (*attr == "true" || *attr == "ir")) {
			transformCoroutineFunction(ir, *fn);
			changed = true;
		}
	}
	if (changed) {
		rebuildPredecessorLists(ir);
	}
	return changed;
}

} // namespace nautilus::compiler::ir
