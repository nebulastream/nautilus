#include "LLVMInliningUtils.hpp"
#include "fmt/format.h"
#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"
#include "nautilus/inline.hpp"
#include <algorithm>
#include <llvm/ADT/STLExtras.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/DebugInfo.h>
#include <llvm/IR/Module.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Support/xxhash.h>
#include <llvm/Transforms/IPO/AlwaysInliner.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <memory>
#include <mutex>
#include <stdexcept>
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

namespace {

using SymbolTable = std::unordered_map<std::string, void*>;

// Names every global in `globals` that the application defines by its runtime address: the inliner and the JIT find it
// by that name. Returns false if one is not registered.
template <class Globals>
bool nameByAddress(Globals&& globals, const SymbolTable& symbolTable) {
	for (auto& global : llvm::make_early_inc_range(globals)) {
		if (!global.isDeclarationForLinker() || global.getName().starts_with("llvm.")) {
			continue;
		}
		auto it = symbolTable.find(global.getName().str());
		if (it == symbolTable.end()) {
			llvm::errs() << "Symbol registry error. " << global.getName() << " not contained in symbol registry.\n";
			return false;
		}
		auto hexStr = ptrToHex(it->second);
		if (auto* existing = global.getParent()->getNamedValue(hexStr)) {
			global.replaceAllUsesWith(existing);
			global.eraseFromParent();
		} else {
			global.setName(hexStr);
		}
	}
	return true;
}

// The attribute with the name that a function has in the application. While functions are put together, each has the
// name of its address: LLVM then links a call to the body, and two functions of the same name do not collide.
constexpr const char* ORIGINAL_NAME = "nautilus-inline-name";

// The attribute with the name of a library function, which the pass gives its declaration.
constexpr const char* LIBRARY_NAME = "nautilus-library-name";

// The module registered for `fnPtr`: the definition of that function and declarations of what it refers to. Null if
// there is none or it cannot be used; calls of the function then stay calls.
std::unique_ptr<llvm::Module> loadRegistered(void* fnPtr, llvm::LLVMContext& context, const SymbolTable& symbolTable) {
	const auto bitcode = InlineFunctionRegistry::instance().getBitcode(fnPtr);
	if (!bitcode.has_value()) {
		return nullptr;
	}
	auto parsed = llvm::parseBitcodeFile(llvm::MemoryBufferRef(*bitcode, ""), context);
	if (!parsed) {
		llvm::logAllUnhandledErrors(parsed.takeError(), llvm::errs(), "Bitcode parse error: ");
		return nullptr;
	}
	auto module = std::move(*parsed);
	auto target = llvm::find_if(*module, [](const llvm::Function& function) {
		return !function.isDeclaration() && function.hasFnAttribute("is_target");
	});
	if (target == module->end()) {
		return nullptr;
	}
	target->addFnAttr(ORIGINAL_NAME, target->getName());
	target->setName(ptrToHex(fnPtr));
	target->setComdat(nullptr);
	target->setVisibility(llvm::GlobalValue::DefaultVisibility);
	target->addFnAttr(llvm::Attribute::AlwaysInline); // TODO maybe use inline hint + tuned threshold instead
	target->removeFnAttr(llvm::Attribute::NoInline);
	target->removeFnAttr(llvm::Attribute::OptimizeNone);
	if (!nameByAddress(module->functions(), symbolTable) || !nameByAddress(module->globals(), symbolTable)) {
		return nullptr;
	}
	// On aarch64 Linux clang compiles with -moutline-atomics, which makes the backend lower atomics to calls
	// into libgcc helpers (e.g. __aarch64_ldadd8_acq_rel). Those are hidden symbols the JIT cannot resolve,
	// and the extra feature also blocks inlining into JIT functions. Let the JIT target emit inline atomics.
	for (auto& function : *module) {
		dropTargetFeature(function, "+outline-atomics");
	}
	llvm::StripDebugInfo(*module);
	// What the translation unit says about itself, and what it asks of the static linker. The flags are those of its
	// own code: merged into the module of the JIT, they would change the code model or conflict with those of another
	// one.
	for (const char* name : {"llvm.ident", "llvm.linker.options", "llvm.dependent-libraries", "llvm.module.flags"}) {
		if (auto* metadata = module->getNamedMetadata(name)) {
			metadata->eraseFromParent();
		}
	}
	return module;
}

// Ends the assembly for one function: nothing outside of its module uses it. LLVM drops it as soon as its last call is
// inlined, and neither optimizes it any further nor generates code for it.
void makeInternal(llvm::Function& function) {
	function.setLinkage(llvm::GlobalValue::InternalLinkage);
	function.setName(function.getFnAttribute(ORIGINAL_NAME).getValueAsString());
	function.removeFnAttr(ORIGINAL_NAME);
}

// The addresses that name the functions which `module` only declares.
std::vector<void*> declaredAddresses(const llvm::Module& module) {
	std::vector<void*> result;
	for (const auto& function : module) {
		if (!function.isDeclaration() || function.isIntrinsic()) {
			continue;
		}
		if (void* address = hexToPtr(function.getName())) {
			result.push_back(address);
		}
	}
	return result;
}

// Gives the library functions that spliced code calls their own names, by which LLVM knows what they do: it removes an
// allocation that nothing uses, and compares a few bytes without a call. This is done last. While functions are put
// together, a name could be that of a function of the traced program.
void nameLibraryFunctions(llvm::Module& module) {
	for (auto& function : module) {
		if (!function.isDeclaration() || !function.hasFnAttribute(LIBRARY_NAME)) {
			continue;
		}
		const auto name = function.getFnAttribute(LIBRARY_NAME).getValueAsString().str();
		// The JIT and a stored payload look the name up. The application may have bound its call to something else.
		if (module.getNamedValue(name) == nullptr && systemSymbolAddress(name) == hexToPtr(function.getName())) {
			function.setName(name);
		}
	}
}

// LLVM does not inline a function into one with another personality. Generated code reaches the personality of C++
// under a name of its own; the spliced functions take that one if the module has it.
void sharePersonality(llvm::Module& module) {
	const auto usesCxxPersonality = [](const llvm::Function& function) {
		const auto* personality = llvm::dyn_cast<llvm::Function>(function.getPersonalityFn()->stripPointerCasts());
		return personality != nullptr &&
		       personality->getFnAttribute(LIBRARY_NAME).getValueAsString() == "__gxx_personality_v0";
	};
	llvm::Constant* generated = nullptr;
	for (const auto& function : module) {
		if (function.hasPersonalityFn() && !function.hasFnAttribute("is_target")) {
			generated = function.getPersonalityFn();
			break;
		}
	}
	if (generated == nullptr) {
		return;
	}
	for (auto& function : module) {
		if (function.hasPersonalityFn() && function.hasFnAttribute("is_target") && usesCxxPersonality(function)) {
			function.setPersonalityFn(generated);
		}
	}
}

// Inlines the calls of the functions that `module` defines and drops those that are not used any more.
void inlineCalls(llvm::Module& module) {
	llvm::LoopAnalysisManager loopAnalyses;
	llvm::FunctionAnalysisManager functionAnalyses;
	llvm::CGSCCAnalysisManager cgsccAnalyses;
	llvm::ModuleAnalysisManager moduleAnalyses;
	// a file system of its own, see runLLVMPasses in LLVMIROptimizer.cpp
	llvm::PassBuilder passBuilder(nullptr, llvm::PipelineTuningOptions(), std::nullopt, nullptr,
	                              llvm::vfs::createPhysicalFileSystem());
	passBuilder.registerModuleAnalyses(moduleAnalyses);
	passBuilder.registerCGSCCAnalyses(cgsccAnalyses);
	passBuilder.registerFunctionAnalyses(functionAnalyses);
	passBuilder.registerLoopAnalyses(loopAnalyses);
	passBuilder.crossRegisterProxies(loopAnalyses, functionAnalyses, cgsccAnalyses, moduleAnalyses);
	llvm::ModulePassManager passes;
	passes.addPass(llvm::AlwaysInlinerPass());
	passes.addPass(llvm::GlobalDCEPass());
	passes.run(module, moduleAnalyses);
}

// The function at `fnPtr` with everything inlined that it calls and that has bitcode, directly or through other
// functions. Null if the function has no usable bitcode.
std::unique_ptr<llvm::Module> assemble(void* fnPtr, llvm::LLVMContext& context, const SymbolTable& symbolTable) {
	auto module = loadRegistered(fnPtr, context, symbolTable);
	if (module == nullptr) {
		return nullptr;
	}
	// A module that is linked may declare functions that no other one did. Every address is loaded once, so this ends
	// also for functions that call each other.
	std::unordered_set<void*> seen {fnPtr};
	for (bool changed = true; changed;) {
		changed = false;
		for (void* address : declaredAddresses(*module)) {
			if (!seen.insert(address).second) {
				continue;
			}
			if (auto callee = loadRegistered(address, context, symbolTable)) {
				if (llvm::Linker::linkModules(*module, std::move(callee))) {
					llvm::errs() << "Failed to link the inlined functions of " << ptrToHex(fnPtr) << "\n";
					return nullptr;
				}
				changed = true;
			}
		}
	}
	const auto* target = module->getFunction(ptrToHex(fnPtr));
	for (auto& function : *module) {
		if (&function != target && function.hasFnAttribute(ORIGINAL_NAME)) {
			makeInternal(function);
		}
	}
	inlineCalls(*module);
	return module;
}

// Every function that a module of this process called so far, assembled, in one module. The modules of an application
// mostly call the same functions: each of them is put together once instead of in every compile, and a compile reads
// one module, of which it only needs the bodies that it calls.
class Library {
public:
	// The bitcode of a library with all functions of `addresses` that can be inlined, or null if there is none.
	std::shared_ptr<const std::string> with(const std::vector<void*>& addresses) {
		if (addresses.empty()) {
			return nullptr;
		}
		auto& registry = InlineFunctionRegistry::instance();
		std::lock_guard<std::mutex> lock(mutex_);
		// a shared object that is loaded later may register bitcode for something an earlier function calls
		if (const auto current = registry.generation(); generation_ != current) {
			generation_ = current;
			known_.clear();
			bitcode_.reset();
		}
		std::vector<void*> missing;
		for (void* address : addresses) {
			if (known_.insert(address).second && registry.containsFunctionBitcode(address)) {
				missing.push_back(address);
			}
		}
		while (!missing.empty()) {
			const auto failed = extend(missing);
			if (failed == missing.end()) {
				break;
			}
			llvm::errs() << "Failed to link the inlined function " << ptrToHex(*failed) << "\n";
			missing.erase(failed);
		}
		return bitcode_;
	}

private:
	// Adds all functions of `addresses`, or none and returns the one that cannot be linked to the others.
	std::vector<void*>::iterator extend(std::vector<void*>& addresses) {
		const auto symbolTable = InlineFunctionRegistry::instance().getSymbolTable();
		llvm::LLVMContext context;
		std::unique_ptr<llvm::Module> library;
		if (bitcode_ != nullptr) {
			library = llvm::cantFail(llvm::parseBitcodeFile(llvm::MemoryBufferRef(*bitcode_, ""), context));
		}
		for (auto address = addresses.begin(); address != addresses.end(); ++address) {
			auto function = assemble(*address, context, symbolTable);
			if (library == nullptr) {
				library = std::move(function);
			} else if (function != nullptr && llvm::Linker::linkModules(*library, std::move(function))) {
				return address;
			}
		}
		if (library != nullptr) {
			llvm::SmallVector<char, 0> buffer;
			llvm::raw_svector_ostream stream(buffer);
			llvm::WriteBitcodeToFile(*library, stream);
			bitcode_ = std::make_shared<const std::string>(buffer.begin(), buffer.end());
		}
		return addresses.end();
	}

	std::mutex mutex_;
	uint64_t generation_ = 0;
	std::unordered_set<void*> known_;
	std::shared_ptr<const std::string> bitcode_;
};

} // namespace

void inlineFunctions(llvm::Module& moduleToOptimize) {
	static Library library;
	const auto addresses = declaredAddresses(moduleToOptimize);
	if (const auto bitcode = library.with(addresses)) {
		auto source = llvm::cantFail(
		    llvm::getLazyBitcodeModule(llvm::MemoryBufferRef(*bitcode, ""), moduleToOptimize.getContext()));
		source->setTargetTriple(moduleToOptimize.getTargetTriple());
		source->setDataLayout(moduleToOptimize.getDataLayout());
		if (llvm::Linker::linkModules(moduleToOptimize, std::move(source), llvm::Linker::LinkOnlyNeeded)) {
			throw std::logic_error("Could not link the inlined functions into the module.");
		}
		for (void* address : addresses) {
			auto* function = moduleToOptimize.getFunction(ptrToHex(address));
			if (function != nullptr && !function->isDeclaration()) {
				makeInternal(*function);
			}
		}
		sharePersonality(moduleToOptimize);
		nameLibraryFunctions(moduleToOptimize);
	}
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
