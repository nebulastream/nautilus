#include "InliningUtils.hpp"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DIBuilder.h"
#include "llvm/IR/DebugInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace nautilus::passes {

std::string hashModule(const llvm::Module& module) {
	llvm::SmallVector<char, 0> buffer;
	llvm::raw_svector_ostream OS(buffer);
	WriteBitcodeToFile(module, OS);
	llvm::MD5 md5;
	md5.update(llvm::StringRef(buffer.data(), buffer.size()));
	llvm::MD5::MD5Result result;
	md5.final(result);
	return result.digest().str().str();
}

// The registry is one name-to-address map per process: the module hash separates the symbols of different translation
// units, the position in the map those of one translation unit (also the unnamed ones).
std::string getUniqueName(llvm::GlobalValue* gv, SymbolMap& symbolMap, const llvm::Module* originalModule) {
	if (auto it = symbolMap.names.find(gv); it != symbolMap.names.end())
		return it->second;
	if (symbolMap.moduleHash.empty()) {
		symbolMap.moduleHash = hashModule(*originalModule);
	}
	auto name = "nautilus." + symbolMap.moduleHash + "." + std::to_string(symbolMap.names.size());
#ifndef NDEBUG
	name = gv->getName().str() + "." + name;
#endif
	symbolMap.names.insert({gv, name});
	return name;
}

namespace {

// Larger tables stay out of the bitcode, which has a copy per function that uses them.
constexpr uint64_t MAX_CONSTANT_BYTES = 4096;

// Whether a constant is made of numbers only: it means the same in every process, unlike the address of a global.
bool isPlainData(const llvm::Constant& constant) {
	if (llvm::isa<llvm::GlobalValue>(constant)) {
		return false;
	}
	return llvm::all_of(constant.operands(), [](const llvm::Use& operand) {
		const auto* element = llvm::dyn_cast<llvm::Constant>(operand.get());
		return element != nullptr && isPlainData(*element);
	});
}

// The value of a constant variable that the JIT may read at compile time, or null.
llvm::Constant* foldableValue(llvm::GlobalValue& global) {
	auto* variable = llvm::dyn_cast<llvm::GlobalVariable>(&global);
	if (variable == nullptr || !variable->isConstant() || !variable->hasDefinitiveInitializer() ||
	    !isPlainData(*variable->getInitializer()) ||
	    variable->getParent()->getDataLayout().getTypeAllocSize(variable->getValueType()).getKnownMinValue() >
	        MAX_CONSTANT_BYTES) {
		return nullptr;
	}
	return variable->getInitializer();
}

// Whether the function has assembler code, for which the JIT has no parser. An empty text, as in a compiler barrier,
// needs none.
bool hasAssembly(const llvm::Function& function) {
	return llvm::any_of(llvm::instructions(function), [](const llvm::Instruction& instruction) {
		const auto* call = llvm::dyn_cast<llvm::CallBase>(&instruction);
		const auto* assembly = call != nullptr ? llvm::dyn_cast<llvm::InlineAsm>(call->getCalledOperand()) : nullptr;
		return assembly != nullptr && !assembly->getAsmString().empty();
	});
}

// Drops the globals that nothing in the module uses.
template <class Globals>
void dropUnused(Globals&& globals, const llvm::GlobalValue* keep) {
	for (auto& global : llvm::make_early_inc_range(globals)) {
		global.removeDeadConstantUsers();
		if (&global != keep && global.use_empty()) {
			global.eraseFromParent();
		}
	}
}

} // namespace

std::optional<std::string> serializeFunctionWithDependencySymbols(llvm::Function& inlineFunction, SymbolMap& symbolMap,
                                                                  const llvm::TargetLibraryInfoImpl& library,
                                                                  std::string& failure) {
	if (hasAssembly(inlineFunction)) {
		failure = "it has inline assembly";
		return std::nullopt;
	}
	auto* originalModule = inlineFunction.getParent();
	// Only the body of this function is copied. Everything else becomes a declaration, also an alias.
	llvm::ValueToValueMapTy v2v {};
	auto wrapperModule = llvm::CloneModule(*originalModule, v2v,
	                                       [&](const llvm::GlobalValue* global) { return global == &inlineFunction; });
	auto* clonedTarget = llvm::cast<llvm::Function>(static_cast<llvm::Value*>(v2v[&inlineFunction]));

	dropUnused(wrapperModule->globals(), nullptr);
	dropUnused(wrapperModule->functions(), clonedTarget);

	// belongs to the translation unit, for example a request of <iostream> to the static linker
	wrapperModule->setModuleInlineAsm("");

	clonedTarget->addFnAttr("is_target");
	clonedTarget->setLinkage(llvm::GlobalValue::ExternalLinkage);
	clonedTarget->setComdat(nullptr);

	StripDebugInfo(*wrapperModule); // to suppress some llvm warning messages for invalid debug info

	llvm::DenseMap<llvm::Value*, llvm::GlobalValue*> originals;
	for (const auto& entry : v2v) {
		if (auto* global = llvm::dyn_cast<llvm::GlobalValue>(const_cast<llvm::Value*>(entry.first))) {
			originals[entry.second] = global;
		}
	}

	for (auto& globalVariable : wrapperModule->globals()) {
		if (globalVariable.isThreadLocal()) {
			// The registry has one address per symbol, and this variable has one per thread.
			failure = "it uses the thread_local variable " + globalVariable.getName().str();
			return std::nullopt;
		}
		auto* original = originals.lookup(&globalVariable);
		if (original == nullptr) {
			continue;
		}
		globalVariable.setName(getUniqueName(original, symbolMap, originalModule));
		globalVariable.setComdat(nullptr);
		// Also a constant refers to the variable of the application, because the user code may check address equality
		// on it. The JIT knows its value besides, and folds what it reads from it.
		if (auto* value = foldableValue(*original)) {
			globalVariable.setInitializer(value);
			globalVariable.setLinkage(llvm::GlobalValue::AvailableExternallyLinkage);
		}
	}

	// The optimizer knows library functions by their names. Code that must not be optimized by that knowledge says so.
	const bool noBuiltins = llvm::any_of(inlineFunction.getAttributes().getFnAttrs(), [](const auto& attribute) {
		return attribute.isStringAttribute() && attribute.getKindAsString().starts_with("no-builtin");
	});
	for (auto& function : wrapperModule->functions()) {
		if (&function == clonedTarget || function.isIntrinsic()) {
			continue;
		}
		auto* original = originals.lookup(&function);
		if (original == nullptr) {
			continue;
		}
		if (const auto* declared = llvm::dyn_cast<llvm::Function>(original);
		    declared != nullptr && declared->isDeclaration()) {
			llvm::LibFunc known;
			if (declared->getName() == "__gxx_personality_v0" ||
			    (!noBuiltins && library.getLibFunc(*declared, known))) {
				function.addFnAttr("nautilus-library-name", declared->getName());
			}
		}
		function.setName(getUniqueName(original, symbolMap, originalModule));
	}

	// serialize wrapperModule to bitcode string
	llvm::SmallVector<char, 0> buffer;
	llvm::raw_svector_ostream OS(buffer);
	WriteBitcodeToFile(*wrapperModule, OS);
	return std::string(buffer.begin(), buffer.end());
}

// inserts call to the bitcode registry to associate the IR bitstring with the target function
void insertBitcodeRegistryCall(std::shared_ptr<llvm::IRBuilder<>> builder, llvm::Function* bitcodeRegistrationFunction,
                               llvm::Function& targetFunction, std::string& bitcodeStr) {
	auto& ctx = builder->getContext();
	llvm::ArrayRef<uint8_t> bitcode((const uint8_t*) bitcodeStr.data(), bitcodeStr.size());

	// Create types
	auto* ptrTy = llvm::PointerType::get(ctx, 0);

	// Create LLVM constant that holds the bitcode string
	auto* bitcodeConstant = llvm::ConstantDataArray::get(ctx, bitcode);
	auto* bitcodeGV = new llvm::GlobalVariable(*targetFunction.getParent(), bitcodeConstant->getType(), true,
	                                           llvm::GlobalValue::PrivateLinkage, bitcodeConstant,
	                                           targetFunction.getName() + ".bitcode");
	bitcodeGV->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
	auto* bitcodePtr = builder->CreateConstGEP2_32(bitcodeConstant->getType(), bitcodeGV, 0, 0);
	auto* bitcodeLen = llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx), bitcode.size());

	// Insert call to registration function
	auto* funcPtr = llvm::ConstantExpr::getBitCast(&targetFunction, ptrTy);
	builder->CreateCall(bitcodeRegistrationFunction, {funcPtr, bitcodePtr, bitcodeLen});
}

// inserts calls to the symbol registry to associate symbol names with function pointers
void insertSymbolRegistryCalls(std::shared_ptr<llvm::IRBuilder<>> builder, llvm::Function* symbolRegistrationFunction,
                               SymbolMap& symbols) {
	llvm::LLVMContext& ctx = builder->getContext();

	// Create types
	auto* ptrTy = llvm::PointerType::get(ctx, 0);

	for (auto& symbol : symbols.names) {
		auto val = symbol.first;
		auto& name = symbol.second;
		llvm::ArrayRef<uint8_t> symbolName((const uint8_t*) name.data(), name.size());

		// Create LLVM values holding the symbol names and pointers
		auto* symbolNameConstant = llvm::ConstantDataArray::get(ctx, symbolName);
		auto* symbolNameGV =
		    new llvm::GlobalVariable(*symbolRegistrationFunction->getParent(), symbolNameConstant->getType(), true,
		                             llvm::GlobalValue::PrivateLinkage, symbolNameConstant, name);
		symbolNameGV->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
		auto* symbolNamePtr = builder->CreateConstGEP2_32(symbolNameConstant->getType(), symbolNameGV, 0, 0);
		auto* symbolNameLen = llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx), name.size());

		// Insert call to registration function
		auto* symbolPtr = llvm::ConstantExpr::getBitCast(val, ptrTy);
		builder->CreateCall(symbolRegistrationFunction, {symbolNamePtr, symbolNameLen, symbolPtr});
	}
}
} // namespace nautilus::passes
