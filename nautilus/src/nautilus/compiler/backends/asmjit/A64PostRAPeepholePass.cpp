
#include "nautilus/compiler/backends/asmjit/A64PostRAPeepholePass.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include <asmjit/a64.h>
#include <asmjit/core/compiler.h>
#include <cstdint>
#include <vector>

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using namespace ::asmjit::a64;

namespace {

bool isRemovableSelfMove(const InstNode* inst) noexcept {
	if (inst->opCount() != 2) {
		return false;
	}
	const Operand& dst = inst->op(0);
	const Operand& src = inst->op(1);
	if (!dst.isReg() || !src.isReg() || !dst.isPhysReg() || !src.isPhysReg()) {
		return false;
	}
	if (dst.id() != src.id()) {
		return false;
	}

	const InstId id = inst->id();
	switch (id) {
	case Inst::kIdMov: {
		// Only delete 64-bit GPR self-moves. W-register self-moves are a
		// zero-extension idiom and must not be touched.
		const auto& dstReg = dst.as<Gp>();
		const auto& srcReg = src.as<Gp>();
		if (dstReg.isGpX() && srcReg.isGpX()) {
			return true;
		}
		return false;
	}
	case Inst::kIdMov_v:
		// The whole register. fmov Sd,Sd / fmov Dd,Dd and mov Vd.8B zero the
		// upper bits of the V register and are therefore NOT pure no-ops.
		return dst.as<Vec>().isVecB16() && src.as<Vec>().isVecB16();
	default:
		return false;
	}
}

/// True when @p label is bound at the position directly after @p node, i.e.
/// among the run of label nodes that follows it before the next instruction.
/// Only label nodes are skipped: data (constant pools), alignment, or the
/// sentinel ending a function all sit between @p node and the label in the
/// emitted code, so a branch across them is not a fallthrough.
bool isBoundDirectlyAfter(const BaseNode* node, uint32_t labelId) noexcept {
	for (const BaseNode* next = node->next(); next != nullptr && next->isLabel(); next = next->next()) {
		if (next->as<LabelNode>()->labelId() == labelId) {
			return true;
		}
	}
	return false;
}

/// The label operand @p index of @p inst, or nullptr when it is not a label.
const Label* labelOperand(const InstNode* inst, uint32_t index) noexcept {
	if (inst->opCount() <= index || !inst->op(index).isLabel()) {
		return nullptr;
	}
	return &inst->op(index).as<Label>();
}

/// The target of an unconditional `b label`, or nullptr.
const Label* unconditionalTarget(const InstNode* inst) noexcept {
	if (inst->id() != Inst::kIdB || inst->opCount() != 1) {
		return nullptr;
	}
	return labelOperand(inst, 0);
}

/// The branch that is taken when `id`, one on a register or a bit of it, is not; kIdNone for any other instruction.
InstId invertedBranch(InstId id) noexcept {
	switch (id) {
	case Inst::kIdCbz:
		return Inst::kIdCbnz;
	case Inst::kIdCbnz:
		return Inst::kIdCbz;
	case Inst::kIdTbz:
		return Inst::kIdTbnz;
	case Inst::kIdTbnz:
		return Inst::kIdTbz;
	default:
		return Inst::kIdNone;
	}
}

/// Rules 2 and 3 (branch simplification) over the whole node list, once.
/// Returns the number of branches removed.
int64_t simplifyBranches(BaseBuilder* cb) noexcept {
	int64_t removed = 0;
	BaseNode* node = cb->firstNode();
	while (node != nullptr) {
		BaseNode* next = node->next();
		if (!node->isInst()) {
			node = next;
			continue;
		}
		auto* inst = node->as<InstNode>();

		// Rule 2: a branch to the label bound right after it is a no-op. The
		// lowering emits one at nearly every block boundary (each
		// block-argument edge ends in an explicit `b`, and the target is
		// usually emitted next).
		if (const Label* target = unconditionalTarget(inst)) {
			if (isBoundDirectlyAfter(node, target->id())) {
				cb->removeNode(node);
				++removed;
			}
			node = next;
			continue;
		}

		// Rule 3: `b.cond A; b B; A:` -> `b.!cond B; A:`, and likewise for
		// cbz/cbnz and tbz/tbnz. The `b` is not a branch target itself (it directly follows
		// the conditional branch), so folding it into the inverted branch
		// removes one taken branch from the path that previously went through
		// it.
		const InstId realId = BaseInst::extractRealId(inst->id());
		const arm::CondCode cond = BaseInst::extractARMCondCode(inst->id());
		const bool isCondBranch = realId == Inst::kIdB && cond != arm::CondCode::kAL && cond != arm::CondCode::kNA;
		const InstId inverted = invertedBranch(realId);
		if ((isCondBranch || inverted != Inst::kIdNone) && next != nullptr && next->isInst()) {
			auto* jump = next->as<InstNode>();
			const uint32_t labelIndex = isCondBranch ? 0 : inst->opCount() - 1;
			const Label* condTarget = labelOperand(inst, labelIndex);
			const Label* jumpTarget = unconditionalTarget(jump);
			if (condTarget != nullptr && jumpTarget != nullptr && isBoundDirectlyAfter(jump, condTarget->id())) {
				if (isCondBranch) {
					inst->setId(BaseInst::composeARMInstId(Inst::kIdB, arm::negateCond(cond)));
				} else {
					inst->setId(inverted);
				}
				inst->setOp(labelIndex, *jumpTarget);
				next = jump->next();
				cb->removeNode(jump);
				++removed;
			}
		}
		node = next;
	}
	return removed;
}

// ---- rule 4: copy forwarding ----------------------------------------------------------------------------------

/// A set of registers: x0..x30 are the bits 0..30, v0..v31 the bits 32..63.
using RegMask = uint64_t;
constexpr RegMask kAllRegs = ~RegMask {0};

/// The bit of a register; none for `sp` and the zero register, all for a register that is not a physical one.
RegMask maskOfReg(const BaseReg& reg) noexcept {
	if (!reg.isPhysReg()) {
		return kAllRegs;
	}
	if (reg.group() == RegGroup::kGp) {
		return reg.id() < 31 ? RegMask {1} << reg.id() : 0;
	}
	if (reg.group() == RegGroup::kVec && reg.id() < 32) {
		return RegMask {1} << (32 + reg.id());
	}
	return kAllRegs;
}

/// The registers that operand `index` of `inst` names.
RegMask maskOfOperand(const InstNode* inst, uint32_t index) noexcept {
	const Operand& op = inst->op(index);
	if (op.isReg()) {
		return maskOfReg(op.as<BaseReg>());
	}
	if (op.isMem()) {
		const auto& mem = op.as<Mem>();
		RegMask mask = 0;
		if (mem.hasBaseReg()) {
			mask |= mem.baseId() < 31 ? RegMask {1} << mem.baseId() : 0;
		}
		if (mem.hasIndexReg()) {
			mask |= mem.indexId() < 31 ? RegMask {1} << mem.indexId() : 0;
		}
		return mask;
	}
	return 0;
}

/// Every register that `inst` names, but for its first operand if `skipFirst`.
RegMask mentioned(const InstNode* inst, bool skipFirst = false) noexcept {
	RegMask mask = 0;
	for (uint32_t i = skipFirst ? 1 : 0; i < inst->opCount(); ++i) {
		mask |= maskOfOperand(inst, i);
	}
	return mask;
}

/// An instruction that does nothing to a register but write all of its first operand, which it reads only if it
/// names it again. An allow-list: `movk`, `bfi` or an insertion into a vector read what they write, a load with
/// writeback changes its base, and whatever is not listed may do either.
bool isPureDefinition(const InstNode* inst) noexcept {
	if (inst->opCount() < 2 || !inst->op(0).isReg() || !inst->op(0).as<BaseReg>().isPhysReg()) {
		return false;
	}
	for (uint32_t i = 1; i < inst->opCount(); ++i) {
		if (inst->op(i).isMem() && inst->op(i).as<Mem>().isPreOrPost()) {
			return false;
		}
	}
	const auto& dst = inst->op(0).as<BaseReg>();
	const InstId id = BaseInst::extractRealId(inst->id());
	if (dst.group() == RegGroup::kGp) {
		if (dst.id() >= 29) {
			return false;
		}
		switch (id) {
		case Inst::kIdAdd:
		case Inst::kIdAdds:
		case Inst::kIdSub:
		case Inst::kIdSubs:
		case Inst::kIdAnd:
		case Inst::kIdAnds:
		case Inst::kIdOrr:
		case Inst::kIdEor:
		case Inst::kIdBic:
		case Inst::kIdOrn:
		case Inst::kIdEon:
		case Inst::kIdNeg:
		case Inst::kIdMvn:
		case Inst::kIdMul:
		case Inst::kIdMadd:
		case Inst::kIdMsub:
		case Inst::kIdSmulh:
		case Inst::kIdUmulh:
		case Inst::kIdSmull:
		case Inst::kIdUmull:
		case Inst::kIdSdiv:
		case Inst::kIdUdiv:
		case Inst::kIdLsl:
		case Inst::kIdLsr:
		case Inst::kIdAsr:
		case Inst::kIdRor:
		case Inst::kIdUbfx:
		case Inst::kIdSbfx:
		case Inst::kIdSxtb:
		case Inst::kIdSxth:
		case Inst::kIdSxtw:
		case Inst::kIdUxtb:
		case Inst::kIdUxth:
		case Inst::kIdCsel:
		case Inst::kIdCsinc:
		case Inst::kIdCsinv:
		case Inst::kIdCsneg:
		case Inst::kIdCinc:
		case Inst::kIdCneg:
		case Inst::kIdCset:
		case Inst::kIdCsetm:
		case Inst::kIdMov:
		case Inst::kIdMovz:
		case Inst::kIdMovn:
		case Inst::kIdLdr:
		case Inst::kIdLdrb:
		case Inst::kIdLdrh:
		case Inst::kIdLdrsb:
		case Inst::kIdLdrsh:
		case Inst::kIdLdrsw:
		case Inst::kIdLdur:
		case Inst::kIdLdurb:
		case Inst::kIdLdurh:
		case Inst::kIdLdursb:
		case Inst::kIdLdursh:
		case Inst::kIdLdursw:
		case Inst::kIdFmov_v:
		case Inst::kIdFcvtzs_v:
		case Inst::kIdFcvtzu_v:
			return true;
		default:
			return false;
		}
	}
	if (dst.group() != RegGroup::kVec) {
		return false;
	}
	const auto& vec = inst->op(0).as<Vec>();
	if (vec.hasElementIndex()) {
		return false;
	}
	if (id == Inst::kIdMov_v) {
		return vec.isVecB16(); // the whole register
	}
	if (!vec.isVecS() && !vec.isVecD()) {
		return false; // a scalar clears the rest of its register; of the vector forms nothing is assumed
	}
	switch (id) {
	case Inst::kIdFadd_v:
	case Inst::kIdFsub_v:
	case Inst::kIdFmul_v:
	case Inst::kIdFnmul_v:
	case Inst::kIdFdiv_v:
	case Inst::kIdFmadd_v:
	case Inst::kIdFmsub_v:
	case Inst::kIdFneg_v:
	case Inst::kIdFabs_v:
	case Inst::kIdFsqrt_v:
	case Inst::kIdFmax_v:
	case Inst::kIdFmin_v:
	case Inst::kIdFmaxnm_v:
	case Inst::kIdFminnm_v:
	case Inst::kIdFcsel_v:
	case Inst::kIdFcvt_v:
	case Inst::kIdFmov_v:
	case Inst::kIdScvtf_v:
	case Inst::kIdUcvtf_v:
	case Inst::kIdLdr_v:
	case Inst::kIdLdur_v:
		return true;
	default:
		return false;
	}
}

/// Where control goes after an instruction.
enum class Flow : uint8_t {
	kNext,     ///< to the next instruction only
	kJump,     ///< to a label only
	kCondJump, ///< to a label or to the next instruction
	kCall,     ///< to the next instruction, after code that may read any register
	kReturn,   ///< to the caller, which reads the registers of results and those that a callee saves
	kUnknown,  ///< an indirect branch or the like: every register is taken to be read
};

/// The registers that a callee saves (AAPCS64), x19..x30 and v8..v15, and to be safe those that belong to nobody,
/// x16..x18: the caller of a function may read them after it returned.
constexpr RegMask kPreservedRegs = (RegMask {0x7FFF} << 16) | (RegMask {0xFF} << 40);
/// With those of any result, x0..x8 and v0..v7: what a return reads when its function is not known.
constexpr RegMask kReadByCaller = kPreservedRegs | RegMask {0x1FF} | (RegMask {0xFF} << 32);

/// What the caller of `func` may read after it returned: the registers of its results, and the preserved ones.
RegMask readByCallerOf(const FuncNode* func) noexcept {
	RegMask mask = kPreservedRegs;
	const auto& pack = func->detail().retPack();
	for (uint32_t i = 0; i < Globals::kMaxValuePack; ++i) {
		const FuncValue& value = pack[i];
		if (!value) {
			continue;
		}
		if (!value.isReg() || value.regId() >= 32) {
			return kReadByCaller;
		}
		const bool isGp = value.regType() == RegType::kARM_GpW || value.regType() == RegType::kARM_GpX;
		mask |= RegMask {1} << (isGp ? value.regId() : 32 + value.regId());
	}
	return mask;
}

/// A copy of a whole register that rule 4 may remove: `mov Xd, Xs` or `mov Vd.16b, Vs.16b`.
bool isWholeCopy(const InstNode* inst) noexcept {
	if (inst->opCount() != 2 || !inst->op(0).isReg() || !inst->op(1).isReg() || !inst->op(0).isPhysReg() ||
	    !inst->op(1).isPhysReg() || inst->op(0).id() == inst->op(1).id()) {
		return false;
	}
	switch (inst->id()) {
	case Inst::kIdMov: {
		const auto& dst = inst->op(0).as<Gp>();
		const auto& src = inst->op(1).as<Gp>();
		return dst.isGpX() && src.isGpX() && dst.id() < 29 && src.id() < 29;
	}
	case Inst::kIdMov_v: {
		const auto& dst = inst->op(0).as<Vec>();
		const auto& src = inst->op(1).as<Vec>();
		return dst.isVecB16() && src.isVecB16() && !dst.hasElementIndex() && !src.hasElementIndex();
	}
	default:
		return false;
	}
}

/// Rule 4: `op s, ...; ...; mov d, s` becomes `op d, ...; ...` when `s` is dead after the copy and nothing between
/// the two names `s` or `d`. The lowering passes the arguments of a block as copies into the registers of its
/// parameters, and the allocator gives the value and the parameter one register only if their lifetimes do not
/// touch: `i = i + 1` on a back edge is `add w0, w2, 1; mov x2, x0`, where the old `i` is read by the instruction
/// that makes the new one. Such a copy is not free, even where the core renames it away: it takes a slot of the
/// front end in every iteration, and it keeps `cinc` or an `add` with a shifted operand from being one instruction
/// on the loop-carried value.
///
/// Whether `s` is dead takes the liveness of the physical registers, computed here over the instructions: every
/// register an instruction names counts as read, but for the one a pure definition (isPureDefinition) writes, and a
/// call or an indirect branch reads all of them, and a return those that the caller may read. So a register is taken to
/// be live too often, never too rarely.
int64_t forwardCopies(BaseBuilder* cb) {
	struct Item {
		InstNode* inst;
		Flow flow;
		bool afterBoundary; ///< a label, data or an alignment lies between the instruction before and this one
		bool removed;
		uint32_t target;   ///< the index of the instruction at the label of a jump
		RegMask readAfter; ///< of a return: what the caller may read
	};
	std::vector<Item> items;
	std::vector<uint32_t> labelIndex(cb->code()->labelCount(), UINT32_MAX);
	// A label that no instruction names is no way into the code after it (the lowering binds one per block, also
	// where an `if` became a `csel`). Labels in data may be anything: then every label counts.
	std::vector<uint8_t> named(labelIndex.size(), 0);
	bool everyLabelNamed = false;
	for (BaseNode* node = cb->firstNode(); node != nullptr; node = node->next()) {
		if (node->isInst()) {
			const auto* inst = node->as<InstNode>();
			for (uint32_t i = 0; i < inst->opCount(); ++i) {
				const Operand& op = inst->op(i);
				const uint32_t id = op.isLabel()                                ? op.id()
				                    : op.isMem() && op.as<Mem>().hasBaseLabel() ? op.as<Mem>().baseId()
				                                                                : UINT32_MAX;
				if (id < named.size()) {
					named[id] = 1;
				}
			}
		} else if (node->type() == NodeType::kEmbedLabel || node->type() == NodeType::kEmbedLabelDelta ||
		           node->type() == NodeType::kJump) {
			everyLabelNamed = true;
		}
	}
	bool hasCopy = false, boundary = true;
	RegMask readByCaller = kReadByCaller;
	for (BaseNode* node = cb->firstNode(); node != nullptr; node = node->next()) {
		if (node->isLabel()) {
			if (node->isFunc()) {
				readByCaller = readByCallerOf(node->as<FuncNode>());
			}
			const uint32_t id = node->as<LabelNode>()->labelId();
			if (id < labelIndex.size()) {
				labelIndex[id] = static_cast<uint32_t>(items.size());
			}
			boundary =
			    boundary || everyLabelNamed || node->type() != NodeType::kLabel || id >= named.size() || named[id] != 0;
			continue;
		}
		if (!node->isInst()) {
			boundary = boundary || !node->isComment();
			continue;
		}
		auto* inst = node->as<InstNode>();
		Flow flow = Flow::kNext;
		switch (BaseInst::extractRealId(inst->id())) {
		case Inst::kIdB:
			flow = inst->opCount() == 1 && inst->op(0).isLabel()
			           ? (inst->id() == Inst::kIdB ? Flow::kJump : Flow::kCondJump)
			           : Flow::kUnknown;
			break;
		case Inst::kIdCbz:
		case Inst::kIdCbnz:
		case Inst::kIdTbz:
		case Inst::kIdTbnz:
			flow = inst->op(inst->opCount() - 1).isLabel() ? Flow::kCondJump : Flow::kUnknown;
			break;
		case Inst::kIdBl:
		case Inst::kIdBlr:
			flow = Flow::kCall;
			break;
		case Inst::kIdRet:
			flow = Flow::kReturn;
			break;
		case Inst::kIdBr:
			flow = Flow::kUnknown;
			break;
		default:
			if (node->type() != NodeType::kInst) {
				flow = Flow::kUnknown; // a node of the compiler that the allocator left
			}
			break;
		}
		hasCopy = hasCopy || isWholeCopy(inst);
		items.push_back({inst, flow, boundary, false, UINT32_MAX, readByCaller});
		boundary = false;
	}
	if (!hasCopy) {
		return 0;
	}
	const auto count = static_cast<uint32_t>(items.size());
	for (auto& item : items) {
		if (item.flow == Flow::kJump || item.flow == Flow::kCondJump) {
			const uint32_t label = item.inst->op(item.inst->opCount() - 1).as<Label>().id();
			item.target = label < labelIndex.size() ? labelIndex[label] : UINT32_MAX;
		}
	}

	// liveIn[i]: the registers that may be read from instruction i on before they are written. Grows to a fixpoint;
	// whatever is not known (the end of the code, a label that is not bound) reads everything.
	std::vector<RegMask> liveIn(count + 1, 0);
	liveIn[count] = kAllRegs;
	std::vector<RegMask> uses(count), defs(count);
	for (uint32_t i = 0; i < count; ++i) {
		const bool pure = items[i].flow == Flow::kNext && isPureDefinition(items[i].inst);
		uses[i] = mentioned(items[i].inst, pure);
		defs[i] = pure ? maskOfOperand(items[i].inst, 0) : 0;
	}
	const auto at = [&](uint32_t index) {
		return index <= count ? liveIn[index] : kAllRegs;
	};
	for (bool changed = true; changed;) {
		changed = false;
		for (uint32_t i = count; i-- > 0;) {
			RegMask in = kAllRegs;
			switch (items[i].flow) {
			case Flow::kNext:
				in = (liveIn[i + 1] & ~defs[i]) | uses[i];
				break;
			case Flow::kJump:
				in = at(items[i].target) | uses[i];
				break;
			case Flow::kCondJump:
				in = at(items[i].target) | liveIn[i + 1] | uses[i];
				break;
			case Flow::kReturn:
				in = items[i].readAfter | uses[i];
				break;
			case Flow::kCall:
			case Flow::kUnknown:
				break;
			}
			if (in != liveIn[i]) {
				liveIn[i] = in;
				changed = true;
			}
		}
	}

	int64_t forwarded = 0;
	constexpr uint32_t maxDistance = 16;
	for (uint32_t i = 0; i < count; ++i) {
		InstNode* copy = items[i].inst;
		if (items[i].flow != Flow::kNext || !isWholeCopy(copy)) {
			continue;
		}
		const RegMask dst = maskOfOperand(copy, 0), src = maskOfOperand(copy, 1);
		if ((liveIn[i + 1] & src) != 0) {
			continue;
		}
		// the instruction before the copy that names its source: it has to be the one that defines it
		uint32_t j = i;
		bool found = false;
		for (uint32_t steps = 0; steps < maxDistance && j > 0 && !items[j].afterBoundary; ++steps) {
			--j;
			if (items[j].removed) {
				continue;
			}
			if (items[j].flow != Flow::kNext) {
				break;
			}
			const RegMask names = mentioned(items[j].inst);
			if ((names & src) != 0) {
				found = isPureDefinition(items[j].inst) && maskOfOperand(items[j].inst, 0) == src;
				break;
			}
			if ((names & dst) != 0) {
				break;
			}
		}
		if (!found) {
			continue;
		}
		items[j].inst->op(0).as<BaseReg>().setId(copy->op(0).id());
		cb->removeNode(copy);
		items[i].removed = true;
		if (isRemovableSelfMove(items[j].inst)) {
			// `mov s, d; ...; mov d, s`: the value never left `d`
			cb->removeNode(items[j].inst);
			items[j].removed = true;
		}
		// the destination now lives from the definition on; the source stays marked as live, which is on the safe side
		for (uint32_t k = j + 1; k <= i; ++k) {
			liveIn[k] |= dst;
		}
		++forwarded;
	}
	return forwarded;
}

} // namespace

Error A64PostRAPeepholePass::run(Zone* /*zone*/, Logger* /*logger*/) {
	BaseBuilder* cb = _cb;
	if (cb == nullptr) {
		return kErrorOk;
	}

	// Removing one branch can make another one a fallthrough (`b L; M: b L;
	// L:`), so iterate to a fixpoint; each round only removes nodes.
	int64_t jumpsRemoved = 0;
	for (int64_t round = simplifyBranches(cb); round != 0; round = simplifyBranches(cb)) {
		jumpsRemoved += round;
	}

	int64_t selfMovesRemoved = 0;
	BaseNode* node = cb->firstNode();
	while (node != nullptr) {
		BaseNode* next = node->next();
		if (node->isInst()) {
			auto* inst = node->as<InstNode>();
			if (isRemovableSelfMove(inst)) {
				cb->removeNode(node);
				++selfMovesRemoved;
			}
		}
		node = next;
	}

	// after the self-moves are gone: one between a definition and its copy would be taken for the definition
	const int64_t copiesForwarded = forwardCopies(cb);

	if (statistics_ != nullptr) {
		statistics_->add("asmjit.peephole.selfMovesRemoved", selfMovesRemoved);
		statistics_->add("asmjit.peephole.jumpsRemoved", jumpsRemoved);
		statistics_->add("asmjit.peephole.copiesForwarded", copiesForwarded);
	}
	return kErrorOk;
}

} // namespace nautilus::compiler::asmjit
