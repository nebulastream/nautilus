#include "LLVMInliningUtils.hpp"
#include "fmt/format.h"
#include "nautilus/inline.hpp"
#include "llvm/ADT/StringSet.h"
#include "llvm/IR/DebugInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/Linker/Linker.h"
#include <algorithm>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Support/FileCollector.h>
#include <llvm/Support/xxhash.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
void dropTargetFeature(llvm::Function& func, llvm::StringRef feature) {
	if (!func.hasFnAttribute("target-features")) {
		return;
	}
	llvm::SmallVector<llvm::StringRef> features;
	func.getFnAttribute("target-features").getValueAsString().split(features, ',', -1, false);
	std::string kept;
	for (auto f : features) {
		if (f != feature) {
			kept += (kept.empty() ? "" : ",") + f.str();
		}
	}
	func.addFnAttr("target-features", kept);
}
} // namespace

namespace nautilus::compiler::mlir {

void* hexToPtr(const llvm::StringRef& hexString) {
	if (hexString.starts_with("0x")) {
		uintptr_t addr;
		if (!hexString.getAsInteger(0, addr)) {
			return reinterpret_cast<void*>(addr);
		}
	}
	return nullptr;
}

std::string ptrToHex(const void* ptr) {
	return fmt::format("0x{:X}", reinterpret_cast<uintptr_t>(ptr));
}

// look up invoked function in the bitcode registry and retrieve if available
std::optional<std::unique_ptr<llvm::Module>>
loadBitcodeIfAvailable(void* fnPtr, llvm::LLVMContext& ctx, const std::unordered_map<std::string, void*>& symbolTable) {
	// look up the function pointer in the bitcode registry
	auto bitcodeStr = InlineFunctionRegistry::instance().getBitcode(fnPtr);
	if (!bitcodeStr.has_value()) {
		return std::nullopt; // function not found in registry, cant inline
	}

	// deserialize bitcode module
	auto buffer = llvm::MemoryBuffer::getMemBuffer(llvm::StringRef(bitcodeStr->data(), bitcodeStr->size()), "", false);
	llvm::Expected<std::unique_ptr<llvm::Module>> moduleOrErr = llvm::parseBitcodeFile(buffer->getMemBufferRef(), ctx);
	if (!moduleOrErr) {
		logAllUnhandledErrors(moduleOrErr.takeError(), llvm::errs(), "Bitcode parse error: ");
		return std::nullopt; // if deserialization fails, fall back to regular invocation
	}

	auto& inlineModule = **moduleOrErr;

	// rewrite names of function dependencies to runtime addresses for linkage + recursive inlining
	for (auto& func : inlineModule) {
		if (!func.isDeclaration() || func.isIntrinsic()) {
			continue;
		}
		auto it = symbolTable.find(func.getName().str());
		if (it == symbolTable.end()) {
			llvm::errs() << "Symbol registry error. Undefined function " << func.getName()
			             << " not contained in symbol registry.\n";
			return std::nullopt;
		}
		auto hexStr = ptrToHex(it->second);
		if (auto* existingFunc = inlineModule.getFunction(hexStr)) {
			func.replaceAllUsesWith(existingFunc);
			func.removeFromParent();
		} else {
			func.setName(hexStr);
		}
	}

	// same for external global variables
	for (auto& globalVar : inlineModule.globals()) {
		if (!globalVar.isDeclaration()) {
			continue;
		}
		auto it = symbolTable.find(globalVar.getName().str());
		if (it == symbolTable.end()) {
			llvm::errs() << "Symbol registry error. Global variable " << globalVar.getName()
			             << " not contained in symbol registry.\n";
			return std::nullopt;
		}
		auto hexStr = ptrToHex(it->second);
		if (auto* existingGV = inlineModule.getGlobalVariable(hexStr)) {
			globalVar.replaceAllUsesWith(existingGV);
			globalVar.removeFromParent();
		} else {
			globalVar.setName(hexStr);
		}
	}

	return std::optional(std::move(*moduleOrErr));
}

void fixFunctionNameConflicts(const llvm::Module& moduleToOptimize, llvm::Module& inlineModule) {
	/* inlining may introduce symbol conflicts that don't occur in the host program
	 * e.g. two internally linked functions from different source files with the same mangled name
	 * If that's the case, we need to update function names to avoid conflicts
	 * target functions that refer to the same host function are correctly deduplicated before using the function ptr
	 */
	// Snapshot the host module's function names once. Each subsequent rename
	// checks the set in O(1); with n `is_target` functions this replaces the
	// previous O(n * hostFnCount) scan.
	llvm::StringSet<> hostFunctionNames;
	for (const auto& func : moduleToOptimize) {
		hostFunctionNames.insert(func.getName());
	}

	for (auto& func1 : inlineModule) {
		if (!func1.hasFnAttribute("is_target")) {
			continue;
		}
		if (!hostFunctionNames.contains(func1.getName())) {
			continue;
		}
		auto originalName = func1.getName().str();
		for (int i = 0;; ++i) {
			auto newName = originalName + "_" + std::to_string(i);
			if (!hostFunctionNames.contains(newName)) {
				func1.setName(newName);
				break;
			}
		}
	}
}

// Safety cap for the fixed-point inlining loop below. Recursive inlining
// converges in practice well under this bound; if it doesn't, we prefer to
// emit a diagnostic and fall back to the partially-inlined state rather
// than hang the JIT.
constexpr int MAX_INLINE_ITERATIONS = 32;

void inlineFunctions(llvm::Module& moduleToOptimize) {
	// Snapshot the symbol table once per inlining call: the table is
	// populated by static initializers at program startup and by
	// `dlopen`-loaded shared object ctors; snapshotting avoids holding the
	// registry mutex across llvm::Linker and keeps repeated lookups cheap.
	const auto symbolTable = InlineFunctionRegistry::instance().getSymbolTable();

	// repeat until module wasnt modified during an iteration
	// this is key for recursive inlining, where inlinable candidates may appear later during processing
	std::unordered_map<void*, llvm::Function*> inlinedFunctions {};
	bool doAnotherIteration; // true if there could still be inlinable functions
	int iteration = 0;
	do {
		if (++iteration > MAX_INLINE_ITERATIONS) {
			llvm::errs() << "inlineFunctions: fixed-point iteration cap (" << MAX_INLINE_ITERATIONS
			             << ") reached; aborting further inlining\n";
			break;
		}
		doAnotherIteration = false;
		std::vector<llvm::Function*> functionListView;
		for (auto& F : moduleToOptimize) {
			functionListView.push_back(&F);
		}

		// iterate over all function calls in the LLVM module
		for (auto originalFunction : functionListView) {
			if (originalFunction->isIntrinsic() || !originalFunction->isDeclaration()) {
				continue;
			}

			// try to parse function name into a function pointer
			// (the name of an inlinable function will represent the runtime address of the function in hex notation)
			void* fnPtr = hexToPtr(originalFunction->getName());
			if (!fnPtr) {
				continue; // not a valid pointer, cant be inlined
			}

			// deduplicate functions that were previously retrieved already
			if (auto it = inlinedFunctions.find(fnPtr); it != inlinedFunctions.end()) {
				originalFunction->replaceAllUsesWith(it->second);
				originalFunction->removeFromParent();
				continue;
			}

			// try to load bitcode for the current function
			auto optInlineModule = loadBitcodeIfAvailable(fnPtr, moduleToOptimize.getContext(), symbolTable);
			if (!optInlineModule.has_value()) {
				continue;
			}
			auto inlineModule = std::move(optInlineModule.value());

			fixFunctionNameConflicts(moduleToOptimize, *inlineModule);

			// find the function counterpart inside the deserialized llvm module
			std::string inlinableFunctionFName;
			for (auto& func : *inlineModule) {
				if (!func.isDeclaration() && func.hasFnAttribute("is_target")) {
					inlinableFunctionFName = func.getName().str();
					break;
				}
			}

			// suppress some warnings
			inlineModule->setTargetTriple(moduleToOptimize.getTargetTriple());
			inlineModule->setDataLayout(moduleToOptimize.getDataLayout().getStringRepresentation());

			// On aarch64 Linux clang compiles with -moutline-atomics, which makes the backend lower atomics to calls
			// into libgcc helpers (e.g. __aarch64_ldadd8_acq_rel). Those are hidden symbols the JIT cannot resolve,
			// and the extra feature also blocks inlining into JIT functions. Let the JIT target emit inline atomics.
			for (auto& func : *inlineModule) {
				dropTargetFeature(func, "+outline-atomics");
			}

			if (moduleToOptimize.getFunction(inlinableFunctionFName) != nullptr) {
				// Should not happen if fixFunctionNameConflicts did its job,
				// but if it does we prefer to skip this candidate (falling
				// back to the non-inlined proxy-call path) rather than abort
				// the entire JIT compile by throwing out of this hook.
				llvm::errs() << "Inlining skipped: symbol '" << inlinableFunctionFName << "' doubly defined.\n";
				continue;
			}

			// link original module with the inline function module (merges two llvm modules)
			if (llvm::Linker::linkModules(moduleToOptimize, std::move(inlineModule))) {
				llvm::errs() << "Failed to link modules\n";
				continue;
			}

			// find the inlinable function in the original module after linking
			llvm::Function* inlinableFunction = nullptr;
			for (auto& func : moduleToOptimize) {
				if (!func.isDeclaration() && func.getName().str() == inlinableFunctionFName) {
					inlinableFunction = &func;
					break;
				}
			}
			if (inlinableFunction == nullptr) {
				llvm::errs() << "Failed to find inline function after linking modules'" << inlinableFunctionFName
				             << "'\n";
				continue;
			}

			// set function attributes for inlining
			inlinableFunction->addFnAttr(
			    llvm::Attribute::AlwaysInline); // TODO maybe use inline hint + tuned threshold instead
			inlinableFunction->removeFnAttr(llvm::Attribute::NoInline);
			inlinableFunction->removeFnAttr(llvm::Attribute::OptimizeNone);
			inlinedFunctions.insert({fnPtr, inlinableFunction});

			// replace uses of original function with inlinable version and give inlining instruction to optimizer
			originalFunction->replaceAllUsesWith(inlinableFunction);
			originalFunction->removeFromParent();
			doAnotherIteration = true;
		}
	} while (doAnotherIteration);

	StripDebugInfo(moduleToOptimize); // suppress more warnings from function cloning
}

namespace {

// The bitcode registered for `fnPtr` as text that two builds of unchanged source agree on, and the addresses of what
// it declares.
std::optional<std::string> stableText(void* fnPtr, const std::unordered_map<std::string, void*>& symbolTable,
                                      std::vector<void*>& declared) {
	auto bitcode = InlineFunctionRegistry::instance().getBitcode(fnPtr);
	if (!bitcode.has_value()) {
		return std::nullopt;
	}
	llvm::LLVMContext context;
	auto buffer = llvm::MemoryBuffer::getMemBuffer(llvm::StringRef(bitcode->data(), bitcode->size()), "", false);
	auto moduleOrErr = llvm::parseBitcodeFile(buffer->getMemBufferRef(), context);
	if (!moduleOrErr) {
		// not consumeError: its handler is a template that needs the typeinfo of LLVM's error classes, which a
		// build of LLVM without RTTI does not have
		llvm::logAllUnhandledErrors(moduleOrErr.takeError(), llvm::nulls(), "");
		return std::nullopt;
	}
	auto& module = **moduleOrErr;
	llvm::StripDebugInfo(module);
	module.setModuleIdentifier("");
	module.setSourceFileName("");
	for (auto& func : module) {
		if (func.isDeclaration() && !func.isIntrinsic()) {
			if (auto it = symbolTable.find(func.getName().str()); it != symbolTable.end()) {
				declared.push_back(it->second);
			}
		}
	}
	std::string text;
	llvm::raw_string_ostream stream(text);
	module.print(stream, nullptr);
	return text;
}

} // namespace

std::optional<std::string> inlineIdentity(void* fnPtr) {
	auto& registry = InlineFunctionRegistry::instance();
	if (!registry.containsFunctionBitcode(fnPtr)) {
		return std::nullopt;
	}
	// One parse per function and state of the registry: a shared object that is loaded later may register bitcode
	// for something an earlier function calls.
	static std::mutex mutex;
	static uint64_t generation = 0;
	static std::unordered_map<void*, std::string> known;
	const auto current = registry.generation();
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (generation != current) {
			known.clear();
			generation = current;
		}
		if (auto it = known.find(fnPtr); it != known.end()) {
			return it->second;
		}
	}
	const auto symbolTable = registry.getSymbolTable();
	std::vector<std::string> hashes;
	std::unordered_set<void*> seen {fnPtr};
	std::vector<void*> pending {fnPtr};
	while (!pending.empty()) {
		auto* next = pending.back();
		pending.pop_back();
		std::vector<void*> declared;
		auto text = stableText(next, symbolTable, declared);
		if (!text.has_value()) {
			continue; // called, not inlined
		}
		const auto hash =
		    llvm::xxh3_128bits(llvm::ArrayRef(reinterpret_cast<const uint8_t*>(text->data()), text->size()));
		hashes.push_back(fmt::format("{:016x}{:016x}", hash.high64, hash.low64));
		for (auto* address : declared) {
			if (seen.insert(address).second) {
				pending.push_back(address);
			}
		}
	}
	if (hashes.empty()) {
		return std::nullopt;
	}
	// the function itself first: two functions that reach the same set are still two
	std::sort(hashes.begin() + 1, hashes.end());
	std::string all;
	for (const auto& hash : hashes) {
		all += hash;
	}
	const auto hash = llvm::xxh3_128bits(llvm::ArrayRef(reinterpret_cast<const uint8_t*>(all.data()), all.size()));
	auto identity = fmt::format("{:016x}{:016x}", hash.high64, hash.low64);
	std::lock_guard<std::mutex> lock(mutex);
	if (generation == current) {
		known.emplace(fnPtr, identity);
	}
	return identity;
}
} // namespace nautilus::compiler::mlir
