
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
	if (inst->op_count() != 2) {
		return false;
	}
	const Operand& dst = inst->op(0);
	const Operand& src = inst->op(1);
	if (!dst.is_reg() || !src.is_reg() || !dst.is_phys_reg() || !src.is_phys_reg()) {
		return false;
	}
	if (dst.id() != src.id()) {
		return false;
	}

	const InstId id = inst->inst_id();
	switch (id) {
	case Inst::kIdMov: {
		// Only delete 64-bit GPR self-moves. W-register self-moves are a
		// zero-extension idiom and must not be touched.
		const auto& dstReg = dst.as<Gp>();
		const auto& srcReg = src.as<Gp>();
		if (dstReg.is_gp64() && srcReg.is_gp64()) {
			return true;
		}
		return false;
	}
	case Inst::kIdMov_v:
		// The whole register. fmov Sd,Sd / fmov Dd,Dd and mov Vd.8B zero the
		// upper bits of the V register and are therefore NOT pure no-ops.
		return dst.as<Vec>().is_vec_b16() && src.as<Vec>().is_vec_b16();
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
	for (const BaseNode* next = node->next(); next != nullptr && next->is_label(); next = next->next()) {
		if (next->as<LabelNode>()->label_id() == labelId) {
			return true;
		}
	}
	return false;
}

/// The label operand @p index of @p inst, or nullptr when it is not a label.
const Label* labelOperand(const InstNode* inst, uint32_t index) noexcept {
	if (inst->op_count() <= index || !inst->op(index).is_label()) {
		return nullptr;
	}
	return &inst->op(index).as<Label>();
}

/// The target of an unconditional `b label`, or nullptr.
const Label* unconditionalTarget(const InstNode* inst) noexcept {
	if (inst->inst_id() != Inst::kIdB || inst->op_count() != 1) {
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
	BaseNode* node = cb->first_node();
	while (node != nullptr) {
		BaseNode* next = node->next();
		if (!node->is_inst()) {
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
				cb->remove_node(node);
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
		const InstId realId = BaseInst::extract_real_id(inst->inst_id());
		const arm::CondCode cond = BaseInst::extract_arm_cond_code(inst->inst_id());
		const bool isCondBranch = realId == Inst::kIdB && cond != arm::CondCode::kAL && cond != arm::CondCode::kNA;
		const InstId inverted = invertedBranch(realId);
		if ((isCondBranch || inverted != Inst::kIdNone) && next != nullptr && next->is_inst()) {
			auto* jump = next->as<InstNode>();
			const uint32_t labelIndex = isCondBranch ? 0 : inst->op_count() - 1;
			const Label* condTarget = labelOperand(inst, labelIndex);
			const Label* jumpTarget = unconditionalTarget(jump);
			if (condTarget != nullptr && jumpTarget != nullptr && isBoundDirectlyAfter(jump, condTarget->id())) {
				if (isCondBranch) {
					inst->set_inst_id(BaseInst::compose_arm_inst_id(Inst::kIdB, arm::negate_cond(cond)));
				} else {
					inst->set_inst_id(inverted);
				}
				inst->set_op(labelIndex, *jumpTarget);
				next = jump->next();
				cb->remove_node(jump);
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
RegMask maskOfReg(const Reg& reg) noexcept {
	if (!reg.is_phys_reg()) {
		return kAllRegs;
	}
	if (reg.reg_group() == RegGroup::kGp) {
		return reg.id() < 31 ? RegMask {1} << reg.id() : 0;
	}
	if (reg.reg_group() == RegGroup::kVec && reg.id() < 32) {
		return RegMask {1} << (32 + reg.id());
	}
	return kAllRegs;
}

/// The registers that operand `index` of `inst` names.
RegMask maskOfOperand(const InstNode* inst, uint32_t index) noexcept {
	const Operand& op = inst->op(index);
	if (op.is_reg()) {
		return maskOfReg(op.as<Reg>());
	}
	if (op.is_mem()) {
		const auto& mem = op.as<Mem>();
		RegMask mask = 0;
		if (mem.has_base_reg()) {
			mask |= mem.base_id() < 31 ? RegMask {1} << mem.base_id() : 0;
		}
		if (mem.has_index_reg()) {
			mask |= mem.index_id() < 31 ? RegMask {1} << mem.index_id() : 0;
		}
		return mask;
	}
	return 0;
}

/// Every register that `inst` names, but for its first operand if `skipFirst`.
RegMask mentioned(const InstNode* inst, bool skipFirst = false) noexcept {
	RegMask mask = 0;
	for (uint32_t i = skipFirst ? 1 : 0; i < inst->op_count(); ++i) {
		mask |= maskOfOperand(inst, i);
	}
	return mask;
}

/// An instruction that does nothing to a register but write all of its first operand, which it reads only if it
/// names it again. An allow-list: `movk`, `bfi` or an insertion into a vector read what they write, a load with
/// writeback changes its base, and whatever is not listed may do either.
bool isPureDefinition(const InstNode* inst) noexcept {
	if (inst->op_count() < 2 || !inst->op(0).is_reg() || !inst->op(0).as<Reg>().is_phys_reg()) {
		return false;
	}
	for (uint32_t i = 1; i < inst->op_count(); ++i) {
		if (inst->op(i).is_mem() && inst->op(i).as<Mem>().is_pre_or_post()) {
			return false;
		}
	}
	const auto& dst = inst->op(0).as<Reg>();
	const InstId id = BaseInst::extract_real_id(inst->inst_id());
	if (dst.reg_group() == RegGroup::kGp) {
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
	if (dst.reg_group() != RegGroup::kVec) {
		return false;
	}
	const auto& vec = inst->op(0).as<Vec>();
	if (vec.has_element_index()) {
		return false;
	}
	if (id == Inst::kIdMov_v) {
		return vec.is_vec_b16(); // the whole register
	}
	if (!vec.is_vec32() && !vec.is_vec64()) {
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
	const auto& pack = func->detail().ret_pack();
	for (uint32_t i = 0; i < Globals::kMaxValuePack; ++i) {
		const FuncValue& value = pack[i];
		if (!value) {
			continue;
		}
		if (!value.is_reg() || value.reg_id() >= 32) {
			return kReadByCaller;
		}
		const bool isGp = value.reg_type() == RegType::kGp32 || value.reg_type() == RegType::kGp64;
		mask |= RegMask {1} << (isGp ? value.reg_id() : 32 + value.reg_id());
	}
	return mask;
}

/// A copy of a whole register that rule 4 may remove: `mov Xd, Xs` or `mov Vd.16b, Vs.16b`.
bool isWholeCopy(const InstNode* inst) noexcept {
	if (inst->op_count() != 2 || !inst->op(0).is_reg() || !inst->op(1).is_reg() || !inst->op(0).is_phys_reg() ||
	    !inst->op(1).is_phys_reg() || inst->op(0).id() == inst->op(1).id()) {
		return false;
	}
	switch (inst->inst_id()) {
	case Inst::kIdMov: {
		const auto& dst = inst->op(0).as<Gp>();
		const auto& src = inst->op(1).as<Gp>();
		return dst.is_gp64() && src.is_gp64() && dst.id() < 29 && src.id() < 29;
	}
	case Inst::kIdMov_v: {
		const auto& dst = inst->op(0).as<Vec>();
		const auto& src = inst->op(1).as<Vec>();
		return dst.is_vec_b16() && src.is_vec_b16() && !dst.has_element_index() && !src.has_element_index();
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
	std::vector<uint32_t> labelIndex(cb->code()->label_count(), UINT32_MAX);
	// A label that no instruction names is no way into the code after it (the lowering binds one per block, also
	// where an `if` became a `csel`). Labels in data may be anything: then every label counts.
	std::vector<uint8_t> named(labelIndex.size(), 0);
	bool everyLabelNamed = false;
	for (BaseNode* node = cb->first_node(); node != nullptr; node = node->next()) {
		if (node->is_inst()) {
			const auto* inst = node->as<InstNode>();
			for (uint32_t i = 0; i < inst->op_count(); ++i) {
				const Operand& op = inst->op(i);
				const uint32_t id = op.is_label()                                  ? op.id()
				                    : op.is_mem() && op.as<Mem>().has_base_label() ? op.as<Mem>().base_id()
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
	for (BaseNode* node = cb->first_node(); node != nullptr; node = node->next()) {
		if (node->is_label()) {
			if (node->is_func()) {
				readByCaller = readByCallerOf(node->as<FuncNode>());
			}
			const uint32_t id = node->as<LabelNode>()->label_id();
			if (id < labelIndex.size()) {
				labelIndex[id] = static_cast<uint32_t>(items.size());
			}
			boundary =
			    boundary || everyLabelNamed || node->type() != NodeType::kLabel || id >= named.size() || named[id] != 0;
			continue;
		}
		if (!node->is_inst()) {
			boundary = boundary || !node->is_comment();
			continue;
		}
		auto* inst = node->as<InstNode>();
		Flow flow = Flow::kNext;
		switch (BaseInst::extract_real_id(inst->inst_id())) {
		case Inst::kIdB:
			flow = inst->op_count() == 1 && inst->op(0).is_label()
			           ? (inst->inst_id() == Inst::kIdB ? Flow::kJump : Flow::kCondJump)
			           : Flow::kUnknown;
			break;
		case Inst::kIdCbz:
		case Inst::kIdCbnz:
		case Inst::kIdTbz:
		case Inst::kIdTbnz:
			flow = inst->op(inst->op_count() - 1).is_label() ? Flow::kCondJump : Flow::kUnknown;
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
			const uint32_t label = item.inst->op(item.inst->op_count() - 1).as<Label>().id();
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
		items[j].inst->op(0).as<Reg>().set_id(copy->op(0).id());
		cb->remove_node(copy);
		items[i].removed = true;
		if (isRemovableSelfMove(items[j].inst)) {
			// `mov s, d; ...; mov d, s`: the value never left `d`
			cb->remove_node(items[j].inst);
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

Error A64PostRAPeepholePass::run(axl::Arena& /*arena*/, Logger* /*logger*/) {
	BaseBuilder* cb = &_cb;
	if (cb == nullptr) {
		return Error::kOk;
	}

	// Removing one branch can make another one a fallthrough (`b L; M: b L;
	// L:`), so iterate to a fixpoint; each round only removes nodes.
	int64_t jumpsRemoved = 0;
	for (int64_t round = simplifyBranches(cb); round != 0; round = simplifyBranches(cb)) {
		jumpsRemoved += round;
	}

	int64_t selfMovesRemoved = 0;
	BaseNode* node = cb->first_node();
	while (node != nullptr) {
		BaseNode* next = node->next();
		if (node->is_inst()) {
			auto* inst = node->as<InstNode>();
			if (isRemovableSelfMove(inst)) {
				cb->remove_node(node);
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
	return Error::kOk;
}

} // namespace nautilus::compiler::asmjit
