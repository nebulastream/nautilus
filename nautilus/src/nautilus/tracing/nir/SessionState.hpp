#pragma once

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include <array>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nautilus::tracing::nirtrace {

namespace nir = ::nautilus::nir;

/// What the functions of a module share while they are recorded: by a tracing session, or by a `ModuleRecorder`.
struct NirTracer::SessionState {
	nir::Module module;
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
	std::string currentFunctionName;
	SourceLocation currentFunctionLocation;
	uint32_t entryIndex = nir::NONE;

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

	/// Whether the debug sections are recorded (D14): `debug`, `perf` or `perf.sample`. Off, a trace pays nothing.
	bool debugInfo = false;
	/// Writes the debug data of the function just emitted: its location, its region table and the region of every
	/// instruction (the region of the block it is in), and the call stack of every instruction if they are recorded.
	/// `hoisted` flags the records whose declaration moved to the entry block; empty if none did.
	void emitDebugData(uint32_t index, const FlatTrace& trace, const std::vector<uint32_t>& order,
	                   std::span<const uint8_t> hoisted);

	/// With `tracing.sourceLocations`: the distinct call stacks of the operations, innermost frame first, and the one
	/// of each record of the function that is written out.
	bool sourceLocations = false;
	std::vector<std::vector<TagAddress>> sourceStacks;
	std::vector<uint32_t> stackOfRecord;
	void noteSourceStacks(const FlatTrace& trace, const std::vector<const Tag*>& operationTags);

	/// Gives the callees of internal functions the signatures and attributes their functions ended up with.
	void finish();
};

} // namespace nautilus::tracing::nirtrace
