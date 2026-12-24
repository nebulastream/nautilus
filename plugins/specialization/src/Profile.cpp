#include "nautilus/specialization/profile.hpp"
#include "AssumptionPass.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/function.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <bit>

namespace nautilus {

using details::ProfileDecision;

namespace {

/// Counters are shared by the threads that run the compiled code. A lost increment does no harm, a torn read would, so
/// loads and stores are atomic and the sum is not.
void increment(uint64_t& counter) {
	__atomic_store_n(&counter, __atomic_load_n(&counter, __ATOMIC_RELAXED) + 1, __ATOMIC_RELAXED);
}

void countFailure(const void* profile, Deoptimizations* deoptimizations) {
	if (deoptimizations != nullptr) {
		deoptimizations->record(profile);
	}
}

} // namespace

bool ProfilingContext::shouldCollectProfile() {
	const auto* context = SpecializationContext::current();
	return context == nullptr || context->mode() != SpecializationMode::Generic;
}

// ---- conditions ----------------------------------------------------------------------------------------------------

void ConditionProfile::profile(ConditionProfile* p, bool condition) {
	increment(condition ? p->taken : p->notTaken);
}

bool ConditionProfile::isValid() {
	return __atomic_load_n(&taken, __ATOMIC_RELAXED) != INITIAL_COUNT_VALUE ||
	       __atomic_load_n(&notTaken, __ATOMIC_RELAXED) != INITIAL_COUNT_VALUE;
}

ProfileDecision ConditionProfile::decide(SpecializationMode mode) const {
	const auto yes = __atomic_load_n(&taken, __ATOMIC_RELAXED), no = __atomic_load_n(&notTaken, __ATOMIC_RELAXED);
	ProfileDecision decision;
	decision.kind = ProfileDecision::Condition;
	if (yes != 0 || no != 0) {
		decision.probability = static_cast<double>(yes) / (static_cast<double>(yes) + static_cast<double>(no));
	}
	if (mode == SpecializationMode::Profile) {
		decision.action = ProfileDecision::Collect;
	} else if (mode == SpecializationMode::Speculate) {
		if (yes == 0 && no == 0) {
			decision.action = ProfileDecision::Collect;
			decision.unreached = true;
		} else if (yes == 0 || no == 0) {
			decision.action = ProfileDecision::Speculate;
			decision.count = 1;
			decision.values[0] = yes != 0 ? 1 : 0;
		}
	}
	return decision;
}

ProfileDecision ConditionProfile::decision(const std::source_location& location) const {
	if (auto* context = SpecializationContext::current()) {
		return context->decisionFor(this, location, [this](SpecializationMode mode) { return decide(mode); });
	}
	// without a context: collect until there is data, then use it for the probability
	auto decision = decide(SpecializationMode::Generic);
	if (decision.probability < 0) {
		decision.action = ProfileDecision::Collect;
	}
	return decision;
}

// Evaluate the condition with profiling information
val<bool> ConditionProfile::eval(val<bool> condition, std::source_location location) {
	const auto decision = this->decision(location);
	// if we have valid profile data, set the probability and use it during compilation
	// if no profing data was collected, we invoke the profiling function to collect data at runtime
	if (decision.action == ProfileDecision::Collect) {
		// two increments of counters: it cannot throw, so the branch it profiles carries no exception handling
		invoke<no_throw>(profile, val<ConditionProfile*>(this), condition);
	} else if (decision.probability >= 0) {
		// set probability based on profile
		condition.setIsTrueProbability(decision.probability);
	}
	return condition;
}

bool ConditionProfile::branch(val<bool> condition, std::source_location location) {
	const auto decision = this->decision(location);
	if (decision.action == ProfileDecision::Speculate && SpeculationScope::speculating()) {
		const bool expected = decision.values[0] != 0;
		condition.setIsTrueProbability(expected ? 1.0 : 0.0);
		const bool direction = static_cast<bool>(condition);
		if (direction != expected) {
			invoke<no_throw>(details::missedCondition, val<ConditionProfile*>(this), val<bool>(direction),
			                 details::currentDeoptimizations());
			SpeculationScope::deoptimize();
		}
		return direction;
	}
	if (decision.action == ProfileDecision::Collect) {
		if (decision.unreached) {
			invoke<no_throw>(details::missedCondition, val<ConditionProfile*>(this), condition,
			                 details::currentDeoptimizations());
		} else {
			invoke<no_throw>(profile, val<ConditionProfile*>(this), condition);
		}
	}
	if (decision.probability >= 0) {
		condition.setIsTrueProbability(decision.probability);
	}
	return static_cast<bool>(condition);
}

// ---- branches and assumptions --------------------------------------------------------------------------------------

ProfileDecision BranchProfile::decision(const std::source_location& location) const {
	auto* context = SpecializationContext::current();
	if (context == nullptr) {
		return {};
	}
	return context->decisionFor(this, location, [this](SpecializationMode mode) {
		ProfileDecision d;
		d.kind = ProfileDecision::Branch;
		if (mode != SpecializationMode::Generic && !wasEntered()) {
			d.action = mode == SpecializationMode::Profile ? ProfileDecision::Collect : ProfileDecision::Speculate;
		}
		return d;
	});
}

void BranchProfile::enter(std::source_location location) {
	const auto decision = this->decision(location);
	if (decision.action == ProfileDecision::Generic) {
		return;
	}
	// recording is what a failed guard does, so both modes share the function; only a speculating compile has a counter
	// that anyone looks at
	invoke<no_throw>(details::missedBranch, val<BranchProfile*>(this), details::currentDeoptimizations());
	if (decision.action == ProfileDecision::Speculate) {
		SpeculationScope::deoptimize();
	}
}

void Assumption::invalidate() noexcept {
	__atomic_store_n(&valid_, false, __ATOMIC_RELEASE);
}

bool Assumption::isCurrentlyValid() const noexcept {
	return __atomic_load_n(&valid_, __ATOMIC_ACQUIRE);
}

ProfileDecision Assumption::decision(const std::source_location& location) const {
	const auto decide = [this](SpecializationMode) {
		ProfileDecision d;
		d.kind = ProfileDecision::Fact;
		d.action = isCurrentlyValid() ? ProfileDecision::Speculate : ProfileDecision::Generic;
		return d;
	};
	auto* context = SpecializationContext::current();
	return context == nullptr ? decide(SpecializationMode::Generic) : context->decisionFor(this, location, decide);
}

bool Assumption::isValid(std::source_location location) {
	if (SpecializationContext::current() != nullptr && decision(location).action != ProfileDecision::Speculate) {
		return false; // for good: an invalidation is final
	}
	val<bool*> address(&valid_);
	val<bool> valid = *address;
	valid.setIsTrueProbability(1.0);
	const bool holds = static_cast<bool>(valid);
	if (!holds && SpeculationScope::speculating()) {
		invoke<no_throw>(details::missedAssumption, val<Assumption*>(this), details::currentDeoptimizations());
		SpeculationScope::deoptimize();
	}
	return holds;
}

// ---- values --------------------------------------------------------------------------------------------------------

namespace details {

void ValueProfileStorage::record(uint64_t bits) noexcept {
	auto count = [&](size_t from, size_t to) {
		for (size_t i = from; i < to; ++i) {
			if (values_[i] == bits) {
				counts_[i].store(counts_[i].load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
				return true;
			}
		}
		return false;
	};
	const auto known = size();
	if (count(0, known) || isMegamorphic()) {
		return;
	}
	while (inserting_.test_and_set(std::memory_order_acquire)) {
	}
	const auto now = size();
	if (!count(known, now)) {
		if (now < MaxValues) {
			values_[now] = bits;
			counts_[now].store(1, std::memory_order_relaxed);
			size_.store(static_cast<uint32_t>(now + 1), std::memory_order_release);
		} else {
			megamorphic_.store(true, std::memory_order_relaxed);
		}
	}
	inserting_.clear(std::memory_order_release);
}

ProfileDecision ValueProfileStorage::decide(SpecializationMode mode, size_t maxCases) const {
	ProfileDecision decision;
	if (mode == SpecializationMode::Profile) {
		decision.action = ProfileDecision::Collect;
	} else if (mode == SpecializationMode::Speculate && !isMegamorphic()) {
		const auto n = size();
		if (n == 0) {
			decision.action = ProfileDecision::Collect;
			decision.unreached = true;
			return decision;
		}
		if (n > maxCases) {
			return decision;
		}
		decision.action = ProfileDecision::Speculate;
		decision.count = static_cast<uint8_t>(n);
		std::array<std::pair<uint64_t, uint64_t>, MaxValues> seen {};
		for (size_t i = 0; i < n; ++i) {
			seen[i] = {counts_[i].load(std::memory_order_relaxed), values_[i]};
		}
		std::stable_sort(seen.begin(), seen.begin() + static_cast<ptrdiff_t>(n),
		                 [](const auto& a, const auto& b) { return a.first > b.first; });
		for (size_t i = 0; i < n; ++i) {
			decision.values[i] = seen[i].second;
		}
	}
	return decision;
}

ProfileDecision ValueProfileStorage::decision(size_t maxCases, bool isSigned,
                                              const std::source_location& location) const {
	auto* context = SpecializationContext::current();
	return context == nullptr ? ProfileDecision {} : context->decisionFor(this, location, [&](SpecializationMode mode) {
		auto decision = decide(mode, maxCases);
		decision.isSigned = isSigned;
		return decision;
	});
}

void RangeProfileStorage::record(uint64_t bits) noexcept {
	const auto k = key(bits);
	// a value inside of the interval, the common case, writes nothing
	for (auto low = low_.load(std::memory_order_relaxed);
	     k < low && !low_.compare_exchange_weak(low, k, std::memory_order_relaxed);) {
	}
	for (auto high = high_.load(std::memory_order_relaxed);
	     k > high && !high_.compare_exchange_weak(high, k, std::memory_order_relaxed);) {
	}
}

ProfileDecision RangeProfileStorage::decide(SpecializationMode mode) const {
	ProfileDecision decision;
	decision.kind = ProfileDecision::Range;
	decision.isSigned = signed_;
	if (mode == SpecializationMode::Generic) {
		return decision;
	}
	if (mode == SpecializationMode::Profile || isEmpty()) {
		decision.action = ProfileDecision::Collect;
		decision.unreached = mode == SpecializationMode::Speculate;
		return decision;
	}
	// `x >= 0` rounded up to 2^k - 1
	const auto roundUp = [](uint64_t x) {
		return x == 0 ? 0 : ~uint64_t {0} >> std::countl_zero(x);
	};
	const uint64_t low = this->low(), high = this->high();
	const auto isNegative = [&](uint64_t x) {
		return signed_ && static_cast<int64_t>(x) < 0;
	};
	// the complement of a negative x is -x - 1, which rounds up to 2^k - 1: the bound is -2^k
	const uint64_t lowBound = isNegative(low) ? ~roundUp(~low) : std::min<uint64_t>(low, 1);
	const uint64_t highBound = isNegative(high) ? ~uint64_t {0} : roundUp(high);
	const uint64_t typeHigh = ~uint64_t {0} >> (64 - bits_ + (signed_ ? 1 : 0));
	const uint64_t typeLow = signed_ ? ~typeHigh : 0;
	decision.values = {lowBound, highBound};
	decision.checkLow = lowBound != typeLow;
	decision.checkHigh = highBound != typeHigh;
	if (decision.checkLow || decision.checkHigh) {
		decision.action = ProfileDecision::Speculate;
	}
	return decision;
}

ProfileDecision RangeProfileStorage::decision(const std::source_location& location) const {
	auto* context = SpecializationContext::current();
	return context == nullptr
	           ? ProfileDecision {}
	           : context->decisionFor(this, location, [this](SpecializationMode mode) { return decide(mode); });
}

void recordValue(ValueProfileStorage* profile, uint64_t bits) {
	profile->record(bits);
}
void recordRange(RangeProfileStorage* profile, uint64_t bits) {
	profile->record(bits);
}
void missedRange(RangeProfileStorage* profile, uint64_t bits, Deoptimizations* deoptimizations) {
	profile->record(bits);
	countFailure(profile, deoptimizations);
}
void missedValue(ValueProfileStorage* profile, uint64_t bits, Deoptimizations* deoptimizations) {
	profile->record(bits);
	countFailure(profile, deoptimizations);
}
void missedCondition(ConditionProfile* profile, bool condition, Deoptimizations* deoptimizations) {
	ConditionProfile::profile(profile, condition);
	countFailure(profile, deoptimizations);
}
void missedBranch(BranchProfile* profile, Deoptimizations* deoptimizations) {
	profile->markEntered();
	countFailure(profile, deoptimizations);
}
void missedAssumption(Assumption* assumption, Deoptimizations* deoptimizations) {
	countFailure(assumption, deoptimizations);
}

val<Deoptimizations*> currentDeoptimizations() {
	const auto* context = SpecializationContext::current();
	return val<Deoptimizations*>(context == nullptr ? nullptr : context->deoptimizations());
}

} // namespace details
} // namespace nautilus

// The assumption pass recognizes specialized code by these callees: the guards they belong to are facts worth folding.
// The backends call the function.
namespace {

struct GuardIntrinsicRegistrar {
	GuardIntrinsicRegistrar() {
		using namespace nautilus::ext;
		constexpr uint32_t attrs = AttrNoUnwind | AttrWillReturn;
		registerIntrinsicFor("specialization.missed_value", &nautilus::details::missedValue, attrs);
		registerIntrinsicFor("specialization.missed_range", &nautilus::details::missedRange, attrs);
		registerIntrinsicFor("specialization.missed_condition", &nautilus::details::missedCondition, attrs);
		registerIntrinsicFor("specialization.missed_branch", &nautilus::details::missedBranch, attrs);
		registerIntrinsicFor("specialization.missed_assumption", &nautilus::details::missedAssumption, attrs);
		nautilus::specialization::registerAssumptionPass();
	}
};
const GuardIntrinsicRegistrar guardRegistrar_;

} // namespace
