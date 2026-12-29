#include "ConstantBranches.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "symbolic_execution/SymbolicExecutionContext.hpp"
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

namespace nautilus::tracing {

namespace {

/// A condition computed from more values than this is not evaluated.
constexpr size_t MAX_SUPPORT = 64;

constexpr uint32_t INITIAL_VALUES = 64;
constexpr uint32_t INITIAL_DECISIONS = 8;

// Decisions and the table of values live in the arena and are never destroyed.
static_assert(std::is_trivially_destructible_v<ConstantBranches::Decision>);

/// Integers and bools are evaluated. Floating-point values and pointers are not: the IR passes that fold constants
/// leave pointers alone as well (ConstantFoldingAndCopyPropagationPass).
bool isEvaluated(Type type) {
	return type == Type::b || isInteger(type);
}

uint64_t maskOf(Type type) {
	const auto width = getBitWith(type);
	return width >= 64 ? std::numeric_limits<uint64_t>::max() : ((uint64_t {1} << width) - 1);
}

ConstantValue makeValue(Type type, uint64_t bits) {
	return {type, bits & maskOf(type)};
}

ConstantValue makeBool(bool value) {
	return {Type::b, value ? uint64_t {1} : uint64_t {0}};
}

int64_t signedValue(const ConstantValue& value) {
	const auto shift = 64 - getBitWith(value.type);
	return static_cast<int64_t>(value.bits << shift) >> shift;
}

std::optional<ConstantValue> fromLiteral(const ConstantLiteral& literal, Type type) {
	if (!isEvaluated(type)) {
		return std::nullopt;
	}
	return std::visit(
	    [type](auto value) -> std::optional<ConstantValue> {
		    using Literal = decltype(value);
		    if constexpr (std::is_floating_point_v<Literal> || std::is_pointer_v<Literal>) {
			    return std::nullopt;
		    } else {
			    if (type == Type::b) {
				    return makeBool(value != 0);
			    }
			    return makeValue(type, static_cast<uint64_t>(value));
		    }
	    },
	    literal);
}

template <typename Compare>
std::optional<ConstantValue> compare(const ConstantValue& left, const ConstantValue& right, Compare&& comparison) {
	if (isSignedInteger(left.type)) {
		return makeBool(comparison(signedValue(left), signedValue(right)));
	}
	return makeBool(comparison(left.bits, right.bits));
}

/// Evaluates `left op right`, or nothing where the result is not the same on every backend.
std::optional<ConstantValue> evaluateBinary(Op op, Type resultType, const ConstantValue& left,
                                            const ConstantValue& right) {
	if (left.type != right.type) {
		return std::nullopt;
	}
	const auto type = left.type;
	const bool isComparison = op == EQ || op == NEQ || op == LT || op == LTE || op == GT || op == GTE;
	if (isComparison) {
		if (resultType != Type::b) {
			return std::nullopt;
		}
		switch (op) {
		case EQ:
			return makeBool(left.bits == right.bits);
		case NEQ:
			return makeBool(left.bits != right.bits);
		default:
			break;
		}
		if (!isInteger(type)) {
			return std::nullopt;
		}
		switch (op) {
		case LT:
			return compare(left, right, [](auto l, auto r) { return l < r; });
		case LTE:
			return compare(left, right, [](auto l, auto r) { return l <= r; });
		case GT:
			return compare(left, right, [](auto l, auto r) { return l > r; });
		case GTE:
			return compare(left, right, [](auto l, auto r) { return l >= r; });
		default:
			return std::nullopt;
		}
	}
	if (resultType != type) {
		return std::nullopt;
	}
	if (type == Type::b) {
		switch (op) {
		case AND:
		case BAND:
			return makeBool((left.bits & right.bits) != 0);
		case OR:
		case BOR:
			return makeBool((left.bits | right.bits) != 0);
		case BXOR:
			return makeBool((left.bits ^ right.bits) != 0);
		default:
			return std::nullopt;
		}
	}
	if (!isInteger(type)) {
		return std::nullopt;
	}
	const auto width = static_cast<uint64_t>(getBitWith(type));
	const bool isSigned = isSignedInteger(type);
	switch (op) {
	case ADD:
		return makeValue(type, left.bits + right.bits);
	case SUB:
		return makeValue(type, left.bits - right.bits);
	case MUL:
		return makeValue(type, left.bits * right.bits);
	case BAND:
		return makeValue(type, left.bits & right.bits);
	case BOR:
		return makeValue(type, left.bits | right.bits);
	case BXOR:
		return makeValue(type, left.bits ^ right.bits);
	case DIV:
	case MOD: {
		if (right.bits == 0) {
			return std::nullopt;
		}
		if (!isSigned) {
			return makeValue(type, op == DIV ? left.bits / right.bits : left.bits % right.bits);
		}
		const auto dividend = signedValue(left);
		const auto divisor = signedValue(right);
		// The quotient of the smallest value and -1 does not fit the type.
		if (divisor == -1 && left.bits == (uint64_t {1} << (width - 1))) {
			return std::nullopt;
		}
		return makeValue(type, static_cast<uint64_t>(op == DIV ? dividend / divisor : dividend % divisor));
	}
	case LSH:
	case RSH: {
		if ((isSigned && signedValue(right) < 0) || right.bits >= width) {
			return std::nullopt;
		}
		if (op == LSH) {
			return makeValue(type, left.bits << right.bits);
		}
		if (isSigned) {
			return makeValue(type, static_cast<uint64_t>(signedValue(left) >> right.bits));
		}
		return makeValue(type, left.bits >> right.bits);
	}
	default:
		return std::nullopt;
	}
}

} // namespace

void ConstantBranches::growValues(ValueRef ref) {
	auto capacity = valueCapacity == 0 ? INITIAL_VALUES : valueCapacity * 2;
	while (capacity <= ref) {
		capacity *= 2;
	}
	auto* grown = static_cast<Value*>(arena->allocate(sizeof(Value) * capacity, alignof(Value)));
	if (valueCapacity != 0) {
		std::memcpy(grown, values, sizeof(Value) * valueCapacity);
	}
	// A value nothing is known about is all zero.
	std::memset(static_cast<void*>(grown + valueCapacity), 0, sizeof(Value) * (capacity - valueCapacity));
	values = grown;
	valueCapacity = capacity;
}

std::optional<ConstantValue> ConstantBranches::evaluate(ValueRef ref, std::vector<ValueRef>& support) const {
	if (ref >= valueCapacity || support.size() >= MAX_SUPPORT) {
		return std::nullopt;
	}
	const auto* definition = values[ref].definition;
	if (definition == nullptr) {
		return std::nullopt;
	}
	support.push_back(ref);
	const auto operand = [&](size_t index) -> std::optional<ConstantValue> {
		const auto* input = std::get_if<TypedValueRef>(&definition->input[index]);
		return input != nullptr ? evaluate(input->ref, support) : std::nullopt;
	};
	// Whether an operand can be a constant at all. Most conditions compare with a value that is not one, and
	// are turned down here before anything is evaluated.
	const auto isDefined = [&](size_t index) {
		const auto* input = std::get_if<TypedValueRef>(&definition->input[index]);
		return input != nullptr && input->ref < valueCapacity && values[input->ref].definition != nullptr;
	};
	switch (definition->op) {
	case CONST: {
		const auto* literal = std::get_if<ConstantLiteral>(&definition->input[0]);
		return literal != nullptr ? fromLiteral(*literal, definition->resultType) : std::nullopt;
	}
	case ASSIGN:
		// A copy: the operation that creates a value from another one.
		return operand(0);
	case CAST: {
		const auto source = operand(0);
		if (!source || !isInteger(definition->resultType)) {
			return std::nullopt;
		}
		const auto bits = isSignedInteger(source->type) ? static_cast<uint64_t>(signedValue(*source)) : source->bits;
		return makeValue(definition->resultType, bits);
	}
	case NOT: {
		const auto input = operand(0);
		if (!input || input->type != Type::b) {
			return std::nullopt;
		}
		return makeBool(input->bits == 0);
	}
	case NEGATE: {
		const auto input = operand(0);
		if (!input || !isInteger(input->type) || definition->resultType != input->type) {
			return std::nullopt;
		}
		return makeValue(input->type, ~input->bits);
	}
	case SELECT: {
		const auto condition = operand(0);
		if (!condition || condition->type != Type::b) {
			return std::nullopt;
		}
		const auto selected = operand(condition->bits != 0 ? 1 : 2);
		if (!selected || selected->type != definition->resultType) {
			return std::nullopt;
		}
		return selected;
	}
	case EQ:
	case NEQ:
	case LT:
	case LTE:
	case GT:
	case GTE:
	case AND:
	case OR:
	case ADD:
	case SUB:
	case MUL:
	case DIV:
	case MOD:
	case LSH:
	case RSH:
	case BAND:
	case BOR:
	case BXOR: {
		if (!isDefined(0) || !isDefined(1)) {
			return std::nullopt;
		}
		const auto left = operand(0);
		if (!left) {
			return std::nullopt;
		}
		const auto right = operand(1);
		if (!right) {
			return std::nullopt;
		}
		return evaluateBinary(definition->op, definition->resultType, *left, *right);
	}
	default:
		return std::nullopt;
	}
}

void ConstantBranches::decide(const TraceOperation* branch, bool direction, SymbolicExecutionContext& explorer,
                              HeldBackPath heldBack, const std::vector<ValueRef>& support) {
	if (decisionCount == decisionCapacity) {
		const auto capacity = decisionCapacity == 0 ? INITIAL_DECISIONS : decisionCapacity * 2;
		auto* grown = static_cast<Decision*>(arena->allocate(sizeof(Decision) * capacity, alignof(Decision)));
		std::uninitialized_copy_n(decisions, decisionCount, grown);
		decisions = grown;
		decisionCapacity = capacity;
	}
	const auto index = decisionCount++;
	::new (&decisions[index]) Decision {branch, &explorer, heldBack, direction, false};
	for (const auto ref : support) {
		// evaluate() only reports values that have a definition, so every one of them has an entry.
		auto& value = values[ref];
		value.watchers = arena->createUnmanaged<Watcher>(Watcher {index, value.watchers});
	}
}

void ConstantBranches::takeBack(Value& value) {
	// The list holds the latest decision first. The decisions are taken back in the order they were taken in, so
	// that the directions they kept back are explored in the order the branches were met.
	Watcher* watcher = nullptr;
	for (auto* latest = value.watchers; latest != nullptr;) {
		auto* earlier = latest->next;
		latest->next = watcher;
		watcher = latest;
		latest = earlier;
	}
	value.watchers = nullptr;
	for (; watcher != nullptr; watcher = watcher->next) {
		auto& decision = decisions[watcher->decision];
		if (decision.takenBack) {
			continue;
		}
		if (decision.explorer == nullptr) {
			throw RuntimeException(
			    "Invalid trace: a branch was folded on a constant (engine.foldConstantBranches) that "
			    "is assigned after the scope it was folded in was completely traced.");
		}
		decision.explorer->takeBack(decision.heldBack);
		decision.takenBack = true;
	}
}

bool ConstantBranches::takeBackFrom(uint32_t firstDecision) {
	bool any = false;
	for (auto index = firstDecision; index < decisionCount; ++index) {
		auto& decision = decisions[index];
		if (!decision.takenBack && decision.explorer != nullptr) {
			decision.explorer->takeBack(decision.heldBack);
			decision.takenBack = true;
			any = true;
		}
	}
	return any;
}

} // namespace nautilus::tracing
