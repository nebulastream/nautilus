#pragma once

// What the parts of the tracer share (NirTracer*.cpp) and ModuleRecorder.cpp, which records through the same members.
// Not for another file to include. The members that run once per traced operation are defined here, inline: they were
// in one file with their callers, and a call across files would cost every operation.

#include "nautilus/Symbols.hpp"
#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/AttributeBits.hpp"
#include "nautilus/nir/Builder.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/tracing/SourceLocations.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/tracing/nir/SessionState.hpp"
#include "nautilus/tracing/nir/TypeMapping.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstring>
#include <exception>
#include <fmt/format.h>
#include <map>
#include <vector>

namespace nautilus::tracing::nirtrace {

namespace nir = ::nautilus::nir;
using NOp = nir::Op;
using nir::TypeId;

inline uint64_t literalBits(const ConstantLiteral& value) {
	// not std::visit, which calls a function of a table for as many alternatives
	uint64_t bits = 0;
	[&]<size_t... I>(std::index_sequence<I...>) {
		const auto take = [&](const auto& v) {
			if constexpr (std::is_same_v<decltype(v), void* const&>) {
				bits = reinterpret_cast<uintptr_t>(v);
			} else {
				bits = constantBits(v);
			}
			return true;
		};
		(void) ((value.index() == I && take(*std::get_if<I>(&value))) || ...);
	}(std::make_index_sequence<std::variant_size_v<ConstantLiteral>> {});
	return bits;
}

inline uint32_t probabilityWord(double p) {
	if (!(p >= 0.0 && p <= 1.0)) {
		return 0xFFFFFFFFu; // unknown
	}
	return static_cast<uint32_t>(std::llround(p * 0xFFFFFFFEull));
}

inline uint32_t attrBits(const FunctionAttributes& a) {
	return nir::attributeBits(a);
}

/// The call stack of @p tag, innermost frame first.
inline std::vector<TagAddress> addressesOf(const Tag* tag) {
	if (tag == nullptr) {
		return {};
	}
	const auto stack = tag->addresses();
	return {stack.begin(), stack.end()};
}

inline uint32_t mixOperand(uint64_t hash, uint64_t operand) {
	const uint64_t h = (hash ^ operand) * 0x9E3779B97F4A7C15ull;
	return static_cast<uint32_t>(h >> 32) | 1u; // never 0, which states no operands
}
template <typename... Refs>
inline uint32_t operandsOf(Op op, const Refs&... refs) {
	uint32_t hash = static_cast<uint32_t>(op) + 1;
	((hash = mixOperand(hash, refs.ref)), ...);
	return hash;
}
inline uint32_t operandsOf(std::span<const TypedValueRef> refs, const void* callee = nullptr, uint32_t calleeRef = 0) {
	uint32_t hash = mixOperand(calleeRef + 1, reinterpret_cast<uintptr_t>(callee));
	for (const auto& r : refs) {
		hash = mixOperand(hash, r.ref);
	}
	return hash;
}

inline bool NirTracer::isFollowing() {
	return TRACES_CPP && state->explorer.mode() != PathExplorer::Mode::Record;
}

inline uint32_t NirTracer::operationWith(const Snapshot& tag) const {
	return TRACES_CPP ? state->trace.tags.find(tag) : nir::NONE;
}

inline bool NirTracer::continueAfterMerge() {
	if (state->explorer.continueAfterMerge(state->trace.recs.size())) {
		enterPhase(Phase::Follow);
		return true;
	}
	pauseAndUnwind();
	return false;
}

template <typename Operands>
inline TypedValueRef& NirTracer::follow(Operands&& operands) {
	if (state->explorer.mode() != PathExplorer::Mode::Continue) {
		return follow();
	}
	const auto id = state->trace.operationAhead();
	if (id != nir::NONE && session_->checkOperands_) {
		const auto recorded = state->trace.meta[id].operands;
		if (recorded != 0 && recorded != operands()) [[unlikely]] {
			checkOperands(id, operands());
		}
	}
	return followTo(id);
}

inline TypedValueRef& NirTracer::follow() {
	if (state->explorer.mode() == PathExplorer::Mode::Continue) {
		return followTo(state->trace.operationAhead());
	}
	++session_->stats_.replayedOperations;
	result_ = state->trace.consumeOperation();
	return result_;
}

inline TypedValueRef& NirTracer::followTo(uint32_t operation) {
	if (!state->explorer.spend() || operation == nir::NONE) {
		// nothing to flip on the way, or the body left the recording: host state that no static_val tracks differs
		// between the paths that merged. The pass ends here, as it would have at the merge.
		pauseAndUnwind();
		return dummyRef_;
	}
	++session_->stats_.replayedOperations;
	result_ = state->trace.consumeOperation();
	return result_;
}

template <typename Operands, typename OnCreation>
inline TypedValueRef& NirTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                                const OperandConstants& constants) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow(operands);
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	const auto existing = operationWith(tag);
	if (existing == nir::NONE) {
		const auto first = trace.nextId();
		auto& result = onCreation(tag);
		// without a snapshot no path gets here again
		if (session_->checkOperands_ && tag.getTag() != nullptr && first < trace.meta.size()) {
			trace.meta[first].operands = operands();
		}
		return result;
	}
	// in its own block the operation is reached by a loop that never ends, which checkTag reports
	if (session_->checkOperands_ && trace.meta[existing].block != trace.currentBlock()) {
		checkOperands(existing, operands());
	}
	trace.checkTag(tag, constants); // merges
	// already explored from here
	return continueAfterMerge() ? follow(operands) : dummyRef_;
}

inline void NirTracer::noteSource(uint32_t first) {
	if (!TRACES_CPP || !session_->recordSources_) [[likely]] {
		return;
	}
	// not the tag of the snapshot, which an optimistic scope does not take
	auto& tags = session_->operationTags_;
	if (tags.size() <= first) {
		tags.resize(first + 1, nullptr);
	}
	tags[first] = state->tagRecorder->createTag();
}

inline TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, TypedValueRef result) {
	state->trace.markOperation(first, &tag, result);
	noteSource(first);
	result_ = result;
	return result_;
}

inline TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType) {
	return finish(first, tag, TypedValueRef(resultType == Type::v ? 0 : resultRecord, resultType));
}

inline nir::Ref NirTracer::emit(NOp op, TypeId type, uint8_t flags, uint32_t a, uint32_t b, uint32_t c) {
	return state->trace.append(nir::Inst {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c});
}

inline nir::Ref NirTracer::emitCast(nir::Ref value, uint8_t kind, TypeId to) {
	return emit(NOp::Cast, to, kind, value);
}

/// The control flow of the explicit constructs, recorded by the tracer and by `FunctionRecorder`.
inline void NirTracer::emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock,
                                  uint32_t falseBlock, const Snapshot* tag) {
	auto& trace = state->trace;
	const auto condIndex = static_cast<uint32_t>(trace.conds.size());
	trace.conds.push_back({probabilityWord(probability), falseBlock});
	const auto first = trace.nextId();
	emit(NOp::CondBr, TypeId::Void, 0, condition.ref, trueBlock, condIndex);
	trace.markOperation(first, tag, TypedValueRef(0, Type::v));
	trace.addPred(trueBlock, trace.currentBlock());
	trace.addPred(falseBlock, trace.currentBlock());
}

inline void NirTracer::jumpTo(uint32_t target) {
	auto& trace = state->trace;
	trace.addPred(target, trace.currentBlock());
	trace.addJump(target, nullptr);
}

} // namespace nautilus::tracing::nirtrace
