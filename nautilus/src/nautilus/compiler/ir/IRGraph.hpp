
#pragma once

#include "nautilus/JITCompiler.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/compiler/ir/FunctionTable.hpp"
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace nautilus::tracing {
class SourceLocationResolver;
} // namespace nautilus::tracing

namespace nautilus::compiler::ir {

class FunctionOperation;
class BasicBlock;
class Operation;

/// What a line reported to an `IRLineSink` belongs to.
enum class IRLineKind : uint8_t {
	/// A function signature line; `owner` is a `const FunctionOperation*`.
	Function,
	/// A block header line; `owner` is a `const BasicBlock*`.
	Block,
	/// The first line of an operation; `owner` is a `const Operation*`.
	Operation,
};

/// Receives the line number of every named object the renderer emits, at the
/// moment it emits it. The renderer owns the counter, so a position cannot
/// disagree with the text it points into.
class IRLineSink {
public:
	virtual ~IRLineSink() = default;

	/// @p lineNo is 1-based and names the line @p owner's text starts on.
	virtual void line(uint32_t lineNo, const void* owner, IRLineKind kind) = 0;
};

/// Options that control how `IRGraph::toString` renders the graph.  Default-
/// constructed options reproduce the historic output byte-for-byte.
struct IRPrintOptions {
	bool showSourceLocations = false;
	tracing::SourceLocationResolver* resolver = nullptr;
	/// When set, receives the line number of every function, block and
	/// operation rendered. Does not affect the rendered text.
	IRLineSink* sink = nullptr;
};

/// Renders @p graph exactly as `IRGraph::toString` does, reporting every
/// function, block and operation to @p sink as it is emitted. The single
/// implementation of the dump's layout; `fmt::formatter<IRGraph>` is a wrapper
/// around it with no sink.
std::string renderIRGraph(const IRGraph& graph, IRLineSink* sink);

struct IRLocationMap;

/**
 * @brief The IRGraph represents a fragment of nautilus ir.
 *
 * All IR nodes (FunctionOperation, BasicBlock, Operation subclasses,
 * BasicBlockArgument) referenced by this graph are allocated from a
 * `common::Arena` that the graph owns through a `common::ArenaPool::Handle`
 * for its full lifetime.  The graph itself owns no IR node directly: it
 * only stores raw pointers into the arena.  When the IRGraph is destroyed
 * the Handle is destroyed; depending on whether the Handle is pool-backed
 * the Arena is either recycled into its pool (typical, engine path) or
 * deleted outright (standalone path, used by tests and benchmarks).
 *
 * Each IRGraph holds its own Arena — distinct from the engine-scoped trace
 * Arena — so the IR survives across `compile()` cycles (e.g. while the
 * tiered compiler caches it for asynchronous tier-1 promotion) without
 * being invalidated by the trace arena's `softReset()`.
 */
class IRGraph {
public:
	/// Constructs an IR graph backed by a freshly heap-allocated standalone
	/// Arena (no pool).  Used by tests and benchmarks.
	explicit IRGraph(const CompilationUnitID& id);

	/// Constructs an IR graph backed by the supplied Arena Handle.  When
	/// the Handle is pool-backed the Arena is recycled on destruction.
	IRGraph(common::ArenaPool::Handle arena, const CompilationUnitID& id);

	~IRGraph() = default;

	/**
	 * @brief Adds a function operation to the IR graph
	 * @param functionOperation Pointer to the arena-allocated function op
	 * @return The same pointer, for convenience
	 */
	FunctionOperation* addFunctionOperation(FunctionOperation* functionOperation);

	/**
	 * @brief Interns a callee, or returns the id it already has.
	 *
	 * Keyed on identity -- a code address for a native callee, the
	 * NautilusFunctionDefinition pointer for an internal one -- never on a
	 * name. This is the single place the "which kind of callee is this?"
	 * question is answered; nothing downstream asks again.
	 */
	FunctionId internCallee(const CalleeDescriptor& descriptor);

	/**
	 * @brief Binds a traced body to an internal target minted earlier.
	 *
	 * A call to a NautilusFunction is traced before that function's own body
	 * is, so the id exists before the FunctionOperation does. This closes
	 * that window.
	 */
	void defineFunction(FunctionId id, FunctionOperation* functionOperation);

	[[nodiscard]] const FunctionTable& getFunctionTable() const {
		return functionTable;
	}

	/// The locations recorded by the last `IRLocationPass` run, or nullptr if
	/// it has not run. Set by that pass so a backend can consume the map the
	/// pass manager produced instead of re-rendering the graph itself; it
	/// describes this graph as it stood when the pass ran, so any later
	/// mutation invalidates it.
	[[nodiscard]] const std::shared_ptr<const IRLocationMap>& getLocationMap() const {
		return locationMap;
	}
	void setLocationMap(std::shared_ptr<const IRLocationMap> map) {
		locationMap = std::move(map);
	}
	/// The SSA-level NIR module of the same trace, set by the pipeline under `tracing.nirChain` for the `nirtbc`
	/// pseudo-backend (type-erased: the IR does not depend on the NIR library). Removed at the cut-over.
	[[nodiscard]] const std::shared_ptr<const void>& getNirModule() const {
		return nirModule;
	}
	void setNirModule(std::shared_ptr<const void> module) {
		nirModule = std::move(module);
	}
	/// The `link::ImportLink` of the NIR module (its import slots; 13-nir-spec.md §4.4.2), or null for a module without
	/// imports. Type-erased like the module: the IR does not depend on the link library. The graph keeps it alive for
	/// the compiles that read the slot addresses from it, tier 0 and the promotion alike.
	[[nodiscard]] const std::shared_ptr<const void>& getImportLink() const {
		return importLink;
	}
	void setImportLink(std::shared_ptr<const void> link) {
		importLink = std::move(link);
	}
	/// What `saveModule` and `explain()` need of the compile that made this graph (a `persist::Persistence`,
	/// type-erased like the module): the SSA module and the result of the eligibility scan (07 §5). Set by the NIR
	/// front end.
	[[nodiscard]] const std::shared_ptr<const void>& getPersistence() const {
		return persistence;
	}
	void setPersistence(std::shared_ptr<const void> info) {
		persistence = std::move(info);
	}
	[[nodiscard]] FunctionTable& getFunctionTableMut() {
		return functionTable;
	}

	/// Convenience accessor for the common case of resolving a call's target.
	[[nodiscard]] const FunctionTarget& getFunctionTarget(FunctionId id) const {
		return functionTable.get(id);
	}

	/**
	 * @brief The identifier a backend should emit @p functionOperation under.
	 *
	 * Always a valid identifier and unique across the module, unlike the
	 * function's own name -- which is whatever a user chose, or a demangled
	 * C++ signature. Definitions and their call sites both resolve through
	 * here, so they cannot disagree.
	 */
	[[nodiscard]] const std::string& getEmissionName(const FunctionOperation* functionOperation) const;

	/**
	 * @brief Gets all function operations in the IR graph
	 * @return Vector of function operations
	 */
	const std::vector<FunctionOperation*>& getFunctionOperations() const;

	/**
	 * @brief Gets a specific function operation by name in O(1) via an internal index.
	 * @param name The name of the function
	 * @return Pointer to the function operation if found, nullptr otherwise
	 */
	const FunctionOperation* getFunctionOperation(const std::string& name) const;

	/// Hands out the next region id for this module. Regions are numbered per module and
	/// never reused, so an id identifies one region() call site's IR scope unambiguously
	/// in a diagnostic that spans functions. Assignment happens once, during trace-to-IR
	/// conversion, which walks functions in a deterministic order.
	uint32_t nextRegionId() {
		return regionIdCounter++;
	}

	std::string toString() const;

	std::string toString(const IRPrintOptions& options) const;

	[[nodiscard]] const CompilationUnitID& getId() const;

	/// Returns the arena that backs every IR node in this graph.  Phases
	/// that mint new nodes (e.g. TraceToIRConversionPhase) allocate through
	/// this arena.
	[[nodiscard]] common::Arena& getArena() const {
		return *arena_;
	}

private:
	common::ArenaPool::Handle arena_;
	std::vector<FunctionOperation*> functionOperations;
	FunctionTable functionTable;
	// Name -> function pointer. The string_view is backed by the name field
	// owned by FunctionOperation, which is stable for the lifetime of the
	// graph (the FunctionOperation itself lives in the arena).
	std::unordered_map<std::string_view, FunctionOperation*> functionOperationsByName;
	const CompilationUnitID id;
	/// Next region id to hand out; see nextRegionId().
	uint32_t regionIdCounter = 0;
	std::shared_ptr<const IRLocationMap> locationMap;
	std::shared_ptr<const void> nirModule;
	std::shared_ptr<const void> importLink;
	std::shared_ptr<const void> persistence;
};

} // namespace nautilus::compiler::ir
