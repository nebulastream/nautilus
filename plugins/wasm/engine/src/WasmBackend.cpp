// The backend `wasm`: WebAssembly from NIR, for a program that is WebAssembly itself. The lowering is that of the
// plugin (WasmLowering.hpp). The binary shares the memory, the stack and the function table of this program, so its
// functions are functions of this program: C++ calls them through a function pointer, they call C++ without a detour
// through JavaScript, and exceptions pass through them. JavaScript is needed to compile and instantiate the binary
// only.

#include "IfConversion.hpp"
#include "LoopFunctions.hpp"
#include "WasmLowering.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#ifdef NAUTILUS_WASM_VECTORS
#include "vector/VectorOps.hpp"
#endif
#include <algorithm>
#include <any>
#include <chrono>
#include <emscripten.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Addresses cross the border to JavaScript as doubles, which are exact for every address of a memory; as i64 they would
// be BigInts.

// clang-format off
EM_JS_DEPS(nautilus_wasm_backend, "$getWasmTableEntry,$setWasmTableEntry,$getEmptyTableSlot,$freeTableIndexes,$addFunction,$stringToUTF8,$UTF8ToString")

EM_JS(double, nautilus_wasm_reserve_function, (), {
	return Number(getEmptyTableSlot());
})

// Whether the memory and the function table take 64-bit addresses. A program that is linked with -sMEMORY64=2 has 64-bit
// pointers in a 32-bit memory.
EM_JS(int, nautilus_wasm_has_memory64, (), {
	return typeof wasmTable.length === "bigint" ? 1 : 0;
})

EM_JS(void, nautilus_wasm_release_function, (double index), {
	functionsInTableMap?.delete(getWasmTableEntry(index));
	setWasmTableEntry(index, null);
	freeTableIndexes.push(index);
})

// Puts function i of the binary into the element functions[i] of the table. Returns what went wrong, and
// writes the message: 1 if the engine does not take the binary, 2 if the binary does not fit its imports.
EM_JS(int, nautilus_wasm_instantiate, (double code, double size, double functions, double count, double message, int messageSize), {
	try {
		const imports = {
			env: { memory: wasmMemory, __stack_pointer: ___stack_pointer, __indirect_function_table: wasmTable },
			// a function by its index
			table: new Proxy({}, { get: (_, index) => getWasmTableEntry(Number(index)) }),
		};
		const module = new WebAssembly.Module(HEAPU8.subarray(code, code + size));
		const { exports } = new WebAssembly.Instance(module, imports);
		for (let i = 0; i < count; i++) {
			setWasmTableEntry(Number(HEAPU64[functions / 8 + i]), exports[i]);
		}
		return 0;
	} catch (error) {
		stringToUTF8(error.message, message, messageSize);
		return error instanceof WebAssembly.CompileError ? 1 : 2;
	}
})

// Calls element `target` of the table. JavaScript can do that with a signature that is known only at run time, C++ cannot.
// The values are in slots of eight bytes, and their types are the letters of Emscripten.
EM_JS(void, nautilus_wasm_call, (double target, double signature, double slots, double result), {
	const [resultType, ...types] = UTF8ToString(signature);
	const views = () => ({i: [HEAP32, 4], j: [HEAP64, 8], f: [HEAPF32, 4], d: [HEAPF64, 8]});
	const args = types.map((type, i) => {
		const [view, size] = views()[type];
		return view[(slots + i * 8) / size];
	});
	const value = getWasmTableEntry(target)(...args);
	if (resultType !== "v") {
		const [view, size] = views()[resultType]; // the call may have grown the memory
		view[result / size] = value;
	}
})
// clang-format on

/// `__builtin_return_address()`, which the core asks for when it begins to record a function. That of Emscripten makes
/// a stack trace in JavaScript, a third of the time that a small function takes to compile. Null means that there is
/// none.
extern "C" void* emscripten_return_address(int /*level*/) {
	return nullptr;
}

namespace nautilus::compiler::wasm { namespace {

using nautilus::wasm::detail::HostProcess;

/// What a store that is computed although its condition does not hold writes to.
uint64_t scratch = 0;

double toJs(const void* pointer) {
	return static_cast<double>(reinterpret_cast<uintptr_t>(pointer));
}

/// Elements of the function table, which are the addresses of the compiled functions.
class TableEntries {
public:
	explicit TableEntries(size_t count) {
		indices_.reserve(count);
		for (size_t i = 0; i < count; ++i) {
			indices_.push_back(static_cast<uint64_t>(nautilus_wasm_reserve_function()));
		}
	}
	TableEntries(const TableEntries&) = delete;
	TableEntries& operator=(const TableEntries&) = delete;
	~TableEntries() {
		for (const auto index : indices_) {
			nautilus_wasm_release_function(static_cast<double>(index));
		}
	}
	[[nodiscard]] void* address(size_t i) const {
		return reinterpret_cast<void*>(static_cast<uintptr_t>(indices_.at(i)));
	}
	/// Compiles `binary` and puts its functions into the elements.
	void instantiate(const std::vector<uint8_t>& binary) const {
		char message[512];
		const int error =
		    nautilus_wasm_instantiate(toJs(binary.data()), static_cast<double>(binary.size()), toJs(indices_.data()),
		                              static_cast<double>(indices_.size()), toJs(message), sizeof(message));
		if (error == 1) {
			// the binary is valid, so it uses something that this engine does not have
			throw NotImplementedException(std::string("wasm: this WebAssembly engine cannot compile the module: ") +
			                              message);
		}
		if (error != 0) {
			throw RuntimeException(std::string("wasm: the module does not fit the functions that it calls: ") +
			                       message);
		}
	}

private:
	std::vector<uint64_t> indices_;
};

char wasmLetter(nir::TypeId type) {
	switch (type) {
	case nir::TypeId::Void:
		return 'v';
	case nir::TypeId::Bool:
	case nir::TypeId::I8:
	case nir::TypeId::I16:
	case nir::TypeId::I32:
		return 'i';
	case nir::TypeId::I64:
	case nir::TypeId::Ptr:
		return 'j';
	case nir::TypeId::F32:
		return 'f';
	case nir::TypeId::F64:
		return 'd';
	default:
		throw NotImplementedException("wasm: a call from the host with a value of an extension type");
	}
}

/// Calls element @p target of the function table with the raw slots of the arguments, a narrow integer extended the way
/// its type word says.
uint64_t callThroughSignature(const void* target, const nir::Module& module, const nir::SignatureRecord& signature,
                              std::vector<uint64_t> args) {
	std::string types {wasmLetter(nir::typeOf(signature.result))};
	for (uint32_t i = 0; i < signature.paramCount; ++i) {
		const auto word = module.paramType(signature, i);
		const bool isUnsigned = nir::extKindOf(word) == nir::ExtKind::Zext;
		types += wasmLetter(nir::typeOf(word));
		auto& slot = args[i];
		switch (nir::typeOf(word)) {
		case nir::TypeId::Bool:
			slot = slot != 0;
			break;
		case nir::TypeId::I8:
			slot = isUnsigned ? static_cast<uint8_t>(slot) : static_cast<uint64_t>(static_cast<int8_t>(slot));
			break;
		case nir::TypeId::I16:
			slot = isUnsigned ? static_cast<uint16_t>(slot) : static_cast<uint64_t>(static_cast<int16_t>(slot));
			break;
		default:
			break;
		}
	}
	uint64_t result = 0;
	nautilus_wasm_call(toJs(target), toJs(types.c_str()), toJs(args.data()), toJs(&result));
	switch (nir::typeOf(signature.result)) {
	case nir::TypeId::I8:
		return static_cast<uint8_t>(result);
	case nir::TypeId::I16:
		return static_cast<uint16_t>(result);
	default:
		return result;
	}
}

/// A function for those who know its signature only at run time.
class WasmInvocable : public Executable::GenericInvocable {
public:
	WasmInvocable(const nir::Module& module, const nir::SignatureRecord& signature, const void* target)
	    : module_(module), signature_(signature), target_(target) {
	}
	std::any invokeGeneric(const std::vector<std::any>&) override {
		throw NotImplementedException("wasm: a call with boxed arguments");
	}
	bool invokeRaw(const uint64_t* args, size_t argCount, uint64_t* result) override {
		*result = callThroughSignature(target_, module_, signature_, {args, args + argCount});
		return true;
	}

private:
	const nir::Module& module_;
	const nir::SignatureRecord& signature_;
	const void* target_;
};

class WasmExecutable : public Executable {
public:
	WasmExecutable(std::shared_ptr<const nir::Module> module, std::unique_ptr<TableEntries> entries)
	    : module_(std::move(module)), entries_(std::move(entries)) {
		for (uint32_t f = 0; f < module_->functions.size(); ++f) {
			functions_.emplace(module_->name(module_->functions[f].nameId), entries_->address(f));
		}
	}

	[[nodiscard]] void* getInvocableFunctionPtr(const std::string& member) override {
		const auto it = functions_.find(member);
		if (it == functions_.end()) {
			throw RuntimeException("wasm: no code for function \"" + member + "\"");
		}
		return it->second;
	}
	bool hasInvocableFunctionPtr() override {
		return true;
	}
	std::unique_ptr<GenericInvocable> getGenericInvocable(const std::string& member) override {
		const auto function = std::ranges::find_if(
		    module_->functions, [&](const auto& candidate) { return module_->name(candidate.nameId) == member; });
		return std::make_unique<WasmInvocable>(*module_, module_->signatures[function->signature],
		                                       getInvocableFunctionPtr(member));
	}

private:
	std::shared_ptr<const nir::Module> module_; ///< the code points to its data objects
	std::unique_ptr<TableEntries> entries_;
	std::unordered_map<std::string, void*> functions_;
};

HostProcess processFor(const nir::Module& module, const nirbackend::HostEnvironment& host,
                       const TableEntries& entries) {
	HostProcess process;
	process.pointer = [&](uint32_t index) {
		return nirbackend::resolvePointer(module, index, host);
	};
	process.binding = [&](uint32_t index) {
		const void* address = host.bindingAddress ? host.bindingAddress(module, index) : nullptr;
		if (address == nullptr) {
			throw RuntimeException("wasm: the host supplies no address for binding #b" + std::to_string(index));
		}
		return address;
	};
	process.intrinsic = [&](uint32_t callee) -> const void* {
		const auto* info = nir::intrinsicOf(module, module.callees.at(callee));
		if (info == nullptr) {
			throw RuntimeException("wasm: an intrinsic callee that is not registered");
		}
		return info->fallback;
	};
	process.function = [&](uint32_t index) {
		return entries.address(index);
	};
	process.import = [&](uint32_t index) {
		if (host.imports == nullptr) {
			throw RuntimeException("wasm: the module calls an imported function but was not linked");
		}
		return HostProcess::ImportSlot {host.imports->address(index), host.imports->frameThunk(index)};
	};
	process.throwArith = reinterpret_cast<const void*>(&nirbackend::nautilus_rt_throw_arith);
	process.fmod = reinterpret_cast<const void*>(&nirbackend::nautilus_rt_fmod_f64);
	process.packTable = nautilus::wasm::detail::PACK_TABLE.data();
	return process;
}

class WasmNirBackend : public nirbackend::NirBackend {
public:
	std::unique_ptr<Executable> compile(std::shared_ptr<const nir::Module> module,
	                                    const nirbackend::CompileContext& context) const override {
		const auto start = std::chrono::steady_clock::now();
		module = nirbackend::legalizeExtensions(std::move(module), context, &nautilus::wasm::detail::extensionTarget);
		if (context.cancellation != nullptr && context.cancellation->cancelled()) {
			return nullptr;
		}
		if (auto converted = nautilus::wasm::detail::convertIfs(*module, {.readableNull = true, .scratch = &scratch})) {
			module = std::make_shared<const nir::Module>(std::move(*converted));
		}
		if (auto outlined = nautilus::wasm::detail::outlineLoops(*module)) {
			module = std::make_shared<const nir::Module>(std::move(*outlined));
		}
		for (uint32_t f = 0; f < module->functions.size(); ++f) {
			nirbackend::checkStackSlots(module->functionAllocas(f), "wasm");
		}

		// the addresses of the functions are constants of the code, so they exist before it
		auto entries = std::make_unique<TableEntries>(module->functions.size());
		const auto process = processFor(*module, context.host, *entries);
		nautilus::wasm::Options options;
		options.memory64 = nautilus_wasm_has_memory64() != 0;
		options.importMemory = true;
		options.interfaceSection = false;
		nautilus::wasm::Module binary;
		try {
			binary = nautilus::wasm::detail::lower(*module, options, &process);
		} catch (const nautilus::wasm::WasmError& e) {
			throw NotImplementedException(e.what());
		}
		if (context.statistics != nullptr) {
			context.statistics->recordTimingMs("wasm.lowering.ms", start);
			context.statistics->set("wasm.codeSize.bytes", static_cast<int64_t>(binary.bytes.size()));
		}

		const auto instantiation = std::chrono::steady_clock::now();
		entries->instantiate(binary.bytes);
		if (context.statistics != nullptr) {
			context.statistics->recordTimingMs("wasm.instantiation.ms", instantiation);
			context.statistics->recordTimingMs("backend.totalMs", start);
		}
		return std::make_unique<WasmExecutable>(std::move(module), std::move(entries));
	}
};

class WasmBackend : public CompilationBackend {
public:
	std::unique_ptr<Executable> compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
	                                    const engine::Options& options, CompilationStatistics* statistics,
	                                    const nirbackend::CancellationToken* cancellation) const override {
		return WasmNirBackend().compile(unit.module, {dumpHandler, options, statistics, cancellation,
		                                              nirbackend::hostEnvironmentFor(unit.importLink.get(), options)});
	}
};

/// This file is linked as an object, so that the backend is there in every program with it.
[[maybe_unused]] const bool registered = [] {
	CompilationBackendRegistry::getInstance()->registerBackend("wasm", std::make_unique<WasmBackend>());
	nirbackend::NirBackendRegistry::instance().registerBackend("wasm", std::make_unique<WasmNirBackend>());
#ifdef NAUTILUS_WASM_VECTORS
	simd::registerVectorExtensions();
#endif
	return true;
}();

}} // namespace nautilus::compiler::wasm
