#pragma once

#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

/// Speculative optimization in the style of Truffle: code is compiled for what its profiles have seen, guards check
/// that at run time, and a failing guard *deoptimizes*. docs/specialization.md has the guide.
///
/// There is no interpreter to fall back to and no frame to rebuild. A `SpeculationScope` holds one `static_val`, which
/// is part of the identity of every traced operation, so the code after a failed guard is recorded as operations of
/// their own: the generic version of the rest of the scope. Execution continues there with all of its values, in the
/// middle of a loop as well as after a side effect.
namespace nautilus {

/// What a compile does with the profiles it meets.
enum class SpecializationMode : uint8_t {
	Profile,   ///< record what happens; assume nothing
	Speculate, ///< compile for what was recorded, guarded; code that was never reached records when it is
	Generic,   ///< use the profiles for branch probabilities only
};

/// Counts the failed guards of one compiled version. The compiled code refers to it by address, so it must live as long
/// as the code.
struct Deoptimizations {
	std::atomic<uint64_t> count {0};
};

namespace details {

/// What a compile does at one profile. It is decided once per compile: a traced function runs once per explored path
/// and must take the same decisions every time, while other threads may still be recording.
struct ProfileDecision {
	static constexpr size_t MaxValues = 4;
	enum Action : uint8_t { Generic, Collect, Speculate };

	Action action = Generic;
	/// `Collect` in a speculating compile: the profile has seen nothing, so reaching it counts as a failed guard.
	bool unreached = false;
	uint8_t count = 0;
	std::array<uint64_t, MaxValues> values {}; ///< most frequent first
	double probability = -1.0;                 ///< that a condition is true; negative if unknown
};

} // namespace details

/// While it lives, the functions traced on this thread are compiled in `mode`. `SpecializedFunction` manages one; use
/// it directly to specialize a module with several functions:
///
///     Deoptimizations deopts;                      // outlives `compiled`
///     SpecializationContext context(SpecializationMode::Speculate, &deopts);
///     auto compiled = module.compile();
class SpecializationContext {
public:
	explicit SpecializationContext(SpecializationMode mode, Deoptimizations* deoptimizations = nullptr);
	~SpecializationContext();
	SpecializationContext(const SpecializationContext&) = delete;
	SpecializationContext& operator=(const SpecializationContext&) = delete;

	/// The innermost context of this thread, or null.
	static SpecializationContext* current() noexcept;

	[[nodiscard]] SpecializationMode mode() const noexcept {
		return mode_;
	}
	[[nodiscard]] Deoptimizations* deoptimizations() const noexcept {
		return deoptimizations_;
	}

	/// The decision for `profile`, made by `decide(mode)` at the first call.
	template <typename Decide>
	const details::ProfileDecision& decisionFor(const void* profile, Decide&& decide) {
		const auto known = decisions_.find(profile);
		return known != decisions_.end() ? known->second : decisions_.emplace(profile, decide(mode_)).first->second;
	}

private:
	SpecializationMode mode_;
	Deoptimizations* deoptimizations_;
	SpecializationContext* outer_;
	std::unordered_map<const void*, details::ProfileDecision> decisions_;
};

/// The code that a failed guard gives up on: from the guard to the end of the innermost scope. Behind the scope the
/// specialized and the generic code meet again. `SpecializedFunction` wraps the whole function in one; a scope of its
/// own bounds the generic copy of a part (a loop body, a `region()`), which keeps the rest specialized.
///
/// As with `region()`, native state must not leave a scope: a `bool` that `ConditionProfile::branch` returned differs
/// between the two versions, a `val` does not.
class SpeculationScope {
public:
	SpeculationScope();
	~SpeculationScope();
	SpeculationScope(const SpeculationScope&) = delete;
	SpeculationScope& operator=(const SpeculationScope&) = delete;

	/// Whether the code being traced here is a specialized version, in which guards are worth having.
	static bool speculating() noexcept;
	/// The rest of the innermost scope is generic code. Guards call it; call it to give up on an explicit condition.
	/// Inside a `region()` or an arm of an explicit construct that the scope encloses, the generic code only reaches to
	/// the end of the guard's own branch: a path through such a body cannot change what is traced behind it.
	static void deoptimize() noexcept;

private:
	static_val<bool> deoptimized_ {false};
	const void* tracer_;
	SpeculationScope* outer_;
};

} // namespace nautilus
