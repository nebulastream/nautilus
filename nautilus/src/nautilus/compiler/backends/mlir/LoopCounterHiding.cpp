#include "nautilus/compiler/backends/mlir/LoopCounterHiding.hpp"
#include <iterator>
#include <llvm/ADT/Any.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassInstrumentation.h>
#include <llvm/IR/PatternMatch.h>
#include <memory>

namespace nautilus::compiler::mlir {

namespace {

constexpr llvm::StringLiteral MODULE_SCCP = "IPSCCPPass";
constexpr llvm::StringLiteral FUNCTION_SCCP = "SCCPPass";
/// The functions that hide a value, one per integer type: `i64 @nautilus.hidden.i64(i64 value)`.
using HidingFunctions = llvm::SmallVector<llvm::Function*, 2>;
/// Below this many instructions in the loop the pass is cheap either way.
constexpr size_t LARGE_LOOP_INSTRUCTIONS = 100;

bool isLarge(const llvm::Loop& loop) {
	size_t instructions = 0;
	for (const auto* block : loop.blocks()) {
		instructions += block->size();
		if (instructions >= LARGE_LOOP_INSTRUCTIONS) {
			return true;
		}
	}
	return false;
}

/// The value of the counter @p phi in the next iteration, if every iteration adds a constant other than zero to it, or
/// null. Another value may turn out to be the same in all iterations, which the solver has to find.
llvm::Instruction* nextOfCounter(llvm::PHINode& phi, const llvm::Loop& loop) {
	using namespace llvm::PatternMatch;
	const auto* latch = loop.getLoopLatch();
	if (latch == nullptr || !phi.getType()->isIntegerTy()) {
		return nullptr;
	}
	auto* next = phi.getIncomingValueForBlock(latch);
	const llvm::APInt* step = nullptr;
	const bool counts =
	    match(next, m_Add(m_Specific(&phi), m_APInt(step))) || match(next, m_Sub(m_Specific(&phi), m_APInt(step)));
	return counts && !step->isZero() ? llvm::cast<llvm::Instruction>(next) : nullptr;
}

/// Hides @p next from @p phi only. The start stays visible, so that the solver still finds that a loop never runs, or
/// never repeats.
void hideNext(llvm::PHINode& phi, llvm::Instruction& next, HidingFunctions& hidingFunctions) {
	auto* type = phi.getType();
	auto hide = phi.getModule()->getOrInsertFunction(
	    ("nautilus.hidden.i" + llvm::Twine(type->getIntegerBitWidth())).str(), type, type);
	auto* hidingFunction = llvm::cast<llvm::Function>(hide.getCallee());
	if (!llvm::is_contained(hidingFunctions, hidingFunction)) {
		hidingFunctions.push_back(hidingFunction);
	}
	auto* call = llvm::CallInst::Create(hide, {&next}, "", std::next(next.getIterator()));
	call->setDoesNotAccessMemory();
	call->setDoesNotThrow();
	phi.replaceUsesOfWith(&next, call);
}

void hideLoopCounters(llvm::Function& function, HidingFunctions& hidingFunctions) {
	if (function.isDeclaration() || function.getInstructionCount() < LARGE_LOOP_INSTRUCTIONS) {
		return;
	}
	const llvm::DominatorTree dominators(function);
	const llvm::LoopInfo loops(dominators);
	for (const auto* loop : loops.getLoopsInPreorder()) {
		if (!isLarge(*loop)) {
			continue;
		}
		for (auto& phi : loop->getHeader()->phis()) {
			if (auto* next = nextOfCounter(phi, *loop)) {
				hideNext(phi, *next, hidingFunctions);
			}
		}
	}
}

/// Finds the hidden values by the functions that hide them, and with that also those in the copies of a function that
/// IPSCCP has specialized.
void restoreLoopCounters(HidingFunctions& hidingFunctions) {
	for (auto* function : hidingFunctions) {
		for (auto* user : llvm::make_early_inc_range(function->users())) {
			auto* call = llvm::cast<llvm::CallInst>(user);
			call->replaceAllUsesWith(call->getArgOperand(0));
			call->eraseFromParent();
		}
		function->eraseFromParent();
	}
	hidingFunctions.clear();
}

} // namespace

void hideLoopCountersFromSCCP(llvm::Module& module, llvm::PassInstrumentationCallbacks& callbacks) {
	auto hidingFunctions = std::make_shared<HidingFunctions>();
	callbacks.registerBeforeNonSkippedPassCallback([&module, hidingFunctions](llvm::StringRef pass, llvm::Any unit) {
		if (pass == MODULE_SCCP) {
			for (auto& function : module) {
				hideLoopCounters(function, *hidingFunctions);
			}
		} else if (pass == FUNCTION_SCCP) {
			// a pass manager hands out the unit as const
			hideLoopCounters(*const_cast<llvm::Function*>(llvm::any_cast<const llvm::Function*>(unit)),
			                 *hidingFunctions);
		}
	});
	callbacks.registerAfterPassCallback(
	    [hidingFunctions](llvm::StringRef pass, const llvm::Any&, const llvm::PreservedAnalyses&) {
		    if (pass == MODULE_SCCP || pass == FUNCTION_SCCP) {
			    restoreLoopCounters(*hidingFunctions);
		    }
	    });
}

} // namespace nautilus::compiler::mlir
