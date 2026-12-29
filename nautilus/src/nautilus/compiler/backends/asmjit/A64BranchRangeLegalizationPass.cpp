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
	if (!node->is_inst()) {
		return false;
	}
	const auto* inst = node->as<InstNode>();
	const InstId id = inst->real_id();
	return (id == Inst::kIdTbz || id == Inst::kIdTbnz) && inst->op_count() == 3 && inst->op(2).is_label();
}

/// The most bytes that `node` takes in the code.
int64_t maxSizeOf(const BaseNode* node) noexcept {
	if (node->is_inst()) {
		// a `mov` of an immediate is up to four instructions, and a branch on a bit two after this pass
		return node->as<InstNode>()->real_id() == Inst::kIdMov ? 16 : isBitBranch(node) ? 8 : 4;
	}
	switch (node->type()) {
	case NodeType::kAlign:
		return node->as<AlignNode>()->alignment();
	case NodeType::kEmbedData:
		return static_cast<int64_t>(node->as<EmbedDataNode>()->data_size());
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

Error A64BranchRangeLegalizationPass::run(axl::Arena& /*arena*/, Logger* /*logger*/) {
	BaseBuilder* cb = &_cb;
	if (cb == nullptr) {
		return Error::kOk;
	}
	int64_t size = 0;
	for (const BaseNode* node = cb->first_node(); node != nullptr; node = node->next()) {
		size += maxSizeOf(node);
	}
	if (size <= MAX_DISTANCE) {
		return Error::kOk;
	}

	std::vector<int64_t> labels(cb->code()->label_count(), -1);
	int64_t position = 0;
	for (const BaseNode* node = cb->first_node(); node != nullptr; node = node->next()) {
		if (node->is_label()) {
			labels[node->as<LabelNode>()->label_id()] = position;
		}
		position += maxSizeOf(node);
	}

	int64_t legalized = 0;
	BaseNode* const savedCursor = cb->cursor();
	position = 0;
	for (BaseNode* node = cb->first_node(); node != nullptr;) {
		BaseNode* const next = node->next();
		const int64_t here = position;
		position += maxSizeOf(node);
		if (isBitBranch(node)) {
			auto* inst = node->as<InstNode>();
			const Label target = inst->op(2).as<Label>();
			const int64_t distance = labels[target.id()] - here;
			if (distance > MAX_DISTANCE || distance < -MAX_DISTANCE) {
				const Label skip = cb->new_label();
				inst->set_inst_id(inst->real_id() == Inst::kIdTbz ? Inst::kIdTbnz : Inst::kIdTbz);
				inst->set_op(2, skip);
				cb->set_cursor(inst);
				ASMJIT_PROPAGATE(cb->emit(Inst::kIdB, target));
				ASMJIT_PROPAGATE(cb->bind(skip));
				++legalized;
			}
		}
		node = next;
	}
	cb->set_cursor(savedCursor);

	if (statistics_ != nullptr && legalized != 0) {
		statistics_->add("asmjit.legalizedBranches", legalized);
	}
	return Error::kOk;
}

} // namespace nautilus::compiler::asmjit
