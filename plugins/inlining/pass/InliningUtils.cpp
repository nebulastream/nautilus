#include "InliningUtils.hpp"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DIBuilder.h"
#include "llvm/IR/DebugInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/IPO/ExtractGV.h"
#include "llvm/Transforms/IPO/GlobalDCE.h"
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

void runExtractionPass(std::vector<llvm::GlobalValue*>& targetFunction, llvm::Module& module) {
	llvm::ModuleAnalysisManager MAM;
	llvm::FunctionAnalysisManager FAM;
	llvm::CGSCCAnalysisManager CGAM;
	llvm::LoopAnalysisManager LAM;

	llvm::PassBuilder PB;
	PB.registerModuleAnalyses(MAM);
	PB.registerFunctionAnalyses(FAM);
	PB.registerCGSCCAnalyses(CGAM);
	PB.registerLoopAnalyses(LAM);
	PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);

	llvm::ModulePassManager MPM;
	MPM.addPass(llvm::ExtractGVPass(targetFunction, false, false));
	MPM.addPass(llvm::GlobalDCEPass());
	MPM.run(module, MAM);
}

std::optional<std::string> serializeFunctionWithDependencySymbols(llvm::Function& inlineFunction,
                                                                  SymbolMap& symbolMap) {
	auto originalModule = inlineFunction.getParent();
	llvm::ValueToValueMapTy v2v {};
	auto wrapperModule = llvm::CloneModule(*originalModule, v2v);
	auto clonedTarget = wrapperModule->getFunction(inlineFunction.getName());

	llvm::DenseMap<llvm::Value*, llvm::Value*> v2vInverted;
	for (const auto& entry : v2v) {
		v2vInverted[entry.second] = const_cast<llvm::Value*>(entry.first);
	}

	std::vector<llvm::GlobalValue*> targetFunction {};
	targetFunction.push_back(clonedTarget);

	runExtractionPass(targetFunction, *wrapperModule);

	wrapperModule->setDataLayout(originalModule->getDataLayout());
	wrapperModule->setTargetTriple(originalModule->getTargetTriple());
	clonedTarget->addFnAttr("is_target");
	clonedTarget->setLinkage(llvm::GlobalValue::ExternalLinkage);

	StripDebugInfo(*wrapperModule); // to suppress some llvm warning messages for invalid debug info

	for (auto& globalVariable : wrapperModule->globals()) {
		// ExtractGVPass may introduce fresh globals that were not present in
		// the original module; those are absent from v2vInverted. Skipping
		// them is safe: without a runtime address in the registry they
		// can't be rewritten anyway.
		auto it = v2vInverted.find(&globalVariable);
		if (it == v2vInverted.end()) {
			continue;
		}
		auto* originalGV = llvm::dyn_cast<llvm::GlobalValue>(it->second);
		if (!originalGV) {
			continue;
		}
		auto uniqueName = getUniqueName(originalGV, symbolMap, originalModule);
		globalVariable.setName(uniqueName);
		globalVariable.setInitializer(nullptr);
		globalVariable.setLinkage(llvm::GlobalValue::ExternalLinkage);
		// note: even constant variables need to be converted to external linkage because the user code may check
		// address equality on them
	}

	for (auto& function : wrapperModule->functions()) {
		if (&function == clonedTarget || function.isIntrinsic()) {
			continue;
		}
		auto it = v2vInverted.find(&function);
		if (it == v2vInverted.end()) {
			continue;
		}
		auto* originalFunction = llvm::dyn_cast<llvm::GlobalValue>(it->second);
		if (!originalFunction) {
			continue;
		}
		auto uniqueName = getUniqueName(originalFunction, symbolMap, originalModule);
		function.setName(uniqueName);
		function.deleteBody();
		function.setLinkage(llvm::GlobalValue::ExternalLinkage);
	}

	// serialize wrapperModule to bitcode string
	llvm::SmallVector<char, 0> buffer;
	llvm::raw_svector_ostream OS(buffer);
	WriteBitcodeToFile(*wrapperModule, OS);
	std::string bitcodeStr(buffer.begin(), buffer.end());
	return std::make_optional(std::move(bitcodeStr));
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
