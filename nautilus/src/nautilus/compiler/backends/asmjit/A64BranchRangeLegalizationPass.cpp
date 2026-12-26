#include "nautilus/compiler/backends/asmjit/A64BranchRangeLegalizationPass.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include <asmjit/a64.h>
#include <cstdint>
#include <vector>

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using namespace ::asmjit::a64;

namespace {

/// The reach of the signed 14-bit offset, in bytes.
constexpr int64_t MAX_DISTANCE = 32764;

bool isBitBranch(const BaseNode* node) noexcept {
	if (!node->isInst()) {
		return false;
	}
	const auto* inst = node->as<InstNode>();
	const InstId id = inst->realId();
	return (id == Inst::kIdTbz || id == Inst::kIdTbnz) && inst->opCount() == 3 && inst->op(2).isLabel();
}

/// The most bytes that `node` takes in the code.
int64_t maxSizeOf(const BaseNode* node) noexcept {
	if (node->isInst()) {
		// a `mov` of an immediate is up to four instructions, and a branch on a bit two after this pass
		return node->as<InstNode>()->realId() == Inst::kIdMov ? 16 : isBitBranch(node) ? 8 : 4;
	}
	switch (node->type()) {
	case NodeType::kAlign:
		return node->as<AlignNode>()->alignment();
	case NodeType::kEmbedData:
		return static_cast<int64_t>(node->as<EmbedDataNode>()->dataSize());
	case NodeType::kConstPool:
		return static_cast<int64_t>(node->as<ConstPoolNode>()->size() + node->as<ConstPoolNode>()->alignment());
	case NodeType::kEmbedLabel:
	case NodeType::kEmbedLabelDelta:
		return 8;
	default:
		return 0;
	}
}

} // namespace

Error A64BranchRangeLegalizationPass::run(Zone* /*zone*/, Logger* /*logger*/) {
	BaseBuilder* cb = _cb;
	if (cb == nullptr) {
		return kErrorOk;
	}
	int64_t size = 0;
	for (const BaseNode* node = cb->firstNode(); node != nullptr; node = node->next()) {
		size += maxSizeOf(node);
	}
	if (size <= MAX_DISTANCE) {
		return kErrorOk;
	}

	std::vector<int64_t> labels(cb->code()->labelCount(), -1);
	int64_t position = 0;
	for (const BaseNode* node = cb->firstNode(); node != nullptr; node = node->next()) {
		if (node->isLabel()) {
			labels[node->as<LabelNode>()->labelId()] = position;
		}
		position += maxSizeOf(node);
	}

	int64_t legalized = 0;
	BaseNode* const savedCursor = cb->cursor();
	position = 0;
	for (BaseNode* node = cb->firstNode(); node != nullptr;) {
		BaseNode* const next = node->next();
		const int64_t here = position;
		position += maxSizeOf(node);
		if (isBitBranch(node)) {
			auto* inst = node->as<InstNode>();
			const Label target = inst->op(2).as<Label>();
			const int64_t distance = labels[target.id()] - here;
			if (distance > MAX_DISTANCE || distance < -MAX_DISTANCE) {
				const Label skip = cb->newLabel();
				inst->setId(inst->realId() == Inst::kIdTbz ? Inst::kIdTbnz : Inst::kIdTbz);
				inst->setOp(2, skip);
				cb->setCursor(inst);
				ASMJIT_PROPAGATE(cb->emit(Inst::kIdB, target));
				ASMJIT_PROPAGATE(cb->bind(skip));
				++legalized;
			}
		}
		node = next;
	}
	cb->setCursor(savedCursor);

	if (statistics_ != nullptr && legalized != 0) {
		statistics_->add("asmjit.legalizedBranches", legalized);
	}
	return kErrorOk;
}

} // namespace nautilus::compiler::asmjit
