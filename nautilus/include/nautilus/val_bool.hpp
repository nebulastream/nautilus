#pragma once

#include "nautilus/val_arith.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_details.hpp"
#include "nautilus/val_queries.hpp"
#include <utility>

namespace nautilus {

/// Type alias for specifying the probability of a boolean value being true.
///
/// The probability is a value between 0.0 and 1.0, where:
/// - 0.0 means the value is definitely false
/// - 1.0 means the value is definitely true
/// - 0.5 (default) means the value is unknown
///
/// This type is used with val<bool>::setIsTrueProbability() to provide hints
/// to the JIT compiler for branch prediction optimization.
///
/// # Usage
/// ```cpp
/// val<bool> likely_condition = get_condition();
/// likely_condition.setIsTrueProbability(0.95);  // 95% likely to be true
/// ```
///
/// # Performance Impact
/// Accurate probability hints can significantly improve code generation quality
/// and reduce branch misprediction penalties in the generated machine code.
using TrueProbability = double;

/// Specialization of val<T> for boolean values with probability tracking.
///
/// This template specialization provides a traced wrapper for boolean values,
/// enabling dynamic branch prediction and probability tracking during JIT compilation.
/// It extends the standard value wrapper with probability-based optimization hints.
///
/// # Key Features
///
/// 1. **Tracing Integration**: Boolean operations are recorded in the execution trace,
///    allowing the JIT compiler to optimize branch predictions based on runtime behavior.
///
/// 2. **Probability Tracking**: Each boolean value can be associated with a probability
///    of being true (default 0.5). The compiler uses this hint for branch prediction:
///    - Values with probability > 0.5 are treated as likely true
///    - Values with probability < 0.5 are treated as likely false
///    - This allows generation of faster code paths for the common case
///
/// 3. **Logical Operations**: Supports logical AND (&&), OR (||), and NOT (!) operations
///    with proper tracing and both val<bool> and raw bool operands.
///
/// 4. **Type Conversion**: Transparent conversion to bool for use in if statements
///    and other boolean contexts. The conversion operator calls traceBool() when tracing.
///
/// 5. **Copy and Move Semantics**: Full support for copy and move constructors with
///    proper state management in both traced and non-traced modes.
///
/// # Constructors
///
/// - **Default**: `val<bool>()` - Initializes to false with 0.5 probability
/// - **Value**: `val<bool>(bool)` - Initializes with explicit boolean value
/// - **Copy**: `val<bool>(const val<bool>&)` - Copies both value and state
/// - **Move**: `val<bool>(val<bool>&&)` - Moves both value and state
/// - **Trace**: `val<bool>(TypedValueRef&)` - Internal use for traced values
///
/// # Member Functions
///
/// - `explicit operator bool()` - Converts to bool in a condition (`if`, `while`, `!`, `&&`, `?:`), recording the
///   conversion as a traced branch
/// - `operator val<T>()` - Converts to an arithmetic val (1 or 0) without a branch
/// - `operator=(const val<bool>&)` - Assignment with tracing support
/// - `setIsTrueProbability(TrueProbability)` - Sets the probability hint
///
/// # Example Usage
///
/// ```cpp
/// #include "nautilus/val.hpp"
/// #include "nautilus/Engine.hpp"
///
/// Engine engine;
///
/// // Create a traced boolean value
/// val<bool> condition = false;
///
/// // Set probability hint: 90% likely to be true
/// condition.setIsTrueProbability(0.9);
///
/// // Use in compiled functions
/// auto executable = engine.Compile<int(val<bool>)>(
///     [](val<bool> cond) {
///         if (cond) {
///             return 1;  // True branch
///         } else {
///             return 0;  // False branch
///         }
///     }
/// );
///
/// // Execute the compiled function
/// int result = executable(true);  // Returns 1
/// ```
///
/// # Probability Recommendations
///
/// | Probability | Scenario |
/// |-------------|----------|
/// | 0.0-0.2 | Very unlikely (error/exceptional cases) |
/// | 0.2-0.4 | Unlikely (uncommon cases) |
/// | 0.4-0.6 | Unknown/no hint (default 0.5) |
/// | 0.6-0.8 | Likely (common cases) |
/// | 0.8-1.0 | Very likely (normal/expected cases) |
///
/// # Tracing Behavior
///
/// When `ENABLE_TRACING` is defined:
/// - Each boolean operation is recorded in the execution trace
/// - The trace captures operands, operation type, and results
/// - The probability hint is passed to traceBool() during conversion
/// - The JIT compiler uses this information for optimization
///
/// When `ENABLE_TRACING` is not defined:
/// - val<bool> behaves like a regular bool with minimal overhead
/// - The probability field is still present but has no effect
/// - Compiled code has zero runtime overhead compared to raw bool
///
/// # Performance Considerations
///
/// - The probability field is a single double (8 bytes)
/// - Copying val<bool> is equivalent to copying a bool plus state reference
/// - The tracing overhead is only incurred during trace collection, not during execution
/// - Setting accurate probabilities can reduce generated code size and improve performance
/// - Inaccurate probabilities may slow down code generation with suboptimal branch ordering
///
/// # Comparison with val<Arithmetic>
///
/// Unlike the generic arithmetic specialization (val<int>, val<double>, etc.),
/// val<bool> includes:
/// - Probability tracking through the probability_ field
/// - Special conversion operator with probability reporting
/// - Logical operators (&&, ||, !)
/// - Arithmetic, bitwise and relational operators as in C++: the operand is promoted to int (see val_arith.hpp),
///   except that `&`, `|` and `^` of two bools are a val<bool>
///
/// @see val_arith.hpp for generic arithmetic template specialization
/// @see val_details.hpp for implementation utilities
/// @see val.hpp for main header and operators
///
template <>
class val<bool> : public val_queries<val<bool>> {
public:
	/// The raw type stored by this value wrapper
	using raw_type = bool;

	/// The basic underlying type
	using basic_type = bool;

	[[nodiscard]] static constexpr Type getType() {
		return Type::b;
	}

#ifdef ENABLE_TRACING
	/// Holds the tracing state for this value when tracing is enabled
	const tracing::StaticValueRefHolder<Type::b> state;
#endif

	/// Default constructor.
	///
	/// Initializes the boolean value to false with default probability 0.5.
	/// If tracing is enabled, records a boolean `false` constant in the trace.
	/// The literal must be a `bool` (not an `int`) so the traced state is
	/// stamped `Type::b`; seeding it from an `int` `0` would stamp it `i32`
	/// and feed a non-`i1` operand into the MLIR backend's `cf.cond_br`.
	///
	/// # Example
	/// ```cpp
	/// val<bool> b;  // b = false, probability = 0.5
	/// ```
#ifdef ENABLE_TRACING
	val() : state(tracing::holdConstant(false)), value(false) {
	}
#else
	val() {
	}
#endif

	/// Constructs a val<bool> from a boolean value.
	///
	/// Initializes with the provided boolean value and default probability 0.5.
	/// If tracing is enabled, records the boolean constant in the execution trace.
	///
	/// # Arguments
	/// * `value` - The boolean value to wrap (true or false)
	///
	/// # Example
	/// ```cpp
	/// val<bool> a = true;   // a = true, probability = 0.5
	/// val<bool> b = false;  // b = false, probability = 0.5
	/// ```
#ifdef ENABLE_TRACING
	val(bool value) : state(tracing::holdConstant(value)), value(value) {
	}
#else
	val(bool value) : value(value) {
	}
#endif

	/// Copy constructor.
	///
	/// Creates a copy of another val<bool>, including both its value and
	/// tracing state (when tracing is enabled). The copy operation is recorded
	/// in the execution trace for precise tracking.
	///
	/// # Arguments
	/// * `other` - The val<bool> instance to copy
	///
	/// # Example
	/// ```cpp
	/// val<bool> a = true;
	/// val<bool> b = a;  // b is a copy of a
	/// assert(b == a);
	/// ```
#ifdef ENABLE_TRACING
	val(const val<bool>& other)
	    : state(tracing::holdCopy(other.state)), value(other.value), probability(other.probability) {
	}
#else
	val(const val<bool>& other) = default;
#endif

	/// Move constructor.
	///
	/// Takes the value and the probability of another val<bool>. When tracing it
	/// records a copy, like the copy constructor: the source can be assigned again
	/// (std::swap does), which must not change this value.
	///
	/// # Arguments
	/// * `other` - The val<bool> instance to move from (will be in valid but unspecified state)
	///
	/// # Example
	/// ```cpp
	/// val<bool> get_flag() {
	///     return val<bool>(true);  // Uses move constructor
	/// }
	/// ```
#ifdef ENABLE_TRACING
	val(val<bool>&& other) : state(tracing::holdCopy(other.state)), value(other.value), probability(other.probability) {
	}
#endif

	/// Constructs a val<bool> from a TypedValueRef for internal tracing use.
	///
	/// This constructor is used internally by the tracing system to create
	/// val<bool> instances from traced operations. User code should not call
	/// this constructor directly.
	///
	/// # Arguments
	/// * `tc` - A TypedValueRef representing a traced boolean value
	///
	/// @internal This is for internal tracing machinery only
#ifdef ENABLE_TRACING
	val(tracing::TypedValueRef& tc) : state(tc), value(false) {
	}
#endif

	/// Assignment operator, of a copied and of a moved value.
	///
	/// Assigns the value and state from another val<bool> to this instance.
	/// The assignment is recorded in the execution trace when tracing is enabled.
	///
	/// # Arguments
	/// * `other` - The val<bool> to assign from
	///
	/// # Returns
	/// A reference to this val<bool> instance (for chaining assignments)
	///
	/// # Example
	/// ```cpp
	/// val<bool> a = true;
	/// val<bool> b = false;
	/// b = a;  // b now contains true
	/// assert(b == a);
	/// ```
#ifdef ENABLE_TRACING
	val<bool>& operator=(const val<bool>& other) {
		if (!tracing::traceAssignment(state, other.state, Type::b)) {
			this->value = other.value;
		}
		this->probability = other.probability;
		return *this;
	}
#else
	val<bool>& operator=(const val<bool>& other) {
		value = other.value;
		probability = other.probability;
		return *this;
	}
#endif

	/// Assignment of a static_val: that of its value, as a native value.
	template <typename OtherType>
	val<bool>& operator=(const static_val<OtherType>& other) {
		return *this = val<bool>(static_cast<bool>(static_cast<OtherType>(other)));
	}

	/// Converts this val<bool> to an arithmetic val: 1 if true, 0 if false.
	///
	/// Traced as a SELECT of two constants, not as a branch, so it is a data operation in the trace.
	///
	/// # Example
	/// ```cpp
	/// val<bool> isNull = x == 0;
	/// val<int64_t> nullCount = count + isNull; // count + 1 or count + 0
	/// ```
	template <typename OtherType>
	    requires(std::is_arithmetic_v<OtherType> && !std::is_same_v<OtherType, bool>)
	operator val<OtherType>() const {
#ifdef ENABLE_TRACING
		if SHOULD_TRACE () {
			val<OtherType> one(static_cast<OtherType>(1));
			val<OtherType> zero(static_cast<OtherType>(0));
			auto& resultRef =
			    tracing::traceTernaryOp(tracing::SELECT, tracing::TypeResolver<OtherType>::to_type(), state,
			                            details::StateResolver<const val<OtherType>&>::getState(one),
			                            details::StateResolver<const val<OtherType>&>::getState(zero));
			return val<OtherType>(resultRef);
		}
#endif
		return val<OtherType>(static_cast<OtherType>(value));
	}

	/// Converts this val<bool> to a native bool: a traced branch.
	///
	/// Explicit: conditions (`if`, `while`, `for`, `!`, `&&`, `||`, `?:`) convert as before, every other conversion
	/// needs a `static_cast<bool>`. An unintended conversion to bool is probably a bug.
	///
	/// # Example
	/// ```cpp
	/// val<bool> condition = x > y;
	/// if (condition) { // a traced branch
	///     do_something();
	/// }
	/// bool b = condition; // does not compile
	/// ```
	explicit operator bool() const {
#ifdef ENABLE_TRACING
		if SHOULD_TRACE () {
			auto ref = state;
			return tracing::traceBool(ref, this->probability);
		}
#endif
		return value;
	}

	/// Sets the probability hint for branch prediction optimization.
	///
	/// This method allows you to provide a hint about how likely this boolean
	/// value is to be true. The JIT compiler uses this information to generate
	/// optimized code with the true branch as the fast path.
	///
	/// Setting accurate probabilities can significantly improve the quality of
	/// generated code by reducing branch misprediction penalties.
	///
	/// # Arguments
	/// * `prob` - A probability value between 0.0 and 1.0
	///   - 0.0: Value is definitely false
	///   - 1.0: Value is definitely true
	///   - 0.5: Value is unknown (default)
	///
	/// # Example
	/// ```cpp
	/// // For a condition that's usually true
	/// val<bool> likely_true = some_check();
	/// likely_true.setIsTrueProbability(0.95);
	///
	/// // For a condition that's usually false
	/// val<bool> likely_false = error_check();
	/// likely_false.setIsTrueProbability(0.05);
	///
	/// // For unknown conditions
	/// val<bool> unknown = external_data();
	/// unknown.setIsTrueProbability(0.5);  // Default
	/// ```
	///
	/// # Performance Tips
	/// - Use accurate probabilities based on profiling or domain knowledge
	/// - Default 0.5 is safe if you don't have probability information
	/// - Inaccurate probabilities can slow down code generation
	/// - Branch-heavy code benefits most from accurate probabilities
	///
	/// A value outside of [0.0, 1.0] is clamped to that range, in every build. The hint belongs to this value: copies
	/// and assignments take it along, the result of an operator (`!condition`, `a && b`) starts at 0.5 again.
	void setIsTrueProbability(TrueProbability prob) {
		this->probability = prob < 0.0 ? 0.0 : (prob > 1.0 ? 1.0 : prob);
	}

	/// Gets the current probability hint for branch prediction.
	///
	/// Returns the probability value that was set via setIsTrueProbability(),
	/// or the default value of 0.5 if never set.
	///
	/// # Returns
	/// The probability that this boolean value is true (0.0 to 1.0)
	///
	/// # Example
	/// ```cpp
	/// val<bool> condition = get_value();
	/// condition.setIsTrueProbability(0.9);
	/// double prob = condition.getIsTrueProbability();  // Returns 0.9
	/// ```
	TrueProbability getIsTrueProbability() const noexcept {
		return this->probability;
	}

private:
	template <typename>
	friend struct details::RawValueResolver;

	/// The underlying boolean value (true or false)
	bool value = false;

	/// The probability of this value being true (0.0 to 1.0).
	/// Default is 0.5, meaning the value's truthiness is unknown.
	/// Used for branch prediction optimization in the JIT compiler.
	/// Set via setIsTrueProbability().
	TrueProbability probability = 0.5;
};

// ============================================================================
// Logical Operators for val<bool>
// ============================================================================

namespace details {

/// Logical OR operation for boolean values
val<bool> inline lOr(const val<bool>& left, const val<bool>& right) {
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceBinaryOp(tracing::OR, Type::b, left.state, right.state);
		return val<bool> {tc};
	}
#endif
	return RawValueResolver<bool>::getRawValue(left) || RawValueResolver<bool>::getRawValue(right);
}

/// Logical AND operation for boolean values
val<bool> inline lAnd(const val<bool>& left, const val<bool>& right) {
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceBinaryOp(tracing::AND, Type::b, left.state, right.state);
		return val<bool> {tc};
	}
#endif
	return RawValueResolver<bool>::getRawValue(left) && RawValueResolver<bool>::getRawValue(right);
}

/// Logical NOT operation for boolean values
val<bool> inline lNot(const val<bool>& arg) {
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceUnaryOp(tracing::NOT, Type::b, arg.state);
		return val<bool> {tc};
	}
#endif
	return !RawValueResolver<bool>::getRawValue(arg);
}

/// Equality comparison for boolean values
val<bool> inline eq(const val<bool>& left, const val<bool>& right) {
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceBinaryOp(tracing::EQ, Type::b, left.state, right.state);
		return val<bool> {tc};
	}
#endif
	return RawValueResolver<bool>::getRawValue(left) == RawValueResolver<bool>::getRawValue(right);
}

/// Inequality comparison for boolean values
val<bool> inline neq(const val<bool>& left, const val<bool>& right) {
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceBinaryOp(tracing::NEQ, Type::b, left.state, right.state);
		return val<bool> {tc};
	}
#endif
	return RawValueResolver<bool>::getRawValue(left) != RawValueResolver<bool>::getRawValue(right);
}

} // namespace details

// ============================================================================
// Comparison Operators for val<bool>
// ============================================================================
// Note: Bitwise operators (&, |, ^) for val<bool> are provided by val_arith.hpp
// since bool is an integral type and those operators work correctly for bool.

/// Equality comparison: val<bool> == val<bool>
auto inline operator==(const val<bool>& left, const val<bool>& right) {
	return details::eq(left, right);
}

/// Equality comparison: val<bool> == bool
auto inline operator==(const val<bool>& left, bool right) {
	auto rightVal = make_value(right);
	return details::eq(left, rightVal);
}

/// Equality comparison: bool == val<bool>
auto inline operator==(bool left, const val<bool>& right) {
	auto leftVal = make_value(left);
	return details::eq(leftVal, right);
}

/// Inequality comparison: val<bool> != val<bool>
auto inline operator!=(const val<bool>& left, const val<bool>& right) {
	return details::neq(left, right);
}

/// Inequality comparison: val<bool> != bool
auto inline operator!=(const val<bool>& left, bool right) {
	auto rightVal = make_value(right);
	return details::neq(left, rightVal);
}

/// Inequality comparison: bool != val<bool>
auto inline operator!=(bool left, const val<bool>& right) {
	auto leftVal = make_value(left);
	return details::neq(leftVal, right);
}

// ============================================================================
// Logical Operators for val<bool>
// ============================================================================
//
// `a && b` and `a || b` give a val<bool> and record no branch that the tracer has to explore. By default both operands
// are evaluated, in compiled code too. With the option `tracing.shortCircuit` the compiled code skips the right operand
// as C++ does, where that matters:
//
//   if (p != nullptr && *p > 3)          // the load is not executed for a null pointer
//   if (n != 0 && total / n > limit)     // nor the division for n == 0
//   if (cached || invoke(lookup, key))   // nor the call
//
// An overloaded operator cannot skip an operand: C++ evaluates both before it calls the overload. While a function is
// traced that is harmless, since the operations of the right operand are only recorded. What the tracer needs to know
// is which of the recorded operations belong to the right operand, and the left operand tells it: C++ evaluates the
// operands of `&&` and `||` from left to right also when they are overloaded (since C++17), and the conversion of the
// left operand to the parameter of the overload, `details::ShortCircuitOperand`, is part of evaluating it. Its
// constructor marks the place in the trace; the operator hands the tracer the mark and the right operand, and the
// tracer puts everything recorded in between under a branch on the left operand
// (`TracingInterface::traceShortCircuitEnd`). One pass records both sides of it.
//
// A right operand that is short, cannot fault and has no effect (a comparison, arithmetic without a division) is not
// worth a branch: the operator is then the `and` or `or` of the two operands. The result is the same.
//
// Where no trace is recorded, both operands are evaluated: in a function that is interpreted (`engine.compilation` off)
// and in a build without ENABLE_TRACING. Code that has to guard its right operand there too uses `if`, or the build
// option below.
//
// With ENABLE_SHORT_CIRCUIT_BOOL the operators skip everywhere, without an option and without a branch of the native
// control flow. The compiled code does as above. In a function that is interpreted C++ still evaluates the right
// operand, but nothing happens there: if the left one decides, its ShortCircuitOperand installs a tracer that ignores
// every operation of a val (`tracing::OperandSkip`) until the operator is called. Native code in the right operand runs
// in both, as it does wherever a function is traced.

namespace details {

/// The truth of an operand of `&&` and `||` that is a value of the trace, as a val<bool>: specialized for the types
/// that have one, with `traced` true and `get`.
template <typename T>
struct truth_of {
	static constexpr bool traced = false;
};
template <>
struct truth_of<val<bool>> {
	static constexpr bool traced = true;
	/// As it is: a copy would be an operation of the trace.
	static const val<bool>& get(const val<bool>& value) {
		return value;
	}
};
template <typename T>
    requires(is_number_val<val<T>>::value)
struct truth_of<val<T>> {
	static constexpr bool traced = true;
	static val<bool> get(const val<T>& value) {
		return static_cast<val<bool>>(value);
	}
};
template <typename T>
concept traced_condition = truth_of<T>::traced;

/// The left operand of a `&&` or `||` of two values of the trace, see above. It is constructed when the left operand is
/// evaluated, which is before the right one is.
template <bool IsAnd>
class ShortCircuitOperand {
public:
	template <traced_condition T>
	ShortCircuitOperand(const T& left) : ShortCircuitOperand(truth_of<T>::get(left), 0) {
	}
	ShortCircuitOperand(const ShortCircuitOperand&) = delete;
	ShortCircuitOperand& operator=(const ShortCircuitOperand&) = delete;

#ifdef ENABLE_TRACING
	/// A copy of the left operand, behind which the right operand is recorded.
	const tracing::TypedValueRefHolder marker;
#endif
	const bool value;
	const TrueProbability probability;
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	/// Of the right operand in a function that is interpreted, if this one decides.
	tracing::OperandSkip skip;
#endif

private:
#ifdef ENABLE_TRACING
	ShortCircuitOperand(const val<bool>& truth, int)
	    : marker(tracing::holdShortCircuit(truth.state), Type::b), value(RawValueResolver<bool>::getRawValue(truth)),
	      probability(truth.getIsTrueProbability())
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	      ,
	      skip(value != IsAnd)
#endif
	{
	}
#else
	ShortCircuitOperand(const val<bool>& truth, int)
	    : value(RawValueResolver<bool>::getRawValue(truth)), probability(truth.getIsTrueProbability()) {
	}
#endif
};

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
/// The left operand if C++ knows it (a literal, a static_val, a pointer) and the right one is a value of the trace.
template <bool IsAnd>
class KnownOperand : public ShortCircuitOperand<IsAnd> {
public:
	template <typename T>
	    requires(logical_operand<const T&> && !traced_condition<T>)
	KnownOperand(const T& left) : ShortCircuitOperand<IsAnd>(toLogicalOperand(left)) {
	}
};
#endif

/// `left && right` (@p IsAnd) or `left || right`, after both were evaluated.
template <bool IsAnd>
val<bool> shortCircuit(ShortCircuitOperand<IsAnd>& left, const val<bool>& right) {
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	if (left.skip.end()) {
		return left.value;
	}
#endif
#ifdef ENABLE_TRACING
	if SHOULD_TRACE () {
		auto tc = tracing::traceShortCircuitEnd(IsAnd ? tracing::AND : tracing::OR, left.marker, right.state,
		                                        left.probability);
		return val<bool> {tc};
	}
#endif
	const bool rightValue = RawValueResolver<bool>::getRawValue(right);
	return IsAnd ? left.value && rightValue : left.value || rightValue;
}

/// The operands of the overloads below that take one operand that C++ knows: a val of a number and a value that is not
/// of the trace (a literal, a static_val, a pointer).
template <typename LHS, typename RHS>
concept number_logical_operands =
    (is_number_val<LHS>::value && logical_operand<const RHS&> && !traced_condition<RHS>) ||
    (is_number_val<RHS>::value && logical_operand<const LHS&> && !traced_condition<LHS>);

} // namespace details

// Two values of the trace: the right operand is skipped where it has to be.
template <details::traced_condition RHS>
val<bool> inline operator&&(details::ShortCircuitOperand<true> left, const RHS& right) {
	return details::shortCircuit(left, details::truth_of<RHS>::get(right));
}

template <details::traced_condition RHS>
val<bool> inline operator||(details::ShortCircuitOperand<false> left, const RHS& right) {
	return details::shortCircuit(left, details::truth_of<RHS>::get(right));
}

#ifdef ENABLE_SHORT_CIRCUIT_BOOL

// One operand that C++ knows. It may be the result of vals all the same, `static_cast<bool>(*p)`, so it is skipped like
// any other, and so is the right operand of a left one that is known.
template <typename RHS>
    requires(details::logical_operand<const RHS&> && !details::traced_condition<RHS>)
val<bool> inline operator&&(details::ShortCircuitOperand<true> left, const RHS& right) {
	return details::shortCircuit(left, details::toLogicalOperand(right));
}

template <typename RHS>
    requires(details::logical_operand<const RHS&> && !details::traced_condition<RHS>)
val<bool> inline operator||(details::ShortCircuitOperand<false> left, const RHS& right) {
	return details::shortCircuit(left, details::toLogicalOperand(right));
}

template <details::traced_condition RHS>
val<bool> inline operator&&(details::KnownOperand<true> left, const RHS& right) {
	return details::shortCircuit(left, details::truth_of<RHS>::get(right));
}

template <details::traced_condition RHS>
val<bool> inline operator||(details::KnownOperand<false> left, const RHS& right) {
	return details::shortCircuit(left, details::truth_of<RHS>::get(right));
}

#else

// One operand that C++ knows: it is a constant of the trace, and nothing is skipped. If it is the left one, C++ has
// evaluated the right one whatever its value.
auto inline operator||(bool left, const val<bool>& right) {
	auto leftVal = make_value(left);
	return details::lOr(leftVal, right);
}

auto inline operator||(const val<bool>& left, bool right) {
	auto rightVal = make_value(right);
	return details::lOr(left, rightVal);
}

auto inline operator&&(bool left, const val<bool>& right) {
	auto leftVal = make_value(left);
	return details::lAnd(leftVal, right);
}

auto inline operator&&(const val<bool>& left, bool right) {
	auto rightVal = make_value(right);
	return details::lAnd(left, rightVal);
}

template <typename LHS, typename RHS>
    requires(details::number_logical_operands<LHS, RHS>)
auto inline operator&&(const LHS& left, const RHS& right) {
	return details::lAnd(details::toLogicalOperand(left), details::toLogicalOperand(right));
}

template <typename LHS, typename RHS>
    requires(details::number_logical_operands<LHS, RHS>)
auto inline operator||(const LHS& left, const RHS& right) {
	return details::lOr(details::toLogicalOperand(left), details::toLogicalOperand(right));
}

#endif // ENABLE_SHORT_CIRCUIT_BOOL

auto inline operator!(const val<bool>& left) {
	return details::lNot(left);
}

/// Unary plus: the promoted value, a val<int> that is 1 or 0.
auto inline operator+(const val<bool>& value) {
	return static_cast<val<int>>(value);
}

/// Unary minus: the negated promoted value, a val<int> that is -1 or 0.
auto inline operator-(const val<bool>& value) {
	return -static_cast<val<int>>(value);
}

} // namespace nautilus
