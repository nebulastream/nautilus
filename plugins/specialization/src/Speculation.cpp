#include "nautilus/specialization/speculation.hpp"
#ifdef ENABLE_TRACING
#include "nautilus/tracing/TracingUtil.hpp"
#endif
#include <algorithm>
#include <tuple>

namespace nautilus {

namespace {

thread_local SpecializationContext* currentContext = nullptr;
thread_local SpeculationScope* currentScope = nullptr;

const void* activeTracer() noexcept {
#ifdef ENABLE_TRACING
	return tracing::getActiveTracer();
#else
	return nullptr;
#endif
}

} // namespace

SpecializationContext::SpecializationContext(SpecializationMode mode, Deoptimizations* deoptimizations)
    : mode_(mode), deoptimizations_(deoptimizations), outer_(currentContext) {
	currentContext = this;
}

SpecializationContext::~SpecializationContext() {
	currentContext = outer_;
}

SpecializationContext* SpecializationContext::current() noexcept {
	return currentContext;
}

namespace {

std::string describe(const details::ProfileDecision& decision) {
	using details::ProfileDecision;
	const auto number = [&](uint64_t bits) {
		return decision.isSigned ? std::to_string(static_cast<int64_t>(bits)) : std::to_string(bits);
	};
	if (decision.unreached) {
		return "code is not reached";
	}
	switch (decision.kind) {
	case ProfileDecision::Value: {
		std::string text = "value is " + number(decision.values[0]);
		for (size_t i = 1; i < decision.count; ++i) {
			text += " or " + number(decision.values[i]);
		}
		return text;
	}
	case ProfileDecision::Range:
		return "value in [" + number(decision.values[0]) + ", " + number(decision.values[1]) + "]";
	case ProfileDecision::Condition:
		return decision.values[0] != 0 ? "condition is true" : "condition is false";
	case ProfileDecision::Branch:
		return "branch is not reached";
	case ProfileDecision::Fact:
		return "assumption holds";
	}
	return {};
}

} // namespace

std::string Speculation::toString() const {
	return assumption + " at " + file + ":" + std::to_string(line);
}

std::vector<Speculation> SpecializationContext::speculations() const {
	std::vector<Speculation> result;
	if (mode_ != SpecializationMode::Speculate) {
		return result;
	}
	for (const auto& [profile, decision] : decisions_) {
		if (decision.action == details::ProfileDecision::Speculate || decision.unreached) {
			const auto place = places_.find(profile);
			if (place != places_.end()) {
				result.push_back({profile, describe(decision), place->second.first, place->second.second});
			} else {
				result.push_back(
				    {profile, describe(decision), decision.location.file_name(), decision.location.line()});
			}
		}
	}
	std::sort(result.begin(), result.end(), [](const Speculation& a, const Speculation& b) {
		return std::tie(a.file, a.line, a.assumption, a.profile) < std::tie(b.file, b.line, b.assumption, b.profile);
	});
	return result;
}

SpeculationScope::SpeculationScope() : tracer_(activeTracer()), outer_(currentScope) {
	currentScope = this;
}

SpeculationScope::~SpeculationScope() {
	currentScope = outer_;
}

bool SpeculationScope::speculating() noexcept {
	const auto* context = currentContext;
	return context != nullptr && context->mode() == SpecializationMode::Speculate &&
	       (currentScope == nullptr || !currentScope->deoptimized_);
}

void SpeculationScope::deoptimize() noexcept {
	// A region or an arm is a scope of the tracer of its own, and is not run again when the enclosing function is: if
	// it changed the state of the enclosing scope, a later pass would not see the change and trace other code.
	if (currentScope != nullptr && currentScope->tracer_ == activeTracer()) {
		currentScope->deoptimized_ = true;
	}
}

} // namespace nautilus
