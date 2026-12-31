#pragma once

#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/tracing/tag/Tag.hpp"
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// Checks every step of a trace while it is recorded, and repeats the finished recording (`tracing.sanitize`,
/// docs/tracing.md).
///
/// The tracer runs the body once per path and takes it on trust that the body repeats itself: a pass that follows the
/// recording gets the recorded values handed out, whatever it does, and what a merge, a region or a further iteration
/// of a loop skips is not looked at again. The sanitizer sits between the `val<T>` and the tracer, which then costs
/// nothing without it, and remembers what every operation was when it was recorded. It finds
///
/// - a path that leaves its recording (NAUT-T006, NAUT-T007): another operation, operand, constant, callee, size or
///   tracked state than what was recorded, or an end where the recording goes on;
/// - an operand that no path to the operation defines (NAUT-T008): a `val` from outside the trace, from another path
///   or of an earlier trace, or one that was destroyed;
/// - a `static_val` that the tracer cannot rely on (NAUT-T009);
/// - an error of the tracer itself (`std::logic_error`): a broken block structure, a cursor beside the recording, two
///   states with one hash.
///
/// It compares in two places. While the function is explored, the passes that follow the recording are compared with
/// it. They do not run what they skip, so C++ state that a region or a construct sets is an old one in them. When the
/// recording is finished, the body therefore runs once more along every direction of every branch
/// (`repeatFunction`), without the tracer: the sanitizer hands out the recorded values, picks the directions, runs the
/// regions and constructs as C++ would, and goes round every loop twice. State may differ on a combination of branches
/// only, so it then runs whole paths: all of them if there are few, else some.
///
/// It takes no part in what is recorded: with and without it the trace is the same. A problem is never thrown where it
/// is found, which may be in a destructor: the pass is paused, runs out, and reports it at its end.
///
/// Every scope has a sanitizer of its own, as it has a tracer: code that tells scopes apart by the address of the
/// active tracer (`SpeculationScope`) sees what it sees without one. What they know of the function is shared.
class TraceSanitizer final : public TracingInterface {
public:
	/// The sanitizer of the traced functions, whose tracer is the one of the session.
	explicit TraceSanitizer(NirTracer& tracer);
	/// The one of a scope in the scope of @p parent.
	TraceSanitizer(NirTracer& tracer, const TraceSanitizer& parent);
	~TraceSanitizer() override;

	// ---- what the tracer tells -----------------------------------------------------------------------------------

	/// A function is traced next, into an empty recording.
	void beginFunction();
	/// Its recording is finished: checks the block structure.
	void endFunction();
	/// Repeats the finished recording with @p body, the function.
	void repeatFunction(std::function<void()>& body);
	/// The operations are those of this scope from here on: it is entered, or an inner one returns to it.
	void activate();
	void beginPass();
	/// The body of the scope returned or was left: throws the problem that was found in the pass, if any.
	void reportFailure() const;
	/// The same, if the pass counts: it does not start over.
	void endPass();
	/// The path that is recorded reached the recorded operation @p operation, which the tracer takes for the same one.
	void merged(uint32_t operation);
	/// A scope started over: the records it made are gone, and their ids are given out again.
	void rolledBack();

	// ---- the tracing interface -----------------------------------------------------------------------------------

	TypedValueRef& registerFunctionArgument(Type type, size_t index) override;
	TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) override;
	TypedValueRef constantOperand(Type type, uint64_t bits) override;
	TypedValueRef& traceAlloca(size_t size, size_t align) override;
	TypedValueRef& traceCopy(TypedValueRef ref) override;
	void noteExplicitCopy() override;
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
	                                              FunctionAttributes fnAttrs, void* captureFunc) override;
	TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) override;
	void registerDestructor(const TypedValueRef& address, void* destructor) override;
	void unregisterDestructor(const TypedValueRef& address) override;
	void transferDestructor(const TypedValueRef& from, const TypedValueRef& to) override;
	TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
	                                 const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
	                                 void* captureFunc) override;
	TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
	                                                      const std::vector<TypedValueRef>& arguments,
	                                                      FunctionAttributes fnAttrs, void* captureFunc) override;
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

private:
	using Kind = NirTracer::ScopeKind;

	enum class StepKind : uint8_t {
		Plain,     ///< an operation with records of its own that the cursor of the tracer steps over
		Constant,  ///< the same, whose `detail` is the value
		Branch,    ///< a condition that native control flow tests, or the one of an explicit loop
		Construct, ///< a region, an `If` or a loop
		Exit,      ///< `Break`, `Continue` and `Return`: the last record a pass makes
		Return,    ///< the end of the function
	};

	/// What the body asks the tracer to record.
	struct Step {
		StepKind kind;
		const char* name;
		Type type;
		/// What is no operand and yet a part of the operation: the callee, the size, the value of a constant.
		uint64_t detail = 0;
		std::vector<TypedValueRef> operands;
		/// Paths may have other constants as operands: the merge makes variables of them (`OperandConstants`).
		bool mergesConstants = false;
	};

	/// What the tracer identifies an operation by, not as a hash but as it is, and the cleanups of the path.
	struct State {
		const Tag* tag = nullptr;
		std::vector<uint64_t> statics;
		uint64_t alive = 0;
		uint64_t destructors = 0;
	};

	struct RecordedStep {
		Step step;
		State state;
	};

	/// A step that is on its way through the tracer.
	struct Pending {
		Step step;
		State state;
		/// The id of the first record it may make.
		uint32_t first = 0;
		/// The recorded operation it is, NONE while it is a new one.
		uint32_t recorded = ::nautilus::nir::NONE;
	};

	/// What is known about a value.
	struct Value {
		uint64_t definedIn = 0;   ///< the pass that got it last
		uint64_t destroyedIn = 0; ///< the pass in which the last `val` that held it went away
	};

	/// Where a pointer into a stack slot comes from. The slot belongs to the place that allocates it: the next
	/// iteration of a loop makes its object where the one of this iteration was.
	struct Pointer {
		uint64_t pass = 0; ///< the pass of the repetition that knows it
		ValueRef slot = 0;
		uint32_t object = 0; ///< which of the objects that the pass made in the slot
	};

	/// A branch in the repetition.
	struct Branch {
		static constexpr uint8_t TRUE_SIDE = 1, FALSE_SIDE = 2;
		uint64_t pass = 0;     ///< the last one that took it
		uint8_t taken = 0;     ///< the sides that some pass took
		bool last = false;     ///< the side it took last
		bool iterated = false; ///< a pass came back to it and took the same side again
		uint32_t visits = 0;   ///< how often the current pass was at it (`Search::Paths`, `Search::Random`)
	};

	/// How the repetition picks the side of a branch.
	enum class Search : uint8_t {
		Sides, ///< one that no pass took yet: ends when every side of every branch was taken
		Paths, ///< that of the next path, in the order of a depth-first search: ends when there is none
		Random ///< any
	};

	enum class ExitKind : uint8_t { None, Break, Continue, Return };

	/// What the scopes of a session know together.
	struct Shared {
		/// The scopes that are open, outermost first.
		std::vector<TraceSanitizer*> open;
		/// The passes of all scopes so far. A value belongs to the pass that got it.
		uint64_t passes = 0;
		std::vector<Value> values;
		/// By the id of the first record of an operation: its index in `steps` and one, or 0.
		std::vector<uint32_t> stepIndex;
		std::vector<RecordedStep> steps;
		/// The place in the recording of a pass that follows it: the next record is the first one after `after` in
		/// `block`.
		uint32_t block = 0;
		uint32_t after = 0;
		/// The constant that a variable for a constant that differs per path has on this one (`RecConstant`).
		std::unordered_map<uint32_t, ::nautilus::nir::Ref> constants;
		/// The tag of the last step, for a problem at the end of a pass.
		const Tag* lastTag = nullptr;
		/// The first problem that was found.
		std::exception_ptr failure;

		// ---- the repetition of the finished recording
		bool repeating = false;
		/// The pass reached the end of the function, or a problem.
		bool over = false;
		/// An exit was taken and is unwinding to the loop or the function that it leaves.
		ExitKind exit = ExitKind::None;
		/// The direction of the last condition of an explicit loop.
		bool loopDirection = false;
		uint64_t pass = 0;
		uint64_t budget = 0;
		/// Whether the pass took a side for the first time.
		bool progress = false;
		std::vector<Branch> branches;
		/// By value: the slot it points into. That of a slot is its last object.
		std::unordered_map<ValueRef, Pointer> pointers;
		/// By block: the branches on the way to a side that no pass took, and to the end of the function.
		std::vector<uint32_t> toUntaken, toEnd;
		bool untakenIsOld = true;
		Search search = Search::Sides;
		/// The sides that the current pass takes, in `Search::Paths`, and how many of them it has taken.
		std::vector<bool> path;
		size_t onPath = 0;
		uint64_t random = 0;
	};

	/// Runs @p forward, which hands the step to the tracer, between `begin` and `end`; or repeats the step.
	template <typename Forward>
	std::invoke_result_t<Forward&, NirTracer&> traced(Step step, Forward&& forward);
	/// Before the tracer sees the step: the operands, the state, and the recording if the pass follows it.
	void begin(Pending& pending);
	/// After it: remembers a new operation, moves on behind a recorded one. @p result is null if there is none.
	void end(Pending& pending, const TypedValueRef* result);
	/// After a branch, which goes to @p direction unless it ended the pass.
	void endBranch(Pending& pending, bool direction);

	// ---- the repetition

	/// The recorded operation that @p step is, or NONE if the pass is over.
	uint32_t repeatStep(Step step);
	TypedValueRef& repeat(Step step);
	/// The slot that @p operand points into in this pass, or null if it is not known.
	[[nodiscard]] const Pointer* pointerOf(const TypedValueRef& operand) const;
	/// Follows the pointers into stack slots through @p step with the result @p result.
	void followPointers(const Step& step, ValueRef result);
	/// An access must not go to an object of an earlier iteration, whose slot has another one by now.
	void checkPointers(const Step& step);
	bool repeatBranch(Step step);
	/// One run of @p body, on the path that `shared_->search` says.
	void repeatPass(std::function<void()>& body);
	/// The side of a branch by `Search::Paths` or `Search::Random`.
	bool sideOnPath(Branch& branch, uint32_t trueBlock, uint32_t falseBlock);
	/// The side of the branch @p cond of the recording that the pass takes, and goes to its block.
	bool takeBranch(uint32_t record);
	[[noreturn]] void repeatExit(Step step, ExitKind kind);
	/// Runs the body of a scope of a region or construct, from the block @p entry of the recording to @p exit.
	void repeatScope(std::function<void()>& body, Kind kind, uint32_t entry, uint32_t exit);
	/// By block: the least number of blocks to one for which @p isGoal holds.
	template <typename Goal>
	[[nodiscard]] std::vector<uint32_t> distancesTo(Goal&& isGoal) const;
	/// The branch that ends @p block, or null.
	[[nodiscard]] const ::nautilus::nir::Inst* branchOf(uint32_t block) const;

	/// Nothing the body does is looked at: the pass is over.
	[[nodiscard]] bool isPaused() const;
	[[nodiscard]] bool isFollowing() const;
	[[nodiscard]] FlatTrace& trace() const;

	/// Where a pass that follows the recording stands.
	enum class Place : uint8_t { Step, ScopeEnd, Lost };
	/// Moves the pass over everything that is no step, to the next one (@p id), or to the end of its scope.
	Place advance(uint32_t& id);
	void enter(uint32_t block);
	void passConstant(uint32_t id);
	/// The body of the scope ends: the recording has to as well.
	void checkEnd();

	void captureState(State& state) const;
	/// What of a tracked state is another one than in @p recorded, or null.
	[[nodiscard]] static const char* differenceOf(const State& state, const State& recorded);
	void checkOperands(const Pending& pending);
	void checkStaticVals(const Tag* tag);
	/// Compares the step with the recorded one, @p id; false if the pass cannot go on.
	bool compare(const Pending& pending, uint32_t id);
	/// The operand @p index of the recorded step @p id as this path has to have it.
	[[nodiscard]] ::nautilus::nir::Ref expectedOperand(uint32_t id, size_t index) const;
	/// Whether an operand is the variable that a merge made for a constant.
	[[nodiscard]] bool isMergedConstant(::nautilus::nir::Ref operand) const;
	/// Whether the records of the step that starts with @p id say what @p step says: the operation and its operands.
	void checkRecord(const Step& step, uint32_t id);
	/// What is wrong with the block structure around @p block, empty if nothing is.
	[[nodiscard]] std::string problemOf(uint32_t block) const;
	void checkBlock(uint32_t block);

	void define(const TypedValueRef& result);
	[[nodiscard]] bool isOfOpenPass(uint64_t pass) const;
	Value& value(ValueRef ref);
	[[nodiscard]] const RecordedStep* stepOf(uint32_t id) const;

	[[nodiscard]] std::string describe(const Step& step) const;
	[[nodiscard]] std::string describe(const RecordedStep& recorded) const;
	[[nodiscard]] std::string describe(const TypedValueRef& operand) const;
	/// Remembers the problem and pauses the pass. Only the first problem counts. @p tag is where it is, null for here.
	void fail(const char* code, const char* title, const std::string& message, const std::string& hint, const Tag* tag);
	/// The same for an error of the tracer, not of the traced code.
	void failInternal(const std::string& message);
	void stop();

	NirTracer& tracer_;
	std::shared_ptr<Shared> shared_;
	uint64_t pass_ = 0;
	/// Of a scope in the repetition: what it is, and the block after it.
	Kind kind_ = Kind::Function;
	uint32_t exit_ = ::nautilus::nir::NONE;
	/// The pass skipped a recorded region or construct. C++ state that it sets may be an old one from there on, which
	/// is only wrong if something that depends on it is recorded: the repetition finds that.
	bool skipped_ = false;
	/// References by value, as `AliveVariableHash` counts them, and a hash of them that shares nothing with its own.
	std::unordered_map<ValueRef, uint32_t> references_;
	uint64_t alive_ = 0;
	/// As `NirTracer::staticVars`, with the frame of the function that made it if it is a local variable.
	struct StaticVal {
		const void* address;
		size_t size;
		const void* frame;
		const void* caller;
	};
	std::vector<StaticVal> staticVals_;
	/// A `static_val` that this scope does not have was destroyed.
	bool unbalancedStaticVal_ = false;
	/// The values to destroy, by address, as in `NirTracer::activeDestructors`.
	std::vector<std::pair<TypedValueRef, void*>> destructors_;
	/// The step that the tracer is recording, for `merged`.
	Pending* pending_ = nullptr;
	TypedValueRef result_ = {0, Type::v};
};

} // namespace nautilus::tracing::nirtrace
