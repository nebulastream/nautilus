#pragma once

#include "nautilus/common/Arena.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/tracing/TracingInterface.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace nautilus::tracing::nirtrace {

class ModuleRecorder;

/**
 * @brief Records one function operation by operation, with control flow that opens and closes
 * (docs/plans/nautilus-0.4/09-c-api.md §1.1).
 *
 * This is the foundation of the C API: `If`, `While`, `For`, `Break`, `Continue` and `Return` of
 * `nautilus/control_flow.hpp` without the callable that they run. The operations go through a `NirTracer` whose control
 * flow is explicit, as a C++ function with those constructs is: one pass, no snapshot, no frame walk, no replay. The
 * constructs emit the same records as the C++ ones.
 *
 * The recorder does not check its caller: types, scopes and the nesting of the constructs are the C API's to verify.
 * Operations made where control flow cannot get to are dropped (`reachable`).
 */
class FunctionRecorder {
public:
	FunctionRecorder(NirTracer& session, nir::Module& module, common::Arena& arena, const engine::Options& options,
	                 std::span<const Type> parameters);

	/// The straight-line operations. A reference that one of them returns is valid until the next call.
	[[nodiscard]] TracingInterface& operations() {
		return tracer_;
	}
	[[nodiscard]] TypedValueRef parameter(uint32_t index) const {
		return parameters_[index];
	}
	/// Whether control flow gets to the next operation.
	[[nodiscard]] bool reachable() const {
		return !tracer_.paused_;
	}

	void beginIf(const TypedValueRef& condition, double probability = -1.0);
	void beginElse();
	void endIf();

	/// Opens the condition part of a loop, which runs before every iteration.
	void beginLoop();
	/// Records @p attributes (13 §4.3.1) with the header of the innermost open loop, in any of its parts. Returns false
	/// if no loop is open.
	bool setLoopAttributes(uint32_t attributes);
	/// Ends the condition part and opens the body.
	void loopWhile(const TypedValueRef& condition, double probability = -1.0);
	/// Ends the body and opens the step, which runs after the body and on `continueLoop`.
	void loopStep();
	void endLoop();
	/// Leaves the innermost open loop, or starts its next iteration; it must be in its body.
	void breakLoop();
	void continueLoop();

	/// Returns @p value, or nothing if its type is `v`.
	void ret(const TypedValueRef& value);

private:
	friend class ModuleRecorder;

	struct Construct {
		enum class Part : uint8_t { Then, Else, LoopHeader, LoopBody, LoopStep };
		Part part;
		/// Whether control flow gets to the construct. One that it does not get to has no blocks.
		bool live;
		uint32_t exitBlock = 0;
		/// The else arm of an `if`, the step of a loop.
		uint32_t secondBlock = 0;
		uint32_t headerBlock = 0;
	};
	FlatTrace& trace() {
		return trace_;
	}
	/// Jumps to @p target if the current place is reachable.
	void leaveTo(uint32_t target);
	/// Continues in @p block, which is unreachable if nothing jumps to it.
	void enter(uint32_t block);
	Construct& innermostLoop();
	/// Closes the innermost construct: what follows it runs in its exit block.
	void close();

	FlatTrace trace_;
	TagRecorder tagRecorder_;
	PathExplorer explorer_;
	NirTracer tracer_;
	std::vector<TypedValueRef> parameters_;
	std::vector<Construct> open_;
	/// A call of a function of the module, and where its extra words say what happens if the callee throws.
	struct InternalCall {
		uint32_t callee;
		uint32_t unwindWord;
	};
	std::vector<InternalCall> calls_;
	/// Whether something other than a checked division or a call of a function of the module may throw in it.
	bool mayThrow_ = false;
};

/// Native code or data: an address in this process, or, if it is null, the name that the resolver of the engine finds.
struct NativeSymbol {
	const void* address = nullptr;
	std::string_view name;
};

/**
 * @brief Records the functions of a module with a `FunctionRecorder` each and writes them out as one pre-SSA module,
 * which compiles like a traced one.
 *
 * The functions may be recorded interleaved and call each other before they are recorded. Not thread-safe, but not
 * bound to a thread either.
 */
class ModuleRecorder {
public:
	ModuleRecorder();
	~ModuleRecorder();
	ModuleRecorder(const ModuleRecorder&) = delete;
	ModuleRecorder& operator=(const ModuleRecorder&) = delete;

	/// Declares function @p name, unique in the module, and starts recording it.
	FunctionRecorder& addFunction(const std::string& name, std::span<const Type> parameters, bool exported);
	/// Records a call of @p callee, a function of this module, into @p caller.
	TypedValueRef call(FunctionRecorder& caller, const FunctionRecorder& callee, Type resultType,
	                   const std::vector<TypedValueRef>& arguments);

	/// Records the address of @p callee, a function of this module.
	TypedValueRef functionAddress(FunctionRecorder& function, const FunctionRecorder& callee);

	/// Records a call of a native function. @p captureThunk calls it and captures what it throws
	/// (`compiler::captureThrowingCall`); without one the function must not throw.
	TypedValueRef callNative(FunctionRecorder& caller, const NativeSymbol& target,
	                         const std::optional<NativeSymbol>& captureThunk, Type resultType,
	                         const std::vector<TypedValueRef>& arguments);
	/// Records a call of an exported function of the module @p moduleName. With @p noThrow, linking checks that the
	/// function cannot throw.
	TypedValueRef callImported(FunctionRecorder& caller, std::string_view moduleName, std::string_view functionName,
	                           Type resultType, const std::vector<TypedValueRef>& arguments, bool noThrow);
	/// Lists a function of another module as an import without calling it: linking checks its signature.
	void requireImport(FunctionRecorder& caller, std::string_view moduleName, std::string_view functionName,
	                   Type resultType, const std::vector<TypedValueRef>& arguments);
	/// Records a call of intrinsic @p id of the extension registry, whose signature the arguments must have.
	TypedValueRef callIntrinsic(FunctionRecorder& caller, uint32_t id, Type resultType,
	                            const std::vector<TypedValueRef>& arguments);
	/// The address that the resolver of the engine finds for @p name.
	TypedValueRef symbol(FunctionRecorder& function, std::string_view name);

	/// Gives the module a name, by which other modules import its functions.
	void setModuleName(std::string_view name);

	/// Writes the module out. Every construct must be closed and every reachable path must have returned. The recorder
	/// is spent afterwards.
	[[nodiscard]] nir::Module finish();

private:
	struct Entry {
		std::string name;
		bool exported;
		FunctionRecorder recorder;
		Entry(std::string name, bool exported, NirTracer& session, nir::Module& module, common::Arena& arena,
		      const engine::Options& options, std::span<const Type> parameters)
		    : name(std::move(name)), exported(exported), recorder(session, module, arena, options, parameters) {
		}
	};
	/// Records a call of @p callee. One that @p mayThrow names @p captureThunk, or NONE if it needs none.
	TypedValueRef recordCall(FunctionRecorder& caller, uint32_t callee, bool mayThrow, uint32_t captureThunk,
	                         Type resultType, const std::vector<TypedValueRef>& arguments);
	/// Finds the functions that no exception leaves and says so in the calls of them.
	void inferNoUnwind();

	common::Arena arena_;
	engine::Options options_;
	/// Holds what the functions share: the module, its callees and the counters.
	NirTracer session_;
	std::deque<Entry> functions_;
	std::unordered_map<const FunctionRecorder*, uint32_t> indexOf_;
};

} // namespace nautilus::tracing::nirtrace
