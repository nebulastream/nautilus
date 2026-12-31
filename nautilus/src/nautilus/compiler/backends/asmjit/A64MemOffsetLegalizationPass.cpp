
#include "nautilus/compiler/backends/asmjit/A64MemOffsetLegalizationPass.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include <asmjit/a64.h>
#include <cstdint>

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using namespace ::asmjit::a64;

namespace {

/// How a load / store encodes its offset; kNone for every other instruction, which this pass leaves alone.
enum class OffsetEncoding : uint8_t {
	kNone,
	/// Unsigned 12-bit immediate scaled by the access size, or (as LDUR / STUR) a signed 9-bit one.
	kScaledOrUnscaled,
	/// Only the signed 9-bit immediate (LDUR / STUR and their variants).
	kUnscaled,
};

/// The access size in bytes of `inst` for its scaled form, or 0 if it has none.
uint32_t scaledAccessSize(const InstNode* inst) noexcept {
	switch (inst->real_id()) {
	case Inst::kIdLdrb:
	case Inst::kIdLdrsb:
	case Inst::kIdStrb:
		return 1;
	case Inst::kIdLdrh:
	case Inst::kIdLdrsh:
	case Inst::kIdStrh:
		return 2;
	case Inst::kIdLdrsw:
		return 4;
	case Inst::kIdLdr:
	case Inst::kIdLdr_v:
	case Inst::kIdStr:
	case Inst::kIdStr_v:
		return inst->op(0).is_reg() ? inst->op(0).as<Reg>().size() : 0;
	default:
		return 0;
	}
}

OffsetEncoding offsetEncoding(const InstNode* inst) noexcept {
	switch (inst->real_id()) {
	case Inst::kIdLdrb:
	case Inst::kIdLdrsb:
	case Inst::kIdStrb:
	case Inst::kIdLdrh:
	case Inst::kIdLdrsh:
	case Inst::kIdStrh:
	case Inst::kIdLdrsw:
	case Inst::kIdLdr:
	case Inst::kIdLdr_v:
	case Inst::kIdStr:
	case Inst::kIdStr_v:
		return OffsetEncoding::kScaledOrUnscaled;
	case Inst::kIdLdur:
	case Inst::kIdLdurb:
	case Inst::kIdLdurh:
	case Inst::kIdLdursb:
	case Inst::kIdLdursh:
	case Inst::kIdLdursw:
	case Inst::kIdLdur_v:
	case Inst::kIdStur:
	case Inst::kIdSturb:
	case Inst::kIdSturh:
	case Inst::kIdStur_v:
		return OffsetEncoding::kUnscaled;
	default:
		return OffsetEncoding::kNone;
	}
}

/// Whether `inst` (a load or store, see offsetEncoding()) can encode the fixed `offset` of its memory operand.
bool isEncodableMemOffset(const InstNode* inst, int64_t offset) noexcept {
	if (offset >= -256 && offset <= 255) {
		return true;
	}
	if (offsetEncoding(inst) != OffsetEncoding::kScaledOrUnscaled) {
		return false;
	}
	const uint32_t accessSize = scaledAccessSize(inst);
	return accessSize != 0 && offset >= 0 && static_cast<uint64_t>(offset) % accessSize == 0 &&
	       static_cast<uint64_t>(offset) / accessSize <= 0xFFFu;
}

bool isGpLoad(InstId instId) noexcept {
	switch (instId) {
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
		return true;
	default:
		return false;
	}
}

/// The index of the operand of `inst` that is a register-based memory operand with a fixed offset (no index, no
/// pre- / post-indexing) the instruction cannot encode, or UINT32_MAX.
uint32_t outOfRangeMemIndex(const InstNode* inst) noexcept {
	if (offsetEncoding(inst) == OffsetEncoding::kNone) {
		return UINT32_MAX;
	}
	for (uint32_t i = 0; i < inst->op_count(); i++) {
		if (!inst->op(i).is_mem()) {
			continue;
		}
		const Mem& mem = inst->op(i).as<Mem>();
		if (!mem.has_base_reg() || mem.has_index() || !mem.is_fixed_offset() || mem.base_id() >= 32u) {
			return UINT32_MAX;
		}
		return isEncodableMemOffset(inst, mem.offset()) ? UINT32_MAX : i;
	}
	return UINT32_MAX;
}

/// Rewrites `inst`, whose memory operand `memIndex` has an offset the instruction cannot encode, so that the address
/// (or all but an encodable remainder of it) is computed into a temporary register first.
Error legalizeMemOffset(BaseBuilder* cb, InstNode* inst, uint32_t memIndex) noexcept {
	Mem& mem = inst->op(memIndex).as<Mem>();
	int64_t offset = mem.offset();
	const uint32_t baseId = mem.base_id();
	const Operand& op0 = inst->op(0);

	// A load into a general purpose register overwrites its destination anyway, so the destination can hold the
	// address. Otherwise (stores, vector loads) the address goes into a register the instruction does not use, which
	// is saved below SP for the duration of the access.
	uint32_t tmpId = Reg::kIdBad;
	bool preserveTmp = false;

	if (memIndex == 1 && isGpLoad(inst->real_id()) && op0.is_reg() && op0.as<Reg>().is_gp() && op0.id() < Gp::kIdSp) {
		tmpId = op0.id();
	} else {
		uint32_t usedRegs = axl::bit_mask<uint32_t>(baseId);
		for (uint32_t i = 0; i < inst->op_count(); i++) {
			const Operand& op = inst->op(i);
			if (op.is_reg() && op.as<Reg>().is_gp() && op.id() < 32u) {
				usedRegs |= axl::bit_mask<uint32_t>(op.id());
			}
		}

		// The intra-procedure-call scratch registers first; x18 is the platform register and must not be touched.
		static constexpr uint32_t kTmpCandidates[] = {17, 16, 15, 14};
		for (uint32_t candidate : kTmpCandidates) {
			if ((usedRegs & axl::bit_mask<uint32_t>(candidate)) == 0) {
				tmpId = candidate;
				break;
			}
		}
		if (tmpId == Reg::kIdBad) {
			return make_error(Error::kInvalidDisplacement);
		}

		preserveTmp = true;
		// The save below moves SP down by 16 bytes.
		if (baseId == Gp::kIdSp) {
			offset += 16;
		}
	}

	const InstId arithInstId = offset < 0 ? Inst::kIdSub : Inst::kIdAdd;
	const uint64_t absOffset = offset < 0 ? axl::neg(static_cast<uint64_t>(offset)) : static_cast<uint64_t>(offset);
	if (absOffset > 0xFFFFFFu) {
		return make_error(Error::kInvalidDisplacement);
	}

	const Gp tmp = a64::x(tmpId);
	Gp base = a64::x(baseId);

	BaseNode* savedCursor = cb->set_cursor(inst->prev());
	if (preserveTmp) {
		ASMJIT_PROPAGATE(cb->emit(Inst::kIdStr, tmp, ptr_pre(sp, -16)));
	}

	// ADD / SUB encode a 12-bit immediate, optionally shifted left by 12: add the high part, and the low part only if
	// the access itself cannot encode it.
	const uint64_t hiOffset = absOffset & 0xFFF000u;
	const uint64_t loOffset = absOffset & 0xFFFu;
	int64_t remainingOffset = offset;

	if (hiOffset != 0) {
		ASMJIT_PROPAGATE(cb->emit(arithInstId, tmp, base, Imm(hiOffset)));
		base = tmp;
		remainingOffset = offset < 0 ? -static_cast<int64_t>(loOffset) : static_cast<int64_t>(loOffset);
	}
	if (!isEncodableMemOffset(inst, remainingOffset)) {
		ASMJIT_PROPAGATE(cb->emit(arithInstId, tmp, base, Imm(loOffset)));
		remainingOffset = 0;
	}

	mem._set_base(sp.reg_type(), tmpId);
	mem.set_offset(remainingOffset);

	if (preserveTmp) {
		cb->set_cursor(inst);
		ASMJIT_PROPAGATE(cb->emit(Inst::kIdLdr, tmp, ptr_post(sp, 16)));
	}
	cb->set_cursor(savedCursor);
	return Error::kOk;
}

} // namespace

Error A64MemOffsetLegalizationPass::run(axl::Arena& /*arena*/, Logger* /*logger*/) {
	BaseBuilder* cb = &_cb;
	if (cb == nullptr) {
		return Error::kOk;
	}

	int64_t legalized = 0;
	BaseNode* node = cb->first_node();
	while (node != nullptr) {
		// Captured before the rewrite: the instructions it inserts use only physical registers and encodable offsets.
		BaseNode* next = node->next();
		if (node->is_inst()) {
			auto* inst = node->as<InstNode>();
			const uint32_t memIndex = outOfRangeMemIndex(inst);
			if (memIndex != UINT32_MAX) {
				ASMJIT_PROPAGATE(legalizeMemOffset(cb, inst, memIndex));
				++legalized;
			}
		}
		node = next;
	}

	if (statistics_ != nullptr && legalized != 0) {
		statistics_->add("asmjit.legalizedMemOffsets", legalized);
	}
	return Error::kOk;
}

} // namespace nautilus::compiler::asmjit
