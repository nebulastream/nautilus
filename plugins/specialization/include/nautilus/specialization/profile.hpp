#pragma once

#include "nautilus/function.hpp"
#include "nautilus/specialization/speculation.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <source_location>
#include <type_traits>
#include <utility>

namespace nautilus {

// Profiles are what the specialized code is specialized for. Compiled code refers to a profile by address, so a profile
// must outlive the code and must not move: make it a member of the object whose code it profiles (an operator, an AST
// node), as a Truffle node holds its profiles. A profile only ever gets more general (nothing seen, one value, a few,
// any), so the recompilations it causes are bounded. The `location` parameters are for reports (`Speculation`).

namespace details {
/// The decisions of the profiles, for front ends that build the guards themselves (nautilus/c/specialization.h).
struct ProfileAccess;
} // namespace details

// Profiling context to manage profiling settings
class ProfilingContext {
public:
	// Whether code traced now records its profiles
	static bool shouldCollectProfile();
};

// Condition profile to collect branch taken/not taken counts.
// This can be used to collect profiling information for conditional branches.
// The collection might cause some overhead, so it should ony be enabled in a first compilation pass.
class ConditionProfile {
	static constexpr std::uint64_t INITIAL_COUNT_VALUE = 0;
	// Number of times the condition was taken
	std::uint64_t taken = INITIAL_COUNT_VALUE;
	// Number of times the condition was not taken
	std::uint64_t notTaken = INITIAL_COUNT_VALUE;

public:
	// Profile the condition by updating taken/not taken counts
	static void profile(ConditionProfile* p, bool condition);
	// Check if the profile has valid data
	bool isValid();
	// Evaluate the condition with profiling information
	val<bool> eval(val<bool> condition, std::source_location location = std::source_location::current());
	// Branch on the condition, `if (profile.branch(x < 0))`. If only one direction was ever taken, specialized code
	// contains only that one: the other direction deoptimizes, and its code is part of the generic version only.
	bool branch(val<bool> condition, std::source_location location = std::source_location::current());

private:
	details::ProfileDecision decide(SpecializationMode mode) const;
	details::ProfileDecision decision(const std::source_location& location) const;
	friend struct details::ProfileAccess;
};

// Profile of code that is expected not to run (an error path, a rare case): call `enter()` as its first statement.
// While it was never entered, entering it deoptimizes, so that nothing of it flows into the specialized code behind it.
class BranchProfile {
	std::atomic<bool> entered_ {false};
	details::ProfileDecision decision(const std::source_location& location) const;
	friend struct details::ProfileAccess;

public:
	void enter(std::source_location location = std::source_location::current());
	bool wasEntered() const {
		return entered_.load(std::memory_order_relaxed);
	}
	void markEntered() noexcept {
		entered_.store(true, std::memory_order_relaxed);
	}
};

// A fact about the world outside of the compiled code (a class has no subclass, a table is not modified) that holds
// until someone calls `invalidate()`, which any thread may do and which is final. Code that relies on the fact asks
// `isValid()` where it starts to; it is one load and a predicted branch. Code that already asked runs on until it asks
// again, so ask in every iteration of a long loop, and note that a backend may move the load out of a loop that writes
// no memory.
class Assumption {
	bool valid_ = true;
	details::ProfileDecision decision(const std::source_location& location) const;
	friend struct details::ProfileAccess;

public:
	Assumption() = default;
	Assumption(const Assumption&) = delete;
	Assumption& operator=(const Assumption&) = delete;

	void invalidate() noexcept;
	bool isCurrentlyValid() const noexcept;
	// In traced code: `if (assumption.isValid()) { fast } else { general }`. After the invalidation, newly compiled
	// code contains only the general side.
	bool isValid(std::source_location location = std::source_location::current());
};

namespace details {

/// The values a `ValueProfile` has seen: up to `MaxValues` with their counts, then "any".
class ValueProfileStorage {
public:
	static constexpr size_t MaxValues = ProfileDecision::MaxValues;

	void record(uint64_t bits) noexcept;
	[[nodiscard]] size_t size() const noexcept {
		return size_.load(std::memory_order_acquire);
	}
	[[nodiscard]] bool isMegamorphic() const noexcept {
		return megamorphic_.load(std::memory_order_relaxed);
	}
	/// What the compile that is running does at this profile, if it can use up to `maxCases` values.
	[[nodiscard]] ProfileDecision decision(size_t maxCases, bool isSigned, const std::source_location& location) const;

private:
	[[nodiscard]] ProfileDecision decide(SpecializationMode mode, size_t maxCases) const;

	std::array<uint64_t, MaxValues> values_ {}; // [0, size_) are written once, before size_ is
	std::array<std::atomic<uint64_t>, MaxValues> counts_ {};
	std::atomic<uint32_t> size_ {0};
	std::atomic<bool> megamorphic_ {false};
	std::atomic_flag inserting_ = ATOMIC_FLAG_INIT;
};

/// The interval a `RangeProfile` has seen. The bounds are kept as keys whose unsigned order is the order of the values.
class RangeProfileStorage {
public:
	/// The profile is of a type with `bits` value bits, the sign included.
	constexpr RangeProfileStorage(bool isSigned, uint32_t bits) noexcept : signed_(isSigned), bits_(bits) {
	}

	void record(uint64_t bits) noexcept;
	[[nodiscard]] bool isEmpty() const noexcept {
		return low_.load(std::memory_order_relaxed) > high_.load(std::memory_order_relaxed);
	}
	/// The bounds, as bits of the type; only if the profile is not empty.
	[[nodiscard]] uint64_t low() const noexcept {
		return key(low_.load(std::memory_order_relaxed));
	}
	[[nodiscard]] uint64_t high() const noexcept {
		return key(high_.load(std::memory_order_relaxed));
	}
	[[nodiscard]] ProfileDecision decision(const std::source_location& location) const;

private:
	[[nodiscard]] uint64_t key(uint64_t bits) const noexcept {
		return signed_ ? bits ^ (uint64_t {1} << 63) : bits; // its own inverse
	}
	[[nodiscard]] ProfileDecision decide(SpecializationMode mode) const;

	const bool signed_;
	const uint32_t bits_;
	std::atomic<uint64_t> low_ {~uint64_t {0}};
	std::atomic<uint64_t> high_ {0};
};

struct ProfileAccess {
	static ProfileDecision decide(const ConditionProfile& profile, const std::source_location& location) {
		return profile.decision(location);
	}
	static ProfileDecision decide(const BranchProfile& profile, const std::source_location& location) {
		return profile.decision(location);
	}
	static ProfileDecision decide(const Assumption& assumption, const std::source_location& location) {
		return assumption.decision(location);
	}
	static bool* flagOf(Assumption& assumption) noexcept {
		return &assumption.valid_;
	}
};

/// The runtime functions of the profiles. The `missed` ones also count a failed guard.
void recordValue(ValueProfileStorage* profile, uint64_t bits);
void missedValue(ValueProfileStorage* profile, uint64_t bits, Deoptimizations* deoptimizations);
void missedCondition(ConditionProfile* profile, bool condition, Deoptimizations* deoptimizations);
void missedBranch(BranchProfile* profile, Deoptimizations* deoptimizations);
void missedAssumption(Assumption* assumption, Deoptimizations* deoptimizations);
void recordRange(RangeProfileStorage* profile, uint64_t bits);
void missedRange(RangeProfileStorage* profile, uint64_t bits, Deoptimizations* deoptimizations);

val<Deoptimizations*> currentDeoptimizations();

/// The value of a profile as the 64 bits that its runtime functions take, and back.
template <typename T>
struct ProfileBits {
	static constexpr bool isSigned = [] {
		if constexpr (std::is_enum_v<T>) {
			return std::is_signed_v<std::underlying_type_t<T>>;
		} else {
			return std::is_signed_v<T>;
		}
	}();
	static T fromBits(uint64_t bits) {
		if constexpr (std::is_pointer_v<T>) {
			return reinterpret_cast<T>(static_cast<uintptr_t>(bits));
		} else {
			return static_cast<T>(bits);
		}
	}
	static val<uint64_t> toBits(val<T>& value) {
		if constexpr (std::is_enum_v<T>) {
			return static_cast<val<uint64_t>>(static_cast<val<std::underlying_type_t<T>>>(value));
		} else if constexpr (std::is_pointer_v<T> && std::is_function_v<std::remove_pointer_t<T>>) {
			return static_cast<val<uint64_t>>(static_cast<val<void*>>(value));
		} else {
			return static_cast<val<uint64_t>>(value);
		}
	}
};

} // namespace details

// Profile of an integer, enum or pointer value (of an object or a function): an inline cache. An object whose address
// it speculates on must outlive the compiled code, like everything a function captures by address, and with `dispatch`
// its members are read while tracing.
template <typename T>
    requires((std::is_integral_v<T> && !std::is_same_v<T, bool>) || std::is_enum_v<T> || std::is_pointer_v<T>)
class ValueProfile {
	using Bits = details::ProfileBits<T>;

public:
	// The value. If only one was ever seen, specialized code checks that and goes on with the constant, so that
	// everything computed from it folds.
	val<T> speculate(val<T> value, std::source_location location = std::source_location::current()) {
		const auto decision = storage_.decision(1, Bits::isSigned, location);
		if (decision.action == details::ProfileDecision::Speculate && decision.count == 1 &&
		    SpeculationScope::speculating()) {
			const T expected = Bits::fromBits(decision.values[0]);
			val<bool> hit = value == val<T>(expected);
			hit.setIsTrueProbability(1.0);
			if (hit) {
				value = val<T>(expected);
			} else {
				miss(value);
				SpeculationScope::deoptimize();
			}
			return value;
		}
		collect(decision, value);
		return value;
	}

	// A polymorphic inline cache: specialized code has one case per value seen (at most four), `onValue(c)` with the
	// value as a native constant, and deoptimizes for any other; generic code is `generic(value)`. The two must do the
	// same for the same value. `generic` returns nothing or a `val`, `onValue` the same type.
	template <typename OnValue, typename Generic>
	auto dispatch(val<T> value, OnValue&& onValue, Generic&& generic,
	              std::source_location location = std::source_location::current())
	    -> std::invoke_result_t<Generic&, val<T>&> {
		using Result = std::invoke_result_t<Generic&, val<T>&>;
		if constexpr (std::is_void_v<Result>) {
			dispatchTo(value, onValue, generic, location);
		} else {
			// one variable that every case assigns, so that the cases meet behind the dispatch
			Result result {};
			dispatchTo(
			    value, [&](T constant) { result = onValue(constant); }, [&](val<T>& any) { result = generic(any); },
			    location);
			return result;
		}
	}

	// How many different values were seen, and whether there were more than the profile keeps
	size_t size() const noexcept {
		return storage_.size();
	}
	bool isMegamorphic() const noexcept {
		return storage_.isMegamorphic();
	}

private:
	void miss(val<T>& value) {
		invoke<no_throw>(details::missedValue, val<details::ValueProfileStorage*>(&storage_), Bits::toBits(value),
		                 details::currentDeoptimizations());
	}
	void collect(const details::ProfileDecision& decision, val<T>& value) {
		if (decision.action == details::ProfileDecision::Collect) {
			if (decision.unreached) {
				miss(value);
			} else {
				invoke<no_throw>(details::recordValue, val<details::ValueProfileStorage*>(&storage_),
				                 Bits::toBits(value));
			}
		}
	}
	template <typename OnValue, typename Generic>
	void dispatchTo(val<T>& value, OnValue&& onValue, Generic&& generic, const std::source_location& location) {
		const auto decision = storage_.decision(details::ProfileDecision::MaxValues, Bits::isSigned, location);
		if (decision.action == details::ProfileDecision::Speculate && SpeculationScope::speculating()) {
			const uint32_t cases = decision.count;
			for (static_val<uint32_t> i = 0; i < cases; ++i) {
				const T constant = Bits::fromBits(decision.values[i]);
				val<bool> hit = value == val<T>(constant);
				hit.setIsTrueProbability(i + 1u == cases ? 1.0 : 0.5);
				if (hit) {
					onValue(constant);
					return;
				}
			}
			miss(value);
			SpeculationScope::deoptimize();
		} else {
			collect(decision, value);
		}
		generic(value);
	}

	details::ValueProfileStorage storage_;
};

// Profile of the interval an integer stays in, for a value that is not constant but small, not negative or never zero:
// `n = profile.speculate(n)`. Specialized code checks the interval and is then compiled as after
// `nautilus_assume_range`: a division by a value that was never zero has no check, `n % 8` of one that was never
// negative is a mask. The bounds are rounded outward to 1, 0 and powers of two, so that a slowly growing value does not
// fail a guard for every step.
template <typename T>
    requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
class RangeProfile {
	using Bits = details::ProfileBits<T>;

public:
	val<T> speculate(val<T> value, std::source_location location = std::source_location::current()) {
		const auto decision = storage_.decision(location);
		if (decision.action == details::ProfileDecision::Speculate && SpeculationScope::speculating()) {
			const val<T> low(Bits::fromBits(decision.values[0])), high(Bits::fromBits(decision.values[1]));
			val<bool> inside = decision.checkLow && decision.checkHigh ? val<bool>(value >= low && value <= high)
			                   : decision.checkLow                     ? val<bool>(value >= low)
			                                                           : val<bool>(value <= high);
			inside.setIsTrueProbability(1.0);
			if (!inside) {
				miss(value);
				SpeculationScope::deoptimize();
			}
		} else if (decision.action == details::ProfileDecision::Collect) {
			if (decision.unreached) {
				miss(value);
			} else {
				invoke<no_throw>(details::recordRange, val<details::RangeProfileStorage*>(&storage_),
				                 Bits::toBits(value));
			}
		}
		return value;
	}

	// The smallest and the largest value seen; only if `isEmpty()` is false
	bool isEmpty() const noexcept {
		return storage_.isEmpty();
	}
	T low() const noexcept {
		return Bits::fromBits(storage_.low());
	}
	T high() const noexcept {
		return Bits::fromBits(storage_.high());
	}

private:
	void miss(val<T>& value) {
		invoke<no_throw>(details::missedRange, val<details::RangeProfileStorage*>(&storage_), Bits::toBits(value),
		                 details::currentDeoptimizations());
	}

	details::RangeProfileStorage storage_ {std::is_signed_v<T>, sizeof(T) * 8};
};

} // namespace nautilus
