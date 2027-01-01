#pragma once

#include "nautilus/common/ExplicitExit.hpp"
#include "nautilus/common/LoopAttributes.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/static.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val.hpp"
#include <concepts>
#include <functional>
#include <iterator>
#include <source_location>
#include <type_traits>
#include <utility>

/**
 * @file control_flow.hpp
 * @brief Explicit, closure-style control-flow constructs for Nautilus.
 *
 * Nautilus normally traces native C++ control flow (`if`, `for`, `while` over a `val<bool>`): the traced function is
 * re-run to explore the other sides of its branches, which costs most where branches return or nest. The constructs in
 * this header state control flow explicitly:
 *
 * @code
 *   If(x == 42, [&] { r = r + 1; }, [&] { r = r + 2; });
 *   val<int32_t> m = If(a > b, [&] { return a; }, [&] { return b; });          // value form
 *   For(0, n, [&](val<int32_t> i) { sum = sum + i; });
 *   While([&] { return a != b; }, [&] { If(a > b, [&] { Break(); }); ... });
 *   For(0, n, [&](val<int64_t> i) { out[i] = in[i] * 2; }, LoopAttributes {.noOverlap = true});
 *   ForEach(list, [&](val<int64_t> element) { sum = sum + element; });
 *   StaticFor(0, 4, [&](int i) { sum = sum + data[i]; });                      // unrolled while tracing
 *   StaticForEach(columns, [&](const Column& column) { ... });
 * @endcode
 *
 * Each construct emits its blocks directly. The arms, the loop header, the body and the step are scopes of their own,
 * as a `region()` body is, so they can be mixed with native control flow: a native `if` inside an arm replays only that
 * arm, and a native `if` outside a construct skips it when the enclosing function runs again. A function written
 * entirely with these constructs traces in one pass.
 *
 * `Break()` and `Continue()` leave the innermost explicit loop, and `Return(v)` leaves the function. C++ `break` and
 * `return` cannot do that from a lambda: a `return;` only ends the lambda, which is the end of the arm or, in a loop
 * body, `Continue()`. An exit does not come back to its caller, whether the function is traced or interpreted: it
 * unwinds the lambda with a private exception, so it must not be called in a `noexcept` lambda. The owned values
 * (`registerDestructor`) between the exit and its target are destroyed on the exit path. An exit does not cross a
 * `region()`.
 *
 * Values flow out of a construct through `val`s declared outside it and assigned inside, as with `region()`; a value
 * created inside an arm or body must not outlive it.
 *
 * A loop takes `LoopAttributes` as its last argument: what its author knows about it or wants for it, which the
 * compiler cannot see (`nautilus/common/LoopAttributes.hpp`). They are recorded with the loop and change nothing while
 * it is traced. `annotateLoop` says the same about a native loop from inside its body.
 *
 * Without tracing the lambdas run natively.
 *
 * @warning When generating constructs from a host (plain C++) loop, make the loop counter a `static_val<T>` (as
 * `static_iterable` loops do), so that the operations inside the bodies of different iterations get distinct snapshots.
 * `StaticFor` and `StaticForEach` do not need one.
 */

namespace nautilus {

namespace cf_detail {
/// Whether the constructs are recorded as blocks instead of run.
inline bool explicitTracing() {
#ifdef ENABLE_TRACING
	return tracing::inTracer();
#else
	return false;
#endif
}

#ifdef ENABLE_TRACING
inline void reportCondition(const val<bool>& condition) {
	tracing::getActiveTracer()->traceLoopCondition(details::StateResolver<const val<bool>&>::getState(condition),
	                                               condition.getIsTrueProbability());
}
#endif

/// A value returned from a lambda that has no place for it was meant to leave the function.
template <typename Result>
constexpr void requireNoResult() {
	static_assert(std::is_void_v<Result>,
	              "this lambda returns a value that nothing receives: `return v;` in the body of a loop or in the arm "
	              "of an If only ends the lambda. Use Return(v) to return from the function, Break() or Continue() to "
	              "leave the loop or its iteration, or the value form `val<T> v = If(c, then, else)`");
}

/// A loop `for (; cond(); step()) body()` of the three callables.
template <typename CondFn, typename StepFn, typename BodyFn>
void loop(CondFn& condFn, StepFn* stepFn, BodyFn& bodyFn, [[maybe_unused]] const LoopAttributes& attributes) {
#ifdef ENABLE_TRACING
	if (explicitTracing()) {
		std::function<void()> header = [&]() {
			val<bool> condition = condFn();
			reportCondition(condition);
		};
		std::function<void()> body = [&]() {
			bodyFn();
		};
		if (stepFn != nullptr) {
			std::function<void()> step = [&]() {
				(*stepFn)();
			};
			tracing::getActiveTracer()->traceLoop(header, body, &step, attributes);
		} else {
			tracing::getActiveTracer()->traceLoop(header, body, nullptr, attributes);
		}
		return;
	}
#endif
	for (; condFn(); stepFn != nullptr ? (*stepFn)() : void()) {
		try {
			bodyFn();
		} catch (const details::BreakSignal&) {
			break;
		} catch (const details::ContinueSignal&) {
			continue;
		}
	}
}

/// The same for a condition and a step that C++ evaluates while tracing: the iterations are recorded one by one.
template <typename CondFn, typename StepFn, typename BodyFn>
void unrolledLoop(CondFn& condFn, StepFn& stepFn, BodyFn& bodyFn) {
#ifdef ENABLE_TRACING
	if (explicitTracing()) {
		std::function<bool()> condition = [&]() -> bool {
			return condFn();
		};
		std::function<void()> body = [&]() {
			bodyFn();
		};
		std::function<void()> step = [&]() {
			stepFn();
		};
		tracing::getActiveTracer()->traceUnrolledLoop(condition, body, step);
		return;
	}
#endif
	loop(condFn, &stepFn, bodyFn, {});
}
} // namespace cf_detail

/**
 * @brief Explicit if-then-else.
 * @param condition Branch condition.
 * @param thenBody Callable emitting the true branch.
 * @param elseBody Callable emitting the false branch.
 */
template <typename ThenFn, typename ElseFn>
    requires std::is_void_v<std::invoke_result_t<ThenFn>>
void If(const val<bool>& condition, ThenFn&& thenBody, ElseFn&& elseBody) {
	cf_detail::requireNoResult<std::invoke_result_t<ElseFn>>();
#ifdef ENABLE_TRACING
	if (cf_detail::explicitTracing()) {
		std::function<void()> thenArm = [&]() {
			thenBody();
		};
		std::function<void()> elseArm = [&]() {
			elseBody();
		};
		tracing::getActiveTracer()->traceIf(details::StateResolver<const val<bool>&>::getState(condition),
		                                    condition.getIsTrueProbability(), thenArm, elseArm);
		return;
	}
#endif
	// Not traced: the tracer records each arm as a scope of its own above.
	if (condition) {
		// NOLINTNEXTLINE(nautilus-traced-branch-tail-collision)
		thenBody();
	} else {
		elseBody();
	}
}

/// Explicit if-then (no else): a degenerate if-then-else with an empty else arm.
template <typename ThenFn>
void If(const val<bool>& condition, ThenFn&& thenBody) {
	cf_detail::requireNoResult<std::invoke_result_t<ThenFn>>();
	if constexpr (std::is_void_v<std::invoke_result_t<ThenFn>>) { // else the assertion above is the only error
		If(condition, std::forward<ThenFn>(thenBody), []() {});
	}
}

/**
 * @brief Value-yielding if-then-else: returns the taken arm's `val<T>`.
 *
 * Selected when the arms return a (non-void) `val<T>`. Only the taken arm is evaluated at runtime; the result is
 * reconciled through a variable that both arms assign. Prefer `select(cond, a, b)` when both values are cheap and you
 * want a branch-free conditional move.
 */
template <typename ThenFn, typename ElseFn>
    requires(!std::is_void_v<std::invoke_result_t<ThenFn>>)
[[nodiscard("the arms of this If return a value; use Return(v) to return from the function")]] auto
If(const val<bool>& condition, ThenFn&& thenBody, ElseFn&& elseBody) -> std::invoke_result_t<ThenFn> {
	using Result = std::invoke_result_t<ThenFn>;
	Result result {};
	If(condition, [&]() { result = thenBody(); }, [&]() { result = elseBody(); });
	return result;
}

/**
 * @brief Leave the innermost explicit loop (`For`, `ForEach`, `While`, `StaticFor`, `StaticForEach`).
 *
 * Does not return to the caller: the rest of the lambda does not run.
 */
[[noreturn]] inline void Break() {
#ifdef ENABLE_TRACING
	if (cf_detail::explicitTracing()) {
		tracing::getActiveTracer()->traceBreak();
	}
#endif
	throw details::BreakSignal {};
}

/**
 * @brief Skip to the next iteration of the innermost explicit loop.
 *
 * For `While` this re-evaluates the condition; the other loops run their step first (as C's `continue` does). Does not
 * return to the caller.
 */
[[noreturn]] inline void Continue() {
#ifdef ENABLE_TRACING
	if (cf_detail::explicitTracing()) {
		tracing::getActiveTracer()->traceContinue();
	}
#endif
	throw details::ContinueSignal {};
}

/**
 * @brief Return @p value from the function out of an explicit construct.
 *
 * The function is the one the engine runs or a `NautilusFunction`, also if a plain C++ helper that it calls does the
 * `Return`. It must return a `val` of the same type (NAUT-T005 otherwise): the value is not converted. Does not return
 * to the caller; the function still needs its own `return` after the construct, for C++.
 */
template <typename T>
[[noreturn]] void Return(const val<T>& value, std::source_location location = std::source_location::current()) {
	if constexpr (std::is_reference_v<T>) {
		// the element reference `ptr[i]`: return the element
		Return(val<std::remove_cvref_t<T>>(value), location);
	} else {
		constexpr auto type = tracing::TypeResolver<typename val<T>::raw_type>::to_type();
		details::ReturnTarget::check(type, SourceLocation::from(location));
#ifdef ENABLE_TRACING
		if (cf_detail::explicitTracing()) {
			tracing::getActiveTracer()->traceExplicitReturn(type,
			                                                details::StateResolver<const val<T>&>::getState(value));
		}
#endif
		throw details::ReturnSignal(value);
	}
}

/// Return from a function without a value.
[[noreturn]] inline void Return(std::source_location location = std::source_location::current()) {
	details::ReturnTarget::check(Type::v, SourceLocation::from(location));
#ifdef ENABLE_TRACING
	if (cf_detail::explicitTracing()) {
		tracing::getActiveTracer()->traceExplicitReturn(Type::v, tracing::TypedValueRef());
	}
#endif
	throw details::ReturnSignal {};
}

/**
 * @brief Explicit while loop.
 *
 * Emits a header, a body and a back edge; loop-carried values that @p bodyFn assigns become block arguments in the
 * conversion, as in an implicit loop.
 *
 * @param condFn Callable returning a fresh `val<bool>` for the loop condition.
 * @param bodyFn Callable emitting the loop body.
 * @param attributes What the author says about the loop.
 */
template <typename CondFn, typename BodyFn>
void While(CondFn&& condFn, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	cf_detail::requireNoResult<std::invoke_result_t<BodyFn&>>();
	using NoStep = void (*)();
	NoStep* none = nullptr;
	cf_detail::loop(condFn, none, bodyFn, attributes);
}

/**
 * @brief Explicit counted for loop: iterates @p i over [begin, end) with the given @p step (ascending). For descending
 * or custom conditions, use the three-clause `For` overload.
 */
template <typename T, typename BodyFn>
    requires(!std::is_reference_v<T>)
void For(val<T> begin, val<T> end, val<T> step, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	cf_detail::requireNoResult<std::invoke_result_t<BodyFn&, val<T>&>>();
	val<T> i = begin;
	auto condFn = [&]() {
		return i < end;
	};
	auto stepFn = [&]() {
		i = i + step;
	};
	auto body = [&]() {
		bodyFn(i);
	};
	cf_detail::loop(condFn, &stepFn, body, attributes);
}

/// Explicit counted for loop with unit stride: iterates @p i over [begin, end).
template <typename T, typename BodyFn>
    requires(!std::is_reference_v<T>)
void For(val<T> begin, val<T> end, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	For(begin, end, val<T>(1), std::forward<BodyFn>(bodyFn), attributes);
}

namespace cf_detail {
/// The C++ type of a bound of a counted loop: that of the value for a `val`, an element `p[i]` or a `static_val`.
template <typename Bound>
struct bound_type {
	using type = std::decay_t<Bound>;
};
template <typename T>
struct bound_type<val<T>> {
	using type = std::remove_cvref_t<T>;
};
template <typename T>
struct bound_type<static_val<T>> {
	using type = T;
};
template <typename Bound>
using bound_type_t = typename bound_type<Bound>::type;

template <typename Bound>
concept loop_bound = is_arithmetic<bound_type_t<Bound>> && !std::is_same_v<bound_type_t<Bound>, bool>;

/// Bounds that are `val`s of one type have overloads of their own.
template <typename Bound, typename... Others>
concept same_vals = std::is_same_v<Bound, val<bound_type_t<Bound>>> && (std::is_same_v<Bound, Others> && ...);

/// What C++ compares the bounds in.
template <typename... Bounds>
using index_type_t = std::common_type_t<bound_type_t<Bounds>...>;

template <typename Index, typename Bound>
val<Index> toIndex(const Bound& bound) {
	using Number = bound_type_t<Bound>;
	if constexpr (std::is_same_v<Bound, Number> || std::is_same_v<Bound, static_val<Number>>) {
		return val<Index>(static_cast<Index>(static_cast<Number>(bound))); // converted by C++: no cast in the trace
	} else {
		return static_cast<val<Index>>(static_cast<val<Number>>(bound));
	}
}
} // namespace cf_detail

/**
 * @brief Explicit counted for loop whose bounds are not `val`s of one type: `For(0, n, ...)`, `For(0, 2 * size, ...)`.
 *
 * A bound is a number of C++, a `val`, an element `p[i]` or a `static_val`. The index has the common type of the bounds
 * and the step, in which C++ would compare them: a `val<uint64_t>` for `0` and a `uint64_t`.
 */
template <cf_detail::loop_bound Begin, cf_detail::loop_bound End, cf_detail::loop_bound Step, typename BodyFn>
    requires(!cf_detail::same_vals<Begin, End, Step>)
void For(const Begin& begin, const End& end, const Step& step, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	using Index = cf_detail::index_type_t<Begin, End, Step>;
	For(cf_detail::toIndex<Index>(begin), cf_detail::toIndex<Index>(end), cf_detail::toIndex<Index>(step),
	    std::forward<BodyFn>(bodyFn), attributes);
}

/// The same with unit stride.
template <cf_detail::loop_bound Begin, cf_detail::loop_bound End, typename BodyFn>
    requires(!cf_detail::same_vals<Begin, End>)
void For(const Begin& begin, const End& end, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	using Index = cf_detail::index_type_t<Begin, End>;
	For(cf_detail::toIndex<Index>(begin), cf_detail::toIndex<Index>(end), std::forward<BodyFn>(bodyFn), attributes);
}

/**
 * @brief Explicit three-clause for loop: `for (init; cond; step) body`.
 * @param init Callable run once before the loop.
 * @param cond Callable returning a fresh `val<bool>` for the loop condition.
 * @param step Callable run after each iteration (and on Continue()).
 * @param body Callable emitting the loop body.
 * @param attributes What the author says about the loop.
 */
template <typename InitFn, typename CondFn, typename StepFn, typename BodyFn>
    requires std::invocable<InitFn&> && std::invocable<CondFn&> && std::invocable<StepFn&> && std::invocable<BodyFn&>
void For(InitFn&& init, CondFn&& cond, StepFn&& step, BodyFn&& body, const LoopAttributes& attributes = {}) {
	cf_detail::requireNoResult<std::invoke_result_t<BodyFn&>>();
	init();
	cf_detail::loop(cond, &step, body, attributes);
}

namespace cf_detail {
/// An iterator and its end that a traced loop can use: whether they differ is only known when the compiled code runs.
template <typename Iterator, typename Sentinel>
concept traced_iteration = requires(Iterator& iterator, const Sentinel& last) {
	{ iterator != last } -> std::same_as<val<bool>>;
	++iterator;
	*iterator;
};

/// `begin(range)` and `end(range)`, as the range-based `for` finds them. An argument without them drops the overload.
namespace range_access {
using std::begin;
using std::end;

template <typename Range>
auto first(Range& range) -> decltype(begin(range)) {
	return begin(range);
}
template <typename Range>
auto last(Range& range) -> decltype(end(range)) {
	return end(range);
}
} // namespace range_access

/// `for (; first != last; ++first) bodyFn(first)`. @p first and @p last belong to the caller.
template <typename Iterator, typename Sentinel, typename BodyFn>
void iterate(Iterator& first, const Sentinel& last, BodyFn& bodyFn, const LoopAttributes& attributes) {
	static_assert(traced_iteration<Iterator, Sentinel>,
	              "ForEach needs an iterator with `*`, `++` and a `!=` that returns a val<bool>. Where `!=` returns a "
	              "bool, as for a std::vector, the length is known while tracing: use StaticForEach, which unrolls the "
	              "loop, or a C++ loop over a static_val or static_iterable");
	auto condFn = [&]() {
		return first != last;
	};
	auto stepFn = [&]() {
		++first;
	};
	auto body = [&]() {
		bodyFn(first);
	};
	loop(condFn, &stepFn, body, attributes);
}
} // namespace cf_detail

/**
 * @brief Explicit loop over the iterators in [@p first, @p last): `for (; first != last; ++first) body(first)`.
 *
 * For a loop that needs the iterator itself, such as one that starts at a saved position or keeps the position of an
 * element. @p last can have another type than @p first.
 *
 * @param first The first iterator. The loop advances a copy of it.
 * @param last The end. It is not evaluated again: the body must not move it.
 * @param bodyFn Callable emitting the loop body, called with a reference to the iterator.
 * @param attributes What the author says about the loop.
 */
template <typename Iterator, typename Sentinel, typename BodyFn>
    requires std::invocable<BodyFn&, Iterator&>
void ForEach(Iterator first, Sentinel last, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	cf_detail::requireNoResult<std::invoke_result_t<BodyFn&, Iterator&>>();
	cf_detail::iterate(first, last, bodyFn, attributes);
}

/**
 * @brief Explicit loop over the elements of a range: `for (auto&& element : range) body(element)`.
 *
 * A native range-based `for` over such a range is a traced branch per iteration, which the tracer explores by running
 * the function again.
 *
 * @param range An object with `begin()` and `end()`, as members or found by their argument. Their iterators have `*`,
 * `++` and a `!=` that returns a `val<bool>`; the end can have a type of its own.
 * @param bodyFn Callable emitting the loop body, called with `*iterator`.
 * @param attributes What the author says about the loop.
 */
template <typename Range, typename BodyFn>
    requires requires(Range& range, BodyFn& body) { body(*cf_detail::range_access::first(range)); }
void ForEach(Range&& range, BodyFn&& bodyFn, const LoopAttributes& attributes = {}) {
	cf_detail::requireNoResult<decltype(bodyFn(*cf_detail::range_access::first(range)))>();
	// in this order, as in C++: both can record operations, and the order of arguments depends on the compiler
	auto first = cf_detail::range_access::first(range);
	const auto last = cf_detail::range_access::last(range);
	auto body = [&](auto& iterator) {
		bodyFn(*iterator);
	};
	cf_detail::iterate(first, last, body, attributes);
}

namespace cf_detail {
/// A bound of `StaticFor`: an integer of C++ or a `static_val`.
template <typename Bound>
concept static_bound =
    std::is_integral_v<details::static_operand_t<Bound>> && !std::is_same_v<details::static_operand_t<Bound>, bool>;

/// An iterator and its end whose `!=` is decided while tracing.
template <typename Iterator, typename Sentinel>
concept static_iteration = requires(Iterator& iterator, const Sentinel& last) {
	{ iterator != last } -> std::same_as<bool>;
	++iterator;
	*iterator;
};

/// Throws for a step with which the loop would not end.
[[noreturn]] inline void invalidStaticStep() {
	throw RuntimeException("StaticFor needs a step greater than 0: it counts up, and is unrolled while tracing. For "
	                       "another order, compute the index in the body");
}
} // namespace cf_detail

/**
 * @brief Counted loop over [@p begin, @p end) that is unrolled while tracing: the compiled code has the iterations one
 * after the other, each with its index as a constant.
 *
 * For a count that C++ knows when the function is traced, such as the number of columns. It stands for
 * `for (static_val<T> i = begin; i < end; i += step)`, with two differences. `Break()` and `Continue()` work in it, and
 * an iteration is a scope of its own, as the body of `For` is: a native `if` in it is explored per iteration, not per
 * combination with the code around it, and a `val` created in the body must not outlive it. Use the C++ loop to collect
 * `val`s in a container.
 *
 * @param begin The first index: an integer of C++ or a `static_val`, like @p end and @p step. The index has their
 * common type.
 * @param end The index to stop in front of.
 * @param step What to add after each iteration, greater than 0 (a RuntimeException otherwise).
 * @param bodyFn Callable emitting the loop body, called with the index as an integer of C++. It runs again for every
 * path through it, so it must not change C++ variables declared outside.
 */
template <typename Begin, typename End, typename Step, typename BodyFn>
void StaticFor(const Begin& begin, const End& end, const Step& step, BodyFn&& bodyFn) {
	constexpr bool known =
	    cf_detail::static_bound<Begin> && cf_detail::static_bound<End> && cf_detail::static_bound<Step>;
	static_assert(known, "StaticFor needs integers of C++ or static_vals as its bounds and step: the loop is unrolled "
	                     "while tracing, when the value of a val is not known. Use For for a loop over vals");
	if constexpr (known) { // else the assertion above is the only error
		using Index = cf_detail::index_type_t<Begin, End, Step>;
		using Distance = std::make_unsigned_t<Index>;
		cf_detail::requireNoResult<std::invoke_result_t<BodyFn&, const Index&>>();
		Index index = static_cast<Index>(begin);
		const Index last = static_cast<Index>(end);
		const Index stride = static_cast<Index>(step);
		if (!(stride > 0)) {
			cf_detail::invalidStaticStep();
		}
		auto condFn = [&]() {
			return index < last;
		};
		auto stepFn = [&]() {
			// stops at the end where the sum does not fit the type: the loop would be unrolled forever
			const auto left = static_cast<Distance>(static_cast<Distance>(last) - static_cast<Distance>(index));
			index = left > static_cast<Distance>(stride) ? static_cast<Index>(index + stride) : last;
		};
		auto body = [&]() {
			bodyFn(std::as_const(index));
		};
		cf_detail::unrolledLoop(condFn, stepFn, body);
	}
}

/// The same with unit stride.
template <typename Begin, typename End, typename BodyFn>
void StaticFor(const Begin& begin, const End& end, BodyFn&& bodyFn) {
	// of the type of a bound, so that it does not change the type of the index
	StaticFor(begin, end, static_cast<cf_detail::bound_type_t<Begin>>(1), std::forward<BodyFn>(bodyFn));
}

/**
 * @brief Loop over the elements of a range whose length is known while tracing, which is unrolled: the `StaticFor` of
 * `ForEach`.
 *
 * It stands for a C++ loop over `static_iterable(range)`, with the differences that `StaticFor` has to a loop over a
 * `static_val`. The range can be any that the range-based `for` takes: a `std::vector`, a `std::array`, a C array, a
 * view.
 *
 * @param range The range. The body must not change its length.
 * @param bodyFn Callable emitting the loop body, called with the element. Like that of `StaticFor`, it runs again for
 * every path through it.
 */
template <typename Range, typename BodyFn>
    requires requires(Range& range, BodyFn& body) { body(*cf_detail::range_access::first(range)); }
void StaticForEach(Range&& range, BodyFn&& bodyFn) {
	cf_detail::requireNoResult<decltype(bodyFn(*cf_detail::range_access::first(range)))>();
	auto first = cf_detail::range_access::first(range);
	const auto last = cf_detail::range_access::last(range);
	constexpr bool known = cf_detail::static_iteration<decltype(first), decltype(last)>;
	static_assert(known,
	              "StaticForEach needs a range whose iterators have `*`, `++` and a `!=` that returns a bool, as "
	              "those of a std::vector: the loop is unrolled while tracing. Use ForEach where `!=` returns a "
	              "val<bool>");
	if constexpr (known) {
		auto condFn = [&]() {
			return first != last;
		};
		auto stepFn = [&]() {
			++first;
		};
		auto body = [&]() {
			bodyFn(*first);
		};
		cf_detail::unrolledLoop(condFn, stepFn, body);
	}
}

/**
 * @brief Says @p attributes about a native loop from inside its body. A C++ `for`, `while` or `do` over `val`s has no
 * argument to take them:
 *
 *   for (val<int64_t> i = 0; i < n; i = i + 1) {
 *       annotateLoop({.vectorize = LoopAttributes::Vectorize::Enable});
 *       sum = sum + column[i];
 *   }
 *
 * The attributes go to the innermost loop of the compiled function that the call is in. Call it first in the body: a
 * place from which every path leaves the loop, such as in front of a `break`, belongs to the loop around it. Inside
 * the body of a `While` or `For` it adds to the attributes of that loop, and where two calls speak about one loop,
 * the later one decides what both say. Outside a loop the call says nothing, and a loop over a `static_val` is
 * no loop of the compiled function: tracing unrolls it.
 *
 * Like the attributes of an explicit loop it changes nothing that is computed, and without tracing it does nothing.
 */
inline void annotateLoop([[maybe_unused]] const LoopAttributes& attributes) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		tracing::getActiveTracer()->traceLoopAttributes(attributes);
	}
#endif
}

} // namespace nautilus
