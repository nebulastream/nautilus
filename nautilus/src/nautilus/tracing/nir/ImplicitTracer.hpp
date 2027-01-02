#pragma once

#include "nautilus/tracing/nir/BranchWalk.hpp"
#include "nautilus/tracing/nir/PassTimer.hpp"
#include "nautilus/tracing/nir/PathExplorer.hpp"
#include "nautilus/tracing/nir/ReplayTrace.hpp"
#include "nautilus/tracing/nir/TracedOperations.hpp"
#include <array>

namespace nautilus::tracing::nirtrace {

struct PathCheck;

/**
 * @brief The tracer of functions with native branches: `if`, `while`, `for` and `?:` on a `val`.
 *
 * It runs one pass of the traced body per explored path: a replay that follows the recorded decisions, a recording that
 * ends at an operation whose snapshot exists (a control-flow merge), then a paused tail. So every operation has a
 * snapshot, and `traceOperation` decides whether it is recorded, followed or merged with.
 *
 * A function shows what its control flow is only as it runs: this tracer takes every one that may have native branches.
 * At the first construct it goes on without them (`decideExplicit`), and an `ExplicitTracer` records what is in the
 * construct. It also runs a finished recording again to check it (`tracing.checkPaths`), that of an `ExplicitTracer`
 * too.
 */
class ImplicitTracer final : public TracedOperations<ImplicitTracer> {
public:
	ImplicitTracer();
	~ImplicitTracer() override;

	TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) override;
	TypedValueRef constantOperand(Type type, uint64_t bits) override;
	TypedValueRef& traceCopy(TypedValueRef ref) override;
	void traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) override;
	void traceReturnOperation(Type type, TypedValueRef ref) override;
	TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) override;
	bool traceBool(TypedValueRef value, double probability) override;
	void traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) override;
	void traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
	             std::function<void()>& elseArm) override;
	void traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
	               const LoopAttributes& attributes) override;
	void traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
	                       std::function<void()>& step) override;
	void traceLoopCondition(const TypedValueRef& condition, double probability) override;
	[[noreturn]] void traceBreak() override;
	[[noreturn]] void traceContinue() override;
	[[noreturn]] void traceExplicitReturn(Type type, const TypedValueRef& ref) override;

	/// Records the function @p body into @p trace.
	void recordFunction(TracingSession& session, ReplayTrace& trace, std::function<void()>& body);
	/// `tracing.checkPaths`: runs @p body on paths through its finished recording @p trace and compares every step.
	void checkFunction(TracingSession& session, ReplayTrace& trace, std::function<void()>& body);

private:
	friend class TracedOperations<ImplicitTracer>;

	/// The recording of this scope: that of the function, which `recordFunction` or `checkFunction` got.
	[[nodiscard]] ReplayTrace& recording() const {
		return static_cast<ReplayTrace&>(scope_->trace);
	}
	[[nodiscard]] bool isExplicit() const {
		return session_->controlFlow == ControlFlow::Explicit;
	}
	/// The function has a construct here: it is explicit from now on. Fails if it has a native branch.
	void enterExplicit() {
		if (!isExplicit()) {
			decideExplicit();
		}
	}
	void decideExplicit();
	using Phase = PassTimer::Phase;
	/// In the tracer of a region this does nothing: its time is in that of the function.
	void enterPhase(Phase phase) {
		timer_.enter(phase, session_->statistics);
	}

	// ---- scopes -------------------------------------------------------------------------------------------------

	void runScope(std::function<void()>& body);
	/// Starts a pass at the block @p entry.
	void startPass(uint32_t entry);
	void runRegion(std::function<void()>& body, uint32_t entry, uint32_t exit,
	               const RegionAttributes& attributes) override;
	/// Prepares a scope of its own; the explorer is @p explorer, or one for this scope if it is null.
	void startScope(PathExplorer* explorer);
	/// The tracer for the regions within this scope that may have native branches, and for what a check runs.
	ImplicitTracer& implicitChild();
	/// The end of the body of a region, in every pass.
	void leaveScope();
	/// A region in a function with native branches (or none so far): whether its body is to be recorded, under @p key.
	/// It is not if the pass follows the recording, which it then does behind the region, or merged with it.
	bool reachRegion(Snapshot& key, const RegionAttributes& attributes);
	/// The end of the body of such a region, where the paths through it meet.
	void leaveRegion();

	// ---- operations ---------------------------------------------------------------------------------------------

	/// @p operands returns the hash of the operands (`checkOperands`).
	template <typename Operands, typename OnCreation>
	__attribute__((always_inline)) inline TypedValueRef& traceOperation(Operands&& operands, OnCreation&& onCreation,
	                                                                    const OperandConstants& constants = {});
	/// The operation that was recorded with the snapshot @p tag, NONE if there is none: an operation without
	/// a tag is not looked for.
	[[nodiscard]] uint32_t recordedBefore(const Snapshot& tag) const {
		return tag.getTag() == nullptr ? ::nautilus::nir::NONE : recording().tags.find(tag);
	}
	/// The snapshot of the operation being recorded: a frame walk and a hash of the static and alive values, unless the
	/// function is explicit by now.
	Snapshot recordSnapshot();
	void enteredShortCircuit();

	// ---- passes on the recording --------------------------------------------------------------------------------

	/// Whether the pass steps through recorded operations: a replay, or a pass that goes on after a merge.
	bool isFollowing();
	/// Takes the next operation from the recording.
	TypedValueRef& follow();
	/// The same, and compares @p operands (a function that returns their hash) with the recorded ones after a merge.
	template <typename Operands>
	__attribute__((always_inline)) inline TypedValueRef& follow(Operands&& operands,
	                                                            const OperandConstants& constants = {});
	/// Takes @p operation, which is the next one of the recording, after a merge; NONE ends the pass.
	TypedValueRef& followTo(uint32_t operation);
	/// Fails (NAUT-T006) if @p operation was recorded with other operands than those with the hash @p operands: the
	/// merge would drop the ones of this path.
	void checkOperands(uint32_t operation, uint32_t operands);
	/// The constant operands that a pass which follows the recording made last, for `follow` to compare: the hash of
	/// the operands leaves constants out. The index in the reference that `constantOperand` returns then is that of the
	/// slot.
	struct FollowedConstant {
		uint64_t bits;
		Type type;
	};
	std::array<FollowedConstant, 2> followedConstants_ {};
	uint32_t constantSlot_ = 0;
	/// Compares the constant @p current with the first or second operand of the recorded @p operation. A constant of
	/// the recording that a merge turned into a variable takes the value of each path, and is not compared.
	void compareConstant(uint32_t operation, bool isSecond, const FollowedConstant& current);
	void constantDiffers(uint32_t operation, bool isSecond);
	/// A pass that goes on after a merge reached @p what where the recorded path did something else, so the merge was
	/// wrong: fails (NAUT-T007), or without `tracing.checkOperands` pauses the pass.
	void leaveRecording(const char* what);
	/// The pass reached recorded operations (`ReplayTrace::checkTag` merged). True if it follows them from here to the
	/// next open branch (`PathExplorer`); otherwise the pass is over, and paused.
	bool continueAfterMerge();
	/// Skips the region that the recording enters next; false if there is none.
	bool skipRecordedRegion();

	// ---- native branches ----------------------------------------------------------------------------------------

	/// Whether `traceBool` takes a snapshot: to record a branch, or to flip an open one after a merge. The two are
	/// functions of their own so that the snapshots of both have the same return addresses, see `traceBool`.
	bool needsBranchSnapshot();
	Snapshot branchSnapshot(bool needed);
	/// The direction of the branch that a followed path reached; none if the pass ended there.
	std::optional<bool> followBranch(const Snapshot& tag);
	/// The same for a pass that goes on after a merge, and for a branch that it took to both sides.
	std::optional<bool> followBranchAfterMerge(const Snapshot& tag);
	std::optional<bool> followBranchAgain(uint32_t cond);

	// ---- the end of a pass --------------------------------------------------------------------------------------

	/// `pause`, also for the timer.
	void pausePass() {
		pause();
		enterPhase(Phase::Paused);
	}
	/// The same, and, with `tracing.unwindPausedPasses`, leaves the body of the scope (R4).
	void pauseAndUnwind();
	/// The same where the pass is on the recording: the paused body then takes a way through it that leads to its end
	/// (`ReplayTrace::findWay`). False, and nothing happened, if the recording has none yet.
	bool pauseOnWayOut();
	/// `followTo` where the pass is over: out of line, and the last call there.
	TypedValueRef& followNoFurther(uint32_t operation);
	/// The pass followed as many operations as there are. True if it is paused now, false if it has to follow on.
	bool stopFollowing();
	/// The direction of a branch for a paused pass: that of the way out if the pass is on one, otherwise false, and
	/// what a `BranchWalk` says once that did not end the body.
	bool pausedBranch();
	BranchWalk walk_;

	// ---- the check of whole paths, see ImplicitTracerCheck.cpp ------------------------------------------------------

	/// The check while it runs the function.
	PathCheck* check_ = nullptr;
	/// Runs the body of a construct or region on the path.
	void runChecked(std::function<void()>& body, ScopeKind kind);
	bool checkedBranch(const TypedValueRef& condition);
	/// Goes to the start of a construct or region of the kind @p scope, or to @p target, which @p what leads to; fails
	/// (NAUT-T007) if the recording has something else there.
	uint32_t enterChecked(FlatBlock::Scope scope, const char* what);
	void arriveAt(uint32_t target, const char* what);
	void checkIf(const TypedValueRef& condition, std::function<void()>& thenArm, std::function<void()>& elseArm);
	void checkRegion(std::function<void()>& body);
	void checkLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step);
	void checkUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body, std::function<void()>& step);
	void checkLoopCondition(const TypedValueRef& condition);
	[[noreturn]] void checkLoopExit(bool isBreak);
	void checkReturn(const TypedValueRef& ref);

	std::unique_ptr<ImplicitTracer> implicitChild_;
	/// Of this scope. A check uses the one of the function in every scope.
	PathExplorer ownExplorer_;
	PathExplorer* explorer_ = &ownExplorer_;
	/// The state at the end of a region, which is the same on every path.
	std::optional<Snapshot> exitSnapshot_;
	/// The last native branch that this scope recorded.
	const Tag* lastBranchTag_ = nullptr;
	/// Of the passes, in the tracer of the function.
	PassTimer timer_;
	/// Whether this scope still unwinds its paused passes (`tracing.unwindPausedPasses`).
	bool unwindEnabled_ = false;
	/// The start of what is left of the way out of a paused pass.
	uint32_t wayOut_ = ::nautilus::nir::NONE;
};

extern template class TracedOperations<ImplicitTracer>;

} // namespace nautilus::tracing::nirtrace
