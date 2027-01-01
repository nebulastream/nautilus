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
#include "nautilus/tracing/nir/PassTimer.hpp"
#include "nautilus/tracing/nir/PathExplorer.hpp"
#include "nautilus/tracing/nir/TracingSession.hpp"
#include "nautilus/tracing/tag/TagRecorder.hpp"
#include <array>
#include <list>
#include <memory>
#include <optional>
#include <string>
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
struct LeaveBody {};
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
	/// Drive the recording half of the tracer without a function to run: the foundation of the C API.
	friend class FunctionRecorder;
	friend class ModuleRecorder;

	NirTraceResult traceSession(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
	                            common::Arena& arena);
	/// Traces @p function into the module of the session, unless it was traced already.
	void traceFunction(const compiler::CompilableFunction& function, bool exported);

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
	/// Skips the region that the recording enters next; false if there is none.
	bool skipRecordedRegion();
	/// Whether `traceBool` takes a snapshot: to record a branch, or to flip an open one after a merge. The two are
	/// functions of their own so that the snapshots of both have the same return addresses, see `traceBool`.
	bool needsBranchSnapshot();
	Snapshot branchSnapshot(bool needed);
	/// The direction of the branch that a followed path reached; none if the pass ended there.
	std::optional<bool> followBranch(const Snapshot& tag);
	/// The same for a pass that goes on after a merge, and for a branch that it took to both sides.
	std::optional<bool> followBranchAfterMerge(const Snapshot& tag);
	std::optional<bool> followBranchAgain(uint32_t cond);
	/// @p operands returns the hash of the operands (`checkOperands`).
	template <typename Operands, typename OnCreation>
	__attribute__((always_inline)) inline TypedValueRef& traceOperation(Operands&& operands, OnCreation&& onCreation,
	                                                                    const OperandConstants& constants = {});
	/// The snapshot of the operation being recorded: a frame walk and a hash of the static and alive values. A
	/// function with explicit control flow runs once, so nothing looks for its operations and they have none, which is
	/// a snapshot with no tag.
	Snapshot recordSnapshot();
	/// The rare case of an operation behind `TracingSession::untaggedEnd` in such a function.
	Snapshot operationWithoutSnapshot();
	/// The snapshot of a construct or region in a function with explicit control flow. Fails (NAUT-T010) if it is
	/// recorded: the function runs once, so only a native loop gets to one twice.
	Snapshot constructSnapshot();
	void runScope(std::function<void()>& body);
	void traceScopeExit();
	/// Fails (NAUT-T004) if a value that was created in this scope is alive: it may not outlive a region
	/// (docs/region.md), the arms and bodies of the constructs included.
	void requireNothingEscapes();
	/// Enters the block @p entry, which starts a construct of the kind @p kind.
	void startConstruct(FlatBlock::Scope kind, uint32_t entry, const Snapshot& key);
	/// Goes on behind the construct, in the block @p exit, or ends the pass if no path gets there.
	void endConstruct(uint32_t entry, uint32_t exit);
	/// What a scope is: the traced function, a `region()` body, or one of the scopes of an explicit construct. They
	/// differ in how a pass ends (`traceScopeExit`) and in what may leave them (`Break`, `Continue`, `Return`).
	enum class ScopeKind : uint8_t { Function, Region, Arm, LoopHeader, LoopBody, LoopStep };
	/// What this tracer records: one scope of the traced function.
	struct Scope {
		ScopeKind kind = ScopeKind::Function;
		TagRecorder& tagRecorder;
		FlatTrace& trace;
		PathExplorer& explorer;
		/// The blocks that it starts and ends in. A function ends in its returns and the header of a loop in the branch
		/// on the condition, so they have no exit block.
		uint32_t entryBlock = 0;
		uint32_t exitBlock = ::nautilus::nir::NONE;
		/// The attributes of a `region()`.
		const RegionAttributes* region = nullptr;
		/// The state at the end of a body with implicit control flow, which is the same on every path.
		std::optional<Snapshot> exitSnapshot {};
	};
	/// The tracer of a scope within this one, which is the active one as long as this object exists.
	class ChildScope {
	public:
		ChildScope(NirTracer& parent, const Scope& scope);
		ChildScope(const ChildScope&) = delete;
		ChildScope& operator=(const ChildScope&) = delete;
		~ChildScope();
		NirTracer* operator->() const {
			return &child_;
		}
		/// The scope came to its end: the destructors that it released or registered anew are those of the parent.
		void takeDestructors();

	private:
		NirTracer& parent_;
		NirTracer& child_;
	};
	/// The tracer for the scopes within this one.
	NirTracer& childTracer();
	/// Records @p body as a scope of the kind @p kind within this one, between the blocks @p entry and @p exit.
	void runChildScope(std::function<void()>& body, ScopeKind kind, uint32_t entry, uint32_t exit,
	                   const RegionAttributes* region = nullptr);
	/// Ends the current block with a branch of an explicit construct to one of two blocks.
	void emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock, uint32_t falseBlock);
	/// Ends the current block with a jump to @p target.
	void jumpTo(uint32_t target);
	/// Records the destructor calls of the owned values above @p depth of the destructor list, last registered first.
	void emitExitDestructors(size_t depth);
	/// The scopes between this one and @p target (exclusive): an exit must not cross a `region()`.
	void requireNoRegionBetween(const NirTracer* target, const char* what);
	/// Reports a diagnostic (`TracingSession::makeDiagnostic`) as `engine.diagnostics` says and fails the compilation
	/// with its text.
	[[noreturn]] void fail(const char* code, std::string title, std::string message, std::string hint,
	                       const SourceLocation* at = nullptr, const Tag* tag = nullptr);
	/// The last branch that this scope recorded.
	const Tag* lastBranchTag_ = nullptr;
	/// `Break` (@p isBreak) and `Continue`: the destructor calls, the jump, and the pause.
	void recordLoopExit(bool isBreak);
	void recordReturn(Type resultType, const TypedValueRef& ref);
	uint32_t destructorCallee(void* destructor);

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
	::nautilus::nir::Ref emitCast(::nautilus::nir::Ref value, ::nautilus::nir::CastKind kind,
	                              ::nautilus::nir::TypeId to);
	::nautilus::nir::Ref emitConversion(const TypedValueRef& source, Type target);
	/// What a call says about exceptions: whether one may come out of the callee, and for a native callee the function
	/// that calls it and captures what it throws.
	struct CallUnwinding {
		bool mayThrow = false;
		bool isNative = false;
		void* captureThunk = nullptr;
	};
	/// Records a call of @p callee as the operation that starts at the record @p first.
	TypedValueRef& recordCall(uint32_t first, const Snapshot& tag, uint32_t callee, Type resultType,
	                          const std::vector<TypedValueRef>& arguments, const CallUnwinding& unwinding);
	/// The list of a call in `extra`: [argument count, arguments, cleanup list or NO_UNWIND, capture thunk], and
	/// @p attributes after it if the call is indirect.
	inline uint32_t callList(const std::vector<TypedValueRef>& arguments, const CallUnwinding& unwinding,
	                         std::optional<uint32_t> attributes = {});
	/// What the traced calls share, by what they call. Inlined: a frame more would be in every tag.
	__attribute__((always_inline)) inline TypedValueRef& traceNativeCall(void* fptn, Type resultType,
	                                                                     const std::vector<TypedValueRef>& arguments,
	                                                                     FunctionAttributes fnAttrs,
	                                                                     const CallUnwinding& unwinding);
	__attribute__((always_inline)) inline TypedValueRef&
	traceNativePointerCall(const TypedValueRef& fnPtrRef, Type resultType, const std::vector<TypedValueRef>& arguments,
	                       FunctionAttributes fnAttrs, const CallUnwinding& unwinding);
	__attribute__((always_inline)) inline TypedValueRef& traceInternalCall(const NautilusFunctionDefinition* definition,
	                                                                       const std::function<void()>& fwrapper,
	                                                                       Type resultType,
	                                                                       const std::vector<TypedValueRef>& arguments,
	                                                                       FunctionAttributes fnAttrs, bool mayThrow);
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

	std::optional<Scope> scope_;

	struct Destructor {
		TypedValueRef address;
		void* ptr;
	};
	std::vector<Destructor> activeDestructors_;

	/// The tracer of the scope around this one, null for a function.
	NirTracer* parent_ = nullptr;
	/// See `childTracer`: made for the first scope within this one and kept, as they run one after the other.
	std::unique_ptr<NirTracer> child_;
	/// Of this scope. A check of whole paths uses the one of the function in every scope.
	PathExplorer explorer_;
	TracingSession* session_ = nullptr;

	[[nodiscard]] bool isExplicit() const {
		return session_->controlFlow == ControlFlow::Explicit;
	}
	/// The function has a native branch or a construct here. Fails if it has one of the other kind already.
	void enterImplicit();
	void enterExplicit();
	/// The copy that is traced next is one that the library makes on purpose.
	bool nextCopyExplicit_ = false;
	/// Of the passes, in the tracer of the function.
	PassTimer timer_;
	using Phase = PassTimer::Phase;
	void enterPhase(Phase phase) {
		timer_.enter(phase, session_->statistics);
	}
	// A finished pass is *paused*: it records nothing while it runs the body to its end.
	bool paused_ = false;
	/// The start of what is left of the way out of a paused pass.
	uint32_t wayOut_ = ::nautilus::nir::NONE;
	/// How often the pass was at a branch without a direction or at a construct, and how it answers the branches then.
	uint32_t pausedSteps_ = 0;
	BranchWalk walk_;
	/// Whether this scope still unwinds its paused passes (`tracing.unwindPausedPasses`), and whether it threw for the
	/// pass it is in.
	bool unwindEnabled_ = false;
	bool unwindThrown_ = false;
	void pause() {
		paused_ = true;
		syncAlive();
		enterPhase(Phase::Paused);
	}
	/// Publishes this scope's reference counts for the inline updates of `val<T>` while it is the active one and not
	/// paused (a paused scope ignores them, which the slow path does).
	void syncAlive() {
		publishAliveVariables(paused_ ? nullptr : &aliveVars_, paused_);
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
	/// The direction of a branch for a paused pass: that of the way out if the pass is on one, otherwise false, and
	/// what a `BranchWalk` says once that did not end the body.
	bool pausedBranch();
	/// A paused pass meets a region or construct, or a branch it has no direction for: ends one that goes on for ever.
	void countPaused();
	/// Fails with NAUT-T007: a paused pass does not get to the end of the body.
	[[noreturn]] void endPausedPass();
	/// What a traced operation does in a paused pass: nothing but hand back a reference that nobody reads.
	TypedValueRef& skipPaused() {
		++session_->statistics.pausedOperations;
		return dummyRef_;
	}
	/// The same for a region or construct, which may be all that is in an endless loop.
	void skipPausedScope() {
		skipPaused();
		countPaused();
	}
	/// Ends the pass at an explicit exit, or after a construct that every path leaves with one. The caller throws the
	/// result, which unwinds to `runScope` of this scope; it throws it itself because the unwinder pays for every
	/// frame.
	[[nodiscard]] LeaveBody finishPass();
	void resume();
	/// With `tracing.sourceLocations`: keeps the call stack of the operation that starts at the record @p first.
	void noteSource(uint32_t first);
	/// The check of `tracing.checkPaths` while it runs the function (NirTracerCheck.cpp).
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
	/// Fails with NAUT-T011: the right operand of the `&&` or `||` with the marker @p marker makes a value that is used
	/// behind the operator (FlatTrace::operandThatIsUsedLater).
	[[noreturn]] void failUseAfterOperand(uint32_t marker, const FlatTrace& trace);
	/// Fails (NAUT-T010): the construct or region of @p tag is in a native loop.
	[[noreturn]] void failImplicitLoop(const Tag* tag);
	/// Fails (NAUT-T001) for a native loop whose condition is no `val`: the operation of @p tag repeats.
	[[noreturn]] void failConstantLoop(const Tag* tag);
	/// Whether the `&&` or `||` of the marker @p marker evaluates its right operand whatever the left one is: what was
	/// recorded since the marker is short, cannot fault and has no effect.
	[[nodiscard]] bool speculatesShortCircuit(uint32_t marker) const;

	std::vector<StaticVarHolder> staticVars_;
	AliveVariableHash aliveVars_;
	TypedValueRef dummyRef_ = {0, Type::v};
	/// What a traced operation hands back; the `val<T>` copies it before the next call.
	TypedValueRef result_ = {0, Type::v};

	/// Of `Trace`, on the tracer of the function.
	std::unique_ptr<TracingSession> ownedSession_;
};

} // namespace nautilus::tracing::nirtrace
