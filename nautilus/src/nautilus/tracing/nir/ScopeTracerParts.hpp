#pragma once

// What the files of the tracers share, and ModuleRecorder.cpp, which records through the same members. Not for another
// file to include. The members that run once per traced operation are defined here, inline: a call across files would
// cost every operation.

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
#include "nautilus/tracing/nir/ExplicitTracer.hpp"
#include "nautilus/tracing/nir/ScopeTracer.hpp"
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

inline void ScopeTracer::noteSource(uint32_t first) {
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

inline TypedValueRef& ScopeTracer::finish(uint32_t first, const Snapshot& tag, TypedValueRef result) {
	scope_->trace.markOperation(first, &tag, result);
	noteSource(first);
	result_ = result;
	return result_;
}

inline TypedValueRef& ScopeTracer::finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType) {
	return finish(first, tag, TypedValueRef(resultType == Type::v ? 0 : resultRecord, resultType));
}

inline nir::Ref ScopeTracer::emit(NOp op, TypeId type, uint8_t flags, uint32_t a, uint32_t b, uint32_t c) {
	return scope_->trace.append(nir::Inst {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c});
}

inline nir::Ref ScopeTracer::emitCast(nir::Ref value, nir::CastKind kind, TypeId to) {
	return emit(NOp::Cast, to, static_cast<uint8_t>(kind), value);
}

inline TypedValueRef& ScopeTracer::record(const Snapshot& tag, const nir::Inst& inst, Type type, uint32_t operands) {
	const auto id = scope_->trace.recordOperation(inst, tag, type, operands);
	noteSource(id);
	result_ = TypedValueRef(type == Type::v ? 0 : id, type);
	return result_;
}

inline nir::Inst instruction(NOp op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
	return {static_cast<uint16_t>(op), static_cast<uint8_t>(type), 0, a, b, c};
}
/// How a binary operation of the tracing interface is written in NIR.
struct BinaryOperation {
	enum Kind : uint8_t {
		Special, ///< see `specialBinaryInst`
		Result,  ///< one instruction of the result type
		Fixed,   ///< one instruction of the type `type`
	};
	NOp op = NOp::Add;
	Kind kind = Special;
	TypeId type = TypeId::Void;
	uint8_t flags = 0;
};

inline constexpr auto binaryOperations = [] {
	std::array<BinaryOperation, static_cast<size_t>(FUNC_ADDR) + 1> table {};
	table[ADD] = {NOp::Add, BinaryOperation::Result};
	table[SUB] = {NOp::Sub, BinaryOperation::Result};
	table[MUL] = {NOp::Mul, BinaryOperation::Result};
	table[LSH] = {NOp::Shl, BinaryOperation::Result};
	table[RSH] = {NOp::Shr, BinaryOperation::Special};
	table[DIV] = {NOp::Div, BinaryOperation::Special};
	table[MOD] = {NOp::Rem, BinaryOperation::Special};
	table[BAND] = {NOp::BAnd, BinaryOperation::Special};
	table[BOR] = {NOp::BOr, BinaryOperation::Special};
	table[BXOR] = {NOp::BXor, BinaryOperation::Special};
	// the flags of a comparison are its predicate
	table[EQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, nir::CMP_EQ};
	table[NEQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, nir::CMP_NE};
	table[LT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, nir::CMP_LT};
	table[LTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, nir::CMP_LE};
	table[GT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, nir::CMP_GT};
	table[GTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, nir::CMP_GE};
	table[AND] = {NOp::And, BinaryOperation::Fixed, TypeId::Bool};
	table[OR] = {NOp::Or, BinaryOperation::Fixed, TypeId::Bool};
	table[STORE] = {NOp::Store, BinaryOperation::Fixed, TypeId::Void};
	return table;
}();

inline nir::Inst ScopeTracer::binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto type = operation.kind == BinaryOperation::Fixed ? operation.type : typeInfo(resultType).id;
	if (operation.kind == BinaryOperation::Special || type == TypeId::Ptr) [[unlikely]] {
		return specialBinaryInst(op, resultType, left, right);
	}
	return {static_cast<uint16_t>(operation.op), static_cast<uint8_t>(type), operation.flags, left.ref, right.ref, 0};
}

inline void ScopeTracer::noteCopy(bool isExplicit) {
	++(isExplicit ? session_->statistics.copiesExplicit : session_->statistics.copiesConstruct);
	if (session_->options.copySites) [[unlikely]] {
		session_->copyTags.push_back(scope_->tagRecorder.createTag());
	}
}

} // namespace nautilus::tracing::nirtrace
