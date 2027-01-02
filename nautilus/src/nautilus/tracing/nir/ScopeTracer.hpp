#pragma once

#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/tracing/AliveVariableHash.hpp"
#include "nautilus/tracing/Snapshot.hpp"
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/nir/BranchWalk.hpp"
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include "nautilus/tracing/nir/PassTimer.hpp"
#include "nautilus/tracing/nir/TracingSession.hpp"
#include "nautilus/tracing/tag/TagRecorder.hpp"
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nautilus::ext {
struct ExtOpInfo;
}

namespace nautilus::tracing::nirtrace {

class ExplicitTracer;

/// Thrown to leave the body of a scope when its pass is finished: by an explicit exit (`Break`, `Continue`, `Return`),
/// and by a merge with `tracing.unwindPausedPasses`. It derives from nothing, so a `catch (const std::exception&)` of
/// the traced code does not see it.
struct LeaveBody {};

/**
 * @brief One scope of a traced function, and how anything is recorded in it.
 *
 * This is what the two tracers share. It writes operations, calls and the explicit constructs as 16-byte NIR
 * instruction records into a `FlatTrace`; a `val<T>` holds the id of the record that defined it. It never asks whether
 * an operation is recorded already: that is the business of an `ImplicitTracer`, which calls the members below only for
 * what is new. An `ExplicitTracer` always does.
 *
 * Every scope has a tracer of its own: the function, each `region()`, and each arm, header, body and step of a
 * construct. The scopes within a construct have no native branch, so an `ExplicitTracer` records them, whichever tracer
 * records the construct.
 */
class ScopeTracer : public TracingInterface {
public:
	ScopeTracer();
	~ScopeTracer() override;

	TypedValueRef& registerFunctionArgument(Type type, size_t index) override;
	void noteExplicitCopy() override {
		nextCopyExplicit_ = true;
	}
	TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte> bytes) override;
	[[nodiscard]] std::span<const std::byte> bytesOfConstant(const TypedValueRef& ref) const override;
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
	[[noreturn]] void invalidExit(const std::string& message, const std::string& hint,
	                              const SourceLocation& at) override;
	void allocateValRef(ValueRef ref) override;
	void freeValRef(ValueRef ref) override;
	void pushStaticVal(void* ptr, size_t size) override;
	void popStaticVal() override;
	void registerDestructor(const TypedValueRef& address, void* destructor) override;
	void unregisterDestructor(const TypedValueRef& address) override;
	void transferDestructor(const TypedValueRef& from, const TypedValueRef& to) override;

protected:
	friend class ExplicitTracer;
	friend class ImplicitTracer;
	/// Drive the recording without a function to run: the foundation of the C API.
	friend class FunctionRecorder;
	friend class ModuleRecorder;

	// ---- the scope ----------------------------------------------------------------------------------------------

	/// What a scope is: the traced function, a `region()` body, or one of the scopes of an explicit construct. They
	/// differ in how a pass ends and in what may leave them (`Break`, `Continue`, `Return`).
	enum class ScopeKind : uint8_t { Function, Region, Arm, LoopHeader, LoopBody, LoopStep };
	struct Scope {
		ScopeKind kind = ScopeKind::Function;
		TagRecorder& tagRecorder;
		FlatTrace& trace;
		/// The blocks that it starts and ends in. A function ends in its returns and the header of a loop in the branch
		/// on the condition, so they have no exit block.
		uint32_t entryBlock = 0;
		uint32_t exitBlock = ::nautilus::nir::NONE;
		/// The attributes of a `region()`.
		const RegionAttributes* region = nullptr;
	};
	/// Makes @p child the active tracer, for a scope within that of @p parent, as long as this object exists.
	class ChildScope {
	public:
		ChildScope(ScopeTracer& parent, ScopeTracer& child, const Scope& scope);
		ChildScope(const ChildScope&) = delete;
		ChildScope& operator=(const ChildScope&) = delete;
		~ChildScope();
		/// The scope came to its end: the destructors that it released or registered anew are those of the parent.
		void takeDestructors();

	private:
		ScopeTracer& parent_;
		ScopeTracer& child_;
	};
	/// The tracer for the scopes within this one that have no native branch.
	ExplicitTracer& childTracer();
	/// Records @p body as such a scope, of the kind @p kind, between the blocks @p entry and @p exit.
	void runChildScope(std::function<void()>& body, ScopeKind kind, uint32_t entry, uint32_t exit,
	                   const RegionAttributes* region = nullptr);
	/// Records the body of a `region()`.
	virtual void runRegion(std::function<void()>& body, uint32_t entry, uint32_t exit,
	                       const RegionAttributes& attributes);
	/// The start of a pass, with nothing alive but what the parent has.
	void resume();
	/// Fails (NAUT-T004) if a value that was created in this scope is alive: it may not outlive a region
	/// (docs/region.md), the arms and bodies of the constructs included.
	void requireNothingEscapes();
	/// Fails if this is not the scope of a function, which is the only one that returns.
	void requireFunctionScope();
	/// Publishes this scope's reference counts for the inline updates of `val<T>` while it is the active one and not
	/// paused (a paused scope ignores them, which the slow path does).
	void syncAlive() {
		publishAliveVariables(paused_ ? nullptr : &aliveVars_, paused_);
	}

	// ---- snapshots ----------------------------------------------------------------------------------------------

	/// The snapshot of an operation in a function with explicit control flow, which has none: the function runs once,
	/// so nothing looks for it.
	Snapshot untaggedSnapshot() {
		if (scope_->trace.nextId() <= session_->untaggedEnd) [[likely]] {
			return {};
		}
		return operationWithoutSnapshot();
	}
	/// The rare case of an operation behind `TracingSession::untaggedEnd`.
	Snapshot operationWithoutSnapshot();
	/// The snapshot of a construct or region in such a function. Fails (NAUT-T010) if it is recorded: only a native
	/// loop gets to one twice.
	Snapshot constructSnapshot();

	// ---- operations: each records one, with the snapshot @p tag --------------------------------------------------

	/// An operation that is the one instruction @p inst, which defines its result unless @p type is void. @p operands
	/// is their hash, which an `ImplicitTracer` compares, 0 if it is set elsewhere or not known.
	TypedValueRef& record(const Snapshot& tag, const ::nautilus::nir::Inst& inst, Type type, uint32_t operands = 0);
	/// Others are a group of records, which `emit` appends and these hand to `FlatTrace`.
	TypedValueRef& finish(uint32_t first, const Snapshot& tag, TypedValueRef result);
	TypedValueRef& finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType);
	::nautilus::nir::Ref emit(::nautilus::nir::Op op, ::nautilus::nir::TypeId type, uint8_t flags, uint32_t a = 0,
	                          uint32_t b = 0, uint32_t c = 0);
	::nautilus::nir::Ref emitCast(::nautilus::nir::Ref value, ::nautilus::nir::CastKind kind,
	                              ::nautilus::nir::TypeId to);
	::nautilus::nir::Ref emitConversion(const TypedValueRef& source, Type target);
	/// The `ptr.const` of the address @p value.
	::nautilus::nir::Ref emitPointer(const ConstantLiteral& value);
	/// The instruction of a binary operation; records the conversion it needs of an operand before.
	::nautilus::nir::Inst binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right);
	/// The binary operations that need more than their instruction.
	::nautilus::nir::Inst specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right);
	TypedValueRef& recordConstant(const Snapshot& tag, Type type, const ConstantLiteral& value);
	/// The constant @p bits as an operand.
	TypedValueRef internConstant(Type type, uint64_t bits);
	/// Returns its record.
	uint32_t recordReturnOperation(const Snapshot& tag, Type resultType, TypedValueRef ref);
	/// The end of a `&&` or `||`, which has no snapshot. @p operands is the hash of the operands.
	TypedValueRef& recordShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability,
	                                     uint32_t operands);
	/// Whether the `&&` or `||` of the marker @p marker evaluates its right operand whatever the left one is: what was
	/// recorded since the marker is short, cannot fault and has no effect.
	[[nodiscard]] bool speculatesShortCircuit(uint32_t marker) const;
	TypedValueRef& recordExtOp(const Snapshot& tag, const ext::ExtOpInfo& info, uint16_t opcode, uint8_t resultType,
	                           std::span<const TypedValueRef> inputs, std::span<const uint32_t> immediates,
	                           uint8_t flags);
	TypedValueRef& recordBinding(const Snapshot& tag, std::string_view name, size_t size, size_t align);
	/// Counts a copy, one that the library makes on purpose if @p isExplicit, and keeps its call stack with
	/// `dump.copySites`.
	void noteCopy(bool isExplicit);
	/// With `tracing.sourceLocations`: keeps the call stack of the operation that starts at the record @p first.
	void noteSource(uint32_t first);

	// ---- calls --------------------------------------------------------------------------------------------------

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
	TypedValueRef& recordIndirectCall(const Snapshot& tag, const TypedValueRef& fnPtrRef, Type resultType,
	                                  const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
	                                  const CallUnwinding& unwinding);
	/// The list of a call in `extra`: [argument count, arguments, cleanup list or NO_UNWIND, capture thunk], and
	/// @p attributes after it if the call is indirect.
	inline uint32_t callList(const std::vector<TypedValueRef>& arguments, const CallUnwinding& unwinding,
	                         std::optional<uint32_t> attributes = {});
	uint32_t externalCallee(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
	                        FunctionAttributes fnAttrs);
	uint32_t internalCallee(uint32_t functionIndex);
	uint32_t importedCallee(std::string_view moduleName, std::string_view functionName, Type resultType,
	                        const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs);
	uint32_t destructorCallee(void* destructor);
	uint32_t pointerEntry(::nautilus::nir::PointerKind kind, const void* address, uint8_t provenance);
	/// The entry of what the resolver of the engine finds under @p name.
	uint32_t pointerEntry(::nautilus::nir::PointerKind kind, std::string_view name);
	uint32_t signatureOf(Type result, const std::vector<TypedValueRef>& arguments);
	uint32_t cleanupList();
	uint32_t nautilusFunctionIndex(const NautilusFunctionDefinition* definition, const std::function<void()>& fwrapper,
	                               FunctionAttributes fnAttrs, bool takesAddress);

	// ---- control flow -------------------------------------------------------------------------------------------

	/// Enters the block @p entry, which starts a construct of the kind @p kind.
	void startConstruct(FlatBlock::Scope kind, uint32_t entry, const Snapshot& key);
	/// Goes on behind the construct, in the block @p exit, or ends the pass if no path gets there.
	void endConstruct(uint32_t entry, uint32_t exit);
	/// Ends the current block with a branch of an explicit construct to one of two blocks.
	void emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock, uint32_t falseBlock);
	/// Ends the current block with a jump to @p target.
	void jumpTo(uint32_t target);
	void recordRegion(std::function<void()>& body, const RegionAttributes& attributes, const Snapshot& key);
	/// Records the destructor calls of the owned values above @p depth of the destructor list, last registered first.
	void emitExitDestructors(size_t depth);
	/// The scopes between this one and @p target (exclusive): an exit must not cross a `region()`.
	void requireNoRegionBetween(const ScopeTracer* target, const char* what);
	/// The same for `Return()`, which leaves all of them.
	void requireNoRegionAround();
	/// `Break` (@p isBreak) and `Continue`: the destructor calls and the jump.
	void recordLoopExit(bool isBreak);

	// ---- a finished pass is *paused*: it records nothing while it runs the body to its end -------------------------

	void pause() {
		paused_ = true;
		syncAlive();
		timer_.enter(PassTimer::Phase::Paused, session_->statistics);
	}
	/// Ends the pass at an explicit exit, or after a construct that every path leaves with one. The caller throws the
	/// result, which unwinds to the function that runs the body of this scope; it throws it itself because the unwinder
	/// pays for every frame.
	[[nodiscard]] LeaveBody finishPass();
	/// The body returned. If it did although the tracer threw, user code swallowed the signal (`catch (...)`): the pass
	/// stays paused (R3). True in that case.
	bool swallowedLeaveBody();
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
	/// A paused pass meets a region or construct, or a branch it has no direction for: ends one that goes on for ever.
	void countPaused();
	/// Fails with NAUT-T007: a paused pass does not get to the end of the body.
	[[noreturn]] void endPausedPass();

	// ---- diagnostics --------------------------------------------------------------------------------------------

	/// Reports a diagnostic (`TracingSession::makeDiagnostic`) as `engine.diagnostics` says and fails the compilation
	/// with its text.
	[[noreturn]] void fail(const char* code, std::string title, std::string message, std::string hint,
	                       const SourceLocation* at = nullptr, const Tag* tag = nullptr);
	/// Fails (NAUT-T010): the construct or region of @p tag is in a native loop.
	[[noreturn]] void failImplicitLoop(const Tag* tag);
	/// Fails (NAUT-T001) for a native loop whose condition is no `val`: the operation of @p tag repeats.
	[[noreturn]] void failConstantLoop(const Tag* tag);

#ifdef ENABLE_IMPLICIT_TRACING
	// ---- native branches where there can be none, see ImplicitTracer.cpp --------------------------------------------

	/// Fails (NAUT-T010): the function has explicit control flow and a native branch here.
	[[noreturn]] void failNativeBranch();
	/// A direction for a native branch in a paused pass, which brings its body to an end.
	bool pausedDirection();
#endif

	std::optional<Scope> scope_;
	TracingSession* session_ = nullptr;
	/// The tracer of the scope around this one, null for a function.
	ScopeTracer* parent_ = nullptr;
	/// See `childTracer`: made for the first scope within this one and kept, as they run one after the other.
	std::unique_ptr<ExplicitTracer> child_;

	struct Destructor {
		TypedValueRef address;
		void* ptr;
	};
	std::vector<Destructor> activeDestructors_;
	std::vector<StaticVarHolder> staticVars_;
	AliveVariableHash aliveVars_;

	bool paused_ = false;
	/// The pass threw a `LeaveBody`, which did not arrive yet.
	bool unwindThrown_ = false;
	/// The copy that is traced next is one that the library makes on purpose.
	bool nextCopyExplicit_ = false;
	/// How often a paused pass was at a branch without a direction or at a construct, and how it answers the branches.
	uint32_t pausedSteps_ = 0;
	BranchWalk walk_;
	/// The last native branch that this scope recorded.
	const Tag* lastBranchTag_ = nullptr;
	/// Of the passes, in the tracer of the function.
	PassTimer timer_;

	TypedValueRef dummyRef_ = {0, Type::v};
	/// What a traced operation hands back; the `val<T>` copies it before the next call.
	TypedValueRef result_ = {0, Type::v};
};

} // namespace nautilus::tracing::nirtrace
