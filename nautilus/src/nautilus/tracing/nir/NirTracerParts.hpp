#pragma once

// What the parts of the tracer share (the NirTracer*.cpp files) and ModuleRecorder.cpp, which records through the same
// members. Not for another file to include. The members that run once per traced operation are defined here, inline: a
// call across files would cost every operation.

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
#include "nautilus/tracing/nir/TracingSession.hpp"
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

/// Runs @p action at the end of the block, also if an exception leaves it.
template <typename Action>
class OnExit {
public:
	explicit OnExit(Action action) : action_(std::move(action)) {
	}
	OnExit(const OnExit&) = delete;
	OnExit& operator=(const OnExit&) = delete;
	~OnExit() {
		action_();
	}

private:
	Action action_;
};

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

inline uint64_t hashOf(std::string_view bytes) {
	return std::hash<std::string_view> {}(bytes);
}

inline bool NirTracer::isFollowing() {
	return scope_->explorer.mode() != PathExplorer::Mode::Record;
}

inline bool NirTracer::continueAfterMerge() {
	if (session_->controlFlow != ControlFlow::Implicit) [[unlikely]] {
		// no branch was recorded, so the one path there is came back to itself
		throw ConstantLoopError();
	}
	if (!scope_->explorer.continueAfterMerge(scope_->trace.recs.size()) && pauseOnWayOut()) {
		return false;
	}
	enterPhase(Phase::Follow);
	return true;
}

inline void NirTracer::compareConstant(uint32_t operation, bool isSecond, const FollowedConstant& current) {
	const auto& record = scope_->trace.recs[operation];
	auto ref = isSecond ? record.b : record.a;
	if (const auto* onPath = scope_->trace.pathConstants; onPath != nullptr) [[unlikely]] {
		if (const auto it = onPath->find(ref); it != onPath->end()) {
			ref = it->second;
		}
	}
	const auto& constants = scope_->trace.module().consts;
	if (ref != nir::NONE && nir::isConstRef(ref) && nir::constIndexOf(ref) < constants.size()) {
		const auto& recorded = constants.record(ref);
		if (recorded.bits != current.bits || recorded.type != static_cast<uint8_t>(typeInfo(current.type).id))
		    [[unlikely]] {
			constantDiffers(operation, isSecond);
		}
	}
}

template <typename Operands>
inline TypedValueRef& NirTracer::follow(Operands&& operands, const OperandConstants& constants) {
	if (scope_->explorer.mode() != PathExplorer::Mode::Continue) {
		return follow();
	}
	const auto id = scope_->trace.operationAhead();
	if (id != nir::NONE && session_->options.checkOperands) {
		if (constants.a != nir::NONE) {
			compareConstant(id, false, followedConstants_[nir::constIndexOf(constants.a) & 1]);
		}
		if (constants.b != nir::NONE) {
			compareConstant(id, true, followedConstants_[nir::constIndexOf(constants.b) & 1]);
		}
		const auto recorded = scope_->trace.meta[id].operands;
		if (recorded != 0 && recorded != operands()) [[unlikely]] {
			checkOperands(id, operands());
		}
	}
	return followTo(id);
}

inline TypedValueRef& NirTracer::follow() {
	if (scope_->explorer.mode() == PathExplorer::Mode::Continue) {
		return followTo(scope_->trace.operationAhead());
	}
	++session_->statistics.replayedOperations;
	result_ = scope_->trace.consumeOperation();
	return result_;
}

inline TypedValueRef& NirTracer::followTo(uint32_t operation) {
	if (!scope_->explorer.spend() || operation == nir::NONE) [[unlikely]] {
		return followNoFurther(operation);
	}
	++session_->statistics.replayedOperations;
	result_ = scope_->trace.consumeOperation();
	return result_;
}

template <typename Operands, typename OnCreation>
inline TypedValueRef& NirTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                                const OperandConstants& constants) {
	if (paused_) {
		return skipPaused();
	}
	if (isFollowing()) {
		return follow(operands, constants);
	}
	auto tag = recordSnapshot();
	auto& trace = scope_->trace;
	const auto existing = trace.tags.find(tag);
	if (existing == nir::NONE) {
		const auto first = trace.nextId();
		auto& result = onCreation(tag);
		// without a snapshot no path gets here again
		if (session_->options.checkOperands && (tag.getTag() != nullptr || session_->options.checkPaths) &&
		    first < trace.meta.size()) {
			trace.meta[first].operands = operands();
		}
		return result;
	}
	// in its own block the operation is reached by a loop that never ends, which checkTag reports
	if (session_->options.checkOperands && trace.meta[existing].block != trace.currentBlock()) {
		checkOperands(existing, operands());
	}
	trace.checkTag(tag, constants); // merges
	// already explored from here
	return continueAfterMerge() ? follow(operands) : dummyRef_;
}

inline void NirTracer::noteSource(uint32_t first) {
	if (!session_->options.sourceLocations) [[likely]] {
		return;
	}
	// not the tag of the snapshot, which a function with explicit control flow does not take
	auto& tags = session_->operationTags;
	if (tags.size() <= first) {
		tags.resize(first + 1, nullptr);
	}
	tags[first] = scope_->tagRecorder.createTag();
}

inline TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, TypedValueRef result) {
	scope_->trace.markOperation(first, &tag, result);
	noteSource(first);
	result_ = result;
	return result_;
}

inline TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType) {
	return finish(first, tag, TypedValueRef(resultType == Type::v ? 0 : resultRecord, resultType));
}

inline nir::Ref NirTracer::emit(NOp op, TypeId type, uint8_t flags, uint32_t a, uint32_t b, uint32_t c) {
	return scope_->trace.append(nir::Inst {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c});
}

inline nir::Ref NirTracer::emitCast(nir::Ref value, nir::CastKind kind, TypeId to) {
	return emit(NOp::Cast, to, static_cast<uint8_t>(kind), value);
}

} // namespace nautilus::tracing::nirtrace
