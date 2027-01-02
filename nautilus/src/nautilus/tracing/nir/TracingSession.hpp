#pragma once

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/config.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/TracingDiagnostics.hpp"
#include "nautilus/tracing/TracingStatistics.hpp"
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nautilus::tracing::nirtrace {

namespace nir = ::nautilus::nir;

class ScopeTracer;

/// Whether this build has the `ImplicitTracer`. Without it every function has explicit control flow.
#ifdef ENABLE_IMPLICIT_TRACING
inline constexpr bool IMPLICIT_TRACING = true;
#else
inline constexpr bool IMPLICIT_TRACING = false;
#endif

/// The options that the tracer reads while it runs, under the names of docs/options.md.
struct TracerOptions {
	TracerOptions() = default;
	explicit TracerOptions(const engine::Options& options);

	bool continueAfterMerge = true;                     ///< `tracing.continueAfterMerge`
	bool unwindPausedPasses = false;                    ///< `tracing.unwindPausedPasses`
	bool checkOperands = true;                          ///< `tracing.checkOperands`
	bool checkPaths = false;                            ///< `tracing.checkPaths`
	bool shortCircuit = false;                          ///< `tracing.shortCircuit`
	bool requireExplicit = false;                       ///< `tracing.requireExplicitControlFlow`
	bool copySites = false;                             ///< `dump.copySites`
	bool sourceLocations = false;                       ///< `tracing.sourceLocations`
	uint64_t maxPasses = 256;                           ///< `tracing.diagnostics.maxPasses`
	uint64_t maxReplayed = 100000;                      ///< `tracing.diagnostics.replayedOperations`
	DiagnosticsMode diagnostics = DiagnosticsMode::Off; ///< `engine.diagnostics`
	/// Whether the debug sections are recorded (D14): `debug`, `perf` or `perf.sample`. Off, a trace pays nothing.
	bool debugInfo = false;
};

/// How a function states its control flow: with native C++, whose branches are explored by running it again, or with
/// the constructs of `nautilus/control_flow.hpp`, which record every side in one run. The first branch or construct
/// decides for the whole function, its regions included, and one of the other kind fails (NAUT-T010).
enum class ControlFlow : uint8_t { Undecided, Implicit, Explicit };

/// What the scopes and functions of a module share while they are recorded: by `NirTracer::Trace`, or by a
/// `ModuleRecorder`. A `ScopeTracer` is one scope and refers to it.
struct TracingSession {
	/// Of a `ModuleRecorder`, with the default options.
	explicit TracingSession(common::Arena& arena) : arena(&arena) {
	}
	TracingSession(const engine::Options& engineOptions, common::Arena& arena);

	nir::Module module;
	TracerOptions options;
	TracingStatistics statistics;
	/// Of the tags.
	common::Arena* arena;
	/// The id of the last tag recorder.
	uint32_t lastRecorder = 0;

	// ---- the function that is recorded ------------------------------------------------------------------------

	std::string currentFunctionName;
	SourceLocation currentFunctionLocation;
	/// Of an `ImplicitTracer`: what it found out so far, and the construct that made the function explicit.
	ControlFlow controlFlow = ControlFlow::Undecided;
	const Tag* firstConstruct = nullptr;
	/// The records after which a function with explicit control flow is taken for one with an endless loop.
	static constexpr uint32_t MAX_UNTAGGED = 1u << 20;
	/// The record behind which an operation asks `ScopeTracer::operationWithoutSnapshot`.
	uint32_t untaggedEnd = MAX_UNTAGGED;
	/// The explicit loops that are open, innermost last: where `Break` and `Continue` go.
	struct LoopFrame {
		uint32_t exitBlock;
		uint32_t continueBlock;
		uint32_t bodyBlock;
		const ScopeTracer* bodyScope;
		size_t destructorDepth;
		bool inHeader;
	};
	std::vector<LoopFrame> loops;
	/// With `options.sourceLocations`: the tag of the operation that starts at each record.
	std::vector<const Tag*> operationTags;

	/// Resets the above for the function @p function.
	void startFunction(const compiler::CompilableFunction& function);

	// ---- the functions ----------------------------------------------------------------------------------------

	/// The functions met while tracing, which are traced after the ones the session was started with.
	std::list<compiler::CompilableFunction> functionsToTrace;
	/// A definition that was met, and the index of its function (`indexOf` the name it is traced under, which is made
	/// unique).
	struct RegisteredFunction {
		std::string name;
		SourceLocation location;
		uint64_t captures;
		uint32_t index;
	};
	/// By the address of the definition. One that is a local variable of the traced code leaves its address to the next
	/// one, so the address alone does not say which function it is.
	std::unordered_map<const void*, std::vector<RegisteredFunction>> registeredFunctions;
	std::unordered_set<std::string> usedFunctionNames;
	/// Function name -> index in the module; assigned when a name is first seen, in the order the functions are traced.
	std::unordered_map<std::string, uint32_t> functionIndex;
	struct FunctionState {
		uint32_t callee = nir::NONE; ///< its callee record, or NONE
		uint32_t attrs = 0;          ///< the guarantees every call of it states
		bool attrsSeen = false;
		bool traced = false; ///< its body was recorded
	};
	std::vector<FunctionState> functionStates; // by function index
	std::unordered_map<std::string, uint32_t> bindingIndex;
	/// (module name id, function name id) -> index in the module's `imports`
	std::unordered_map<uint64_t, uint32_t> importIndex;
	/// The external callee of the last calls, by (target, result type, argument types, attributes): a runtime call
	/// from a loop unrolled by static_val interns the same signature, pointer and callee thousands of times, and each
	/// interning allocates and walks an ordered map. A hit returns the id the interning would have returned.
	struct CalleeCacheEntry {
		const void* target = nullptr;
		uint64_t argumentTypes = 0;
		uint32_t attrs = 0;
		uint32_t callee = nir::NONE;
		uint8_t resultType = 0;
		uint8_t argumentCount = 0;
	};
	static constexpr size_t CALLEE_CACHE_SIZE = 64;
	static constexpr size_t CALLEE_CACHE_MAX_ARGUMENTS = 16;
	/// Null until the first external call: many functions make none, and the entries have to be filled.
	std::unique_ptr<std::array<CalleeCacheEntry, CALLEE_CACHE_SIZE>> calleeCache;
	bool processLocal = false;
	/// The namer of the engine (07 §3), null when there is none and `buildId` is off: every pointer entry stays mode 0.
	const SymbolNamer* namer = nullptr;
	/// Whether an address that the namer does not name is looked up in the loaded ELF objects (mode 2).
	bool buildId = false;
	/// What a named or located address resolved to, by address: the tracer meets the same callee and the same traced
	/// address on every pass over a function.
	struct NamedAddress {
		uint8_t mode = 0;
		uint32_t nameId = nir::NONE;
		uint64_t address = 0;
	};
	std::unordered_map<const void*, NamedAddress> namedAddresses;
	/// The runtime bindings the traced module may use (07 §4); the options outlive the session.
	const RuntimeBindings* runtimeBindings = nullptr;

	uint32_t indexOf(const std::string& name) {
		auto [it, inserted] = functionIndex.try_emplace(name, static_cast<uint32_t>(functionIndex.size()));
		if (inserted) {
			functionStates.emplace_back();
		}
		return it->second;
	}

	void noteCallAttributes(uint32_t function, uint32_t bits) {
		auto& state = functionStates[function];
		state.attrs = state.attrsSeen ? state.attrs & bits : bits;
		state.attrsSeen = true;
	}

	/// Writes the finished trace of function `index` into the module as a pre-SSA function.
	void emitFunction(uint32_t index, const std::string& name, FlatTrace& trace, bool exported);

	/// Writes the debug data of the function just emitted: its location, its region table and the region of every
	/// instruction (the region of the block it is in), and the call stack of every instruction if they are recorded.
	/// `hoisted` flags the records whose declaration moved to the entry block; empty if none did.
	void emitDebugData(uint32_t index, const FlatTrace& trace, const std::vector<uint32_t>& order,
	                   std::span<const uint8_t> hoisted);

	/// With `options.copySites`: the tags of the copies.
	std::vector<const Tag*> copyTags;
	/// With `options.sourceLocations`: the distinct call stacks of the operations, innermost frame first, and the one
	/// of each record of the function that is written out.
	std::vector<std::vector<TagAddress>> sourceStacks;
	std::vector<uint32_t> stackOfRecord;
	/// Takes the stacks of the operations out of `operationTags`, for the finished recording @p trace.
	void noteSourceStacks(const FlatTrace& trace);

	/// Gives the callees of internal functions the signatures and attributes their functions ended up with.
	void finish();

	// ---- diagnostics ------------------------------------------------------------------------------------------

	/// A diagnostic at @p at (a place the user wrote down) or at the innermost user frame of @p tag, or at the place
	/// the recorded function was registered at.
	[[nodiscard]] TracingDiagnostic makeDiagnostic(const char* code, std::string title, std::string message,
	                                               std::string hint, const SourceLocation* at = nullptr,
	                                               const Tag* tag = nullptr) const;
	/// Reports such a diagnostic as `engine.diagnostics` says and fails the compilation with its text.
	[[noreturn]] void fail(const char* code, std::string title, std::string message, std::string hint,
	                       const SourceLocation* at = nullptr, const Tag* tag = nullptr) const;
	/// " in function 'f' (registered at file:line)", or nothing if the function has no name.
	[[nodiscard]] std::string describeCurrentFunction() const;
	/// A scope took @p passes passes; @p lastBranch is the last branch it recorded.
	void noteScope(uint64_t passes, const Tag* lastBranch);
	/// The warnings of the session: NAUT-T002, NAUT-T003.
	[[nodiscard]] std::vector<TracingDiagnostic> warnings() const;

private:
	/// The last branch of the scope with the most passes.
	const Tag* hotBranch_ = nullptr;
};

/// The call stack of @p tag, innermost frame first.
std::vector<TagAddress> addressesOf(const Tag* tag);

} // namespace nautilus::tracing::nirtrace
