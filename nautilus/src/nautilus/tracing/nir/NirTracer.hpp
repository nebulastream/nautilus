#pragma once

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/AliveVariableHash.hpp"
#include "nautilus/tracing/Snapshot.hpp"
#include "nautilus/tracing/TracingDiagnostics.hpp"
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TracingStatistics.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/nir/BranchWalk.hpp"
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include "nautilus/tracing/nir/PathExplorer.hpp"
#include "nautilus/tracing/tag/TagRecorder.hpp"
#include <array>
#include <chrono>
#include <deque>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// What tracing a set of functions produced: a pre-SSA NIR module, and what the session counted.
struct NirTraceResult {
	::nautilus::nir::Module module;
	TracingStatistics statistics;
	/// The warnings of the session (NAUT-T002, NAUT-T003).
	std::vector<TracingDiagnostic> diagnostics;
	/// With `dump.copySites`: the call stack of every copy, innermost frame first (`formatCopySites`).
	std::vector<std::vector<TagAddress>> copySites;
	/// With `tracing.sourceLocations`: the call stacks that `module.debugInstLocations` refers to until
	/// `resolveSourceLocations` replaces them by lines, innermost frame first.
	std::vector<std::vector<TagAddress>> sourceStacks;
};

/// Thrown to leave the body of a scope when its pass is finished: by an explicit exit (`Break`, `Continue`, `Return`),
/// and by a merge with `tracing.unwindPausedPasses`. It derives from nothing, so a `catch (const std::exception&)` of
/// the traced code does not see it.
struct PausedPass {};
struct PathCheck;

/**
 * @brief The tracer (docs/plans/nautilus-0.4/01-tracing-frontend.md §6), which records the pre-SSA NIR of a function
 * directly.
 *
 * It runs one pass of the traced body per explored path: a replay that follows the recorded decisions, a recording that
 * ends at an operation whose snapshot exists (a control-flow merge), then a paused tail. A recording is 16-byte NIR
 * instruction records in a `FlatTrace`, an open-addressing tag map from snapshot to record id, and a replay cursor over
 * the block's list of record ids. A `val<T>` holds the id of the record that defined it.
 */
class NirTracer final : public TracingInterface {
public:
	TypedValueRef& registerFunctionArgument(Type type, size_t index) override;
	TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) override;
	TypedValueRef constantOperand(Type type, uint64_t bits) override;
	TypedValueRef& traceAlloca(size_t size, size_t align) override;
	TypedValueRef& traceCopy(TypedValueRef ref) override;
	void noteExplicitCopy() override {
		nextCopyExplicit_ = true;
	}
	TypedValueRef& traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) override;
	TypedValueRef& traceUnaryOp(Op op, Type resultType, TypedValueRef input) override;
	TypedValueRef& traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second,
	                              TypedValueRef third) override;
	void traceReturnOperation(Type type, TypedValueRef ref) override;
	void traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) override;
	TypedValueRef& traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
	                         FunctionAttributes fnAttrs) override;
	TypedValueRef& traceCallWithExceptionHandling(void* fptn, Type resultType,
	                                              const std::vector<TypedValueRef>& arguments,
	                                              FunctionAttributes fnAttrs, void* captureFunc = nullptr) override;
	TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) override;
	TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
	                                 void* captureFunc = nullptr) override;
	TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs,
	                                                      void* captureFunc = nullptr) override;
	TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition* definition,
	                                 const std::function<void()>& fwrapper, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) override;
	TypedValueRef& traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
	                                                      const std::function<void()>& fwrapper, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs) override;
	TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
	                                        const std::function<void()>& fwrapper) override;
	bool traceBool(TypedValueRef value, double probability) override;
	TypedValueRef& traceShortCircuit(TypedValueRef left) override;
	TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) override;
	void traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) override;
	TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
	                          std::span<const uint32_t> immediates, uint8_t flags) override;
	TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte> bytes) override;
	[[nodiscard]] std::span<const std::byte> bytesOfConstant(const TypedValueRef& ref) const override;
	TypedValueRef& traceData(std::span<const std::byte> bytes, size_t align) override;
	TypedValueRef& traceBinding(std::string_view name, size_t size, size_t align) override;
	TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry& entry) override;
	void traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
	             std::function<void()>& elseArm) override;
	void traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step,
	               const LoopAttributes& attributes) override;
	void traceUnrolledLoop(std::function<bool()>& condition, std::function<void()>& body,
	                       std::function<void()>& step) override;
	void traceLoopAttributes(const LoopAttributes& attributes) override;
	void traceLoopCondition(const TypedValueRef& condition, double probability) override;
	[[noreturn]] void traceBreak() override;
	[[noreturn]] void traceContinue() override;
	[[noreturn]] void traceExplicitReturn(Type type, const TypedValueRef& ref) override;
	[[noreturn]] void invalidExit(const std::string& message, const std::string& hint,
	                              const SourceLocation& at) override;
	void allocateValRef(ValueRef ref) override;
	void freeValRef(ValueRef ref) override;
	void pushStaticVal(void* ptr, size_t size) override;
	void popStaticVal() override;
	void registerDestructor(const TypedValueRef& address, void* destructor) override;
	void unregisterDestructor(const TypedValueRef& address) override;
	void transferDestructor(const TypedValueRef& from, const TypedValueRef& to) override;

	~NirTracer() override;
	NirTracer();

	/// Traces all functions of the list, and the Nautilus functions they invoke, into one pre-SSA module: the first
	/// function is the exported entry, the others internal, in the order they were first seen. @p arena backs the
	/// tags and must outlive the call only.
	static NirTraceResult Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
	                            common::Arena& arena);

private:
	struct SessionState;
	struct ScopeState;
	/// Drive the recording half of the tracer without a function to run: the foundation of the C API.
	friend class FunctionRecorder;
	friend class ModuleRecorder;

	NirTraceResult traceSession(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
	                            common::Arena& arena);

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
	TypedValueRef recordedConstant(Type type, uint64_t bits);
	/// Compares the constant @p current with the first or second operand of the recorded @p operation. A constant of
	/// the recording that a merge turned into a variable takes the value of each path, and is not compared.
	void compareConstant(uint32_t operation, bool isSecond, const FollowedConstant& current);
	void constantDiffers(uint32_t operation, bool isSecond);
	/// A pass that goes on after a merge reached @p what where the recorded path did something else, so the merge was
	/// wrong: fails (NAUT-T007), or without `tracing.checkOperands` pauses the pass.
	void leaveRecording(const char* what);
	/// The pass reached recorded operations (`FlatTrace::checkTag` merged). True if it follows them from here to the
	/// next open branch (`PathExplorer`); otherwise the pass is over, and paused.
	bool continueAfterMerge();
	/// Skips the region or construct that the recording enters next; false if there is none. @p operands is the hash of
	/// the operands of the branch that it begins with (`checkOperands`), 0 if it begins with none.
	bool skipRecordedScope(uint32_t operands = 0);
	/// Whether `traceBool` takes a snapshot: to record a branch, or to flip an open one after a merge. The two are
	/// functions of their own so that the snapshots of both have the same return addresses, see `traceBool`.
	bool needsBranchSnapshot();
	Snapshot branchSnapshot(bool needed);
	/// The direction of the branch that a followed path reached; none if the pass ended there.
	std::optional<bool> followBranch(const Snapshot& tag);
	/// @p operands returns the hash of the operands (`checkOperands`).
	template <typename Operands, typename OnCreation>
	__attribute__((always_inline)) inline TypedValueRef& traceOperation(Operands&& operands, OnCreation&& onCreation,
	                                                                    const OperandConstants& constants = {});
	/// The snapshot of the operation being recorded: a frame walk and a hash of the static and alive values. An
	/// optimistic scope (explicit constructs, 01 §5.2) records its operations without one, which is a snapshot with no
	/// tag; @p force takes it anyway, for the constructs and regions that are memo keys.
	Snapshot recordSnapshot(bool force = false);
	/// The rare cases of an optimistic scope: an operation behind `untaggedEnd_`, and a construct.
	Snapshot operationWithoutSnapshot();
	Snapshot constructSnapshot();
	void runScope(std::function<void()>& body);
	void traceScopeExit();
	void initRegionScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
	                     const RegionAttributes& attributes);
	/// What a scope is: the traced function, a `region()` body, or one of the scopes of an explicit construct. They
	/// differ in how a pass ends (`traceScopeExit`) and in what may leave them (`Break`, `Continue`, `Return`).
	enum class ScopeKind : uint8_t { Function, Region, Arm, LoopHeader, LoopBody, LoopStep };
	void initConstructScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder, ScopeKind kind);
	/// Runs @p scopeBody as a scope of kind @p kind of this scope, between @p entry and @p exit, and takes the
	/// destructor list it ends with back.
	void runConstructScope(std::function<void()>& scopeBody, uint32_t entry, uint32_t exit, ScopeKind kind);
	/// Ends the pass of an arm, loop body or step: the jump to the construct's continuation.
	void constructExit();
	/// Ends the current block with a branch to one of two blocks; with @p tag null nothing merges with it.
	void emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock, uint32_t falseBlock,
	                const Snapshot* tag);
	/// Ends the current block with a jump to @p target.
	void jumpTo(uint32_t target);
	/// Records the destructor calls of the owned values above @p depth of the destructor list, last registered first.
	void emitExitDestructors(size_t depth);
	/// The scopes between this one and @p target (exclusive): an exit must not cross a `region()`.
	void requireNoRegionBetween(const NirTracer* target, const char* what) const;
	/// A diagnostic at @p at (a place the user wrote down) or at the innermost user frame of @p tag, or at the place
	/// the traced function was registered at.
	TracingDiagnostic makeDiagnostic(const char* code, std::string title, std::string message, std::string hint,
	                                 const SourceLocation* at = nullptr, const Tag* tag = nullptr) const;
	/// Reports @p diagnostic as `engine.diagnostics` says and fails the compilation with its text.
	[[noreturn]] void fail(const TracingDiagnostic& diagnostic) const;
	/// The place of the scope with the most passes, resolved before its tag recorder goes away.
	void locateHot(TracingDiagnostic& diagnostic) const;
	std::string hotFile_;
	uint32_t hotLine_ = 0;
	uint64_t maxPasses_ = 256, maxReplayed_ = 100000;
	const Tag* lastBranchTag_ = nullptr;
	const Tag* hotTag_ = nullptr;
	const Tag* lastTag_ = nullptr;
	DiagnosticsMode diagnosticsMode_ = DiagnosticsMode::Off;
	/// `Break` (@p isBreak) and `Continue`: the destructor calls, the jump, and the pause.
	void recordLoopExit(bool isBreak);
	void recordReturn(Type resultType, const TypedValueRef& ref);
	uint32_t destructorCallee(void* destructor);
	/// Called when the scope that was recording optimistically meets an implicit branch.
	void requestRestart();
	/// The same, but leaves the body: called when the pass goes round a native loop, which it might never leave.
	[[noreturn]] void recordAgainWithTags();
	/// The records after which a scope without tags is taken for an endless loop.
	static constexpr uint32_t MAX_UNTAGGED = 1u << 20;
	/// Takes back everything the optimistic pass recorded and records again with snapshots.
	void restartScope();
	NirTracer& acquireChildScope();
	/// Starts an explicit construct, which @p key identifies. False if this pass has nothing to record for it: it is
	/// paused, or went to the exit of the construct, which is recorded. @p what names the construct in errors, and
	/// @p operands is that of `skipRecordedScope`.
	bool enterConstruct(Snapshot& key, const char* what, uint32_t operands = 0);
	std::string describeCurrentFunction() const;

	/// The instruction of a binary operation; records the conversion it needs of an operand before.
	::nautilus::nir::Inst binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right);
	/// The binary operations that need more than their instruction.
	::nautilus::nir::Inst specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right);
	/// Records an operation that is the one instruction @p inst, which defines its result unless @p type is void.
	/// @p operands is what `checkOperands` compares, 0 if it is set elsewhere or not known.
	TypedValueRef& record(const Snapshot& tag, const ::nautilus::nir::Inst& inst, Type type, uint32_t operands = 0);
	/// Records the operations of the traced operations; each is a group of records handed to `FlatTrace`.
	TypedValueRef& finish(uint32_t first, const Snapshot& tag, TypedValueRef result);
	TypedValueRef& finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType);
	::nautilus::nir::Ref emit(::nautilus::nir::Op op, ::nautilus::nir::TypeId type, uint8_t flags, uint32_t a = 0,
	                          uint32_t b = 0, uint32_t c = 0);
	::nautilus::nir::Ref emitCast(::nautilus::nir::Ref value, uint8_t kind, ::nautilus::nir::TypeId to);
	::nautilus::nir::Ref emitConversion(const TypedValueRef& source, Type target);
	TypedValueRef& recordCallRecord(uint32_t first, const Snapshot& tag, uint32_t callee, bool exceptionHandling,
	                                Type resultType, const std::vector<TypedValueRef>& arguments,
	                                FunctionAttributes fnAttrs, bool external, void* captureFunc);
	TypedValueRef& recordIndirectCall(const Snapshot& tag, bool exceptionHandling, const TypedValueRef& fnPtrRef,
	                                  Type resultType, const std::vector<TypedValueRef>& arguments,
	                                  FunctionAttributes fnAttrs, void* captureFunc);
	uint32_t externalCallee(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
	                        FunctionAttributes fnAttrs);
	uint32_t internalCallee(uint32_t functionIndex);
	uint32_t importedCallee(std::string_view moduleName, std::string_view functionName, Type resultType,
	                        const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs);
	uint32_t pointerEntry(::nautilus::nir::PointerKind kind, const void* address, uint8_t provenance);
	/// The entry of what the resolver of the engine finds under @p name.
	uint32_t pointerEntry(::nautilus::nir::PointerKind kind, std::string_view name);
	uint32_t signatureOf(Type result, const std::vector<TypedValueRef>& arguments);
	uint32_t cleanupList();
	uint32_t nautilusFunctionIndex(const NautilusFunctionDefinition* definition, const std::function<void()>& fwrapper,
	                               FunctionAttributes fnAttrs, bool takesAddress);
	const TypedValueRef& valueOf(const TypedValueRef& ref) const {
		return ref;
	}

	/// The state of the scope being traced: the function's (or region's) recording and the objects it explores with.
	struct TraceScope {
		TagRecorder& tagRecorder;
		FlatTrace& trace;
		PathExplorer& explorer;
		const engine::Options& options;
	};
	std::optional<TraceScope> state;

	struct Destructor {
		TypedValueRef address;
		void* ptr;
	};
	std::vector<Destructor> activeDestructors;

	uint32_t entryBlock_ = 0;
	NirTracer* parent_ = nullptr;
	NirTracer* session_ = this;

	struct RegionScopeState {
		uint32_t exitBlock = 0;
		RegionAttributes attributes;
		std::optional<Snapshot> exitSnapshot;
		PathExplorer explorer;
		std::deque<TagRecorder> tagRecorders;
		std::unique_ptr<NirTracer> childScope;
	};
	RegionScopeState& regionState();
	std::unique_ptr<RegionScopeState> regionState_;

	ScopeKind kind_ = ScopeKind::Function;
	/// Optimistic recording: no snapshots, no tag-map entries, until an implicit branch restarts the scope. Valid
	/// between the checkpoint and the end of the scope's first pass.
	bool optimistic_ = false;
	bool restart_ = false;
	bool forcedRestartDone_ = false;
	std::optional<FlatTrace::Checkpoint> checkpoint_;
	/// The record behind which an operation of an optimistic scope asks `operationWithoutSnapshot`.
	uint32_t untaggedEnd_ = MAX_UNTAGGED;
	/// The loops that are being traced, innermost last (on the session's tracer): where `Break` and `Continue` go. An
	/// unrolled loop has a frame per iteration, whose `continueBlock` starts the next one.
	struct LoopFrame {
		uint32_t exitBlock;
		uint32_t continueBlock;
		uint32_t bodyBlock;
		const NirTracer* bodyScope;
		size_t destructorDepth;
		bool inHeader;
	};
	std::vector<LoopFrame> loops_;
	/// `tracing.forceConstructRestarts` (on the session's tracer).
	bool forceRestarts_ = false;

	enum class Phase : uint8_t { None, Follow, Record, Paused };
	TracingStatistics stats_;
	Phase phase_ = Phase::None;
	bool rerunPass_ = false;
	bool nextCopyExplicit_ = false;
	std::chrono::steady_clock::time_point phaseStart_, passStart_;
	void beginPass(bool rerun);
	void enterPhase(Phase phase);
	void endPass();
	void accountPhase(std::chrono::steady_clock::time_point now);
	void pause() {
		paused_ = true;
		syncAlive();
		enterPhase(Phase::Paused);
	}
	/// Publishes this scope's reference counts for the inline updates of `val<T>` while it is the active one and not
	/// paused (a paused scope ignores them, which the slow path does).
	void syncAlive() {
		publishAliveVariables(paused_ ? nullptr : &aliveVars, paused_);
	}
	/// Finishes the pass like `pause`, and, with `tracing.unwindPausedPasses`, leaves the body of the scope (R4).
	void pauseAndUnwind();
	/// The same where the pass is on the recording: the paused body then takes a way through it that leads to its end
	/// (`FlatTrace::findWay`). False, and nothing happened, if the recording has none yet.
	bool pauseOnWayOut();
	/// `followTo` where the pass is over: out of line, and the last call there.
	TypedValueRef& followNoFurther(uint32_t operation);
	/// The pass followed as many operations as there are. True if it is paused now, false if it has to follow on.
	bool stopFollowing();
	/// Every path from here is recorded and none ends the body. Only an exception can, such as that of a `Return()` in
	/// an arm of the endless loop, which its own scope caught when it was recorded. Leaves the body like that.
	[[noreturn]] void leaveEndlessLoop();
	/// The block that the recording of this scope ends in; `NONE` for a function, which ends in its returns.
	[[nodiscard]] uint32_t endBlock() const;
	/// The direction of a branch for a paused pass: that of the way out if the pass is on one, otherwise false, and
	/// what a `BranchWalk` says once that did not end the body.
	bool pausedBranch();
	/// A paused pass meets a region or construct, or a branch it has no direction for: ends one that goes on for ever.
	void countPaused();
	/// Leaves the body of a pass that is thrown away, and fails (NAUT-T007) for any other.
	[[noreturn]] void endPausedPass();
	/// The start of what is left of the way out of a paused pass.
	uint32_t wayOut_ = ::nautilus::nir::NONE;
	uint32_t pausedSteps_ = 0;
	BranchWalk walk_;
	/// Ends the pass at an explicit exit, or after a construct that every path leaves with one. The caller throws the
	/// result, which unwinds to `runScope` of this scope; it throws it itself because the unwinder pays for every
	/// frame.
	[[nodiscard]] PausedPass finishPass();
	void resume();
	/// `tracing.unwindPausedPasses` of the session (on the session's tracer), whether this scope still unwinds, and
	/// whether it threw for the pass it is in.
	bool unwindPaused_ = false;
	/// `dump.copySites` (on the session's tracer): the tags of the copies in the function that is traced.
	bool recordCopySites_ = false;
	std::vector<const Tag*> copyTags_;
	/// `tracing.sourceLocations` (on the session's tracer): the tag of the operation that starts at each record of the
	/// function that is traced. A restart of a construct reuses the ids of the records it takes back, and so the
	/// entries.
	bool recordSources_ = false;
	std::vector<const Tag*> operationTags_;
	void noteSource(uint32_t first);
	/// `tracing.continueAfterMerge` (on the session's tracer).
	bool continueAfterMerge_ = true;
	/// `tracing.checkOperands` (on the session's tracer).
	bool checkOperands_ = true;
	/// `tracing.checkPaths` (on the session's tracer), and the check while it runs the function (NirTracerCheck.cpp).
	bool checkPaths_ = false;
	PathCheck* check_ = nullptr;
	void checkPaths(std::function<void()>& body);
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
	/// `tracing.shortCircuit` (on the session's tracer).
	bool shortCircuit_ = true;
	/// `tracing.requireExplicitControlFlow` (on the session's tracer).
	bool requireExplicit_ = false;
	/// Fails with NAUT-T011: the right operand of the `&&` or `||` with the marker @p marker makes a value that is used
	/// behind the operator (FlatTrace::operandThatIsUsedLater).
	[[noreturn]] void failUseAfterOperand(uint32_t marker, const FlatTrace& trace) const;
	/// Fails with NAUT-T010: `traceBool` was reached although `tracing.requireExplicitControlFlow` is set.
	[[noreturn]] void failImplicitBranch();
	/// With the option every scope runs once and is recorded without snapshots, except for the keys of the constructs
	/// and regions. Fails with NAUT-T010 if @p key is recorded: only a native loop gets to one twice.
	void rejectImplicitLoop(const Snapshot& key) const;
	/// Fails (NAUT-T001) for a native loop whose condition is no `val`: the operation of @p tag repeats.
	[[noreturn]] void failConstantLoop(const Tag* tag) const;
	/// Whether the `&&` or `||` of the marker @p marker evaluates its right operand whatever the left one is: what was
	/// recorded since the marker is short, cannot fault and has no effect.
	[[nodiscard]] bool speculatesShortCircuit(uint32_t marker) const;
	bool unwindEnabled_ = false;
	bool unwindThrown_ = false;

	std::vector<StaticVarHolder> staticVars;
	AliveVariableHash aliveVars;
	bool paused_ = false;
	/// The arena of the tags; set on the session's tracer and read through `session_`.
	common::Arena* arena_ = nullptr;
	/// The id of the last tag recorder (on the session's tracer).
	uint32_t lastRecorder_ = 0;
	TypedValueRef dummyRef_ = {0, Type::v};
	/// What a traced operation hands back; the `val<T>` copies it before the next call.
	TypedValueRef result_ = {0, Type::v};

	std::unique_ptr<SessionState> sessionState_;
};

} // namespace nautilus::tracing::nirtrace
