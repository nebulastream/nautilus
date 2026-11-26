
#include "nautilus/compiler/backends/mlir/MLIRLoweringProvider.hpp"
#include "nautilus/compiler/CoroRuntime.hpp"
#include "nautilus/compiler/backends/mlir/LLVMBackendHooks.hpp"
#include "nautilus/compiler/backends/mlir/debug/RegionScopeInfo.hpp"
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/compiler/ir/IRLocationMap.hpp"
#include "nautilus/compiler/ir/operations/AllocaOperation.hpp"
#include "nautilus/compiler/ir/operations/ArithmeticOperations/ModOperation.hpp"
#include "nautilus/compiler/ir/operations/IndirectCallOperation.hpp"
#include "nautilus/compiler/ir/operations/OperationProperties.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/tracing/Types.hpp"
#include <fmt/format.h>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <mlir/Dialect/Arith/IR/Arith.h>
#include <mlir/Dialect/ControlFlow/IR/ControlFlow.h>
#include <mlir/Dialect/ControlFlow/IR/ControlFlowOps.h>
#include <mlir/Dialect/Func/IR/FuncOps.h>
#include <mlir/Dialect/LLVMIR/LLVMDialect.h>
#include <mlir/Dialect/LLVMIR/LLVMTypes.h>
#include <mlir/Dialect/Math/IR/Math.h>
#include <mlir/IR/Attributes.h>
#include <mlir/IR/Builders.h>
#include <mlir/IR/BuiltinAttributes.h>
#include <mlir/IR/Location.h>
#include <mlir/IR/Operation.h>
#include <mlir/IR/PatternMatch.h>
#include <mlir/IR/TypeRange.h>
#include <mlir/IR/Value.h>
#include <mlir/IR/Verifier.h>

namespace nautilus::compiler::mlir {
using namespace ::mlir;

//==-----------------------==//
//==-- UTILITY FUNCTIONS --==//
//==-----------------------==//
::mlir::Type MLIRLoweringProvider::getMLIRType(Type type) {
	switch (type) {
	case Type::v:
		return ::mlir::LLVM::LLVMVoidType::get(context);
	case Type::b:
		return builder->getI1Type();
	case Type::ui8:
	case Type::i8:
		return builder->getI8Type();
	case Type::ui16:
	case Type::i16:
		return builder->getI16Type();
	case Type::ui32:
	case Type::i32:
		return builder->getI32Type();
	case Type::ui64:
	case Type::i64:
		return builder->getI64Type();
	case Type::f32:
		return builder->getF32Type();
	case Type::f64:
		return builder->getF64Type();
	case Type::ptr:
		return mlir::LLVM::LLVMPointerType::get(context);
	}
	throw NotImplementedException("No matching type for stamp ");
}

std::vector<mlir::Type> MLIRLoweringProvider::getMLIRType(std::span<ir::Operation* const> types) {
	std::vector<mlir::Type> resultTypes;
	resultTypes.reserve(types.size());
	for (auto* type : types) {
		resultTypes.push_back(getMLIRType(type->getStamp()));
	}
	return resultTypes;
}

/// Returns the LLVM ABI extension attribute that @p stamp requires when it
/// crosses a native call boundary, or nullptr for stamps that need none.
///
/// Several C ABIs (Darwin AArch64, x86-64 SysV) make the *caller* responsible
/// for widening a sub-32-bit integer argument, leaving the callee free to read
/// the full register. Both ends of every boundary Nautilus generates are
/// ABI-conforming compilers -- natively compiled C++ on one side, LLVM on the
/// other -- so the two only agree if the generated signature spells the
/// contract out. Types 32 bits and wider occupy a full register already and
/// need no attribute.
///
/// Type::b is grouped with the unsigned types because C++ passes and returns
/// `bool` zero-extended. It needs listing explicitly: isUnsignedInteger() does
/// not cover it, as Type::b is a stamp of its own distinct from ui8.
static const char* getNarrowIntExtensionAttr(Type stamp) {
	switch (stamp) {
	case Type::i8:
	case Type::i16:
		return "llvm.signext";
	case Type::b:
	case Type::ui8:
	case Type::ui16:
		return "llvm.zeroext";
	default:
		return nullptr;
	}
}

/// Whether the host C ABI makes the *caller* responsible for extending a narrow
/// integer argument, so that a callee may read the full register.
///
/// This is the difference between the two directions an extension attribute can
/// be used in, and it is not symmetric:
///
///   * On a *call* Nautilus emits (insertExternalFunction), the attribute makes
///     the JIT extend before calling a natively compiled callee. Extending when
///     the callee did not need it is merely redundant, so that site annotates
///     unconditionally.
///   * On the *entry function's parameters*, the attribute makes the JIT trust
///     that its caller already extended. Where the ABI does not require the
///     caller to, that trust is misplaced and the callee reads whatever the
///     register's upper bits held.
///
/// AAPCS64 (Linux/AArch64) leaves the bits above a narrow argument unspecified
/// and clang accordingly emits no attribute for one, so the entry function must
/// keep extending defensively there. Darwin AArch64 and x86-64 SysV do require
/// the caller to extend. The JIT always targets the host and its callers are
/// compiled into this same process, so the host ABI is the one that governs and
/// a compile-time answer is exact.
static constexpr bool callerExtendsNarrowArguments() {
#if defined(__aarch64__) && !defined(__APPLE__)
	return false;
#else
	return true;
#endif
}

mlir::Value MLIRLoweringProvider::getConstInt(const std::string& location, Type stamp, int64_t value) {
	auto type = getMLIRType(stamp);
	return mlir::arith::ConstantOp::create(*builder, getNameLoc(location), type, builder->getIntegerAttr(type, value));
}

mlir::Value MLIRLoweringProvider::getConstBool(const std::string& location, bool value) {
	return mlir::LLVM::ConstantOp::create(*builder, getNameLoc(location), builder->getI1Type(),
	                                      builder->getIntegerAttr(builder->getIndexType(), value));
}

mlir::LocationAttr MLIRLoweringProvider::getRegionScopeLoc(uint32_t index) {
	if (locationMap_ == nullptr || index == ir::IRLocationMap::NO_CHAIN) {
		return {};
	}
	// Presence in the cache, not truthiness of the entry, decides a hit: a chain
	// may legitimately resolve to a null LocationAttr, and that result is worth
	// memoizing too.
	if (index < regionScopeLocs_.size() && regionScopeLocs_[index].has_value()) {
		return *regionScopeLocs_[index];
	}
	// The chain arrives flattened and outermost-first from computeIRLocations();
	// this only re-expresses it in MLIR's encoding.
	const ir::RegionChain& chain = locationMap_->chains[index];
	::mlir::LocationAttr scope;
	for (const auto& region : chain) {
		llvm::StringRef file =
		    region.file.empty() ? llvm::StringRef(debugInfo_.sourceFile) : llvm::StringRef(region.file);
		scope = buildRegionScopeChain(context, region.name, file, region.line, region.column, scope,
		                              debugInfo_.sourceFile, region.irLine);
	}
	if (index >= regionScopeLocs_.size()) {
		regionScopeLocs_.resize(index + 1);
	}
	regionScopeLocs_[index] = scope;
	return scope;
}

mlir::Location MLIRLoweringProvider::wrapWithRegionScope(mlir::Location loc, uint32_t chainIndex) {
	return attachRegionScope(context, loc, getRegionScopeLoc(chainIndex));
}

mlir::Location MLIRLoweringProvider::getNameLoc(const std::string& name) {
	// When debug info is active:
	//  * If we know which Nautilus op is currently being lowered, tag the
	//    NameLoc with the "$N" identifier and point at the op's line in
	//    the IR source dump so EmitDbgValuePass can attach the matching
	//    llvm.intr.dbg.declare.
	//  * Otherwise (locations created outside dispatch) fall back to the
	//    IR source file with line 0 so DIScopeForLLVMFuncOpPass still
	//    builds a DISubprogram whose DIFile refers to the real IR dump.
	//
	// Whenever the current op was traced inside a region(), the returned
	// location is additionally fused with that region's scope chain (see
	// RegionScopeInfo.hpp) — regardless of whether debug info is enabled,
	// so a plain `dump.mlir` also carries readable region nesting.
	if (locationMap_ == nullptr) {
		// No map: debug info is off entirely (neither `debug` nor `perf` is
		// set). Region nesting is unavailable here -- it is computed as part
		// of the map -- so a plain `dump.mlir` carries no region annotations
		// unless one of them is.
		auto baseLocation = mlir::FileLineColLoc::get(builder->getStringAttr("Query_1"), 0, 0);
		return mlir::NameLoc::get(builder->getStringAttr(name), baseLocation);
	}
	// One lookup for every operation, terminators included: the map is keyed by
	// IR node, so a `br`/`if`/`return` needs no positional fallback.
	::mlir::StringAttr fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
	const uint32_t line = locationMap_->lineOf(currentOp_);
	// `$N` only for operations that actually define one in the dump:
	// EmitDbgValuePass treats a `$N` NameLoc as naming a value's shadow slot.
	// Two kinds of operation carry an identifier they never spell -- one with a
	// void stamp (a store, a void call), and a terminator, including
	// `return ($N)`, whose stamp is the returned value's, not one it defines.
	const bool definesValue = currentOp_ != nullptr && currentOp_->getStamp() != Type::v &&
	                          !ir::isTerminatorOp(currentOp_->getOperationType());
	const std::string label =
	    definesValue ? "$" + std::to_string(currentOp_->getIdentifier().getId()) : std::string(name);
	auto baseLocation = mlir::FileLineColLoc::get(fileAttr, line, line != 0 ? 1 : 0);
	return wrapWithRegionScope(mlir::NameLoc::get(builder->getStringAttr(label), baseLocation),
	                           locationMap_->chainIndexOf(currentOp_));
}

mlir::Location MLIRLoweringProvider::makeDollarLoc(const ir::Operation* definition, llvm::StringRef fallbackName,
                                                   std::optional<uint32_t> chainIndexOverride) {
	if (!debugInfo_.enableDebug || locationMap_ == nullptr || definition == nullptr) {
		return getNameLoc(fallbackName.str());
	}
	const uint32_t id = definition->getIdentifier().getId();
	auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
	const uint32_t defLine = locationMap_->lineOf(definition);
	auto fileLine = mlir::FileLineColLoc::get(fileAttr, defLine, defLine != 0 ? 1 : 0);
	auto baseLoc = mlir::NameLoc::get(builder->getStringAttr("$" + std::to_string(id)), fileLine);
	const uint32_t chainIndex = chainIndexOverride ? *chainIndexOverride : locationMap_->chainIndexOf(currentOp_);
	return wrapWithRegionScope(baseLoc, chainIndex);
}

mlir::Value MLIRLoweringProvider::ensureDebugAlloca(const ir::Operation* definition, mlir::Type type) {
	const uint32_t id = definition->getIdentifier().getId();
	if (auto it = debugAllocas_.find(id); it != debugAllocas_.end()) {
		return it->second;
	}
	// Walk up to the enclosing func.func.  The alloca goes at the
	// entry block — a dynamic alloca in a loop body would leak stack
	// every iteration and isn't what DWARF expects for a local.
	auto* currentBlock = builder->getInsertionBlock();
	auto* funcOp = currentBlock ? currentBlock->getParentOp() : nullptr;
	while (funcOp != nullptr && !llvm::isa<mlir::func::FuncOp>(funcOp)) {
		funcOp = funcOp->getParentOp();
	}
	if (funcOp == nullptr) {
		return {};
	}
	auto& entryBlock = llvm::cast<mlir::func::FuncOp>(funcOp).getBody().front();

	// declLine is where the variable was introduced in the IR dump. It is used
	// twice: as DILocalVariable.line (attached below as a side attribute so
	// EmitDbgValuePass can find it without a handle to the location map), and
	// as the !dbg line of the alloca itself, so that every instruction traces
	// back to the IR line it belongs to rather than collapsing onto the
	// function header. The function header is only a fallback for a value the
	// map has no line for.
	const uint32_t declLine = locationMap_ != nullptr ? locationMap_->lineOf(definition) : 0;
	const uint32_t prologueLine = declLine != 0 ? declLine : currentFunctionHeaderLine_;

	auto savedIP = builder->saveInsertionPoint();
	builder->setInsertionPointToStart(&entryBlock);
	auto ptrTy = mlir::LLVM::LLVMPointerType::get(context);
	auto i64Ty = mlir::IntegerType::get(context, 64);
	auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
	auto prologueFileLine = mlir::FileLineColLoc::get(fileAttr, prologueLine, 1);
	auto allocaLoc = mlir::NameLoc::get(builder->getStringAttr("$" + std::to_string(id)), prologueFileLine);
	auto one = mlir::LLVM::ConstantOp::create(*builder, allocaLoc, i64Ty, builder->getI64IntegerAttr(1));
	auto alloca = mlir::LLVM::AllocaOp::create(*builder, allocaLoc, ptrTy, type, one.getResult(), /*align=*/0u);
	alloca->setAttr("nautilus.debug.decl_line", builder->getI32IntegerAttr(declLine));
	builder->restoreInsertionPoint(savedIP);
	debugAllocas_[id] = alloca.getResult();
	return alloca.getResult();
}

void MLIRLoweringProvider::storeDebugValue(const ir::Operation* definition, mlir::Value value, mlir::Location loc) {
	if (!debugInfo_.enableDebug || !value || definition == nullptr) {
		return;
	}
	auto alloca = ensureDebugAlloca(definition, value.getType());
	if (!alloca) {
		return;
	}
	mlir::LLVM::StoreOp::create(*builder, loc, value, alloca);
}

void MLIRLoweringProvider::setDebugInfo(DebugInfoOptions debugInfo,
                                        std::shared_ptr<const ir::IRLocationMap> locationMap) {
	debugInfo_ = std::move(debugInfo);
	locationMap_ = std::move(locationMap);
	// Retag the already-created ModuleOp with a location pointing at the
	// IR source dump.  DIScopeForLLVMFuncOpPass derives the
	// DICompileUnit's DW_AT_name / DW_AT_comp_dir from the module's
	// location, and without this step it would inherit the "Query_1"
	// placeholder that getNameLoc() produced at construction time, which
	// breaks GDB's ability to resolve the compilation-unit source path. A
	// perf-only compile needs the same DICompileUnit naming for `perf
	// annotate` to resolve the source file, so this keys on `emitDebugInfo()`
	// rather than `enableDebug` alone.
	if (debugInfo_.emitDebugInfo() && !debugInfo_.sourceFile.empty() && theModule) {
		auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
		auto loc = mlir::FileLineColLoc::get(fileAttr, 1, 1);
		theModule->setLoc(loc);
	}
}

mlir::arith::CmpIPredicate convertToIntMLIRComparison(ir::CompareOperation::Comparator comparisonType, Type& stamp) {
	if (isSignedInteger(stamp)) {
		switch (comparisonType) {
		case (ir::CompareOperation::Comparator::EQ):
			return mlir::arith::CmpIPredicate::eq;
		case (ir::CompareOperation::Comparator::NE):
			return mlir::arith::CmpIPredicate::ne;
		case (ir::CompareOperation::Comparator::LT):
			return mlir::arith::CmpIPredicate::slt;
		case (ir::CompareOperation::Comparator::LE):
			return mlir::arith::CmpIPredicate::sle;
		case (ir::CompareOperation::Comparator::GT):
			return mlir::arith::CmpIPredicate::sgt;
		case (ir::CompareOperation::Comparator::GE):
			return mlir::arith::CmpIPredicate::sge;
		default:
			return mlir::arith::CmpIPredicate::slt;
		}
	} else if (isUnsignedInteger(stamp)) {
		switch (comparisonType) {
		case (ir::CompareOperation::Comparator::EQ):
			return mlir::arith::CmpIPredicate::eq;
		case (ir::CompareOperation::Comparator::NE):
			return mlir::arith::CmpIPredicate::ne;
		case (ir::CompareOperation::Comparator::LT):
			return mlir::arith::CmpIPredicate::ult;
		case (ir::CompareOperation::Comparator::LE):
			return mlir::arith::CmpIPredicate::ule;
		case (ir::CompareOperation::Comparator::GT):
			return mlir::arith::CmpIPredicate::ugt;
		case (ir::CompareOperation::Comparator::GE):
			return mlir::arith::CmpIPredicate::uge;
		default:
			return mlir::arith::CmpIPredicate::ult;
		}
	}
	throw RuntimeException("");
}

mlir::arith::CmpFPredicate convertToFloatMLIRComparison(ir::CompareOperation::Comparator comparisonType) {
	switch (comparisonType) {
	// the U in U(LT/LE/..) stands for unordered, not unsigned! Float comparisons
	// are always signed.
	case (ir::CompareOperation::Comparator::LT):
		return mlir::arith::CmpFPredicate::OLT;
	case (ir::CompareOperation::Comparator::LE):
		return mlir::arith::CmpFPredicate::OLE;
	case (ir::CompareOperation::Comparator::EQ):
		return mlir::arith::CmpFPredicate::OEQ;
	case (ir::CompareOperation::Comparator::GT):
		return mlir::arith::CmpFPredicate::OGT;
	case (ir::CompareOperation::Comparator::GE):
		return mlir::arith::CmpFPredicate::OGE;
	case (ir::CompareOperation::Comparator::NE):
		// Unlike EQ/LT/LE/GT/GE (which are all false whenever either operand is
		// NaN, matching C++'s "ordered" float comparison semantics), C++'s `!=`
		// is true whenever either operand is NaN -- it's the negation of `==`,
		// not an independently-ordered predicate. ONE ("ordered and not-equal")
		// is false for NaN operands and would silently disagree with `!=` on
		// every NaN comparison; UNE ("unordered or not-equal") is the correct
		// match.
		return mlir::arith::CmpFPredicate::UNE;
	default:
		return mlir::arith::CmpFPredicate::OLT;
	}
}

mlir::LLVM::ICmpPredicate convertToLLVMComparison(ir::CompareOperation::Comparator comparisonType) {
	switch (comparisonType) {
	// the U in U(LT/LE/..) stands for unordered, not unsigned! Float comparisons
	// are always signed.
	case (ir::CompareOperation::Comparator::LT):
		return mlir::LLVM::ICmpPredicate::ult;
	case (ir::CompareOperation::Comparator::LE):
		return mlir::LLVM::ICmpPredicate::ule;
	case (ir::CompareOperation::Comparator::EQ):
		return mlir::LLVM::ICmpPredicate::eq;
	case (ir::CompareOperation::Comparator::GT):
		return mlir::LLVM::ICmpPredicate::ugt;
	case (ir::CompareOperation::Comparator::GE):
		return mlir::LLVM::ICmpPredicate::uge;
	case (ir::CompareOperation::Comparator::NE):
		return mlir::LLVM::ICmpPredicate::ne;
	default:
		assert(false);
		return mlir::LLVM::ICmpPredicate::ult;
	}
}

mlir::arith::CmpIPredicate convertToBooleanMLIRComparison(ir::CompareOperation::Comparator comparisonType) {
	switch (comparisonType) {
	// the U in U(LT/LE/..) stands for unordered, not unsigned! Float comparisons
	// are always signed.
	case (ir::CompareOperation::Comparator::EQ):
		return mlir::arith::CmpIPredicate::eq;
	case (ir::CompareOperation::Comparator::NE):
		return mlir::arith::CmpIPredicate::ne;
	case ir::CompareOperation::LT:
		return mlir::arith::CmpIPredicate::slt;
	case ir::CompareOperation::LE:
		return mlir::arith::CmpIPredicate::sle;
	case ir::CompareOperation::GT:
		return mlir::arith::CmpIPredicate::sgt;
	case ir::CompareOperation::GE:
		return mlir::arith::CmpIPredicate::sge;
	default:
		assert(false);
		return mlir::arith::CmpIPredicate::sge;
	}
}

mlir::LLVM::MemoryEffectsAttr getMemoryEffectsAttr(const FunctionAttributes& fnAttrs, mlir::MLIRContext* context) {
	switch (fnAttrs.modRefInfo) {
	case nautilus::ModRefInfo::NoModRef: {
		return mlir::LLVM::MemoryEffectsAttr::get(context, LLVM::ModRefInfo::NoModRef, LLVM::ModRefInfo::NoModRef,
		                                          LLVM::ModRefInfo::NoModRef, LLVM::ModRefInfo::NoModRef,
		                                          LLVM::ModRefInfo::NoModRef, LLVM::ModRefInfo::NoModRef);
	}
	case nautilus::ModRefInfo::Ref: {
		return mlir::LLVM::MemoryEffectsAttr::get(context, LLVM::ModRefInfo::Ref, LLVM::ModRefInfo::Ref,
		                                          LLVM::ModRefInfo::Ref, LLVM::ModRefInfo::Ref, LLVM::ModRefInfo::Ref,
		                                          LLVM::ModRefInfo::Ref);
	}
	case nautilus::ModRefInfo::ModRef: {
		return mlir::LLVM::MemoryEffectsAttr::get(context, LLVM::ModRefInfo::ModRef, LLVM::ModRefInfo::ModRef,
		                                          LLVM::ModRefInfo::ModRef, LLVM::ModRefInfo::ModRef,
		                                          LLVM::ModRefInfo::ModRef, LLVM::ModRefInfo::ModRef);
	}
	case nautilus::ModRefInfo::Mod: {
		return mlir::LLVM::MemoryEffectsAttr::get(context, LLVM::ModRefInfo::Mod, LLVM::ModRefInfo::Mod,
		                                          LLVM::ModRefInfo::Mod, LLVM::ModRefInfo::Mod, LLVM::ModRefInfo::Mod,
		                                          LLVM::ModRefInfo::Mod);
	}
	default: {
		throw NotImplementedException("Unsupported ModRefInfo");
	}
	}
}

void setLLVMAttributes(mlir::LLVM::LLVMFuncOp& funcOp, const FunctionAttributes& fnAttrs,
                       ::mlir::MLIRContext* context) {
	funcOp.setMemoryEffectsAttr(getMemoryEffectsAttr(fnAttrs, context));
	funcOp.setWillReturn(fnAttrs.willReturn);
	funcOp.setNoUnwind(fnAttrs.noUnwind);
}

static mlir::LLVM::ModRefInfo toLLVMModRef(nautilus::ModRefInfo m) {
	using MR = mlir::LLVM::ModRefInfo;
	switch (m) {
	case nautilus::ModRefInfo::NoModRef:
		return MR::NoModRef;
	case nautilus::ModRefInfo::Ref:
		return MR::Ref;
	case nautilus::ModRefInfo::Mod:
		return MR::Mod;
	case nautilus::ModRefInfo::ModRef:
		return MR::ModRef;
	}
	return MR::ModRef; // fallback
}

void setFuncAttributes(mlir::func::FuncOp funcOp, const FunctionAttributes& fnAttrs) {
	mlir::MLIRContext* ctx = funcOp.getContext();

	// (A) Prefer structured memory effects over passthrough("memory(...)").
	// Pick a conservative mapping; tweak argMem/inaccessibleMem/errnoMem if you can.
	auto mr = toLLVMModRef(fnAttrs.modRefInfo);
	auto memEffects = mlir::LLVM::MemoryEffectsAttr::get(ctx,
	                                                     /*other=*/mr,
	                                                     /*argMem=*/mr,
	                                                     /*inaccessibleMem=*/mr,
	                                                     /*errnoMem=*/mr,
	                                                     /*targetMem0=*/mr,
	                                                     /*targetMem1=*/mr);

	// MUST be discardable to survive convert-func-to-llvm.
	funcOp->setDiscardableAttr("memory_effects", memEffects);

	// (B) Forward plain LLVM IR attributes via passthrough (optional).
	llvm::SmallVector<mlir::Attribute> passthrough;

	if (fnAttrs.willReturn)
		passthrough.push_back(mlir::StringAttr::get(ctx, "willreturn"));
	if (fnAttrs.noUnwind)
		passthrough.push_back(mlir::StringAttr::get(ctx, "nounwind"));

	// Important: don't also add "memory(...)" here if you already set memory_effects,
	// or you'll end up with two competing ways to describe memory behavior.
	if (!passthrough.empty())
		funcOp->setDiscardableAttr("passthrough", mlir::ArrayAttr::get(ctx, passthrough));
}

mlir::FlatSymbolRefAttr MLIRLoweringProvider::insertExternalFunction(const std::string& name, void* functionPtr,
                                                                     const mlir::Type& resultType,
                                                                     const std::vector<mlir::Type>& argTypes,
                                                                     const std::vector<Type>& argStamps,
                                                                     const FunctionAttributes& fnAttrs) {
	// The InsertionGuard saves the current insertion point (IP) and restores it
	// after scope is left.
	mlir::PatternRewriter::InsertionGuard insertGuard(*builder);
	builder->restoreInsertionPoint(*globalInsertPoint);

	// Create function name (potentially using pointer address for inline optimization).
	// A plugin may install a hook that provides an alternative name for
	// external proxy calls given the runtime address (e.g. the inlining
	// plugin returns the hex-formatted pointer so the JIT-time inliner can
	// match it against registered bitcode).
	std::string functionName = name;
	if (options->getOptionOrDefault("mlir.inline_invoke_calls", false)) {
		if (const auto& hook = getLLVMBackendHooks().callNameOverride) {
			if (auto overridden = hook(functionPtr)) {
				functionName = *overridden;
			}
		}
	}

	// Use func dialect for external functions to enable better optimization
	// Handle void vs non-void return types
	llvm::SmallVector<mlir::Type> resultTypes;
	if (!llvm::isa<mlir::LLVM::LLVMVoidType>(resultType)) {
		resultTypes.push_back(resultType);
	}

	auto functionType = builder->getFunctionType(argTypes, resultTypes);
	auto funcOp = mlir::func::FuncOp::create(*builder, theModule.getLoc(), functionName, functionType);

	// Mark as private (will be converted to external linkage during lowering if needed)
	funcOp.setPrivate();

	// Sub-32-bit integer arguments must carry an explicit extension attribute:
	// several C ABIs (Darwin AArch64, x86-64 SysV) require the *caller* to
	// sign/zero-extend them, and the natively compiled callee assumes that
	// happened. Without the attribute LLVM emits the call with whatever the
	// register's upper bits held (e.g. bits of a truncated pointer), and the
	// callee mis-reads the argument. The *result* deliberately gets no such
	// attribute: not every ABI guarantees the callee extends a narrow return
	// (AAPCS64 does not), and an unattributed narrow result is always safe --
	// LLVM re-extends it itself before any wider use.
	for (size_t i = 0; i < argStamps.size() && i < argTypes.size(); ++i) {
		if (const char* extensionAttr = getNarrowIntExtensionAttr(argStamps[i])) {
			funcOp.setArgAttr(static_cast<unsigned>(i), extensionAttr, mlir::UnitAttr::get(context));
		}
	}

	// Set function attributes
	setFuncAttributes(funcOp, fnAttrs);

	jitProxyFunctionSymbols.push_back(functionName);
	if (functionPtr == nullptr) {
		functionPtr = ProxyFunctions.getProxyFunctionAddress(functionName);
	}
	jitProxyFunctionTargetAddresses.push_back(functionPtr);
	return mlir::SymbolRefAttr::get(context, functionName);
}

//==---------------------------------==//
//==-- MAIN WORK - Generating MLIR --==//
//==---------------------------------==//
MLIRLoweringProvider::MLIRLoweringProvider(mlir::MLIRContext& context, const engine::Options& options,
                                           MLIRIntrinsicManager& intrinsicManager)
    : intrinsicManager(intrinsicManager), context(&context), options(&options) {
	// Create builder object, which helps to generate MLIR. Create Module, which
	// contains generated MLIR.
	builder = std::make_unique<mlir::OpBuilder>(&context);
	builder->getContext()->loadDialect<mlir::arith::ArithDialect>();
	builder->getContext()->loadDialect<mlir::math::MathDialect>();
	builder->getContext()->loadDialect<mlir::cf::ControlFlowDialect>();
	builder->getContext()->loadDialect<mlir::LLVM::LLVMDialect>();
	builder->getContext()->loadDialect<mlir::func::FuncDialect>();
	this->theModule = mlir::ModuleOp::create(getNameLoc("module"));
	// Store InsertPoint for inserting globals such as Strings or TupleBuffers.
	globalInsertPoint = new mlir::RewriterBase::InsertPoint(theModule.getBody(), theModule.begin());
}

MLIRLoweringProvider::~MLIRLoweringProvider() {
	delete globalInsertPoint;
}

mlir::OwningOpRef<mlir::ModuleOp> MLIRLoweringProvider::generateModuleFromIR(std::shared_ptr<ir::IRGraph> graph) {
	this->ir = std::move(graph);
	// Generate MLIR for all function operations in the IR graph
	const auto& functions = ir->getFunctionOperations();

	// New path: multiple functions via TraceModule
	std::unordered_map<std::string, ::mlir::func::FuncOp> functionDefinitions;
	for (const auto& functionOp : functions) {
		auto defintion = this->generateFunctionDefinitions(*functionOp);
		functionDefinitions.insert({functionOp->getName(), defintion});
	}

	for (const auto& functionOp : functions) {
		ValueFrame frame;
		auto& funcref = functionDefinitions.at(functionOp->getName());
		generateFunction(funcref, *functionOp, frame);
	}

	// If MLIR module creation is incorrect, gracefully emit error message, return
	// nullptr, and continue.
	if (failed(mlir::verify(theModule))) {
		theModule.emitError("module verification error");
		return nullptr;
	}
	return theModule;
}

void MLIRLoweringProvider::generateMLIR(const ir::BasicBlock* basicBlock, ValueFrame& frame) {
	for (auto* operation : basicBlock->getOperations()) {
		// Record which Nautilus op is currently being lowered so
		// getNameLoc() can produce a FileLineColLoc pointing at the
		// right line of the IR source dump.  Cleared after dispatch so
		// helper ops created outside the visitXxx hooks don't inherit
		// a stale location.
		currentOp_ = operation;
		dispatch(operation, frame);
		currentOp_ = nullptr;

		// Shadow-store the op's result into its $N alloca.  Control-flow
		// ops (branch, return) don't register a value and are skipped.
		if (debugInfo_.enableDebug && locationMap_ != nullptr && frame.contains(operation->getIdentifier())) {
			if (auto produced = resolveOperand(operation, frame)) {
				// currentOp_ was just cleared above, so pass the operation's
				// chain explicitly rather than let makeDollarLoc fall back to
				// NO_CHAIN regardless of which region this store is for.
				storeDebugValue(operation, produced,
				                makeDollarLoc(operation, "debug.store", locationMap_->chainIndexOf(operation)));
			}
		}
	}
}

void MLIRLoweringProvider::visitNegate(ir::NegateOperation* negateOperation, ValueFrame& frame) {
	auto input = resolveOperand(negateOperation->getInput(), frame);
	if (isFloat(negateOperation->getStamp())) {
		auto negate = mlir::LLVM::FNegOp::create(*builder, getNameLoc("binOpResult"), input.getType(), input,
		                                         mlir::LLVM::FastmathFlags::none);
		bind(frame, negateOperation, negate);
	} else {
		auto constInt = mlir::arith::ConstantOp::create(*builder, getNameLoc("location"), input.getType(),
		                                                builder->getIntegerAttr(input.getType(), ~0));
		auto negate = mlir::arith::XOrIOp::create(*builder, getNameLoc("comparison"), input, constInt);
		bind(frame, negateOperation, negate);
	}
}

void MLIRLoweringProvider::visitNot(ir::NotOperation* notOperation, ValueFrame& frame) {
	auto input = resolveOperand(notOperation->getInput(), frame);
	auto constInt = getConstBool("loc", true);
	auto negate = mlir::arith::XOrIOp::create(*builder, getNameLoc("comparison"), input, constInt);
	bind(frame, notOperation, negate);
}

void MLIRLoweringProvider::visitSelect(ir::SelectOperation* selectOperation, ValueFrame& frame) {
	auto condition = resolveOperand(selectOperation->getCondition(), frame);
	auto trueValue = resolveOperand(selectOperation->getTrueValue(), frame);
	auto falseValue = resolveOperand(selectOperation->getFalseValue(), frame);
	auto mlirSelectOp =
	    mlir::arith::SelectOp::create(*builder, getNameLoc("selectResult"), condition, trueValue, falseValue);
	bind(frame, selectOperation, mlirSelectOp);
}

void MLIRLoweringProvider::visitOr(ir::OrOperation* orOperation, ValueFrame& frame) {
	auto leftInput = resolveOperand(orOperation->getLeftInput(), frame);
	auto rightInput = resolveOperand(orOperation->getRightInput(), frame);
	auto mlirOrOp = mlir::LLVM::OrOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput);
	bind(frame, orOperation, mlirOrOp);
}

void MLIRLoweringProvider::visitAnd(ir::AndOperation* andOperation, ValueFrame& frame) {
	auto leftInput = resolveOperand(andOperation->getLeftInput(), frame);
	auto rightInput = resolveOperand(andOperation->getRightInput(), frame);
	auto mlirAndOp = mlir::LLVM::AndOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput);
	bind(frame, andOperation, mlirAndOp);
}

::mlir::func::FuncOp MLIRLoweringProvider::generateFunctionDefinitions(const ir::FunctionOperation& functionOp) {
	// Currently, no function definitions other than the main execute function are created.
	// This is a placeholder for future functionality.
	const bool isLLVMCoro = functionOp.getAttribute("coroutine") == "llvm";

	// Generate execute function. Set input/output types and get its entry block.
	// The stamps are collected alongside the types, from the same source, so the
	// indices used for the argument attributes below cannot drift out of step
	// with the signature they annotate.
	llvm::SmallVector<mlir::Type> inputTypes(0);
	llvm::SmallVector<Type> inputStamps(0);
	if (isLLVMCoro) {
		inputTypes.emplace_back(mlir::LLVM::LLVMPointerType::get(context));
		inputStamps.emplace_back(Type::ptr);
	}
	for (auto& inputArg : functionOp.getFunctionBasicBlock().getArguments()) {
		inputTypes.emplace_back(getMLIRType(inputArg->getStamp()));
		inputStamps.emplace_back(inputArg->getStamp());
	}

	// Handle void vs non-void return types (LLVM switched-resume coroutines return `%hdl` as `!llvm.ptr`).
	llvm::SmallVector<mlir::Type> outputTypes;
	if (isLLVMCoro) {
		outputTypes.push_back(mlir::LLVM::LLVMPointerType::get(context));
	} else if (functionOp.getOutputArg() != Type::v) {
		outputTypes.push_back(getMLIRType(functionOp.getOutputArg()));
	}

	auto functionInOutTypes = builder->getFunctionType(inputTypes, outputTypes);

	// Locate the function on the line where its header appears in the IR
	// source dump.  Without this, DIScopeForLLVMFuncOpPass synthesizes a
	// DISubprogram with `line: 0`, which DWARF treats as "no location" —
	// GDB's `step` cannot land inside the function even though per-op
	// !dbg metadata on the body is correct.  The location map records the
	// function's own line for exactly this purpose.
	::mlir::Location loc = getNameLoc("EntryPoint");
	// `emitDebugInfo()`: without a real function line here, the DISubprogram
	// gets `line: 0`, which costs a perf-only compile source attribution on
	// the function entry just as much as it costs GDB's `step`.
	if (debugInfo_.emitDebugInfo() && locationMap_ != nullptr) {
		const uint32_t line = locationMap_->lineOf(&functionOp);
		auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
		auto fileLoc = mlir::FileLineColLoc::get(fileAttr, line, 1);
		loc = mlir::NameLoc::get(builder->getStringAttr(functionOp.getName()), fileLoc);
	}

	// Intentionally do NOT attach a DISubprogramAttr via FusedLoc here.
	// DIScopeForLLVMFuncOpPass, which runs after conversion, materializes a
	// distinct DISubprogram on every llvm.func that lacks one.

	auto mlirFunction = mlir::func::FuncOp::create(*builder, loc, ir->getEmissionName(&functionOp), functionInOutTypes);

	// No `llvm.emit_c_interface`: nothing calls the `_mlir_ciface_*` wrapper
	// it adds, yet LLVM would still optimize it, inlining a full copy of the
	// body, and generate machine code for it.
	//
	// MLIRExecutable::getInvocableFunctionPtr resolves the bare symbol and
	// Executable.hpp's Invocable calls it through a function pointer typed
	// with the traced signature. Its parameters therefore sit on a real C
	// ABI boundary, so where that ABI has the caller extend narrow arguments,
	// saying so here makes the generated signature a faithful implementation of
	// the C prototype it is invoked as and lets LLVM drop the defensive
	// re-extension it otherwise emits in the prologue.
	//
	// Only where the caller is actually required to extend, though: this
	// attribute makes the callee *trust* its caller, and under AAPCS64 nothing
	// extended the argument, so trusting it reads unspecified upper bits. The
	// defensive prologue extension is the correct code there.
	if (callerExtendsNarrowArguments()) {
		for (size_t i = 0; i < inputStamps.size(); ++i) {
			if (const char* extensionAttr = getNarrowIntExtensionAttr(inputStamps[i])) {
				mlirFunction.setArgAttr(static_cast<unsigned>(i), extensionAttr, mlir::UnitAttr::get(context));
			}
		}
	}

	if (isLLVMCoro) {
		mlirFunction->setDiscardableAttr(
		    "passthrough", mlir::ArrayAttr::get(context, {mlir::StringAttr::get(context, "presplitcoroutine")}));
	} else if (functionOp.getOutputArg() != Type::v) {
		// Only set result attributes if the function returns a narrow scalar value
		if (isUnsignedInteger(functionOp.getStamp()) || functionOp.getStamp() == Type::b) {
			mlirFunction.setResultAttr(0, "llvm.zeroext", mlir::UnitAttr::get(context));
		} else if (isSignedInteger(functionOp.getStamp())) {
			mlirFunction.setResultAttr(0, "llvm.signext", mlir::UnitAttr::get(context));
		}
	}

	theModule.push_back(mlirFunction);
	return mlirFunction;
}

void MLIRLoweringProvider::generateFunction(mlir::func::FuncOp& mlirFunction, const ir::FunctionOperation& functionOp,
                                            ValueFrame& frame) {
	// Clear per-function state so that basic block identifiers from a previous
	// function are not incorrectly reused.  Block identifiers are simple numeric
	// strings that restart at 0 for every function, so stale entries would cause
	// the new function's control-flow blocks to alias blocks from the previous
	// function.
	blockMapping.clear();
	definedValues.clear();
	inductionVars.clear();
	debugAllocas_.clear();
	functionAllocaSlots_.clear();
	isLLVMCoroutine_ = false;
	coroId_ = {};
	coroHdl_ = {};
	coroPromise_ = {};
	coroCompleteBlock_ = nullptr;
	coroCleanupBlock_ = nullptr;
	coroEndBlock_ = nullptr;
	currentFunction_ = &functionOp;
	transport_ = CapturedExceptionTransport(functionOp);
	currentFunctionHeaderLine_ = locationMap_ != nullptr ? locationMap_->lineOf(&functionOp) : 0;

	if (functionOp.getAttribute("coroutine") == "llvm") {
		generateLLVMCoroutineFunction(mlirFunction, functionOp, frame);
		return;
	}

	// add entry block for the function
	mlirFunction.addEntryBlock();

	// Set InsertPoint to beginning of the execute function.
	builder->setInsertionPointToStart(&mlirFunction.getBody().front());

	// Materialise the function's alloca table into one LLVM alloca per
	// entry, pinned at the prologue.  visitAlloca() just looks the slot up
	// by index later.  Doing this here (rather than per-use) replaces the
	// old hoisting phase: the alloca order is determined by the trace's
	// allocaSpecs vector, not by the position of the AllocaOperation in
	// any block.
	const auto& allocaSpecs = functionOp.getAllocaSpecs();
	if (!allocaSpecs.empty()) {
		auto i8Type = builder->getI8Type();
		auto ptrTy = LLVM::LLVMPointerType::get(context);
		auto i64Ty = IntegerType::get(context, 64);
		functionAllocaSlots_.reserve(allocaSpecs.size());
		for (const auto& spec : allocaSpecs) {
			Value sizeVal = LLVM::ConstantOp::create(*builder, getNameLoc("location"), i64Ty,
			                                         builder->getI64IntegerAttr(spec.size));
			auto align = static_cast<uint32_t>(std::max<size_t>(spec.align, 1));
			auto slot = LLVM::AllocaOp::create(*builder, getNameLoc("location"), ptrTy, i8Type, sizeVal, align);
			functionAllocaSlots_.emplace_back(slot);
		}
	}

	// Store references to function args in the valueMap map.
	auto valueMapIterator = mlirFunction.args_begin();
	const auto& irArgs = functionOp.getFunctionBasicBlock().getArguments();
	for (int i = 0; i < (int) irArgs.size(); ++i) {
		bind(frame, irArgs.at(i), valueMapIterator[i]);
		// When debug info is active, tag the entry-block argument with a
		// `$N` NameLoc and emit a store into its shadow alloca. The store is
		// attributed to the line the argument is printed on -- the entry
		// block's header -- not to the function header, so it points at the
		// `$N` it actually saves.
		if (debugInfo_.enableDebug && locationMap_ != nullptr) {
			auto argNameLoc = makeDollarLoc(irArgs.at(i), "arg");
			mlirFunction.getArgument(i).setLoc(argNameLoc);
			auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
			const uint32_t argLine = locationMap_->lineOf(irArgs.at(i)) != 0 ? locationMap_->lineOf(irArgs.at(i))
			                                                                 : currentFunctionHeaderLine_;
			auto storeLoc = mlir::FileLineColLoc::get(fileAttr, argLine, 1);
			storeDebugValue(irArgs.at(i), mlirFunction.getArgument(i), storeLoc);
		}
	}

	// Generate MLIR for operations in function body (BasicBlock).
	generateMLIR(&functionOp.getFunctionBasicBlock(), frame);

	// Don't add the function again - it's already been added in generateFunctionDefinitions
}

void MLIRLoweringProvider::generateLLVMCoroutineFunction(mlir::func::FuncOp& mlirFunction,
                                                         const ir::FunctionOperation& functionOp, ValueFrame& frame) {
	isLLVMCoroutine_ = true;

	auto ptrTy = LLVM::LLVMPointerType::get(context);
	auto tokenTy = LLVM::LLVMTokenType::get(context);
	auto i1Ty = builder->getI1Type();
	auto i8Ty = builder->getI8Type();
	auto i32Ty = builder->getI32Type();
	auto i64Ty = builder->getI64Type();

	// Ensure runtime allocator helpers are declared in the module.
	if (!theModule.lookupSymbol<mlir::func::FuncOp>("__nautilus_coro_alloc")) {
		insertExternalFunction("__nautilus_coro_alloc", reinterpret_cast<void*>(&__nautilus_coro_alloc), ptrTy, {i64Ty},
		                       {Type::ui64}, FunctionAttributes {});
	}
	if (!theModule.lookupSymbol<mlir::func::FuncOp>("__nautilus_coro_free")) {
		insertExternalFunction("__nautilus_coro_free", reinterpret_cast<void*>(&__nautilus_coro_free),
		                       LLVM::LLVMVoidType::get(context), {ptrTy}, {Type::ptr}, FunctionAttributes {});
	}

	auto* entryBlock = mlirFunction.addEntryBlock();
	builder->setInsertionPointToStart(entryBlock);
	const auto loc = getNameLoc("coroPrologue");

	// Materialize Nautilus stack allocas in entryBlock before `llvm.intr.coro.begin`
	// so LLVM's CoroSplit promotes any cross-suspend allocas into the coroutine frame.
	const auto& allocaSpecs = functionOp.getAllocaSpecs();
	if (!allocaSpecs.empty()) {
		functionAllocaSlots_.reserve(allocaSpecs.size());
		for (const auto& spec : allocaSpecs) {
			Value sizeVal = LLVM::ConstantOp::create(*builder, loc, i64Ty, builder->getI64IntegerAttr(spec.size));
			auto align = static_cast<uint32_t>(std::max<size_t>(spec.align, 1));
			auto slot = LLVM::AllocaOp::create(*builder, loc, ptrTy, i8Ty, sizeVal, align);
			functionAllocaSlots_.emplace_back(slot);
		}
	}

	// Allocate the promise at `%hdl + 16` (`CoroFrameHeader` layout):
	//   +0  (%hdl + 16): onComplete (ptr, 8B)
	//   +8  (%hdl + 24): userCtx    (ptr, 8B)
	//   +16 (%hdl + 32): state      (i32, 4B)
	//   +20 (%hdl + 36): flags      (i32, 4B)
	//   +24 (%hdl + 40): result     (8B when non-void)
	const uint64_t promiseBytes = (functionOp.getOutputArg() == Type::v) ? 24 : 32;
	auto promiseArrayTy = LLVM::LLVMArrayType::get(i8Ty, promiseBytes);
	Value oneI64 = LLVM::ConstantOp::create(*builder, loc, i64Ty, builder->getI64IntegerAttr(1));
	coroPromise_ = LLVM::AllocaOp::create(*builder, loc, ptrTy, promiseArrayTy, oneI64, /*alignment=*/8u);

	Value align8I32 = LLVM::ConstantOp::create(*builder, loc, i32Ty, builder->getI32IntegerAttr(8));
	Value nullPtr = LLVM::ZeroOp::create(*builder, loc, ptrTy);
	coroId_ = LLVM::CoroIdOp::create(*builder, loc, tokenTy, align8I32, coroPromise_, nullPtr, nullPtr);

	auto* region = &mlirFunction.getBody();
	auto* allocHeapBlock = new ::mlir::Block();
	auto* coroBeginBlock = new ::mlir::Block();
	auto* coroBodyEntry = new ::mlir::Block();
	coroCleanupBlock_ = new ::mlir::Block();
	coroEndBlock_ = new ::mlir::Block();
	region->push_back(allocHeapBlock);
	region->push_back(coroBeginBlock);
	region->push_back(coroBodyEntry);
	region->push_back(coroCleanupBlock_);
	region->push_back(coroEndBlock_);

	coroBeginBlock->addArgument(ptrTy, loc);
	coroBeginBlock->addArgument(i32Ty, loc);

	Value preallocBuf = mlirFunction.getArgument(0);
	Value zeroFlags = LLVM::ConstantOp::create(*builder, loc, i32Ty, builder->getI32IntegerAttr(0));
	Value preallocIsNull = LLVM::ICmpOp::create(*builder, loc, LLVM::ICmpPredicate::eq, preallocBuf, nullPtr);
	cf::CondBranchOp::create(*builder, loc, preallocIsNull, allocHeapBlock, ValueRange {}, coroBeginBlock,
	                         ValueRange {preallocBuf, zeroFlags});

	// Heap allocation path (`preallocBuf == nullptr`).
	builder->setInsertionPointToStart(allocHeapBlock);
	Value frameSize = LLVM::CoroSizeOp::create(*builder, loc, i64Ty);
	auto allocFn = theModule.lookupSymbol<mlir::func::FuncOp>("__nautilus_coro_alloc");
	auto heapCall = mlir::func::CallOp::create(*builder, loc, allocFn, ValueRange {frameSize});
	Value ownedFlags = LLVM::ConstantOp::create(
	    *builder, loc, i32Ty, builder->getI32IntegerAttr(static_cast<int32_t>(CoroFrameHeader::kFlagOwnedAlloc)));
	cf::BranchOp::create(*builder, loc, coroBeginBlock, ValueRange {heapCall.getResult(0), ownedFlags});

	// `coro.begin` + header zero-init + initial suspend (`suspend_always`).
	builder->setInsertionPointToStart(coroBeginBlock);
	Value memPtr = coroBeginBlock->getArgument(0);
	Value flagsVal = coroBeginBlock->getArgument(1);
	coroHdl_ = LLVM::CoroBeginOp::create(*builder, loc, ptrTy, coroId_, memPtr);

	auto gepPromise = [&](int64_t byteOffset) -> Value {
		if (byteOffset == 0) {
			return coroPromise_;
		}
		Value off = LLVM::ConstantOp::create(*builder, loc, i64Ty, builder->getI64IntegerAttr(byteOffset));
		return LLVM::GEPOp::create(*builder, loc, ptrTy, i8Ty, coroPromise_, ArrayRef<Value> {off});
	};

	Value nullInit = LLVM::ZeroOp::create(*builder, loc, ptrTy);
	Value zeroState = LLVM::ConstantOp::create(*builder, loc, i32Ty, builder->getI32IntegerAttr(0));
	LLVM::StoreOp::create(*builder, loc, nullInit, gepPromise(0));
	LLVM::StoreOp::create(*builder, loc, nullInit, gepPromise(8));
	LLVM::StoreOp::create(*builder, loc, zeroState, gepPromise(16));
	LLVM::StoreOp::create(*builder, loc, flagsVal, gepPromise(20));

	// Bind user arguments (`mlirFunction.getArgument(i + 1)`): LLVM's CoroSplit
	// automatically spills any parameter used after the initial suspend.
	const auto& irArgs = functionOp.getFunctionBasicBlock().getArguments();
	for (size_t i = 0; i < irArgs.size(); ++i) {
		const unsigned argIdx = static_cast<unsigned>(i + 1);
		bind(frame, irArgs.at(i), mlirFunction.getArgument(argIdx));
		if (debugInfo_.enableDebug && locationMap_ != nullptr) {
			auto argNameLoc = makeDollarLoc(irArgs.at(i), "arg");
			mlirFunction.getArgument(argIdx).setLoc(argNameLoc);
			auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
			const uint32_t argLine = locationMap_->lineOf(irArgs.at(i)) != 0 ? locationMap_->lineOf(irArgs.at(i))
			                                                                 : currentFunctionHeaderLine_;
			auto storeLoc = mlir::FileLineColLoc::get(fileAttr, argLine, argLine != 0 ? 1 : 0);
			storeDebugValue(irArgs.at(i), mlirFunction.getArgument(argIdx), storeLoc);
		}
	}

	Value initSave = LLVM::CoroSaveOp::create(*builder, loc, tokenTy, coroHdl_);
	Value falseI1 = LLVM::ConstantOp::create(*builder, loc, i1Ty, builder->getBoolAttr(false));
	Value initSusp = LLVM::CoroSuspendOp::create(*builder, loc, i8Ty, initSave, falseI1);
	llvm::SmallVector<llvm::APInt, 2> initCases {llvm::APInt(8, 0), llvm::APInt(8, 1)};
	llvm::SmallVector<::mlir::Block*, 2> initDests {coroBodyEntry, coroCleanupBlock_};
	llvm::SmallVector<::mlir::ValueRange, 2> initCaseOps {ValueRange {}, ValueRange {}};
	LLVM::SwitchOp::create(*builder, loc, initSusp, coroEndBlock_, ValueRange {}, initCases, initDests, initCaseOps);

	// Lower coroutine body starting at `coroBodyEntry`.
	blockMapping[functionOp.getFunctionBasicBlock().getIdentifier()] = coroBodyEntry;
	builder->setInsertionPointToStart(coroBodyEntry);
	generateMLIR(&functionOp.getFunctionBasicBlock(), frame);

	// Shared completion epilogue (if at least one `co_return` is reachable).
	if (coroCompleteBlock_ != nullptr) {
		builder->setInsertionPointToStart(coroCompleteBlock_);
		Value doneState = LLVM::ConstantOp::create(
		    *builder, loc, i32Ty, builder->getI32IntegerAttr(static_cast<int32_t>(CoroFrameHeader::kDoneState)));
		LLVM::StoreOp::create(*builder, loc, doneState, gepPromise(16));
		Value nullResume = LLVM::ZeroOp::create(*builder, loc, ptrTy);
		LLVM::StoreOp::create(*builder, loc, nullResume, coroHdl_);

		Value cbPtr = LLVM::LoadOp::create(*builder, loc, ptrTy, gepPromise(0));
		Value cbIsNull = LLVM::ICmpOp::create(*builder, loc, LLVM::ICmpPredicate::eq, cbPtr, nullResume);
		auto* invokeCbBlock = new ::mlir::Block();
		region->push_back(invokeCbBlock);
		cf::CondBranchOp::create(*builder, loc, cbIsNull, coroEndBlock_, ValueRange {}, invokeCbBlock, ValueRange {});

		builder->setInsertionPointToStart(invokeCbBlock);
		Value ctxPtr = LLVM::LoadOp::create(*builder, loc, ptrTy, gepPromise(8));
		auto cbFnTy = LLVM::LLVMFunctionType::get(LLVM::LLVMVoidType::get(context), {ptrTy, ptrTy});
		LLVM::CallOp::create(*builder, loc, cbFnTy, ValueRange {cbPtr, ctxPtr, coroHdl_});
		cf::BranchOp::create(*builder, loc, coroEndBlock_, ValueRange {});
	}

	// Shared destroy/cleanup epilogue.
	builder->setInsertionPointToStart(coroCleanupBlock_);
	Value curFlags = LLVM::LoadOp::create(*builder, loc, i32Ty, gepPromise(20));
	Value freePtr = LLVM::CoroFreeOp::create(*builder, loc, ptrTy, coroId_, coroHdl_);
	Value ownedMask = LLVM::ConstantOp::create(
	    *builder, loc, i32Ty, builder->getI32IntegerAttr(static_cast<int32_t>(CoroFrameHeader::kFlagOwnedAlloc)));
	Value masked = LLVM::AndOp::create(*builder, loc, curFlags, ownedMask);
	Value zeroI32 = LLVM::ConstantOp::create(*builder, loc, i32Ty, builder->getI32IntegerAttr(0));
	Value isOwned = LLVM::ICmpOp::create(*builder, loc, LLVM::ICmpPredicate::ne, masked, zeroI32);
	Value nullFree = LLVM::ZeroOp::create(*builder, loc, ptrTy);
	Value hasFreePtr = LLVM::ICmpOp::create(*builder, loc, LLVM::ICmpPredicate::ne, freePtr, nullFree);
	Value shouldFree = LLVM::AndOp::create(*builder, loc, isOwned, hasFreePtr);
	auto* callFreeBlock = new ::mlir::Block();
	region->push_back(callFreeBlock);
	cf::CondBranchOp::create(*builder, loc, shouldFree, callFreeBlock, ValueRange {}, coroEndBlock_, ValueRange {});

	builder->setInsertionPointToStart(callFreeBlock);
	auto freeFn = theModule.lookupSymbol<mlir::func::FuncOp>("__nautilus_coro_free");
	mlir::func::CallOp::create(*builder, loc, freeFn, ValueRange {freePtr});
	cf::BranchOp::create(*builder, loc, coroEndBlock_, ValueRange {});

	// Shared `coro.end` + `return %hdl`.
	builder->setInsertionPointToStart(coroEndBlock_);
	Value nullEndHdl = LLVM::ZeroOp::create(*builder, loc, ptrTy);
	Value falseEnd = LLVM::ConstantOp::create(*builder, loc, i1Ty, builder->getBoolAttr(false));
	Value noneTok = LLVM::NoneTokenOp::create(*builder, loc);
	LLVM::CoroEndOp::create(*builder, loc, i1Ty, nullEndHdl, falseEnd, noneTok);
	mlir::func::ReturnOp::create(*builder, loc, ValueRange {coroHdl_});
}

void MLIRLoweringProvider::visitLoad(ir::LoadOperation* loadOp, ValueFrame& frame) {
	auto address = resolveOperand(loadOp->getAddress(), frame);
	auto mlirLoadOp =
	    mlir::LLVM::LoadOp::create(*builder, getNameLoc("loadedValue"), getMLIRType(loadOp->getStamp()), address);
	bind(frame, loadOp, mlirLoadOp);
}

void MLIRLoweringProvider::visitConstInt(ir::ConstIntOperation* constIntOp, ValueFrame& frame) {
	bind(frame, constIntOp, getConstInt("ConstantOp", constIntOp->getStamp(), constIntOp->getValue()));
}

void MLIRLoweringProvider::visitConstPtr(ir::ConstPtrOperation* constPtr, ValueFrame& frame) {
	auto val = (int64_t) constPtr->getValue();
	auto constInt = mlir::arith::ConstantOp::create(*builder, getNameLoc("location"), builder->getI64Type(),
	                                                builder->getIntegerAttr(builder->getI64Type(), val));

	auto elementAddress = mlir::LLVM::IntToPtrOp::create(
	    *builder, getNameLoc("fieldAccess"), mlir::LLVM::LLVMPointerType::get(context), mlir::ValueRange(constInt));
	bind(frame, constPtr, elementAddress);
}

void MLIRLoweringProvider::visitConstFloat(ir::ConstFloatOperation* constFloatOp, ValueFrame& frame) {
	if (isFloat(constFloatOp->getStamp())) {
		auto floatType = (constFloatOp->getStamp() == Type::f32) ? builder->getF32Type() : builder->getF64Type();
		bind(frame, constFloatOp,
		     mlir::LLVM::ConstantOp::create(*builder, getNameLoc("constantFloat"), floatType,
		                                    builder->getFloatAttr(floatType, constFloatOp->getValue())));
	}
}

//==---------------------------==//
//==-- ARITHMETIC OPERATIONS --==//
//==---------------------------==//
void MLIRLoweringProvider::visitAdd(ir::AddOperation* addOp, ValueFrame& frame) {
	auto leftInput = resolveOperand(addOp->getLeftInput(), frame);
	auto rightInput = resolveOperand(addOp->getRightInput(), frame);
	if (addOp->getLeftInput()->getStamp() == Type::ptr) {
		// if we add something to a ptr we have to use a llvm getelementptr
		mlir::Value elementAddress =
		    mlir::LLVM::GEPOp::create(*builder, getNameLoc("fieldAccess"), mlir::LLVM::LLVMPointerType::get(context),
		                              builder->getI8Type(), leftInput, mlir::ArrayRef<mlir::Value>({rightInput}));
		bind(frame, addOp, elementAddress);
	} else if (isFloat(addOp->getStamp())) {
		auto mlirAddOp = mlir::LLVM::FAddOp::create(*builder, getNameLoc("binOpResult"), leftInput.getType(), leftInput,
		                                            rightInput, mlir::LLVM::FastmathFlags::none);
		bind(frame, addOp, mlirAddOp);
	} else {
		if (!inductionVars.contains(addOp->getLeftInput()->getIdentifier())) {
			if (!frame.contains(addOp->getIdentifier())) {
				auto mlirAddOp = mlir::LLVM::AddOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput);
				bind(frame, addOp, mlirAddOp);
			} else {
				auto mlirAddOp = mlir::LLVM::AddOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput);
				bind(frame, addOp, mlirAddOp);
			}
		}
	}
}

void MLIRLoweringProvider::visitSub(ir::SubOperation* subIntOp, ValueFrame& frame) {
	auto leftInput = resolveOperand(subIntOp->getLeftInput(), frame);
	auto rightInput = resolveOperand(subIntOp->getRightInput(), frame);
	if (subIntOp->getLeftInput()->getStamp() == Type::ptr) {
		// if we add something to a ptr we have to use a llvm getelementptr
		mlir::Value elementAddress =
		    mlir::LLVM::GEPOp::create(*builder, getNameLoc("fieldAccess"), mlir::LLVM::LLVMPointerType::get(context),
		                              builder->getI8Type(), leftInput, mlir::ArrayRef<mlir::Value>({rightInput}));
		bind(frame, subIntOp, elementAddress);
	} else if (isFloat(subIntOp->getStamp())) {
		auto mlirSubOp =
		    mlir::LLVM::FSubOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput,
		                               mlir::LLVM::FastmathFlagsAttr::get(context, mlir::LLVM::FastmathFlags::none));
		bind(frame, subIntOp, mlirSubOp);
	} else {
		auto mlirSubOp = mlir::LLVM::SubOp::create(*builder, getNameLoc("binOpResult"), leftInput, rightInput);
		bind(frame, subIntOp, mlirSubOp);
	}
}

void MLIRLoweringProvider::visitMul(ir::MulOperation* mulOp, ValueFrame& frame) {
	auto leftInput = resolveOperand(mulOp->getLeftInput(), frame);
	auto rightInput = resolveOperand(mulOp->getRightInput(), frame);
	auto resultType = leftInput.getType();
	if (isFloat(mulOp->getStamp())) {
		auto mlirMulOp = mlir::LLVM::FMulOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput,
		                                            rightInput, mlir::LLVM::FastmathFlags::none);
		bind(frame, mulOp, mlirMulOp);
	} else {
		auto mlirMulOp =
		    mlir::LLVM::MulOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput, rightInput);
		bind(frame, mulOp, mlirMulOp);
	}
}

void MLIRLoweringProvider::visitDiv(ir::DivOperation* divIntOp, ValueFrame& frame) {
	auto leftInput = resolveOperand(divIntOp->getLeftInput(), frame);
	auto rightInput = resolveOperand(divIntOp->getRightInput(), frame);
	auto resultType = leftInput.getType();
	if (isFloat(divIntOp->getStamp())) {
		auto mlirDivOp = mlir::LLVM::FDivOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput,
		                                            rightInput, mlir::LLVM::FastmathFlags::none);
		bind(frame, divIntOp, mlirDivOp);
	} else {
		if (isSignedInteger(divIntOp->getStamp())) {
			auto mlirDivOp =
			    mlir::LLVM::SDivOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput, rightInput);
			bind(frame, divIntOp, mlirDivOp);
		} else {
			auto mlirDivOp =
			    mlir::LLVM::UDivOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput, rightInput);
			bind(frame, divIntOp, mlirDivOp);
		}
	}
}

void MLIRLoweringProvider::visitMod(ir::ModOperation* modIntOp, ValueFrame& frame) {
	auto leftInput = resolveOperand(modIntOp->getLeftInput(), frame);
	auto rightInput = resolveOperand(modIntOp->getRightInput(), frame);
	auto resultType = leftInput.getType();
	if (isFloat(modIntOp->getStamp())) {
		auto mlirDivOp = mlir::LLVM::FRemOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput,
		                                            rightInput, mlir::LLVM::FastmathFlags::none);
		bind(frame, modIntOp, mlirDivOp);
	} else {
		if (isSignedInteger(modIntOp->getStamp())) {
			auto mlirDivOp =
			    mlir::arith::RemSIOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput, rightInput);
			bind(frame, modIntOp, mlirDivOp);
		} else {
			auto mlirDivOp =
			    mlir::arith::RemUIOp::create(*builder, getNameLoc("binOpResult"), resultType, leftInput, rightInput);
			bind(frame, modIntOp, mlirDivOp);
		}
	}
}

void MLIRLoweringProvider::visitStore(ir::StoreOperation* storeOp, ValueFrame& frame) {
	auto value = resolveOperand(storeOp->getValue(), frame);
	auto address = resolveOperand(storeOp->getAddress(), frame);
	mlir::LLVM::StoreOp::create(*builder, getNameLoc("outputStore"), value, address);
}

void MLIRLoweringProvider::visitReturn(ir::ReturnOperation* returnOp, ValueFrame& frame) {
	if (isLLVMCoroutine_) {
		const auto loc = getNameLoc("coroReturn");
		if (returnOp->hasReturnValue()) {
			Value retVal = resolveOperand(returnOp->getReturnValue(), frame);
			auto ptrTy = LLVM::LLVMPointerType::get(context);
			auto i8Ty = builder->getI8Type();
			auto i64Ty = builder->getI64Type();
			Value off24 = LLVM::ConstantOp::create(*builder, loc, i64Ty, builder->getI64IntegerAttr(24));
			Value resPtr = LLVM::GEPOp::create(*builder, loc, ptrTy, i8Ty, coroPromise_, ArrayRef<Value> {off24});
			LLVM::StoreOp::create(*builder, loc, retVal, resPtr);
		}
		if (coroCompleteBlock_ == nullptr) {
			coroCompleteBlock_ = new ::mlir::Block();
			builder->getInsertionBlock()->getParent()->push_back(coroCompleteBlock_);
		}
		cf::BranchOp::create(*builder, loc, coroCompleteBlock_, ValueRange {});
		return;
	}
	// Insert return into function block.
	// Use func::ReturnOp for func::FuncOp functions (not LLVM::ReturnOp)
	if (!returnOp->hasReturnValue()) {
		mlir::func::ReturnOp::create(*builder, getNameLoc("return"), mlir::ValueRange());
	} else {
		mlir::func::ReturnOp::create(*builder, getNameLoc("return"), resolveOperand(returnOp->getReturnValue(), frame));
	}
}

void MLIRLoweringProvider::visitCall(ir::CallOperation* callOp, ValueFrame& frame) {
	// The callee's table entry decides what this call is. An internal target
	// was emitted as a func::FuncOp under this same emission name, so the
	// symbol is guaranteed to be there -- no probe, and no chance of a
	// demangled C++ name colliding with a traced function and silently
	// retargeting the call.
	const auto& target = ir->getFunctionTarget(callOp->getCalleeId());

	if (isLLVMCoroutine_) {
		const auto intrinsicRaw = static_cast<uint32_t>(target.getIntrinsic());
		if (intrinsicRaw == getCoroFramePtrIntrinsicRawId()) {
			bind(frame, callOp, coroHdl_);
			return;
		}
		if (intrinsicRaw == getCoroSuspendIfIntrinsicRawId()) {
			const auto loc = getNameLoc("coroSuspend");
			Value cond = resolveOperand(callOp->getInputArguments()[0], frame);
			auto* currentBlock = builder->getInsertionBlock();
			auto* region = currentBlock->getParent();
			auto* doSuspendBlock = new ::mlir::Block();
			auto* afterSuspendBlock = new ::mlir::Block();
			region->getBlocks().insert(std::next(::mlir::Region::iterator(currentBlock)), doSuspendBlock);
			region->getBlocks().insert(std::next(::mlir::Region::iterator(doSuspendBlock)), afterSuspendBlock);

			cf::CondBranchOp::create(*builder, loc, cond, doSuspendBlock, ValueRange {}, afterSuspendBlock,
			                         ValueRange {});

			builder->setInsertionPointToStart(doSuspendBlock);
			auto tokenTy = LLVM::LLVMTokenType::get(context);
			auto i1Ty = builder->getI1Type();
			auto i8Ty = builder->getI8Type();
			Value saveTok = LLVM::CoroSaveOp::create(*builder, loc, tokenTy, coroHdl_);
			Value falseI1 = LLVM::ConstantOp::create(*builder, loc, i1Ty, builder->getBoolAttr(false));
			Value suspVal = LLVM::CoroSuspendOp::create(*builder, loc, i8Ty, saveTok, falseI1);
			llvm::SmallVector<llvm::APInt, 2> caseVals {llvm::APInt(8, 0), llvm::APInt(8, 1)};
			llvm::SmallVector<::mlir::Block*, 2> caseDests {afterSuspendBlock, coroCleanupBlock_};
			llvm::SmallVector<::mlir::ValueRange, 2> caseOps {ValueRange {}, ValueRange {}};
			LLVM::SwitchOp::create(*builder, loc, suspVal, coroEndBlock_, ValueRange {}, caseVals, caseDests, caseOps);

			builder->setInsertionPointToStart(afterSuspendBlock);
			return;
		}
	}

	// An intrinsic is an external callee this backend may expand in place.
	// The linkage was decided when the callee was interned, so this is an id
	// lookup rather than a match against the raw address. Failing to find a
	// handler is not an error: the target keeps its address, and falling
	// through emits the ordinary call to it.
	if (auto intrinsic = intrinsicManager.getIntrinsic(target.getIntrinsic())) {
		// Intrinsic handlers (plugins) read the call's arguments straight
		// from the block-scoped frame, so seed any cross-block operand into
		// it first -- the frame-side equivalent of resolveOperand's
		// `definedValues` fallback.
		for (auto* input : callOp->getInputs()) {
			if (input != nullptr && !frame.contains(input->getIdentifier())) {
				frame.setValue(input->getIdentifier(), resolveOperand(input, frame));
			}
		}
		const auto& intrinsicFunction = *intrinsic;
		if (intrinsicFunction(builder, callOp, frame)) {
			// Handlers bind their result into the block-scoped frame only;
			// record it in `definedValues` too so a later block can resolve
			// it as a cross-block operand, as `bind` does for regular ops.
			if (frame.contains(callOp->getIdentifier())) {
				definedValues[callOp] = frame.getValue(callOp->getIdentifier());
			}
			return;
		}
	}

	const bool isInternalFunction = target.getLinkage() == ir::Linkage::Internal;

	// An external call may still be renamed by the inlining plugin, which
	// matches registered bitcode on the hex-formatted runtime address.
	const std::string functionName = [&]() -> std::string {
		if (!isInternalFunction && options->getOptionOrDefault("mlir.inline_invoke_calls", false)) {
			if (const auto& hook = getLLVMBackendHooks().callNameOverride) {
				if (auto overridden = hook(target.getAddress())) {
					return *overridden;
				}
			}
		}
		return target.getName().forEmission();
	}();

	// Collect function arguments
	std::vector<mlir::Value> functionArgs;
	for (const auto& arg : callOp->getInputArguments()) {
		functionArgs.push_back(resolveOperand(arg, frame));
	}

	// Internal targets, and externals already declared by an earlier call
	// site, resolve straight to their existing declaration -- unless this
	// call needs exception handling and none has been emitted for it yet.
	if (auto func = theModule.lookupSymbol<mlir::func::FuncOp>(functionName);
	    func && !callOp->requiresExceptionHandling()) {
		// Function already exists in func dialect - use func::CallOp
		if (callOp->getStamp() != Type::v) {
			auto res = mlir::func::CallOp::create(*builder, getNameLoc("funcCall"), func, functionArgs);
			bind(frame, callOp, res.getResult(0));
		} else {
			mlir::func::CallOp::create(*builder, getNameLoc("funcCall"), func, functionArgs);
		}
		return;
	}

	// Function doesn't exist yet - create external function declaration using func dialect
	std::vector<Type> argStamps;
	argStamps.reserve(callOp->getInputArguments().size());
	for (const auto& arg : callOp->getInputArguments()) {
		argStamps.push_back(arg->getStamp());
	}
	if (!theModule.lookupSymbol<mlir::func::FuncOp>(functionName)) {
		insertExternalFunction(functionName, target.getAddress(), getMLIRType(callOp->getStamp()),
		                       getMLIRType(callOp->getInputArguments()), argStamps, callOp->getFunctionAttributes());
	}

	// A potentially-throwing call with no active destructors (pad == nullptr)
	// has nothing to clean up on unwind, so it lowers to a plain call: the
	// exception propagates natively through this unwindable frame. Only calls
	// with a landing pad need the invoke/landingpad and the personality
	// function.
	const ir::LandingPadBlock* pad = transport_.getPadForCall(callOp);

	if (callOp->requiresExceptionHandling() && pad != nullptr && pad->block != nullptr) {
		const auto location = getNameLoc("invoke");
		auto callee = mlir::FlatSymbolRefAttr::get(context, functionName);
		auto* currentBlock = builder->getInsertionBlock();
		auto* region = currentBlock->getParent();
		auto* normalBlock = new mlir::Block();
		auto* unwindBlock = new mlir::Block();
		region->getBlocks().insert(std::next(mlir::Region::iterator(currentBlock)), normalBlock);
		region->push_back(unwindBlock);

		llvm::SmallVector<mlir::Type> resultTypes;
		if (callOp->getStamp() != Type::v) {
			resultTypes.push_back(getMLIRType(callOp->getStamp()));
		}
		auto invoke = mlir::LLVM::InvokeOp::create(*builder, location, resultTypes, callee, functionArgs, normalBlock,
		                                           mlir::ValueRange {}, unwindBlock, mlir::ValueRange {});

		// The Itanium C++ ABI represents the active exception as {ptr, i32}.
		// The landing pad is cleanup-only: destructors run in reverse construction
		// order and llvm.resume continues unwinding to the native caller.
		builder->setInsertionPointToStart(unwindBlock);
		auto ptrType = mlir::LLVM::LLVMPointerType::get(context);
		auto selectorType = builder->getI32Type();
		auto exceptionType = mlir::LLVM::LLVMStructType::getLiteral(context, {ptrType, selectorType});
		auto landingPad =
		    mlir::LLVM::LandingpadOp::create(*builder, location, exceptionType, true, mlir::ValueRange {});

		generateMLIR(pad->block, frame);

		mlir::LLVM::ResumeOp::create(*builder, location, landingPad.getResult());

		// convert-func-to-llvm forwards this discardable attribute onto the
		// resulting llvm.func. Declare the ABI personality directly in the LLVM
		// dialect so the final module has a typed symbol to reference.
		auto parentFunction = currentBlock->getParentOp();
		parentFunction->setDiscardableAttr("personality",
		                                   mlir::FlatSymbolRefAttr::get(context, "__gxx_personality_v0"));
		if (!theModule.lookupSymbol<mlir::LLVM::LLVMFuncOp>("__gxx_personality_v0")) {
			mlir::PatternRewriter::InsertionGuard insertGuard(*builder);
			builder->restoreInsertionPoint(*globalInsertPoint);
			auto personalityType = mlir::LLVM::LLVMFunctionType::get(builder->getI32Type(), {}, true);
			mlir::LLVM::LLVMFuncOp::create(*builder, theModule.getLoc(), "__gxx_personality_v0", personalityType);
		}

		builder->setInsertionPointToStart(normalBlock);
		if (callOp->getStamp() != Type::v) {
			bind(frame, callOp, invoke.getResult());
		}
		return;
	}

	// Now lookup the function we just created and call it using func::CallOp
	auto func = theModule.lookupSymbol<mlir::func::FuncOp>(functionName);
	if (callOp->getStamp() != Type::v) {
		auto res = mlir::func::CallOp::create(*builder, getNameLoc("funcCall"), func, functionArgs);
		bind(frame, callOp, res.getResult(0));
	} else {
		mlir::func::CallOp::create(*builder, getNameLoc("funcCall"), func, functionArgs);
	}
}

void MLIRLoweringProvider::visitIndirectCall(ir::IndirectCallOperation* indirectCallOp, ValueFrame& frame) {
	auto calleePtr = resolveOperand(indirectCallOp->getFunctionPtrOperand(), frame);
	std::vector<mlir::Value> callArgs;
	std::vector<mlir::Type> argTypes;
	for (const auto& arg : indirectCallOp->getInputArguments()) {
		callArgs.push_back(resolveOperand(arg, frame));
		argTypes.push_back(getMLIRType(arg->getStamp()));
	}
	auto resultMLIRType = getMLIRType(indirectCallOp->getStamp());
	auto fnType = mlir::LLVM::LLVMFunctionType::get(resultMLIRType, argTypes);

	// See visitCall: only calls with an actual landing pad (live
	// destructors) need the invoke/landingpad machinery; pad-less calls fall
	// through to the plain LLVM call below and the exception propagates
	// natively through this unwindable frame.
	const ir::LandingPadBlock* pad = transport_.getPadForCall(indirectCallOp);

	if (indirectCallOp->requiresExceptionHandling() && pad != nullptr && pad->block != nullptr) {
		auto* currentBlock = builder->getInsertionBlock();
		auto* region = currentBlock->getParent();
		auto* normalBlock = new mlir::Block();
		auto* unwindBlock = new mlir::Block();
		region->getBlocks().insert(std::next(mlir::Region::iterator(currentBlock)), normalBlock);
		region->push_back(unwindBlock);

		llvm::SmallVector<mlir::Type> resultTypes;
		if (indirectCallOp->getStamp() != Type::v) {
			resultTypes.push_back(resultMLIRType);
		}

		// For indirect calls the function-pointer value must be in the
		// callee_operands segment, not forwarded as a FlatSymbolRefAttr.
		llvm::SmallVector<mlir::Value> calleeOperands;
		calleeOperands.push_back(calleePtr);
		calleeOperands.append(callArgs.begin(), callArgs.end());

		auto invoke = mlir::LLVM::InvokeOp::create(*builder, getNameLoc("indirectInvoke"), resultTypes,
		                                           /*var_callee_type=*/mlir::TypeAttr {},
		                                           /*callee=*/mlir::FlatSymbolRefAttr {}, calleeOperands,
		                                           /*arg_attrs=*/mlir::ArrayAttr {},
		                                           /*res_attrs=*/mlir::ArrayAttr {},
		                                           /*normalDestOperands=*/mlir::ValueRange {},
		                                           /*unwindDestOperands=*/mlir::ValueRange {},
		                                           /*branch_weights=*/mlir::DenseI32ArrayAttr {},
		                                           /*CConv=*/mlir::LLVM::CConvAttr {},
		                                           /*op_bundle_operands=*/llvm::ArrayRef<mlir::ValueRange> {},
		                                           /*op_bundle_tags=*/mlir::ArrayAttr {}, normalBlock, unwindBlock);

		builder->setInsertionPointToStart(unwindBlock);
		auto ptrType = mlir::LLVM::LLVMPointerType::get(context);
		auto selectorType = builder->getI32Type();
		auto exceptionType = mlir::LLVM::LLVMStructType::getLiteral(context, {ptrType, selectorType});
		auto landingPad = mlir::LLVM::LandingpadOp::create(*builder, getNameLoc("indirectInvoke"), exceptionType, true,
		                                                   mlir::ValueRange {});

		generateMLIR(pad->block, frame);

		mlir::LLVM::ResumeOp::create(*builder, getNameLoc("indirectInvoke"), landingPad.getResult());

		auto parentFunction = currentBlock->getParentOp();
		parentFunction->setDiscardableAttr("personality",
		                                   mlir::FlatSymbolRefAttr::get(context, "__gxx_personality_v0"));
		if (!theModule.lookupSymbol<mlir::LLVM::LLVMFuncOp>("__gxx_personality_v0")) {
			mlir::PatternRewriter::InsertionGuard insertGuard(*builder);
			builder->restoreInsertionPoint(*globalInsertPoint);
			auto personalityType = mlir::LLVM::LLVMFunctionType::get(builder->getI32Type(), {}, true);
			mlir::LLVM::LLVMFuncOp::create(*builder, theModule.getLoc(), "__gxx_personality_v0", personalityType);
		}

		builder->setInsertionPointToStart(normalBlock);
		if (indirectCallOp->getStamp() != Type::v) {
			bind(frame, indirectCallOp, invoke.getResult());
		}
		return;
	}

	// For indirect calls in the MLIR LLVM dialect, the callee pointer is the
	// first element of the operands. Reuses `callArgs` (resolved once above)
	// instead of re-resolving every argument: resolveOperand can materialize
	// conversion ops, so calling it twice per argument on this -- the common,
	// no-landing-pad -- path would both waste work and risk duplicate ops.
	std::vector<mlir::Value> allOperands;
	allOperands.reserve(callArgs.size() + 1);
	allOperands.push_back(calleePtr);
	allOperands.insert(allOperands.end(), callArgs.begin(), callArgs.end());
	if (indirectCallOp->getStamp() != Type::v) {
		auto res = mlir::LLVM::CallOp::create(*builder, getNameLoc("indirectCall"), fnType, allOperands);
		bind(frame, indirectCallOp, res.getResult());
	} else {
		mlir::LLVM::CallOp::create(*builder, builder->getUnknownLoc(), fnType, allOperands);
	}
}

void MLIRLoweringProvider::visitFunctionAddressOf(ir::FunctionAddressOfOperation* funcAddrOp, ValueFrame& frame) {
	const auto& target = ir->getFunctionTarget(funcAddrOp->getCalleeId());
	auto ptrType = mlir::LLVM::LLVMPointerType::get(builder->getContext());

	// Taking the address of a native function: its address is known now, so
	// materialise it as a pointer constant. This path did not exist before the
	// function table -- the symbol lookup below returned a null FuncOp and
	// getFunctionType() dereferenced it -- so address-of-external crashed
	// rather than degrading.
	if (target.getLinkage() != ir::Linkage::Internal) {
		auto constInt = mlir::arith::ConstantOp::create(
		    *builder, getNameLoc("funcAddr"), builder->getI64Type(),
		    builder->getIntegerAttr(builder->getI64Type(), reinterpret_cast<int64_t>(target.getAddress())));
		auto addressValue =
		    mlir::LLVM::IntToPtrOp::create(*builder, getNameLoc("funcAddr"), ptrType, mlir::ValueRange(constInt));
		bind(frame, funcAddrOp, addressValue);
		return;
	}

	const auto& functionName = target.getName().forEmission();

	// The nested function is compiled as a func::FuncOp in this module.
	// To get its address as an !llvm.ptr, we create a helper function that
	// returns the function reference via func::ConstantOp. The helper's return
	// type uses the original function type (not !llvm.ptr) so that the
	// func-to-llvm pass can cleanly convert everything — ConstantOp becomes
	// llvm.mlir.addressof and the function type becomes !llvm.ptr.
	auto helperName = "__nautilus_fptr_" + functionName;
	auto funcOp = theModule.lookupSymbol<mlir::func::FuncOp>(functionName);
	auto funcType = funcOp.getFunctionType();

	if (!theModule.lookupSymbol<mlir::func::FuncOp>(helperName)) {
		mlir::PatternRewriter::InsertionGuard insertGuard(*builder);
		builder->restoreInsertionPoint(*globalInsertPoint);

		// Create helper: func @__nautilus_fptr_add() -> (original-func-type)
		auto helperFnType = builder->getFunctionType({}, {funcType});
		auto helperFn = mlir::func::FuncOp::create(*builder, theModule.getLoc(), helperName, helperFnType);
		helperFn.setPrivate();

		auto* entryBlock = helperFn.addEntryBlock();
		builder->setInsertionPointToStart(entryBlock);

		// Get the function reference via func::ConstantOp and return it.
		auto funcConstant = mlir::func::ConstantOp::create(*builder, theModule.getLoc(), funcType, functionName);
		mlir::func::ReturnOp::create(*builder, theModule.getLoc(), funcConstant.getResult());
	}

	// Call the helper. After func-to-llvm, the return type becomes !llvm.ptr.
	auto callOp = mlir::func::CallOp::create(*builder, getNameLoc("funcAddr"), helperName, mlir::TypeRange {funcType},
	                                         mlir::ValueRange {});
	// Cast the function-typed result to !llvm.ptr for downstream use.
	auto castOp =
	    mlir::UnrealizedConversionCastOp::create(*builder, getNameLoc("funcAddr"), ptrType, callOp.getResult(0));
	bind(frame, funcAddrOp, castOp.getResult(0));
}

void MLIRLoweringProvider::visitCompare(ir::CompareOperation* compareOp, ValueFrame& frame) {
	auto leftStamp = compareOp->getLeftInput()->getStamp();
	auto rightStamp = compareOp->getRightInput()->getStamp();

	if ((isInteger(leftStamp) && isFloat(rightStamp)) || ((isInteger(rightStamp) && isFloat(leftStamp)))) {
		// Avoid comparing integer to float
		throw NotImplementedException("Type missmatch: cannot compare");
	} else if (isInteger(leftStamp) && isInteger(rightStamp)) {
		// handle integer
		auto cmpOp = mlir::arith::CmpIOp::create(
		    *builder, getNameLoc("comparison"), convertToIntMLIRComparison(compareOp->getComparator(), leftStamp),
		    resolveOperand(compareOp->getLeftInput(), frame), resolveOperand(compareOp->getRightInput(), frame));
		bind(frame, compareOp, cmpOp);
	} else if (isFloat(leftStamp) && isFloat(rightStamp)) {
		// handle float comparison
		auto cmpOp = mlir::arith::CmpFOp::create(
		    *builder, getNameLoc("comparison"), convertToFloatMLIRComparison(compareOp->getComparator()),
		    resolveOperand(compareOp->getLeftInput(), frame), resolveOperand(compareOp->getRightInput(), frame));
		bind(frame, compareOp, cmpOp);
	} else if (leftStamp == Type::b && rightStamp == Type::b) {
		// handle float comparison
		auto cmpOp = mlir::arith::CmpIOp::create(
		    *builder, getNameLoc("comparison"), convertToBooleanMLIRComparison(compareOp->getComparator()),
		    resolveOperand(compareOp->getLeftInput(), frame), resolveOperand(compareOp->getRightInput(), frame));
		bind(frame, compareOp, cmpOp);
	} else if (leftStamp == Type::ptr && rightStamp == Type::ptr) {
		// handle float comparison
		auto cmpOp = mlir::LLVM::ICmpOp::create(
		    *builder, getNameLoc("comparison"), convertToLLVMComparison(compareOp->getComparator()),
		    resolveOperand(compareOp->getLeftInput(), frame), resolveOperand(compareOp->getRightInput(), frame));
		bind(frame, compareOp, cmpOp);
	} else {
		throw NotImplementedException("Unknown type to compare");
	}
}

void MLIRLoweringProvider::visitIf(ir::IfOperation* ifOp, ValueFrame& frame) {
	auto parentBlockInsertionPoint = builder->saveInsertionPoint();

	// Capture the branch's source location BEFORE generating the
	// successor blocks — those recursions will reassign
	// `currentOp_` as they lower each nested op and leave it null by the
	// time control returns here.
	auto branchLoc = getNameLoc("branch");

	// create true block and set block arguments
	std::vector<mlir::Value> trueBlockArgs;
	mlir::Block* trueBlock = generateBasicBlock(ifOp->getTrueBlockInvocation(), frame);
	for (auto blockArg : ifOp->getTrueBlockInvocation().getArguments()) {
		trueBlockArgs.push_back(resolveOperand(blockArg, frame));
	}

	// create false block and set block arguments
	std::vector<mlir::Value> elseBlockArgs;
	mlir::Block* elseBlock = generateBasicBlock(ifOp->getFalseBlockInvocation(), frame);
	for (auto blockArg : ifOp->getFalseBlockInvocation().getArguments()) {
		elseBlockArgs.push_back(resolveOperand(blockArg, frame));
	}

	builder->restoreInsertionPoint(parentBlockInsertionPoint);
	// create cond branch operation, which evaluates the condition and branches to the true or false block
	auto mlirOp = mlir::cf::CondBranchOp::create(*builder, branchLoc, resolveOperand(ifOp->getValue(), frame),
	                                             trueBlock, trueBlockArgs, elseBlock, elseBlockArgs);

	// set the branch weights for branches by using the branch probabilities
	// The if probability indicates how likely the true branch is taken and is derived from the val<bool> condition
	// during tracing.
	// We only set weights if the probability is not neutral (0.5)
	if (ifOp->getProbability() < 0.4 || ifOp->getProbability() > 0.6) {
		::llvm::SmallVector<int32_t, 2> weights;
		weights.push_back(static_cast<int32_t>(ifOp->getProbability() * 1000));
		weights.push_back(static_cast<int32_t>((1.0 - ifOp->getProbability()) * 1000));
		mlirOp.setWeights(weights);
	}
}

void MLIRLoweringProvider::visitBranch(ir::BranchOperation* branchOp, ValueFrame& frame) {
	// Capture before recursion so the generated `cf.br` carries the
	// terminator line rather than the last nested op's line 0 reset.
	auto branchLoc = getNameLoc("branch");
	std::vector<mlir::Value> mlirTargetBlockArguments;
	for (auto targetBlockArgument : branchOp->getNextBlockInvocation().getArguments()) {
		mlirTargetBlockArguments.push_back(resolveOperand(targetBlockArgument, frame));
	}
	auto* mlirTargetBlock = generateBasicBlock(branchOp->getNextBlockInvocation(), frame);
	mlir::cf::BranchOp::create(*builder, branchLoc, mlirTargetBlock, mlirTargetBlockArguments);
}

mlir::Block* MLIRLoweringProvider::generateBasicBlock(ir::BasicBlockInvocation& blockInvocation, ValueFrame&) {
	auto targetBlock = blockInvocation.getBlock();
	// Check if the block already exists.
	if (blockMapping.contains(targetBlock->getIdentifier())) {
		return blockMapping[targetBlock->getIdentifier()];
	}

	auto parentBlockInsertionPoint = builder->saveInsertionPoint();
	// Create new block.
	auto mlirBasicBlock = builder->createBlock(builder->getBlock()->getParent());

	// Tag each block arg with a `$N` NameLoc (when debug info is on)
	// so the store at block entry below and the dbg.declare emitted by
	// EmitDbgValuePass line up with the right shadow alloca.
	//
	// The region tag comes from the target block's own region, not
	// currentOp_ (the op of whichever branch happens to be the first to
	// reach this not-yet-created block): a branch can cross a region
	// boundary in either direction (e.g. a loop back-edge from inside
	// region() to a header outside it, or vice versa), so the branching
	// op's region and the target block's region can legitimately differ.
	auto& targetBlockArguments = targetBlock->getArguments();
	for (auto& blockArg : targetBlockArguments) {
		auto argLoc = debugInfo_.enableDebug && locationMap_ != nullptr
		                  ? makeDollarLoc(blockArg, "arg", locationMap_->chainIndexOf(targetBlock))
		                  : getNameLoc("arg");
		mlirBasicBlock->addArgument(getMLIRType(blockArg->getStamp()), argLoc);
	}
	ValueFrame blockFrame;
	for (uint32_t i = 0; i < targetBlockArguments.size(); i++) {
		bind(blockFrame, targetBlock->getArguments()[i], mlirBasicBlock->getArgument(i));
	}

	blockMapping[blockInvocation.getBlock()->getIdentifier()] = mlirBasicBlock;
	builder->setInsertionPointToStart(mlirBasicBlock);

	// Refresh each block arg's shadow alloca at block entry, tagged
	// with the block's header line — not the variable's original decl
	// line — so GDB advances to the block header on branch-in rather
	// than jumping back to wherever $N was first introduced.
	if (debugInfo_.enableDebug && locationMap_ != nullptr) {
		const uint32_t blockLine = locationMap_->lineOf(targetBlock);
		auto fileAttr = builder->getStringAttr(debugInfo_.sourceFile);
		auto storeLoc = wrapWithRegionScope(mlir::FileLineColLoc::get(fileAttr, blockLine, 1),
		                                    locationMap_->chainIndexOf(targetBlock));
		for (uint32_t i = 0; i < targetBlockArguments.size(); i++) {
			storeDebugValue(targetBlockArguments[i], mlirBasicBlock->getArgument(i), storeLoc);
		}
	}

	generateMLIR(targetBlock, blockFrame);
	builder->restoreInsertionPoint(parentBlockInsertionPoint);

	return mlirBasicBlock;
}

void MLIRLoweringProvider::bind(ValueFrame& frame, const ir::Operation* op, ::mlir::Value value) {
	frame.setValue(op->getIdentifier(), value);
	definedValues[op] = value;
}

::mlir::Value MLIRLoweringProvider::resolveOperand(const ir::Operation* value, ValueFrame& frame) {
	// The block-scoped binding wins: inside its owning block, an argument
	// shadows the same-named incoming definition it was named after.
	if (frame.contains(value->getIdentifier())) {
		return frame.getValue(value->getIdentifier());
	}
	// Cross-block operand: the value is defined in a dominating block, so
	// its own SSA value can be used directly and has already been recorded
	// (the DFS lowering visits a definition's block before any block that
	// uses it).
	auto it = definedValues.find(value);
	if (it == definedValues.end()) {
		throw RuntimeException("MLIRLoweringProvider: no SSA value recorded for operation " +
		                       value->getIdentifier().toString());
	}
	return it->second;
}

MLIRLoweringProvider::ValueFrame
MLIRLoweringProvider::createFrameFromParentBlock(MLIRLoweringProvider::ValueFrame& frame,
                                                 ir::BasicBlockInvocation& invocation) {
	auto invocationArguments = invocation.getArguments();
	auto& childBlockArguments = invocation.getBlock()->getArguments();
	// NES_ASSERT(invocationArguments.size() == childBlockArguments.size(),
	//            "the number of invocation parameters has to be the same as the
	//            number of block arguments in the invoked block.");
	ValueFrame childFrame;
	// Copy all frame values to the child frame that are arguments of the child
	// block.
	for (uint64_t i = 0; i < invocationArguments.size(); i++) {
		auto parentOperation = invocationArguments[i];
		auto parentValue = resolveOperand(parentOperation, frame);
		auto& childBlockArgument = childBlockArguments[i];
		bind(childFrame, childBlockArgument, parentValue);
	}
	return childFrame;
}

void MLIRLoweringProvider::visitCast(ir::CastOperation* castOperation, MLIRLoweringProvider::ValueFrame& frame) {
	auto inputStamp = castOperation->getInput()->getStamp();
	auto outputStamp = castOperation->getStamp();
	auto mlirInput = resolveOperand(castOperation->getInput(), frame);
	auto outputType = getMLIRType(outputStamp);

	if (inputStamp == outputStamp) {
		// we skip the cast if input and output is the same stamp.
		bind(frame, castOperation, mlirInput);
		return;
	}

	if (isFloat(inputStamp) && isFloat(outputStamp)) {
		if (getBitWith(inputStamp) == getBitWith(outputStamp)) {
			// we skip the cast if input and output is the same bitwith.
			bind(frame, castOperation, mlirInput);
			return;
		} else if (getBitWith(inputStamp) < getBitWith(outputStamp)) {
			// upcast
			auto mlirCast = mlir::arith::ExtFOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		} else if (getBitWith(inputStamp) > getBitWith(outputStamp)) {
			// downcast
			auto mlirCast = mlir::arith::TruncFOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		}
	} else if (isInteger(inputStamp) && isFloat(outputStamp)) {
		if (isSignedInteger(inputStamp)) {
			// cast to signed int to float
			auto mlirCast = mlir::arith::SIToFPOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		} else {
			// cast to signed int to double
			auto mlirCast = mlir::arith::UIToFPOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		}
	} else if (isFloat(inputStamp) && isInteger(outputStamp)) {
		if (isSignedInteger(outputStamp)) {
			// cast float or double to signed int
			auto mlirCast = mlir::arith::FPToSIOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		} else if (isUnsignedInteger(outputStamp)) {
			// cast float or double to unsigned int
			auto mlirCast = mlir::arith::FPToUIOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		}
	} else if (isInteger(inputStamp) && isInteger(outputStamp) && getBitWith(inputStamp) == getBitWith(outputStamp)) {
		// we skip the cast if input and output is the same stamp.
		bind(frame, castOperation, mlirInput);
		return;
	} else if (isInteger(inputStamp) && outputStamp == Type::ptr) {
		auto ptrType = mlir::LLVM::LLVMPointerType::get(context);
		auto i64Input = mlirInput;
		if (getBitWith(inputStamp) < 64) {
			auto i64Type = builder->getI64Type();
			if (isSignedInteger(inputStamp)) {
				i64Input = mlir::arith::ExtSIOp::create(*builder, getNameLoc("location"), i64Type, mlirInput);
			} else {
				i64Input = mlir::arith::ExtUIOp::create(*builder, getNameLoc("location"), i64Type, mlirInput);
			}
		}
		auto mlirCast = mlir::LLVM::IntToPtrOp::create(*builder, getNameLoc("location"), ptrType, i64Input);
		bind(frame, castOperation, mlirCast);
		return;
	} else if (inputStamp == Type::ptr && isInteger(outputStamp)) {
		auto mlirCast = mlir::LLVM::PtrToIntOp::create(*builder, getNameLoc("location"), outputType, mlirInput);
		bind(frame, castOperation, mlirCast);
		return;
	} else if (inputStamp == Type::ptr && isFloat(outputStamp)) {
		auto i64Type = builder->getI64Type();
		auto i64Value = mlir::LLVM::PtrToIntOp::create(*builder, getNameLoc("location"), i64Type, mlirInput);
		auto mlirCast = mlir::arith::UIToFPOp::create(*builder, getNameLoc("location"), outputType, i64Value);
		bind(frame, castOperation, mlirCast);
		return;
	} else if (isFloat(inputStamp) && outputStamp == Type::ptr) {
		auto i64Type = builder->getI64Type();
		auto i64Value = mlir::arith::FPToUIOp::create(*builder, getNameLoc("location"), i64Type, mlirInput).getResult();
		auto ptrType = mlir::LLVM::LLVMPointerType::get(context);
		auto mlirCast = mlir::LLVM::IntToPtrOp::create(*builder, getNameLoc("location"), ptrType, i64Value);
		bind(frame, castOperation, mlirCast);
		return;
	} else if (inputStamp == Type::ptr && outputStamp == Type::ptr) {
		bind(frame, castOperation, mlirInput);
		return;
	} else if (getBitWith(inputStamp) < getBitWith(outputStamp)) {
		// upcast
		if (isSignedInteger(inputStamp) && (isUnsignedInteger(outputStamp) || isSignedInteger(outputStamp))) {
			auto mlirCast =
			    mlir::arith::ExtSIOp::create(*builder, getNameLoc("location"), getMLIRType(outputStamp), mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		} else if (isUnsignedInteger(inputStamp) && (isUnsignedInteger(outputStamp) || isSignedInteger(outputStamp))) {
			auto mlirCast =
			    mlir::arith::ExtUIOp::create(*builder, getNameLoc("location"), getMLIRType(outputStamp), mlirInput);
			bind(frame, castOperation, mlirCast);
			return;
		}
	} else if (isInteger(inputStamp) && isInteger(outputStamp) && getBitWith(inputStamp) > getBitWith(outputStamp)) {
		// downcast
		auto mlirCast =
		    mlir::arith::TruncIOp::create(*builder, getNameLoc("location"), getMLIRType(outputStamp), mlirInput);
		bind(frame, castOperation, mlirCast);
		return;
	} else if (isInteger(inputStamp) && outputStamp == Type::b) {
		auto mlirZero = getConstInt("location", inputStamp, 0);
		auto mlirCmp = mlir::arith::CmpIOp::create(*builder, getNameLoc("location"), mlir::arith::CmpIPredicate::ne,
		                                           mlirInput, mlirZero);
		bind(frame, castOperation, mlirCmp);
		return;
	} else if (isFloat(inputStamp) && outputStamp == Type::b) {
		// Unordered not-equal: NaN converts to true, as in C++.
		auto floatType = getMLIRType(inputStamp);
		auto mlirZero = mlir::arith::ConstantOp::create(*builder, getNameLoc("location"), floatType,
		                                                builder->getFloatAttr(floatType, 0.0));
		auto mlirCmp = mlir::arith::CmpFOp::create(*builder, getNameLoc("location"), mlir::arith::CmpFPredicate::UNE,
		                                           mlirInput, mlirZero);
		bind(frame, castOperation, mlirCmp);
		return;
	}

	throw NotImplementedException(
	    fmt::format("Cast from {} to {} is not supported.", toString(inputStamp), toString(outputStamp)));
}

void MLIRLoweringProvider::visitBinaryComp(ir::BinaryCompOperation* binaryCompOperation,
                                           nautilus::compiler::mlir::MLIRLoweringProvider::ValueFrame& frame) {
	auto leftInput = resolveOperand(binaryCompOperation->getLeftInput(), frame);
	auto rightInput = resolveOperand(binaryCompOperation->getRightInput(), frame);
	mlir::Value op;
	switch (binaryCompOperation->getType()) {
	case ir::BinaryCompOperation::BAND:
		op = mlir::arith::AndIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		break;
	case ir::BinaryCompOperation::BOR:
		op = mlir::arith::OrIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		break;
	case ir::BinaryCompOperation::XOR:
		op = mlir::arith::XOrIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		break;
	}
	bind(frame, binaryCompOperation, op);
}

void MLIRLoweringProvider::visitShift(ir::ShiftOperation* shiftOperation,
                                      nautilus::compiler::mlir::MLIRLoweringProvider::ValueFrame& frame) {
	auto leftInput = resolveOperand(shiftOperation->getLeftInput(), frame);
	auto rightInput = resolveOperand(shiftOperation->getRightInput(), frame);
	mlir::Value op;
	switch (shiftOperation->getType()) {
	case ir::ShiftOperation::LS:
		op = mlir::arith::ShLIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		break;
	case ir::ShiftOperation::RS:
		if (isSignedInteger(shiftOperation->getStamp())) {
			op = mlir::arith::ShRSIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		} else {
			op = mlir::arith::ShRUIOp::create(*builder, getNameLoc("location"), leftInput, rightInput);
		}
		break;
	}
	bind(frame, shiftOperation, op);
}

void MLIRLoweringProvider::visitAlloca(ir::AllocaOperation* allocaOperation, ValueFrame& frame) {
	// Real allocations were emitted once in generateFunction()'s prologue;
	// every per-use AllocaOperation just looks up the corresponding slot.
	auto index = allocaOperation->getIndex();
	assert(index < functionAllocaSlots_.size() && "AllocaOperation index out of range for function");
	bind(frame, allocaOperation, functionAllocaSlots_[index]);
}

void MLIRLoweringProvider::visitConstBoolean(ir::ConstBooleanOperation* constBooleanOp,
                                             MLIRLoweringProvider::ValueFrame& frame) {
	auto constOp =
	    mlir::arith::ConstantOp::create(*builder, getNameLoc("location"), builder->getI1Type(),
	                                    builder->getIntegerAttr(builder->getI1Type(), constBooleanOp->getValue()));
	bind(frame, constBooleanOp, constOp);
}

std::vector<std::string> MLIRLoweringProvider::getJitProxyFunctionSymbols() {
	return std::move(jitProxyFunctionSymbols);
}

std::vector<void*> MLIRLoweringProvider::getJitProxyTargetAddresses() {
	return std::move(jitProxyFunctionTargetAddresses);
}

} // namespace nautilus::compiler::mlir
