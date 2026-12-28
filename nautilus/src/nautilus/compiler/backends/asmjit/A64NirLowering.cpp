#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/ConstantDivision.hpp"
#include "nautilus/compiler/backends/LoopInvariants.hpp"
#include "nautilus/compiler/backends/asmjit/A64BranchRangeLegalizationPass.hpp"
#include "nautilus/compiler/backends/asmjit/A64MemOffsetLegalizationPass.hpp"
#include "nautilus/compiler/backends/asmjit/A64PostRAPeepholePass.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitCodeMarks.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitStackSlot.hpp"
#include "nautilus/compiler/backends/asmjit/CarriedSelects.hpp"
#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Operands.hpp"
#include <algorithm>
#include <array>
#include <asmjit/a64.h>
#include <asmjit/arm/armutils.h>
#include <bit>
#include <chrono>
#include <cstring>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>

// The AArch64 lowering of SSA NIR (docs/plans/nautilus-0.4/05-backends.md §4, M4.4): the counterpart of
// X64NirLowering.cpp over AsmJit's a64 `Compiler`. Integers live in 64-bit virtual registers and are not kept extended:
// an operation on a type of at most 32 bits runs on the W view and leaves its upper bits as they come out, and each
// consumer that needs more (compares and divisions of 8 and 16 bits, widening casts, calls, returns) extends what it
// needs. `bool` is kept clean (a W register holding 0 or 1), since `cbnz` reads it.

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using namespace ::asmjit::a64;
using nir::CalleeKind;
using N = nir::Op;
using nir::Ref;
using nir::TypeId;
using CC = arm::CondCode;

namespace {

class ThrowOnError : public ::asmjit::ErrorHandler {
public:
	void handleError(::asmjit::Error err, const char* message, ::asmjit::BaseEmitter* /*origin*/) override {
		fprintf(stderr, "[AsmJit/A64] Error %u: %s\n", err, message ? message : "(null)");
		throw std::runtime_error(std::string("AsmJit/A64 error: ") + (message ? message : "unknown"));
	}
};

bool isFp(TypeId t) {
	return t == TypeId::F32 || t == TypeId::F64;
}

unsigned bitsOf(TypeId t) {
	switch (t) {
	case TypeId::Bool:
	case TypeId::I8:
		return 8;
	case TypeId::I16:
		return 16;
	case TypeId::I32:
	case TypeId::F32:
		return 32;
	default:
		if (nir::isExtension(t)) [[unlikely]] {
			throw NotImplementedException("asmjit: values of extension types are not supported (M4.4)");
		}
		return 64;
	}
}

/// The width an operation on a value of `t` is carried out in.
unsigned opBitsOf(TypeId t) {
	return bitsOf(t) == 64 ? 64 : 32;
}

Gp view(const Gp& r, unsigned opBits) {
	if (opBits == 64) {
		return r.x();
	}
	return r.w();
}

uint64_t maskOf(unsigned bits) {
	return bits >= 64 ? ~uint64_t {0} : (uint64_t {1} << bits) - 1;
}

::asmjit::TypeId asmjitType(nir::TypeWord word) {
	const auto kind = nir::extKindOf(word);
	switch (nir::typeOf(word)) {
	case TypeId::Void:
		return ::asmjit::TypeId::kVoid;
	case TypeId::Bool:
		return ::asmjit::TypeId::kUInt8;
	case TypeId::I8:
		return kind == nir::ExtKind::Zext ? ::asmjit::TypeId::kUInt8 : ::asmjit::TypeId::kInt8;
	case TypeId::I16:
		return kind == nir::ExtKind::Zext ? ::asmjit::TypeId::kUInt16 : ::asmjit::TypeId::kInt16;
	case TypeId::I32:
		return kind == nir::ExtKind::Zext ? ::asmjit::TypeId::kUInt32 : ::asmjit::TypeId::kInt32;
	case TypeId::I64:
		return ::asmjit::TypeId::kInt64;
	case TypeId::F32:
		return ::asmjit::TypeId::kFloat32;
	case TypeId::F64:
		return ::asmjit::TypeId::kFloat64;
	case TypeId::Ptr:
		return ::asmjit::TypeId::kUIntPtr;
	default:
		throw NotImplementedException("asmjit: extension types in a signature are lowered with the extension opcode");
	}
}

/// `base + offset + disp`, where offset is a plain 64-bit value or `scaledInput << shift` computed by `offset`.
struct AddressParts {
	Ref base = nir::NONE;
	Ref offset = nir::NONE;      ///< NONE when the address is `base + disp`
	Ref scaledInput = nir::NONE; ///< x when `offset` computes `x << shift`
	uint32_t shift = 0;
	int32_t disp = 0;
};

constexpr uint8_t kConstValue = 1;    ///< a constant that no code defines: consumers fold or rematerialise it
constexpr uint8_t kAddressPart = 2;   ///< an address computation that every consumer folds into its memory operand
constexpr uint8_t kScaledIndex = 4;   ///< a scaled index that every address add folds
constexpr uint8_t kExtendedIndex = 8; ///< the extension of a 32-bit index that the address it belongs to folds

constexpr uint8_t kEmitsCompare = 1; ///< a `condbr` or `select` that emits the compare of its condition itself
constexpr uint8_t kNotEmitted = 2;   ///< a compare (or a chain of them) that its user emits
constexpr uint8_t kChain = 4;        ///< an `and` / `or` of compares that is emitted as conditional compares
constexpr uint8_t kRotate = 8;       ///< an `or` / `xor` of two shifts that is a rotation
constexpr uint8_t kFactor = 16;      ///< a `select` of floats that is one operation on a choice (FactoredSelect)

/// What a conditional compare continues: the value of the compares before it, and how the next one joins them.
struct Chained {
	CC holdsIf;
	bool isAnd;
};

/// What a compare leaves for a branch to read: the flags under a condition, or a register that is compared with zero,
/// or one bit of it.
struct Test {
	std::optional<Gp> zeroReg;
	std::optional<unsigned> bit;
	bool equalZero = false;
	CC cond = CC::kAL;
};

/// The state of the function being lowered, in arrays indexed by value id or block id.
struct Fn {
	uint32_t index = 0;
	std::span<const nir::Inst> insts;
	std::span<const nir::BlockRecord> blocks;
	std::vector<BaseReg> regs;
	std::vector<uint32_t> useCount;
	std::vector<uint32_t> blockOf;     ///< the block that computes the instruction: its own, or see `invariants`
	LoopInvariants invariants;         ///< the instructions that are computed ahead of a loop
	std::vector<uint32_t> addressUses; ///< uses as the address of a load or store that the address fits
	std::vector<uint32_t> scaledUses;  ///< uses as the scaled index of a foldable address add in the same block
	std::vector<uint8_t> deferred;
	std::vector<uint8_t> signExtended; ///< a narrow value whose load extended it to 64 bits
	std::vector<uint64_t> constBits;
	std::vector<uint32_t> soleUser;    ///< for a value with one use: the instruction that uses it
	std::vector<uint8_t> fusedCompare; ///< kEmitsCompare on a branch or select, kNotEmitted on its compare; also
	                                   ///< kNotEmitted on the `and` and the shift of a bit test, and the shifts of a
	                                   ///< rotation (kRotate) or a choice (kFactor)
	std::vector<uint32_t> preds;       ///< the number of edges into each block
	std::vector<uint8_t> converted;    ///< a block that was lowered into the branch that enters it (tryConvertIf)
	uint32_t pendingChecks = 0;        ///< the calls after which a pending exception is looked for
	bool hasLoop = false;
	bool hasExtensions = false;  ///< uses extension operations
	Gp exceptionFrame;           ///< the exception frame of this activation, if it is read once at the entry
	std::vector<uint8_t> shared; ///< a block that is lowered twice (tail duplication): its values share registers
	std::vector<Label> labels;
	std::vector<std::optional<Mem>> allocas;
	std::vector<std::function<void()>> cold;
	Label exitLabel;
	uint32_t block = 0;
	uint32_t nextBlock = nir::NONE;
	bool inlined = false;
	bool duplicating = false;
	std::optional<AsmReg> inlineResult;
};

class Lowerer final : private ExtensionOperands {
public:
	Lowerer(const nir::Module& module, CodeHolder& code, const engine::Options& options,
	        CompilationStatistics* statistics, const AsmJitIntrinsicManager& intrinsics,
	        const nirbackend::HostEnvironment& host, bool dumped)
	    : m_(module), cc(&code), intrinsics_(intrinsics), host_(host), statistics_(statistics),
	      extensions_(module, cc, *this, options), notes_(module, cc, dumped) {
		if (CodeMarks::wanted(options)) {
			marks_.attach(cc);
		}
		// Runs after the register allocator whatever the options: without it a large frame puts stack slots out of
		// reach of a load's or store's offset (#602)
		cc.addPassT<A64MemOffsetLegalizationPass>(statistics);
		if (options.getOptionOrDefault<bool>("asmjit.enablePostRAPeephole", true)) {
			cc.addPassT<A64PostRAPeepholePass>(statistics);
		}
		branchFusion_ = options.getOptionOrDefault<bool>("asmjit.enableBranchFusion", true);
		constFolding_ = options.getOptionOrDefault<bool>("asmjit.enableConstFolding", true);
		selectCmov_ = options.getOptionOrDefault<bool>("asmjit.enableSelectCmov", true);
		lazyNarrowing_ = options.getOptionOrDefault<bool>("asmjit.enableLazyNarrowing", true);
		addressFusion_ = options.getOptionOrDefault<bool>("asmjit.enableAddressFusion", true);
		inlining_ = options.getOptionOrDefault<bool>("asmjit.enableInlining", true);
		invariantHoisting_ = options.getOptionOrDefault<bool>("asmjit.enableInvariantHoisting", true);
		loopRotation_ = options.getOptionOrDefault<bool>("asmjit.enableLoopRotation", true);
		constantDivision_ = options.getOptionOrDefault<bool>("asmjit.enableConstantDivision", true);
		ifConversion_ = options.getOptionOrDefault<bool>("asmjit.enableIfConversion", true);
		tailDuplication_ = options.getOptionOrDefault<bool>("asmjit.enableTailDuplication", true);
		inliningMaxOperations_ =
		    static_cast<size_t>(options.getOptionOrDefault<int>("asmjit.inliningMaxOperations", 24));
	}

	void run(std::string* irDump) {
		if (m_.functions.empty()) {
			throw std::runtime_error("AsmJit: no functions found in the module");
		}
		nodes_.resize(m_.functions.size());
		for (uint32_t i = 0; i < m_.functions.size(); ++i) {
			const auto& record = m_.functions[i];
			if (record.level != static_cast<uint8_t>(nir::Level::SSA)) {
				throw RuntimeException("asmjit: function #" + std::to_string(i) + " is not an SSA function");
			}
			nodes_[i] = cc.newFunc(signatureOf(m_.signatures[record.signature]));
			nodesByName_[std::string(m_.name(record.nameId))] = nodes_[i];
		}
		const auto loweringStart = std::chrono::steady_clock::now();
		inlinable_.assign(m_.functions.size(), -1);
		for (uint32_t i = 0; i < m_.functions.size(); ++i) {
			lowerFunction(i);
		}

		if (statistics_ != nullptr && branchFusion_) {
			statistics_->add("asmjit.lowering.fusedBranches", fusedBranches_);
			statistics_->add("asmjit.lowering.chainedCompares", chainedCompares_);
			statistics_->add("asmjit.lowering.bitTests", bitTests_);
		}
		if (statistics_ != nullptr && constFolding_) {
			statistics_->add("asmjit.lowering.foldedImmediates", foldedImmediates_);
			statistics_->add("asmjit.lowering.rotations", rotations_);
		}
		if (statistics_ != nullptr && addressFusion_) {
			statistics_->add("asmjit.lowering.fusedAddresses", fusedAddresses_);
		}
		if (statistics_ != nullptr && inlining_) {
			statistics_->add("asmjit.lowering.inlinedCalls", inlinedCalls_);
		}
		if (statistics_ != nullptr && branchFusion_ && loopRotation_) {
			statistics_->add("asmjit.lowering.rotatedLoops", rotatedLoops_);
		}
		if (statistics_ != nullptr && invariantHoisting_) {
			statistics_->add("asmjit.lowering.hoistedInvariants", hoistedInvariants_);
		}
		if (statistics_ != nullptr && branchFusion_ && selectCmov_) {
			statistics_->add("asmjit.lowering.fusedSelects", fusedSelects_);
			statistics_->add("asmjit.lowering.factoredSelects", factoredSelects_);
		}
		if (statistics_ != nullptr && constantDivision_) {
			statistics_->add("asmjit.lowering.constantDivisions", constantDivisions_);
		}
		if (statistics_ != nullptr && ifConversion_) {
			statistics_->add("asmjit.lowering.convertedIfs", convertedIfs_);
			statistics_->add("asmjit.lowering.guardedLoads", guardedLoadCount_);
		}
		if (statistics_ != nullptr && tailDuplication_) {
			statistics_->add("asmjit.lowering.duplicatedTails", duplicatedTails_);
		}

		if (irDump != nullptr) {
			::asmjit::String sb;
			::asmjit::FormatOptions formatOptions;
			::asmjit::Formatter::formatNodeList(sb, formatOptions, &cc);
			irDump->assign(sb.data(), sb.size());
		}
		if (branchesOnBit_) {
			// the last pass: it depends on where the code of the others ends up
			cc.addPassT<A64BranchRangeLegalizationPass>(statistics_);
		}
		const auto finalizeStart = std::chrono::steady_clock::now();
		cc.finalize();
		if (statistics_ != nullptr) {
			// the builder nodes (this file), then AsmJit's register allocation, the peephole pass and the encoding
			statistics_->set("asmjit.lowering.ms",
			                 std::chrono::duration<double, std::milli>(finalizeStart - loweringStart).count());
			statistics_->recordTimingMs("asmjit.finalize.ms", finalizeStart);
		}
	}

	const std::unordered_map<std::string, FuncNode*>& functionNodes() const {
		return nodesByName_;
	}

	/// Where the code of each instruction landed, in code order; empty unless the options ask for a profile.
	std::vector<NirCodeMark> takeMarks() {
		return marks_.take();
	}

private:
	const nir::Module& m_;
	a64::Compiler cc;
	const AsmJitIntrinsicManager& intrinsics_;
	std::vector<std::optional<FuncSignature>> signatures_; // per signature, without and with a leading target
	std::vector<Operand> callArgs_;                        // the arguments of the call that is being lowered
	std::vector<int8_t> handled_; // per callee: -1 unknown, else whether a handler expands calls of it
	const nirbackend::HostEnvironment& host_;
	CompilationStatistics* statistics_;
	ModuleExtensions extensions_;

	CodeMarks marks_;
	SourceNotes notes_;
	std::vector<FuncNode*> nodes_;
	std::unordered_map<std::string, FuncNode*> nodesByName_;
	std::vector<int8_t> inlinable_;
	Fn* f_ = nullptr;

	bool branchFusion_ = true, constFolding_ = true, selectCmov_ = true, lazyNarrowing_ = true, addressFusion_ = true,
	     inlining_ = true, loopRotation_ = true, invariantHoisting_ = true, tailDuplication_ = true,
	     constantDivision_ = true, ifConversion_ = true;
	size_t inliningMaxOperations_ = 24;
	std::optional<CC> guardedLoads_; ///< set while the side of a converted `if` is lowered: when its loads may read
	int64_t guardedLoadCount_ = 0;
	bool branchesOnBit_ = false; ///< a `tbz` or `tbnz` was emitted
	int64_t factoredSelects_ = 0, chainedCompares_ = 0, bitTests_ = 0, rotations_ = 0;
	int64_t fusedBranches_ = 0, foldedImmediates_ = 0, fusedAddresses_ = 0, inlinedCalls_ = 0, rotatedLoops_ = 0,
	        hoistedInvariants_ = 0, duplicatedTails_ = 0, fusedSelects_ = 0, constantDivisions_ = 0, convertedIfs_ = 0;

	Fn& F() {
		return *f_;
	}

	// ---- signatures and types ---------------------------------------------------------------------------------

	/// The signature for AsmJit; it is kept, since a function called often would otherwise be described each time.
	const FuncSignature& signatureOf(const nir::SignatureRecord& sig, bool withTarget = false) {
		const auto index = 2 * static_cast<size_t>(&sig - m_.signatures.data()) + (withTarget ? 1 : 0);
		if (index >= signatures_.size()) {
			signatures_.resize(2 * m_.signatures.size());
		}
		auto& known = signatures_[index];
		if (!known.has_value()) {
			known = describe(sig, withTarget);
		}
		return *known;
	}
	FuncSignature describe(const nir::SignatureRecord& sig, bool withTarget) const {
		FuncSignature out;
		out.setRet(asmjitType(sig.result));
		if (withTarget) {
			out.addArg(::asmjit::TypeId::kUIntPtr);
		}
		for (uint32_t p = 0; p < sig.paramCount; ++p) {
			out.addArg(asmjitType(m_.paramType(sig, p)));
		}
		return out;
	}

	TypeId typeOfRef(Ref r) const {
		return nir::isConstRef(r) ? static_cast<TypeId>(m_.consts.record(r).type)
		                          : static_cast<TypeId>(f_->insts[r].type);
	}

	// ---- constants and registers ------------------------------------------------------------------------------

	std::optional<uint64_t> constOf(Ref r) const {
		if (nir::isConstRef(r)) {
			return m_.consts.record(r).bits;
		}
		if (nir::isValueRef(r) && (f_->deferred[r] & kConstValue) != 0) {
			return f_->constBits[r];
		}
		return std::nullopt;
	}

	// what the extension lowerings read
	Gp gpOperand(Ref r) override {
		return gp(r);
	}
	Vec floatOperand(Ref r) override {
		return vec(r);
	}
	const BaseReg& extensionOperand(Ref r) override {
		return regOf(r);
	}
	Mem addressOperand(Ref r, uint32_t /*size*/) override {
		return a64::ptr(gp(r));
	}
	std::optional<uint64_t> constantOperand(Ref r) const override {
		return constOf(r);
	}
	TypeId operandType(Ref r) const override {
		return typeOfRef(r);
	}

	Gp gpConst(uint64_t bits) {
		Gp g = cc.newInt64();
		cc.mov(g, Imm(bits));
		return g;
	}

	Vec newVec(TypeId t) {
		return t == TypeId::F32 ? cc.newVecS() : cc.newVecD();
	}

	/// A float constant, built through a general register (`fmov` takes W for S and X for D).
	void loadFloatConst(const Vec& v, uint64_t bits, TypeId t) {
		if (t == TypeId::F32) {
			Gp tmp = cc.newUInt32();
			cc.mov(tmp, static_cast<uint32_t>(bits));
			cc.fmov(v, tmp);
		} else {
			Gp tmp = cc.newUInt64();
			cc.mov(tmp, bits);
			cc.fmov(v, tmp);
		}
	}

	Gp gp(Ref r) {
		if (const auto c = constOf(r)) {
			return gpConst(*c);
		}
		if (isExtendedIndexDeferred(r)) {
			// its user does not fold it after all
			const auto index = extendedIndex(r);
			if (const Ref narrow = F().insts[r].a;
			    index.isSigned && nir::isValueRef(narrow) && F().signExtended[narrow] != 0) {
				return regOf(narrow).as<Gp>().x(); // loaded by `ldrsw`
			}
			const Gp wide = cc.newInt64();
			index.isSigned ? cc.sxtw(wide.x(), index.reg) : cc.mov(wide.w(), index.reg);
			return wide;
		}
		return regOf(r).as<Gp>();
	}

	/// The value of `r` as a register that is zero when the constant is: the zero register stands in for it.
	Gp gpOrZero(Ref r) {
		if (const auto c = constOf(r); c.has_value() && *c == 0 && constFolding_) {
			return Gp(xzr);
		}
		return gp(r);
	}

	Vec vec(Ref r) {
		const auto t = typeOfRef(r);
		if (const auto c = constOf(r)) {
			Vec v = newVec(t);
			loadFloatConst(v, *c, t);
			return v;
		}
		return regOf(r).as<Vec>();
	}

	const BaseReg& regOf(Ref r) {
		if (!nir::isValueRef(r) || r >= F().regs.size() || !F().regs[r].isValid()) {
			throw RuntimeException("asmjit: value %" + std::to_string(r) + " is used before it is lowered");
		}
		return F().regs[r];
	}

	/// The register of value `id`: a value of a block that is lowered twice keeps the register of its first lowering.
	Gp defGp(uint32_t id) {
		if (F().regs[id].isValid()) {
			return F().regs[id].as<Gp>();
		}
		Gp g = cc.newInt64();
		F().regs[id] = g;
		return g;
	}

	Vec defVec(uint32_t id, TypeId t) {
		if (F().regs[id].isValid()) {
			return F().regs[id].as<Vec>();
		}
		Vec v = newVec(t);
		F().regs[id] = v;
		return v;
	}

	bool canReuse(Ref r) const {
		if (!nir::isValueRef(r) || f_->shared[f_->block] != 0 ||
		    (f_->inlined && f_->insts[r].op == static_cast<uint16_t>(N::BlockArg))) {
			return false;
		}
		return f_->deferred[r] == 0 && f_->useCount[r] == 1 && f_->blockOf[r] == f_->block && f_->regs[r].isValid();
	}

	Gp destGp(uint32_t id, Ref candidate, bool* reused = nullptr) {
		if (canReuse(candidate) && f_->regs[candidate].isGp()) {
			F().regs[id] = F().regs[candidate];
			if (reused != nullptr) {
				*reused = true;
			}
			return F().regs[id].as<Gp>();
		}
		if (reused != nullptr) {
			*reused = false;
		}
		return defGp(id);
	}

	Vec destVec(uint32_t id, Ref candidate, TypeId t, bool* reused = nullptr) {
		if (canReuse(candidate) && f_->regs[candidate].isVec() && typeOfRef(candidate) == t) {
			F().regs[id] = F().regs[candidate];
			if (reused != nullptr) {
				*reused = true;
			}
			return F().regs[id].as<Vec>();
		}
		if (reused != nullptr) {
			*reused = false;
		}
		return defVec(id, t);
	}

	void bindResult(uint32_t id, const AsmReg& r) {
		F().regs[id] = std::holds_alternative<Gp>(r) ? BaseReg(std::get<Gp>(r)) : BaseReg(std::get<Vec>(r));
	}

	BaseReg argRegOf(uint32_t b, uint32_t k) {
		const auto id = F().blocks[b].first + k;
		if (!F().regs[id].isValid()) {
			const auto t = static_cast<TypeId>(F().insts[id].type);
			F().regs[id] = nir::isExtension(t) ? extensions_.type(t).newRegister(t)
			               : isFp(t)           ? BaseReg(newVec(t))
			                                   : BaseReg(cc.newInt64());
		}
		return F().regs[id];
	}

	// ---- immediates -------------------------------------------------------------------------------------------

	static bool isAddSubImm(uint64_t value) {
		return arm::Utils::isAddSubImm(value);
	}

	/// dst = src + value (or - value) at `ow` bits, with the immediate form when the constant encodes.
	void emitAddConst(const Gp& dst, const Gp& src, uint64_t value, bool subtract, unsigned ow) {
		const uint64_t mask = maskOf(ow);
		const uint64_t magnitude = (subtract ? (uint64_t {0} - value) : value) & mask;
		const uint64_t negated = (uint64_t {0} - magnitude) & mask;
		if (isAddSubImm(magnitude)) {
			cc.add(dst, src, Imm(magnitude));
			++foldedImmediates_;
		} else if (isAddSubImm(negated)) {
			cc.sub(dst, src, Imm(negated));
			++foldedImmediates_;
		} else {
			Gp tmp = cc.newInt64();
			cc.mov(tmp, Imm(magnitude));
			cc.add(dst, src, view(tmp, ow));
		}
	}

	// ---- analysis ---------------------------------------------------------------------------------------------

	void prepare(Fn& f, uint32_t function) {
		f.index = function;
		f.insts = m_.functionInsts(function);
		f.blocks = m_.functionBlocks(function);
		const auto n = f.insts.size();
		f.regs.assign(n, BaseReg());
		f.useCount.assign(n, 0);
		f.blockOf.assign(n, 0);
		f.addressUses.assign(n, 0);
		f.scaledUses.assign(n, 0);
		f.deferred.assign(n, 0);
		f.constBits.assign(n, 0);
		f.fusedCompare.assign(n, 0);
		f.shared.assign(f.blocks.size(), 0);
		f.soleUser.assign(n, nir::NONE);
		f.signExtended.assign(n, 0);
		f.preds.assign(f.blocks.size(), 0);
		f.converted.assign(f.blocks.size(), 0);
		const auto& record = m_.functions[function];
		f.allocas.assign(record.allocaCount, std::nullopt);
		for (uint32_t b = 0; b < f.blocks.size(); ++b) {
			for (uint32_t i = 0; i < f.blocks[b].count; ++i) {
				f.blockOf[f.blocks[b].first + i] = b;
			}
		}
		f.invariants.clear();
		if (invariantHoisting_) {
			f.invariants.find(m_, f.insts, f.blocks, f.blockOf);
			hoistedInvariants_ += static_cast<int64_t>(f.invariants.size());
		}
		for (uint32_t id = 0; id < n; ++id) {
			nir::forEachRef(f.insts[id], m_.extra.data(), nir::Level::SSA, [&](const uint32_t& ref) {
				if (nir::isValueRef(ref) && ref < n) {
					f.soleUser[ref] = ++f.useCount[ref] == 1 ? id : nir::NONE;
				}
			});
			countFlow(f, id);
		}
	}

	/// Counts the edges into the blocks and the calls that may throw.
	void countFlow(Fn& f, uint32_t id) {
		const auto& inst = f.insts[id];
		const auto countEdge = [&](uint32_t to) {
			++f.preds[to];
			f.hasLoop |= to <= f.blockOf[id];
		};
		switch (static_cast<N>(inst.op)) {
		case N::Br:
			countEdge(inst.a);
			break;
		case N::CondBr: {
			const uint32_t* list = m_.extra.data() + inst.c;
			countEdge(inst.b);
			countEdge(list[2 + list[1]]);
			break;
		}
		case N::Call:
		case N::CallIndirect: {
			const uint32_t* list = m_.extra.data() + inst.c;
			f.pendingChecks += list[1 + list[0]] != nir::NO_UNWIND ? 1 : 0;
			break;
		}
		default:
			break;
		}
	}

	static uint32_t accessSize(TypeId t) {
		return std::max<uint32_t>(nir::sizeOf(t), 1);
	}

	/// Counts the uses that fold into addresses; needs `f_` to be the function.
	void analyzeAddresses() {
		if (!addressFusion_) {
			return;
		}
		auto& f = F();
		for (uint32_t id = 0; id < f.insts.size(); ++id) {
			const auto& inst = f.insts[id];
			switch (static_cast<N>(inst.op)) {
			case N::Load:
			case N::Store: {
				if (!nir::isValueRef(inst.a) || f.blockOf[inst.a] != f.blockOf[id] ||
				    static_cast<N>(f.insts[inst.a].op) != N::Add) {
					break;
				}
				// the address must fit the access: a signed 9-bit or scaled unsigned 12-bit displacement, or an index
				// shifted by the access size or not at all
				const auto t = static_cast<N>(inst.op) == N::Load ? static_cast<TypeId>(inst.type) : typeOfRef(inst.b);
				if (const auto parts = matchAddress(inst.a);
				    parts.has_value() && fitsAccess(*parts, accessSize(t)) &&
				    inst.a != (static_cast<N>(inst.op) == N::Store ? inst.b : nir::NONE)) {
					++f.addressUses[inst.a];
				}
				break;
			}
			case N::Add:
				if (const auto parts = matchAddress(id)) {
					if (parts->scaledInput != nir::NONE && f.blockOf[parts->offset] == f.blockOf[id]) {
						++f.scaledUses[parts->offset];
					}
				}
				break;
			default:
				break;
			}
		}
	}

	static bool fitsAccess(const AddressParts& parts, uint32_t size) {
		if (parts.offset == nir::NONE) {
			const int64_t disp = parts.disp;
			return (disp >= -256 && disp <= 255) || (disp >= 0 && disp % size == 0 && disp / size < 4096);
		}
		return parts.scaledInput == nir::NONE || parts.shift == 0 || (parts.shift <= 3 && (1u << parts.shift) == size);
	}

	std::optional<std::pair<Ref, uint32_t>> scaledOf(Ref candidate) {
		if (!nir::isValueRef(candidate)) {
			return std::nullopt;
		}
		const auto& c = F().insts[candidate];
		if (static_cast<TypeId>(c.type) != TypeId::I64) {
			return std::nullopt;
		}
		if (static_cast<N>(c.op) == N::Mul) {
			for (int side = 0; side < 2; ++side) {
				const Ref x = side == 0 ? c.a : c.b, k = side == 0 ? c.b : c.a;
				const auto value = constOf(k);
				if (value.has_value() && !constOf(x).has_value() && *value > 0 && std::has_single_bit(*value)) {
					return std::make_pair(x, static_cast<uint32_t>(std::countr_zero(*value)));
				}
			}
		} else if (static_cast<N>(c.op) == N::Shl) {
			const auto count = constOf(c.b);
			if (count.has_value() && *count <= 63 && !constOf(c.a).has_value()) {
				return std::make_pair(c.a, static_cast<uint32_t>(*count));
			}
		}
		return std::nullopt;
	}

	std::optional<AddressParts> matchAddress(uint32_t id) {
		if (!addressFusion_) {
			return std::nullopt;
		}
		const auto& add = F().insts[id];
		const auto type = static_cast<TypeId>(add.type);
		if (type != TypeId::Ptr && type != TypeId::I64) {
			return std::nullopt;
		}
		Ref base = add.a, offset = add.b;
		if (constOf(base).has_value() && constOf(offset).has_value()) {
			return std::nullopt;
		}
		AddressParts parts;
		if (const auto disp = constOf(offset); disp.has_value() && constFolding_) {
			const auto s = static_cast<int64_t>(*disp);
			if (s < INT32_MIN || s > INT32_MAX || constOf(base).has_value()) {
				return std::nullopt;
			}
			parts.base = base;
			parts.disp = static_cast<int32_t>(s);
			return parts;
		}
		if (type != TypeId::Ptr && !scaledOf(offset).has_value() && scaledOf(base).has_value()) {
			std::swap(base, offset);
		}
		parts.base = base;
		parts.offset = offset;
		if (const auto scaled = scaledOf(offset)) {
			parts.scaledInput = scaled->first;
			parts.shift = scaled->second;
		}
		return parts;
	}

	bool isScaledIndexDeferred(Ref r) const {
		return nir::isValueRef(r) && (f_->deferred[r] & kScaledIndex) != 0;
	}
	bool isAddressPartDeferred(Ref r) const {
		return nir::isValueRef(r) && (f_->deferred[r] & kAddressPart) != 0;
	}

	bool isExtendedIndexDeferred(Ref r) const {
		return nir::isValueRef(r) && (f_->deferred[r] & kExtendedIndex) != 0;
	}

	struct ExtendedIndex {
		Gp reg; ///< the W register that is extended
		bool isSigned;

		arm::Shift by(uint32_t shift) const {
			return isSigned ? a64::sxtw(shift) : a64::uxtw(shift);
		}
	};
	ExtendedIndex extendedIndex(Ref cast) {
		const auto& inst = F().insts[cast];
		return {gp(inst.a).w(), (inst.flags & 15) == 0};
	}

	/// True when the 32-bit operand of the extension `id` can be extended by the one address that reads it, scaled or
	/// not: `[base, w, sxtw #k]`, or an `add` with an extended register.
	bool foldsIntoAddress(uint32_t id, const nir::Inst& inst) {
		const auto& f = F();
		if (!addressFusion_ || static_cast<TypeId>(inst.type) != TypeId::I64 || constOf(inst.a).has_value()) {
			return false;
		}
		uint32_t user = f.soleUser[id];
		if (user == nir::NONE || f.blockOf[user] != f.blockOf[id]) {
			return false;
		}
		if (const auto scaled = scaledOf(user)) {
			// only as a scaled index that the address adds fold: they shift the register by up to 4
			return scaled->first == id && scaled->second <= 4 && f.scaledUses[user] == f.useCount[user];
		}
		if (static_cast<N>(f.insts[user].op) != N::Add) {
			return false;
		}
		const auto parts = matchAddress(user);
		return parts.has_value() && parts->offset == id && parts->scaledInput == nir::NONE;
	}

	Mem memFromParts(const AddressParts& parts) {
		auto base = gp(parts.base);
		if (parts.offset == nir::NONE) {
			return a64::ptr(base, parts.disp);
		}
		if (isExtendedIndexDeferred(parts.offset)) {
			const auto index = extendedIndex(parts.offset);
			return a64::ptr(base, index.reg, index.by(0));
		}
		if (parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset)) {
			if (isExtendedIndexDeferred(parts.scaledInput)) {
				const auto index = extendedIndex(parts.scaledInput);
				return a64::ptr(base, index.reg, index.by(parts.shift));
			}
			auto index = gp(parts.scaledInput);
			return parts.shift == 0 ? a64::ptr(base, index) : a64::ptr(base, index, arm::lsl(parts.shift));
		}
		return a64::ptr(base, gp(parts.offset));
	}

	Mem memOperand(Ref address) {
		if (isAddressPartDeferred(address)) {
			++fusedAddresses_;
			return memFromParts(*matchAddress(address));
		}
		return a64::ptr(gp(address));
	}

	// ---- functions --------------------------------------------------------------------------------------------

	void lowerFunction(uint32_t function) {
		Fn fn;
		prepare(fn, function);
		f_ = &fn;
		analyzeAddresses();
		markFusedCompares();
		markFloatSelects();
		const auto& record = m_.functions[function];
		cc.addFunc(nodes_[function]);
		fn.hasExtensions =
		    std::any_of(fn.insts.begin(), fn.insts.end(), [](const auto& inst) { return !nir::isCoreOp(inst.op); });
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->beginFunction(nodes_[function], fn.insts);
			}
		}

		fn.labels.reserve(fn.blocks.size());
		for (size_t b = 0; b < fn.blocks.size(); ++b) {
			fn.labels.push_back(cc.newLabel());
		}

		for (uint32_t k = 0; k < fn.blocks[0].argCount; ++k) {
			const auto id = fn.blocks[0].first + k;
			const auto t = static_cast<TypeId>(fn.insts[id].type);
			if (isFp(t)) {
				Vec abi = newVec(t);
				nodes_[function]->setArg(k, abi);
				Vec value = defVec(id, t);
				cc.fmov(value, abi);
			} else {
				Gp abi = cc.newInt64();
				nodes_[function]->setArg(k, abi);
				Gp value = defGp(id);
				cc.mov(value, abi);
				if (t == TypeId::Bool) {
					// AAPCS64 leaves the bits above a narrow argument unspecified; a bool is tested whole
					cc.uxtb(value.w(), value.w());
				}
			}
		}

		// see X64NirLowering.cpp: the frame stays the same until the function returns
		if (fn.pendingChecks > 1 || (fn.pendingChecks == 1 && fn.hasLoop)) {
			fn.exceptionFrame = emitCurrentExceptionFrame();
		}

		for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
			lowerBlock(b);
		}
		// the cold paths and the exit belong to no instruction
		marks_.mark(cc, function, nir::NONE);
		for (size_t i = 0; i < fn.cold.size(); ++i) {
			fn.cold[i]();
		}
		if (fn.exitLabel.isValid()) {
			cc.bind(fn.exitLabel);
			emitDefaultReturn(nir::typeOf(m_.signatures[record.signature].result));
		}
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->endFunction(nodes_[function]);
			}
		}
		cc.endFunc();
		f_ = nullptr;
	}

	/// The block that is emitted after block `b`, or NONE.
	uint32_t blockAfter(uint32_t b) const {
		do {
			++b;
		} while (b < f_->blocks.size() && f_->converted[b] != 0);
		return b < f_->blocks.size() ? b : nir::NONE;
	}

	void lowerBlock(uint32_t b) {
		auto& f = F();
		f.block = b;
		if (f.converted[b] != 0) {
			return;
		}
		f.nextBlock = blockAfter(b);
		for (const auto& extension : extensions_) {
			extension->beginBlock();
		}
		cc.bind(f.labels[b]);
		const auto& block = f.blocks[b];
		const uint32_t last = block.first + block.count - 1;
		for (uint32_t id = block.first + block.argCount; id < last; ++id) {
			if (!isComputedAhead(id)) {
				lowerInstruction(id);
			}
		}
		for (const auto& [entry, id] : f.invariants.at(b)) {
			lowerInstruction(id);
		}
		lowerInstruction(last);
	}

	void emitDefaultReturn(TypeId t) {
		if (t == TypeId::Void) {
			cc.ret();
		} else if (isFp(t)) {
			// A64 only encodes `fmov Sd, Wn` and `fmov Dd, Xn`: the general register matches the width
			Vec v = newVec(t);
			Gp tmp = t == TypeId::F32 ? cc.newUInt32() : cc.newUInt64();
			cc.mov(tmp, 0);
			cc.fmov(v, tmp);
			cc.ret(v);
		} else {
			Gp g = cc.newInt64();
			cc.mov(g, 0);
			cc.ret(g);
		}
	}

	Label exitLabel() {
		if (!F().exitLabel.isValid()) {
			F().exitLabel = cc.newLabel();
		}
		return F().exitLabel;
	}

	Label unwindLabel(uint32_t unwind) {
		return unwind == nir::NO_CLEANUP ? exitLabel() : F().labels.at(unwind);
	}

	// ---- instructions -----------------------------------------------------------------------------------------

	/// Whether instruction `id` is computed ahead of the loop that it stands in.
	bool isComputedAhead(uint32_t id) const {
		return f_->invariants.contains(id, f_->blocks, f_->blockOf);
	}

	void lowerInstruction(uint32_t id) {
		marks_.mark(cc, F().index, id);
		const SourceNotes::Scope note(notes_, F().index, id);
		const nir::Inst& inst = F().insts[id];
		const auto op = static_cast<N>(inst.op);
		switch (op) {
		case N::Add:
		case N::Sub:
		case N::Mul:
			return lowerArithmetic(op, id, inst);
		case N::Div:
		case N::Rem:
			return lowerDivision(op, id, inst);
		case N::FNeg: {
			const auto t = static_cast<TypeId>(inst.type);
			bool reused = false;
			Vec d = destVec(id, inst.a, t, &reused);
			cc.fneg(d, vec(inst.a));
			return;
		}
		case N::And:
		case N::Or:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
			return lowerBitwise(op, id, inst);
		case N::Not:
		case N::BNot:
			return lowerNot(op, id, inst);
		case N::Shl:
		case N::Shr:
			return lowerShift(op, id, inst);
		case N::Cmp:
			return lowerCompare(id, inst);
		case N::Select:
			return lowerSelect(id, inst);
		case N::Cast:
			return lowerCast(id, inst);
		case N::Load:
			return lowerLoad(id, inst);
		case N::Store:
			return lowerStore(inst);
		case N::Alloca:
			return lowerAlloca(id, inst);
		case N::Call:
			return lowerCall(id, inst);
		case N::CallIndirect:
			return lowerCallIndirect(id, inst);
		case N::FuncAddr:
			return lowerFuncAddr(id, inst);
		case N::BindAddr: {
			void* address = host_.bindingAddress ? host_.bindingAddress(m_, inst.a) : nullptr;
			if (address == nullptr) {
				throw RuntimeException("asmjit: the host supplies no address for binding #b" + std::to_string(inst.a));
			}
			return deferConstant(id, reinterpret_cast<uint64_t>(address));
		}
		case N::DataAddr: {
			const auto& data = m_.data.at(inst.a);
			return deferConstant(id, reinterpret_cast<uint64_t>(m_.dataBytes.data() + data.byteOffset));
		}
		case N::PtrConst: {
			void* address = inst.a == nir::NONE ? nullptr : nirbackend::resolvePointer(m_, inst.a, host_);
			return deferConstant(id, reinterpret_cast<uint64_t>(address));
		}
		case N::Br:
			return lowerBr(inst);
		case N::CondBr:
			return lowerCondBr(id, inst);
		case N::Ret:
			return lowerRet(inst);
		case N::Resume:
			cc.b(exitLabel());
			return;
		default:
			if (const BaseReg result = extensions_.operation(inst.op).lower(inst); !result.isValid()) {
				return;
			} else if (F().regs[id].isValid()) {
				emitMoveRegs(F().regs[id], result); // a block that is lowered twice
			} else {
				F().regs[id] = result;
			}
			return;
		}
	}

	void deferConstant(uint32_t id, uint64_t bits) {
		F().deferred[id] |= kConstValue;
		F().constBits[id] = bits;
	}

	/// Re-extends the narrow result of an operation that leaves garbage above its width, when lazy narrowing is off.
	void narrowResult(const Gp& g, TypeId t) {
		if (lazyNarrowing_) {
			return;
		}
		switch (bitsOf(t)) {
		case 8:
			cc.uxtb(g.w(), g.w());
			break;
		case 16:
			cc.uxth(g.w(), g.w());
			break;
		default:
			break;
		}
	}

	/// `dst` (W) = the value of narrow `src` extended to 32 bits.
	void extendNarrow(const Gp& dst, const Gp& src, unsigned bits, bool isSigned) {
		if (bits == 8) {
			isSigned ? cc.sxtb(dst.x(), src.w()) : cc.uxtb(dst.w(), src.w());
		} else {
			isSigned ? cc.sxth(dst.x(), src.w()) : cc.uxth(dst.w(), src.w());
		}
	}

	// ---- arithmetic -------------------------------------------------------------------------------------------

	void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (isFp(t)) {
			if (F().fusedCompare[id] != 0) {
				return; // a side of a select that is lowered as this operation on a choice
			}
			bool reused = false;
			Vec d = destVec(id, inst.a, t, &reused);
			const Vec a = vec(inst.a), b = vec(inst.b);
			op == N::Add ? cc.fadd(d, a, b) : op == N::Sub ? cc.fsub(d, a, b) : cc.fmul(d, a, b);
			return;
		}
		if (op == N::Add && (t == TypeId::Ptr || t == TypeId::I64)) {
			if (const auto parts = matchAddress(id)) {
				if (addressFusion_ && F().useCount[id] > 0 && F().addressUses[id] == F().useCount[id]) {
					F().deferred[id] |= kAddressPart;
					return;
				}
				return emitAddressAdd(id, *parts);
			}
		}
		if (op == N::Mul && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
			F().deferred[id] |= kScaledIndex;
			return;
		}
		const unsigned ow = opBitsOf(t);
		Ref a = inst.a, b = inst.b;
		if (op != N::Sub && !constOf(b).has_value() && constOf(a).has_value()) {
			std::swap(a, b);
		}
		Gp d = destGp(id, a);
		const auto dv = view(d, ow);
		if (op == N::Mul) {
			if (const auto c = constOf(b);
			    c.has_value() && constFolding_ && *c > 1 && std::has_single_bit(*c) && (*c & maskOf(ow)) == *c) {
				cc.lsl(dv, view(gp(a), ow), Imm(std::countr_zero(*c)));
				++foldedImmediates_;
				narrowResult(d, t);
				return;
			}
			// by 2^k + 1 or 2^k - 1: an add or a subtraction of the shifted value, which is ready a cycle or two
			// before a product and needs no register for the constant
			if (const auto c = constOf(b); c.has_value() && constFolding_ && (*c & maskOf(ow)) == *c && *c > 2) {
				const Gp av = view(gp(a), ow);
				if (std::has_single_bit(*c - 1)) {
					cc.add(dv, av, av, arm::lsl(static_cast<uint32_t>(std::countr_zero(*c - 1))));
					++foldedImmediates_;
					narrowResult(d, t);
					return;
				}
				// (2^ow - 1 is -1: there is no shift by the width)
				if (std::has_single_bit(*c + 1) && static_cast<unsigned>(std::countr_zero(*c + 1)) < ow) {
					const Gp shifted = view(cc.newInt64(), ow);
					cc.lsl(shifted, av, Imm(std::countr_zero(*c + 1)));
					cc.sub(dv, shifted, av);
					++foldedImmediates_;
					narrowResult(d, t);
					return;
				}
			}
			cc.mul(dv, view(gp(a), ow), view(gp(b), ow));
			narrowResult(d, t);
			return;
		}
		if (const auto c = constOf(b); c.has_value() && constFolding_) {
			emitAddConst(dv, view(gp(a), ow), *c, op == N::Sub, ow);
		} else if (op == N::Add) {
			cc.add(dv, view(gp(a), ow), view(gp(b), ow));
		} else {
			cc.sub(dv, view(gp(a), ow), view(gp(b), ow));
		}
		narrowResult(d, t);
	}

	/// A materialised address: one add with a shifted index, plus a constant.
	void emitAddressAdd(uint32_t id, const AddressParts& parts) {
		// the register of an operand that dies here takes the result (a folded scaled index is read again by every
		// add that folds it, so its input dies here only when this add is the index's sole consumer)
		const bool foldsIndex = parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset);
		Ref dying = nir::NONE;
		for (const Ref candidate : {parts.base, foldsIndex ? parts.scaledInput : parts.offset}) {
			if (foldsIndex && candidate == parts.scaledInput && F().useCount[parts.offset] != 1) {
				continue;
			}
			if (dying == nir::NONE && canReuse(candidate)) {
				dying = candidate;
			}
		}
		emitAddressInto(destGp(id, dying), parts, foldsIndex);
	}

	void emitAddressInto(const Gp& d, const AddressParts& parts, bool foldsIndex) {
		Gp base = gp(parts.base);
		if (parts.offset == nir::NONE) {
			emitAddConst(d.x(), base.x(), static_cast<uint64_t>(static_cast<int64_t>(parts.disp)), false, 64);
			return;
		}
		if (isExtendedIndexDeferred(parts.offset)) {
			const auto index = extendedIndex(parts.offset);
			cc.add(d.x(), base.x(), index.reg.x(), index.by(0));
		} else if (foldsIndex && isExtendedIndexDeferred(parts.scaledInput)) {
			const auto index = extendedIndex(parts.scaledInput);
			cc.add(d.x(), base.x(), index.reg.x(), index.by(parts.shift));
		} else if (foldsIndex) {
			cc.add(d.x(), base.x(), gp(parts.scaledInput).x(), arm::lsl(parts.shift));
		} else {
			cc.add(d.x(), base.x(), gp(parts.offset).x());
		}
	}

	static bool isLogicalImm(uint64_t value, unsigned ow) {
		return arm::Utils::isLogicalImm(value & maskOf(ow), ow);
	}

	void lowerBitwise(N op, uint32_t id, const nir::Inst& inst) {
		if (const auto fused = F().fusedCompare[id]; fused != 0) {
			if (fused == kRotate) {
				lowerRotation(id, inst);
			} else if ((fused & kNotEmitted) == 0) {
				const auto test = emitCondition(id, false);
				cc.cset(defGp(id).w(), Imm(static_cast<uint32_t>(test.cond)));
			}
			return;
		}
		const auto t = static_cast<TypeId>(inst.type);
		const unsigned ow = opBitsOf(t);
		Ref a = inst.a, b = inst.b;
		if (!constOf(b).has_value() && constOf(a).has_value()) {
			std::swap(a, b);
		}
		Gp d = destGp(id, a);
		const auto dv = view(d, ow);
		const auto av = view(gp(a), ow);
		const bool isAnd = op == N::And || op == N::BAnd;
		const bool isOr = op == N::Or || op == N::BOr;
		if (const auto c = constOf(b); c.has_value() && constFolding_ && isLogicalImm(*c, ow)) {
			const Imm imm(*c & maskOf(ow));
			isAnd ? cc.and_(dv, av, imm) : isOr ? cc.orr(dv, av, imm) : cc.eor(dv, av, imm);
			++foldedImmediates_;
		} else {
			const auto bv = view(gp(b), ow);
			isAnd ? cc.and_(dv, av, bv) : isOr ? cc.orr(dv, av, bv) : cc.eor(dv, av, bv);
		}
	}

	/// The rotation that `id` and its two shifts are (markRotation).
	void lowerRotation(uint32_t id, const nir::Inst& inst) {
		const auto& shift = F().insts[inst.a];
		const unsigned bits = bitsOf(static_cast<TypeId>(inst.type));
		const auto amount = static_cast<uint32_t>(*constOf(shift.b) & (bits - 1));
		const uint32_t right = static_cast<N>(shift.op) == N::Shr ? amount : bits - amount;
		const Gp source = gp(shift.a);
		cc.ror(view(defGp(id), bits), view(source, bits), Imm(right));
		++rotations_;
	}

	void lowerNot(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		const unsigned ow = opBitsOf(t);
		Gp d = destGp(id, inst.a);
		if (op == N::Not) {
			cc.eor(d.w(), gp(inst.a).w(), Imm(1));
		} else {
			cc.mvn(view(d, ow), view(gp(inst.a), ow));
			narrowResult(d, t);
		}
	}

	// ---- shifts -----------------------------------------------------------------------------------------------

	void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
		if (F().fusedCompare[id] != 0) {
			return; // part of a rotation or a bit test
		}
		const auto t = static_cast<TypeId>(inst.type);
		const unsigned bits = bitsOf(t);
		const unsigned ow = opBitsOf(t);
		const bool isLeft = op == N::Shl;
		if (isLeft && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
			F().deferred[id] |= kScaledIndex;
			return;
		}
		const bool isUnsigned = !isLeft && (inst.flags & 1) != 0;
		Gp d = destGp(id, inst.a);
		const auto dv = view(d, ow);
		Gp src = gp(inst.a);
		if (!isLeft && bits < 32) {
			// a right shift pulls the bits above the width down: extend first
			extendNarrow(d, src, bits, !isUnsigned);
			src = d;
		}
		if (const auto c = constOf(inst.b)) {
			const auto count = static_cast<uint32_t>(*c & (bits - 1));
			if (count == 0) {
				if (isLeft || bits >= 32) {
					cc.mov(dv, view(src, ow));
				}
			} else {
				isLeft       ? cc.lsl(dv, view(src, ow), Imm(count))
				: isUnsigned ? cc.lsr(dv, view(src, ow), Imm(count))
				             : cc.asr(dv, view(src, ow), Imm(count));
				++foldedImmediates_;
			}
		} else {
			Gp amount = gp(inst.b);
			if (bits < 32) {
				// the register forms take the count modulo 32, not modulo the width
				Gp masked = cc.newInt64();
				cc.and_(masked.w(), amount.w(), Imm(bits - 1));
				amount = masked;
			}
			// the register forms take the count modulo the register width, which is the width of 32- and 64-bit values
			isLeft       ? cc.lsl(dv, view(src, ow), view(amount, ow))
			: isUnsigned ? cc.lsr(dv, view(src, ow), view(amount, ow))
			             : cc.asr(dv, view(src, ow), view(amount, ow));
		}
		if (isLeft) {
			narrowResult(d, t);
		}
	}

	// ---- integer division -------------------------------------------------------------------------------------

	void lowerDivision(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (isFp(t)) {
			if (op == N::Div) {
				bool reused = false;
				Vec d = destVec(id, inst.a, t, &reused);
				cc.fdiv(d, vec(inst.a), vec(inst.b));
				return;
			}
			Vec d = defVec(id, t);
			FuncSignature sig;
			sig.setRet(asmjitType(nir::makeTypeWord(t)));
			sig.addArg(asmjitType(nir::makeTypeWord(t)));
			sig.addArg(asmjitType(nir::makeTypeWord(t)));
			Vec a = vec(inst.a), b = vec(inst.b);
			void* helper = t == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
			                                : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64);
			Gp target = cc.newIntPtr();
			cc.mov(target, reinterpret_cast<uint64_t>(helper));
			InvokeNode* node = nullptr;
			cc.invoke(&node, target, sig);
			node->setArg(0, a);
			node->setArg(1, b);
			node->setRet(0, d);
			return;
		}
		const bool isUnsigned = (inst.flags & 1) != 0;
		const bool checked = (inst.flags & 2) != 0;
		const unsigned bits = bitsOf(t);
		const unsigned ow = opBitsOf(t);
		if (constantDivision_) {
			if (const auto c = constOf(inst.b); c.has_value() && !constOf(inst.a).has_value()) {
				const uint64_t divisor = extendBits(*c, bits, !isUnsigned);
				// 0 and -1 may throw, or are not reached
				if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
					++constantDivisions_;
					return lowerConstantDivision(op == N::Div, id, inst, t, isUnsigned, divisor);
				}
			}
		}
		// the operands of the division, narrow ones extended
		Gp left = gp(inst.a), right = gp(inst.b);
		if (bits < 32) {
			Gp l = cc.newInt64(), r = cc.newInt64();
			extendNarrow(l, left, bits, !isUnsigned);
			extendNarrow(r, right, bits, !isUnsigned);
			left = l;
			right = r;
		}
		if (checked) {
			// the divisor is zero, or the signed minimum is divided by -1: compare and branch to a cold block that
			// throws (13 §5.10)
			Label cold = cc.newLabel();
			cc.cbz(view(right, ow), cold);
			if (!isUnsigned) {
				Label ok = cc.newLabel();
				cc.cmn(view(right, ow), Imm(1));
				cc.b(CC::kNE, ok);
				if (bits >= 32) {
					// a - 1 overflows exactly for the minimum of the type
					cc.cmp(view(left, ow), Imm(1));
					cc.b(CC::kVS, cold);
				} else {
					cc.cmn(view(left, ow), Imm(uint64_t {1} << (bits - 1)));
					cc.b(CC::kEQ, cold);
				}
				cc.bind(ok);
			}
			const auto target = unwindLabel(inst.c);
			F().cold.push_back([this, cold, target]() {
				cc.bind(cold);
				emitThrowArith();
				cc.b(target);
			});
		}
		Gp d = defGp(id);
		if (op == N::Div) {
			isUnsigned ? cc.udiv(view(d, ow), view(left, ow), view(right, ow))
			           : cc.sdiv(view(d, ow), view(left, ow), view(right, ow));
		} else {
			// there is no remainder instruction: dividend - quotient * divisor
			Gp q = cc.newInt64();
			isUnsigned ? cc.udiv(view(q, ow), view(left, ow), view(right, ow))
			           : cc.sdiv(view(q, ow), view(left, ow), view(right, ow));
			cc.msub(view(d, ow), view(q, ow), view(right, ow), view(left, ow));
		}
		narrowResult(d, t);
	}

	/// The low `bits` bits of `value`, sign- or zero-extended.
	static uint64_t extendBits(uint64_t value, unsigned bits, bool sign) {
		if (bits >= 64) {
			return value;
		}
		value <<= 64 - bits;
		return sign ? static_cast<uint64_t>(static_cast<int64_t>(value) >> (64 - bits)) : value >> (64 - bits);
	}

	/// Extends the narrow value in `src` of type `t` to the 64-bit register `dst`.
	void emitExtend(const Gp& dst, const Gp& src, TypeId t, bool sign) {
		switch (bitsOf(t)) {
		case 8:
		case 16:
			extendNarrow(dst, src, bitsOf(t), sign);
			break;
		default:
			sign ? cc.sxtw(dst.x(), src.w()) : cc.mov(dst.w(), src.w());
			break;
		}
	}

	/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
	/// (ConstantDivision.hpp). All of it runs on X registers with the dividend extended.
	void lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, TypeId t, bool isUnsigned,
	                           uint64_t divisor) {
		const unsigned bits = bitsOf(t);
		const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
		const uint64_t magnitude = negative ? 0 - divisor : divisor;
		const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
		Gp x = gp(inst.a);
		if (bits < 64) {
			const Gp wide = cc.newInt64();
			emitExtend(wide, x, t, !isUnsigned);
			x = wide;
		}
		const Gp d = defGp(id);
		if (magnitude == 1) {
			isDiv ? cc.mov(d.x(), x.x()) : cc.mov(d.x(), Imm(0));
			return;
		}
		if (std::has_single_bit(magnitude)) {
			if (isUnsigned) {
				isDiv ? cc.lsr(d.x(), x.x(), Imm(log)) : cc.and_(d.x(), x.x(), Imm(magnitude - 1));
				return;
			}
			// round toward zero: a negative dividend is moved up by |divisor| - 1 first
			Gp sum = cc.newInt64();
			if (log == 1) {
				cc.add(sum.x(), x.x(), x.x(), arm::lsr(63));
			} else {
				Gp sign = cc.newInt64();
				cc.asr(sign.x(), x.x(), Imm(63));
				cc.add(sum.x(), x.x(), sign.x(), arm::lsr(64 - log));
			}
			if (isDiv) {
				cc.asr(d.x(), sum.x(), Imm(log));
				if (negative) {
					cc.neg(d.x(), d.x());
				}
			} else {
				cc.and_(sum.x(), sum.x(), Imm(~(magnitude - 1)));
				cc.sub(d.x(), x.x(), sum.x());
			}
			return;
		}
		Gp quotient = cc.newInt64();
		const auto narrow =
		    bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
		const auto wide = narrow.fits  ? WideMagic {narrow.multiplier, narrow.shift, false}
		                  : bits < 64  ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
		                  : isUnsigned ? unsignedMagic(magnitude)
		                               : signedMagic(magnitude);
		const Gp multiplier = gpConst(wide.multiplier);
		if (narrow.fits) {
			cc.mul(quotient.x(), x.x(), multiplier.x());
		} else if (isUnsigned) {
			cc.umulh(quotient.x(), x.x(), multiplier.x());
		} else {
			cc.smulh(quotient.x(), x.x(), multiplier.x());
		}
		unsigned shift = wide.shift;
		if (wide.add && isUnsigned) {
			Gp rest = cc.newInt64();
			cc.sub(rest.x(), x.x(), quotient.x());
			cc.add(quotient.x(), quotient.x(), rest.x(), arm::lsr(1));
			--shift;
		} else if (wide.add) {
			cc.add(quotient.x(), quotient.x(), x.x());
		}
		if (shift != 0) {
			isUnsigned ? cc.lsr(quotient.x(), quotient.x(), Imm(shift))
			           : cc.asr(quotient.x(), quotient.x(), Imm(shift));
		}
		if (!isUnsigned) {
			cc.add(quotient.x(), quotient.x(), x.x(), arm::lsr(63));
		}
		if (!isDiv) {
			cc.msub(d.x(), quotient.x(), gpConst(magnitude).x(), x.x());
		} else if (negative) {
			cc.neg(d.x(), quotient.x());
		} else {
			cc.mov(d.x(), quotient.x());
		}
	}

	void emitThrowArith() {
		FuncSignature sig;
		sig.setRet(::asmjit::TypeId::kVoid);
		sig.addArg(::asmjit::TypeId::kUIntPtr);
		Gp target = cc.newIntPtr();
		cc.mov(target, reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()));
		Gp thunk = cc.newIntPtr();
		cc.mov(thunk, reinterpret_cast<uint64_t>(nirbackend::throwArithThunk()));
		InvokeNode* node = nullptr;
		cc.invoke(&node, thunk, sig);
		node->setArg(0, target);
	}

	// ---- compare and select -----------------------------------------------------------------------------------

	static CC integerCondition(unsigned predicate, bool isUnsigned) {
		switch (predicate) {
		case 0:
			return CC::kEQ;
		case 1:
			return CC::kNE;
		case 2:
			return isUnsigned ? CC::kLO : CC::kLT;
		case 3:
			return isUnsigned ? CC::kLS : CC::kLE;
		case 4:
			return isUnsigned ? CC::kHI : CC::kGT;
		case 5:
			return isUnsigned ? CC::kHS : CC::kGE;
		default:
			throw RuntimeException("asmjit: an invalid compare predicate");
		}
	}

	static unsigned swapPredicate(unsigned p) {
		switch (p) {
		case 2:
			return 4;
		case 3:
			return 5;
		case 4:
			return 2;
		case 5:
			return 3;
		default:
			return p;
		}
	}

	/// Flags (NZCV) under which `cond` holds, or does not.
	static uint32_t flagsFor(CC cond, bool holds) {
		constexpr uint32_t N = 8, Z = 4, C = 2;
		switch (cond) {
		case CC::kEQ:
		case CC::kLE:
			return holds ? Z : 0;
		case CC::kNE:
		case CC::kGT:
			return holds ? 0 : Z;
		case CC::kHS:
		case CC::kHI:
			return holds ? C : 0;
		case CC::kLO:
		case CC::kLS:
			return holds ? 0 : C;
		case CC::kLT:
		case CC::kMI:
			return holds ? N : 0;
		case CC::kGE:
			return holds ? 0 : N;
		default:
			throw RuntimeException("asmjit: a condition that no compare has");
		}
	}

	/// The last two operands of a conditional compare whose own condition is `cond`. It compares where the compares
	/// before it leave the result open; where they decide it, it sets flags under which `cond` says so.
	static std::pair<Imm, Imm> chainOperands(const Chained& chained, CC cond) {
		const CC compareIf = chained.isAnd ? chained.holdsIf : arm::negateCond(chained.holdsIf);
		return {Imm(flagsFor(cond, !chained.isAnd)), Imm(static_cast<uint32_t>(compareIf))};
	}

	/// Whether `r` is computed for `user` alone, in its block, and has not been folded into something else.
	bool belongsTo(Ref r, uint32_t user) const {
		return nir::isValueRef(r) && f_->soleUser[r] == user && f_->blockOf[r] == f_->blockOf[user] &&
		       f_->deferred[r] == 0 && f_->fusedCompare[r] == 0;
	}

	/// Marks `(x << c) | (x >> (width - c))`, or with `^`, where the right shift is logical: hash functions rotate.
	void markRotation(uint32_t id, const nir::Inst& inst) {
		auto& f = F();
		const auto t = static_cast<TypeId>(inst.type);
		if (!constFolding_ || (t != TypeId::I32 && t != TypeId::I64) || inst.a == inst.b || !belongsTo(inst.a, id) ||
		    !belongsTo(inst.b, id)) {
			return;
		}
		const auto &a = f.insts[inst.a], &b = f.insts[inst.b];
		const bool aIsLeft = static_cast<N>(a.op) == N::Shl;
		const auto &left = aIsLeft ? a : b, &right = aIsLeft ? b : a;
		if (static_cast<N>(left.op) != N::Shl || static_cast<N>(right.op) != N::Shr || (right.flags & 1) == 0 ||
		    left.a != right.a) {
			return;
		}
		const auto up = constOf(left.b), down = constOf(right.b);
		const unsigned bits = bitsOf(t);
		if (!up.has_value() || !down.has_value() || (*up & (bits - 1)) + (*down & (bits - 1)) != bits) {
			return;
		}
		f.fusedCompare[inst.a] = f.fusedCompare[inst.b] = kNotEmitted;
		f.fusedCompare[id] = kRotate;
	}

	/// The `and` of the bit test that the compare `cmp` emits (markBitTest), or NONE.
	Ref bitTestOf(const nir::Inst& cmp) const {
		for (const Ref r : {cmp.a, cmp.b}) {
			if (nir::isValueRef(r) && f_->fusedCompare[r] == kNotEmitted &&
			    static_cast<N>(f_->insts[r].op) == N::BAnd) {
				return r;
			}
		}
		return nir::NONE;
	}

	/// Marks `(x & m) != 0`, `== 0` and, for a single bit, `== m`: the compare emits the `and` as a `tst`, which writes
	/// no register, or a branch reads the bit itself (`tbz`). A shift that only moves the bits to the mask goes too.
	void markBitTest(uint32_t id) {
		auto& f = F();
		const auto& cmp = f.insts[id];
		const auto t = typeOfRef(cmp.a);
		if (!branchFusion_ || !constFolding_ || (cmp.flags & 7) > 1 || t == TypeId::Bool || t == TypeId::Ptr ||
		    isFp(t) || nir::isExtension(t)) {
			return;
		}
		const unsigned bits = bitsOf(t);
		const Ref tested = constOf(cmp.b).has_value() ? cmp.a : cmp.b;
		const auto expected = constOf(tested == cmp.a ? cmp.b : cmp.a);
		if (!expected.has_value() || !belongsTo(tested, id) || static_cast<N>(f.insts[tested].op) != N::BAnd) {
			return;
		}
		const auto& both = f.insts[tested];
		const auto mask = constOf(both.a).has_value() ? constOf(both.a) : constOf(both.b);
		if (!mask.has_value() && bits < 32) {
			return; // the bits above the width are garbage in both
		}
		if ((*expected & maskOf(bits)) != 0 && (!mask.has_value() || !std::has_single_bit(*mask & maskOf(bits)) ||
		                                        ((*expected ^ *mask) & maskOf(bits)) != 0)) {
			return;
		}
		f.fusedCompare[tested] = kNotEmitted;
		for (const Ref shift : {both.a, both.b}) {
			if (belongsTo(shift, tested) && isTestedShift(f.insts[shift], shift == both.a ? both.b : both.a, bits)) {
				f.fusedCompare[shift] = kNotEmitted;
				return;
			}
		}
	}

	/// Whether the test of `shift & other` replaces the shift: `(x >> c) & m` if `m << c` is an immediate and loses no
	/// bit, and `(1 << n) & x`, which is bit 0 of `x >> n`.
	bool isTestedShift(const nir::Inst& shift, Ref other, unsigned bits) const {
		const auto amount = constOf(shift.b);
		if (static_cast<N>(shift.op) == N::Shl) {
			return !amount.has_value() && bits >= 32 && constOf(shift.a) == uint64_t {1};
		}
		const auto mask = constOf(other);
		if (static_cast<N>(shift.op) != N::Shr || !mask.has_value() || !amount.has_value()) {
			return false;
		}
		const uint64_t m = *mask & maskOf(bits);
		const auto count = static_cast<unsigned>(*amount & (bits - 1));
		const uint64_t moved = (m << count) & maskOf(bits);
		return moved >> count == m && isLogicalImm(moved, bits == 64 ? 64 : 32);
	}

	/// Lets the `and` of the bit test `cmp`, and its shift, be computed on their own after all.
	void unmarkBitTest(const nir::Inst& cmp) {
		auto& f = F();
		const Ref both = bitTestOf(cmp);
		if (both == nir::NONE) {
			return;
		}
		f.fusedCompare[both] = 0;
		for (const Ref r : {f.insts[both].a, f.insts[both].b}) {
			if (nir::isValueRef(r)) {
				f.fusedCompare[r] &= static_cast<uint8_t>(~kNotEmitted);
			}
		}
	}

	/// The bit test that `both`, an `and`, is (markBitTest); it holds if one of the bits is set, or if none is.
	Test emitBitTest(const nir::Inst& both, bool ifSet, bool allowBitBranch) {
		++bitTests_;
		const unsigned bits = bitsOf(static_cast<TypeId>(both.type));
		const unsigned ow = bits == 64 ? 64 : 32;
		Ref x = both.a, m = both.b;
		if (constOf(x).has_value()) {
			std::swap(x, m);
		}
		Gp value;
		std::optional<uint64_t> mask = constOf(m);
		for (const Ref r : {both.a, both.b}) {
			if (!nir::isValueRef(r) || F().fusedCompare[r] != kNotEmitted) {
				continue;
			}
			const auto& shift = F().insts[r];
			if (const auto amount = constOf(shift.b)) {
				x = shift.a;
				*mask <<= *amount & (bits - 1);
			} else {
				// (the register form takes the amount modulo the width)
				const Gp source = gp(r == both.a ? both.b : both.a), count = gp(shift.b);
				value = cc.newInt64();
				cc.lsr(view(value, ow), view(source, ow), view(count, ow));
				mask = 1;
			}
			break;
		}
		if (!value.isValid()) {
			value = gp(x);
		}
		Test test;
		test.cond = ifSet ? CC::kNE : CC::kEQ;
		if (!mask.has_value()) {
			cc.tst(view(value, ow), view(gp(m), ow));
			return test;
		}
		*mask &= maskOf(bits);
		if (allowBitBranch && std::has_single_bit(*mask)) {
			test.bit = static_cast<unsigned>(std::countr_zero(*mask));
			test.zeroReg = view(value, ow);
			test.equalZero = !ifSet;
			++foldedImmediates_;
		} else if (isLogicalImm(*mask, ow)) {
			cc.tst(view(value, ow), Imm(*mask));
			++foldedImmediates_;
		} else {
			cc.tst(view(value, ow), view(gpConst(*mask), ow));
		}
		return test;
	}

	/// The compare of `cmp`: flags under a condition, or a register tested against zero for an `eq`/`ne` with zero.
	Test emitIntegerCompare(const nir::Inst& cmp, bool allowZeroTest, const Chained* chained = nullptr) {
		unsigned predicate = cmp.flags & 7;
		if (const Ref both = bitTestOf(cmp); both != nir::NONE) { // (the first of a chain: findChain)
			const auto expected = constOf(both == cmp.a ? cmp.b : cmp.a);
			const bool isZero = (*expected & maskOf(bitsOf(typeOfRef(both)))) == 0;
			return emitBitTest(F().insts[both], (predicate == 0) != isZero, allowZeroTest);
		}
		const auto type = typeOfRef(cmp.a);
		const bool isUnsigned = (cmp.flags & 8) != 0 || type == TypeId::Ptr;
		const unsigned bits = bitsOf(type);
		const unsigned ow = opBitsOf(type);
		Ref l = cmp.a, r = cmp.b;
		if (constOf(l).has_value() && !constOf(r).has_value()) {
			std::swap(l, r);
			predicate = swapPredicate(predicate);
		}
		// an operand of 8 or 16 bits is extended to 32 first; the extension follows the order of the compare
		const bool signedOrder = (predicate >= 2) && !isUnsigned;
		Gp left = gp(l);
		if (bits < 32 && type != TypeId::Bool && !isLoadedExtended(l, signedOrder)) {
			Gp e = cc.newInt64();
			extendNarrow(e, left, bits, signedOrder);
			left = e;
		} else if (type == TypeId::Bool) {
			// bools are kept clean
		}
		const auto c = constOf(r);
		if (allowZeroTest && c.has_value() && constFolding_ && (*c & maskOf(bits)) == 0 &&
		    (predicate == 0 || predicate == 1)) {
			Test t;
			t.zeroReg = view(left, ow);
			t.equalZero = predicate == 0;
			++foldedImmediates_;
			return t;
		}
		Test t;
		t.cond = integerCondition(predicate, isUnsigned);
		if (c.has_value() && constFolding_) {
			// the constant as the extended compare sees it
			uint64_t k = *c & maskOf(bits);
			if (signedOrder && bits < 32 && (k >> (bits - 1)) != 0) {
				k |= maskOf(32) & ~maskOf(bits);
			}
			k &= maskOf(ow);
			const uint64_t negated = (uint64_t {0} - k) & maskOf(ow);
			constexpr uint64_t MAX_CHAINED = 31;
			if (chained != nullptr) {
				const auto [flags, compareIf] = chainOperands(*chained, t.cond);
				if (k <= MAX_CHAINED) {
					cc.ccmp(view(left, ow), Imm(k), flags, compareIf);
					++foldedImmediates_;
					return t;
				}
				if (negated <= MAX_CHAINED && (predicate == 0 || predicate == 1)) {
					cc.ccmn(view(left, ow), Imm(negated), flags, compareIf);
					++foldedImmediates_;
					return t;
				}
			} else if (isAddSubImm(k)) {
				cc.cmp(view(left, ow), Imm(k));
				++foldedImmediates_;
				return t;
			} else if (k != 0 && isAddSubImm(negated) && (predicate == 0 || predicate == 1)) {
				// `cmn x, #-k` sets the flags that decide equality like `cmp x, #k`
				cc.cmn(view(left, ow), Imm(negated));
				++foldedImmediates_;
				return t;
			}
		}
		Gp right = gp(r);
		if (bits < 32 && type != TypeId::Bool && !isLoadedExtended(r, signedOrder)) {
			Gp e = cc.newInt64();
			extendNarrow(e, right, bits, signedOrder);
			right = e;
		}
		if (chained != nullptr) {
			const auto [flags, compareIf] = chainOperands(*chained, t.cond);
			cc.ccmp(view(left, ow), view(right, ow), flags, compareIf);
		} else {
			cc.cmp(view(left, ow), view(right, ow));
		}
		return t;
	}

	/// `fcmp` sets NZCV so that these conditions, and their negations, have C++'s semantics for unordered operands.
	static CC floatCondition(unsigned predicate) {
		switch (predicate) {
		case 0:
			return CC::kEQ;
		case 1:
			return CC::kNE;
		case 2:
			return CC::kMI;
		case 3:
			return CC::kLS;
		case 4:
			return CC::kGT;
		case 5:
			return CC::kGE;
		default:
			throw RuntimeException("asmjit: an invalid compare predicate");
		}
	}

	/// The compare of `cmp`, of integers or floats.
	Test emitCompare(const nir::Inst& cmp, bool allowZeroTest, const Chained* chained = nullptr) {
		if (!isFp(typeOfRef(cmp.a))) {
			return emitIntegerCompare(cmp, allowZeroTest, chained);
		}
		Test test;
		test.cond = floatCondition(cmp.flags & 7);
		const Vec left = vec(cmp.a), right = vec(cmp.b);
		if (chained != nullptr) {
			const auto [flags, compareIf] = chainOperands(*chained, test.cond);
			cc.fccmp(left, right, flags, compareIf);
		} else {
			cc.fcmp(left, right);
		}
		return test;
	}

	/// Condition `id`: a compare, or a chain of them (kChain), `cmp` and a `ccmp` for each one after the first.
	Test emitCondition(uint32_t id, bool allowZeroTest) {
		const auto& f = F();
		if (static_cast<N>(f.insts[id].op) == N::Cmp) {
			return emitCompare(f.insts[id], allowZeroTest);
		}
		std::vector<uint32_t> links; // from the last one to the first
		uint32_t first = id;
		while (static_cast<N>(f.insts[first].op) != N::Cmp) {
			links.push_back(first);
			first = chainSides(f.insts[first]).first;
		}
		Test test = emitCompare(f.insts[first], false);
		for (size_t k = links.size(); k-- > 0;) {
			const auto& link = f.insts[links[k]];
			const Chained chained {test.cond, static_cast<N>(link.op) == N::And};
			test = emitCompare(f.insts[chainSides(link).second], false, &chained);
			++chainedCompares_;
		}
		return test;
	}

	/// The operands of an `and` / `or` in a chain: what comes first, and the compare that is added to it.
	/// Of two compares a bit test comes first, since there is no conditional one.
	std::pair<Ref, Ref> chainSides(const nir::Inst& link) const {
		const auto &a = f_->insts[link.a], &b = f_->insts[link.b];
		const bool isCompare = static_cast<N>(b.op) == N::Cmp;
		const bool testsFirst =
		    isCompare && static_cast<N>(a.op) == N::Cmp && bitTestOf(b) != nir::NONE && bitTestOf(a) == nir::NONE;
		return isCompare && !testsFirst ? std::make_pair(link.a, link.b) : std::make_pair(link.b, link.a);
	}

	/// Marks the `and` / `or` `id` as conditional compares if its operands are compares, one of them possibly such a
	/// chain itself, that nothing else reads.
	void findChain(uint32_t id) {
		auto& f = F();
		const auto& inst = f.insts[id];
		uint32_t compares = 0;
		for (const Ref r : {inst.a, inst.b}) {
			if (!nir::isValueRef(r) || f.useCount[r] != 1 || f.blockOf[r] != f.blockOf[id]) {
				return;
			}
			const bool isCompare = static_cast<N>(f.insts[r].op) == N::Cmp;
			if (!isCompare && f.fusedCompare[r] != kChain) {
				return;
			}
			compares += isCompare ? 1 : 0;
		}
		if (compares != 0) {
			f.fusedCompare[inst.a] |= kNotEmitted;
			f.fusedCompare[inst.b] |= kNotEmitted;
			f.fusedCompare[id] = kChain;
			unmarkBitTest(f.insts[chainSides(inst).second]);
		}
	}

	void emitBranchOn(const Test& test, bool jumpIfTrue, const Label& target) {
		if (test.zeroReg.has_value()) {
			const bool branchIfZero = test.equalZero == jumpIfTrue;
			if (test.bit.has_value()) {
				const Imm bit(*test.bit);
				branchIfZero ? cc.tbz(*test.zeroReg, bit, target) : cc.tbnz(*test.zeroReg, bit, target);
				branchesOnBit_ = true;
				return;
			}
			branchIfZero ? cc.cbz(*test.zeroReg, target) : cc.cbnz(*test.zeroReg, target);
			return;
		}
		cc.b(jumpIfTrue ? test.cond : arm::negateCond(test.cond), target);
	}

	/// The `condbr` that the compare `id` hands its flags to, or NONE when the compare is materialised. That is the
	/// `condbr` right after the compare, or the one that is alone in the block which the jump after the compare enters:
	/// an explicit `If` records its condition in the block before the one that branches. The compare is then emitted
	/// in that block, where its operands are still defined, because the compare dominates it.
	uint32_t fusedCondBrOf(uint32_t id) const {
		const auto& f = *f_;
		if (!branchFusion_ || id + 1 >= f.insts.size() || f.blockOf[id + 1] != f.blockOf[id] || f.useCount[id] != 1) {
			return nir::NONE;
		}
		const auto& next = f.insts[id + 1];
		if (static_cast<N>(next.op) == N::CondBr) {
			return next.a == id ? id + 1 : nir::NONE;
		}
		if (static_cast<N>(next.op) != N::Br || m_.extra[next.c] != 0) {
			return nir::NONE;
		}
		const auto& target = f.blocks[next.a];
		if (target.argCount != 0 || target.count != 1 || (target.flags & nir::BLOCK_LANDING_PAD) != 0) {
			return nir::NONE;
		}
		const auto& only = f.insts[target.first];
		return static_cast<N>(only.op) == N::CondBr && only.a == id ? target.first : nir::NONE;
	}

	/// Marks the branches that emit their compare themselves, and what else several instructions are emitted as; needs
	/// `f_` to be the function.
	void markFusedCompares() {
		auto& f = F();
		for (uint32_t id = 0; id < f.insts.size(); ++id) {
			const auto op = static_cast<N>(f.insts[id].op);
			if ((op == N::And || op == N::Or) && branchFusion_) {
				findChain(id);
			} else if (op == N::BOr || op == N::BXor) {
				markRotation(id, f.insts[id]);
			} else if (op == N::Cmp) {
				markBitTest(id);
			}
			if (op != N::Cmp && f.fusedCompare[id] != kChain) {
				continue;
			}
			if (const auto branch = fusedCondBrOf(id); branch != nir::NONE) {
				f.fusedCompare[branch] = kEmitsCompare;
				f.fusedCompare[id] |= kNotEmitted;
			} else if (const uint32_t user = f.soleUser[id]; branchFusion_ && selectCmov_ && user != nir::NONE &&
			                                                 static_cast<N>(f.insts[user].op) == N::Select &&
			                                                 f.insts[user].a == id &&
			                                                 f.blockOf[user] == f.blockOf[id]) {
				f.fusedCompare[user] = kEmitsCompare;
				f.fusedCompare[id] |= kNotEmitted;
			}
		}
	}

	/// Whether a choice between `yes` and `no` is the condition itself (true) or its negation (false) as a number.
	std::optional<bool> zeroOrOne(Ref yes, Ref no) const {
		const auto a = constOf(yes), b = constOf(no);
		if (!a.has_value() || !b.has_value() || !constFolding_ || isFp(typeOfRef(yes)) || *a + *b != 1 || *a > 1) {
			return std::nullopt;
		}
		return *a == 1;
	}

	void lowerCompare(uint32_t id, const nir::Inst& inst) {
		if ((F().fusedCompare[id] & kNotEmitted) != 0) {
			return; // its user emits it (a branch may be lowered before the compare)
		}
		const auto test = emitCompare(inst, false);
		Gp d = isFp(typeOfRef(inst.a)) ? defGp(id) : destGp(id, inst.a);
		cc.cset(d.w(), Imm(static_cast<uint32_t>(test.cond)));
	}

	void lowerSelect(uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (selectCmov_) {
			CC holdsIf = CC::kNE;
			if ((F().fusedCompare[id] & kEmitsCompare) != 0) {
				holdsIf = emitCondition(inst.a, false).cond;
				++fusedSelects_;
			} else {
				cc.cmp(gp(inst.a).w(), Imm(0));
			}
			if (const auto flag = zeroOrOne(inst.b, inst.c)) {
				cc.cset(defGp(id).w(), Imm(static_cast<uint32_t>(*flag ? holdsIf : arm::negateCond(holdsIf))));
				return;
			}
			// (loading a constant leaves the flags alone)
			const Imm holds(static_cast<uint32_t>(holdsIf));
			if ((F().fusedCompare[id] & kFactor) != 0) {
				lowerFactoredSelect(id, inst, holds, t);
			} else if (isFp(t)) {
				Vec d = defVec(id, t);
				cc.fcsel(d, vec(inst.b), vec(inst.c), holds);
			} else {
				const unsigned ow = opBitsOf(t);
				Gp d = defGp(id);
				cc.csel(view(d, ow), view(gpOrZero(inst.b), ow), view(gpOrZero(inst.c), ow), holds);
			}
			return;
		}
		Gp cond = gp(inst.a);
		Label falsePath = cc.newLabel(), done = cc.newLabel();
		AsmReg d = isFp(t) ? AsmReg(defVec(id, t)) : AsmReg(defGp(id));
		cc.cbz(cond.w(), falsePath);
		emitMove(d, inst.b);
		cc.b(done);
		cc.bind(falsePath);
		emitMove(d, inst.c);
		cc.bind(done);
	}

	std::optional<FactoredSelect> factorsOf(const nir::Inst& select) const {
		return FactoredSelect::of(f_->insts, select, [this](Ref r) { return constOf(r).has_value(); });
	}

	/// Takes what the sides of a select of floats have in common out of the choice where a loop carries it: an
	/// iteration then does not wait for the `fcsel` of the previous one. Elsewhere the operation and the compare can
	/// run at the same time as they are, and if the choice depends on the previous iteration anyway, too. (A branch
	/// would save no more than the `fcsel`, and cost a misprediction where the condition does not repeat.)
	void markFloatSelects() {
		auto& f = F();
		if (!selectCmov_ || !f.hasLoop) {
			return;
		}
		CarriedSelects carried(m_, f.insts, f.blocks, f.blockOf);
		for (uint32_t id = 0; id < f.insts.size(); ++id) {
			const auto& select = f.insts[id];
			if (static_cast<N>(select.op) != N::Select || !isFp(static_cast<TypeId>(select.type))) {
				continue;
			}
			const auto factored = factorsOf(select);
			if (!factored.has_value()) {
				continue;
			}
			const auto isOnlyChosen = [&](Ref r) {
				return r == factored->common || belongsTo(r, id);
			};
			if (isOnlyChosen(select.b) && isOnlyChosen(select.c) && carried.isCarried(id, {factored->common}, false) &&
			    !carried.isCarried(id, {select.a, factored->x, factored->y}, false)) {
				for (const Ref r : {select.b, select.c}) {
					if (r != factored->common) {
						f.fusedCompare[r] = kNotEmitted;
					}
				}
				f.fusedCompare[id] |= kFactor;
			}
		}
	}

	/// The operation that a select is (kFactor) on the choice under the flags `holds`.
	void lowerFactoredSelect(uint32_t id, const nir::Inst& select, const Imm& holds, TypeId t) {
		const auto [op, common, x, y] = *factorsOf(select);
		++factoredSelects_;
		// what leaves `common` as it is, also a negative zero; none of these changes the flags
		const auto neutral = [&, op = op]() {
			const Vec v = newVec(t);
			if (op == N::Mul) {
				cc.fmov(v, 1.0);
			} else if (op == N::Sub) {
				cc.movi(v.d(), 0);
			} else {
				loadFloatConst(v, t == TypeId::F32 ? 0x80000000u : 0x8000000000000000ULL, t);
			}
			return v;
		};
		const Vec onTrue = x != nir::NONE ? vec(x) : neutral();
		const Vec onFalse = y != nir::NONE ? vec(y) : neutral();
		const Vec chosen = newVec(t);
		cc.fcsel(chosen, onTrue, onFalse, holds);
		const Vec s = vec(common), d = defVec(id, t);
		op == N::Add ? cc.fadd(d, s, chosen) : op == N::Sub ? cc.fsub(d, s, chosen) : cc.fmul(d, s, chosen);
	}

	/// Copies the whole register: unlike an `fmov`, which clears the upper half, this does nothing if the register
	/// allocator gives both values the same register, and the peephole pass removes it. An `fmov d0, d0` would cost
	/// every iteration of a loop that carries the value two cycles.
	void moveVec(const Vec& dst, const Vec& src) {
		cc.mov(dst.b16(), src.b16());
	}

	void emitMove(const AsmReg& dst, Ref src) {
		if (std::holds_alternative<Vec>(dst)) {
			const auto d = std::get<Vec>(dst);
			if (const auto c = constOf(src)) {
				loadFloatConst(d, *c, typeOfRef(src));
			} else {
				moveVec(d, regOf(src).as<Vec>());
			}
		} else {
			const auto d = std::get<Gp>(dst);
			if (const auto c = constOf(src)) {
				cc.mov(d, Imm(*c));
			} else {
				cc.mov(d, regOf(src).as<Gp>());
			}
		}
	}

	// ---- casts ------------------------------------------------------------------------------------------------

	/// Whether nothing reads the bits of value `r` above the lowest `bits`: its users compute with it and then truncate
	/// the result, as C++ does with every sum of narrow integers.
	bool onlyLowBitsUsed(Ref r, unsigned bits) const {
		constexpr int MAX_DEPTH = 8;
		for (int depth = 0; depth < MAX_DEPTH; ++depth) {
			const uint32_t user = f_->soleUser[r];
			if (user == nir::NONE) {
				return false;
			}
			const auto& u = f_->insts[user];
			switch (static_cast<N>(u.op)) {
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
				break;
			case N::Shl:
				if (u.b == r) {
					return false;
				}
				break;
			case N::Cast:
				return (u.flags & 15) == 2 && bitsOf(static_cast<TypeId>(u.type)) <= bits;
			default:
				return false;
			}
			r = user;
		}
		return false;
	}

	void lowerCast(uint32_t id, const nir::Inst& inst) {
		const auto kind = inst.flags & 15;
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		if (kind <= 1 && (kind == 1 || from != TypeId::Bool) && nir::isValueRef(inst.a) &&
		    onlyLowBitsUsed(id, bitsOf(from))) {
			const Gp src = gp(inst.a);
			bool reused = false;
			const Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), src.x());
			}
			return;
		}
		if (kind <= 1 && bitsOf(from) == 32 && foldsIntoAddress(id, inst)) {
			F().deferred[id] |= kExtendedIndex;
			return;
		}
		switch (kind) {
		case 0: { // sext
			Gp src = gp(inst.a);
			if (nir::isValueRef(inst.a) && F().signExtended[inst.a] != 0) {
				bool reused = false;
				Gp d = destGp(id, inst.a, &reused);
				if (!reused) {
					cc.mov(d.x(), src.x());
				}
				return;
			}
			Gp d = destGp(id, inst.a);
			switch (bitsOf(from)) {
			case 8:
				if (from == TypeId::Bool) {
					// 0 or -1
					cc.sub(d.x(), Gp(xzr), src.x());
				} else {
					cc.sxtb(d.x(), src.w());
				}
				break;
			case 16:
				cc.sxth(d.x(), src.w());
				break;
			case 32:
				cc.sxtw(d.x(), src.w());
				break;
			default:
				cc.mov(d.x(), src.x());
				break;
			}
			return;
		}
		case 1: { // zext
			Gp src = gp(inst.a);
			if (isLoadedExtended(inst.a, false)) {
				bool reused = false;
				Gp d = destGp(id, inst.a, &reused);
				if (!reused) {
					cc.mov(d.x(), src.x());
				}
				return;
			}
			Gp d = destGp(id, inst.a);
			switch (bitsOf(from)) {
			case 8:
				cc.uxtb(d.w(), src.w());
				break;
			case 16:
				cc.uxth(d.w(), src.w());
				break;
			case 32:
				cc.mov(d.w(), src.w());
				break;
			default:
				cc.mov(d.x(), src.x());
				break;
			}
			return;
		}
		case 2: { // trunc
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), gp(inst.a).x());
			}
			narrowResult(d, to);
			return;
		}
		case 3:
		case 4:
			return lowerIntToFloat(id, inst, kind == 3);
		case 5:
		case 6:
			return lowerFloatToInt(id, inst, kind == 5);
		case 7:
		case 8: {
			Vec src = vec(inst.a);
			Vec d = defVec(id, to);
			cc.fcvt(d, src);
			return;
		}
		case 9: { // bitcast
			if (isFp(to)) {
				Gp src = gp(inst.a);
				Vec d = defVec(id, to);
				if (to == TypeId::F32) {
					cc.fmov(d, src.w());
				} else {
					cc.fmov(d, src.x());
				}
			} else if (isFp(from)) {
				Vec src = vec(inst.a);
				Gp d = defGp(id);
				if (from == TypeId::F32) {
					cc.fmov(d.w(), src);
				} else {
					cc.fmov(d.x(), src);
				}
			} else {
				bool reused = false;
				Gp d = destGp(id, inst.a, &reused);
				if (!reused) {
					cc.mov(d.x(), gp(inst.a).x());
				}
			}
			return;
		}
		case 10:
		case 11: {
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), gp(inst.a).x());
			}
			return;
		}
		default:
			throw RuntimeException("asmjit: an invalid cast kind");
		}
	}

	void lowerIntToFloat(uint32_t id, const nir::Inst& inst, bool isSigned) {
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		const unsigned bits = bitsOf(from);
		Gp src = gp(inst.a);
		Vec d = defVec(id, to);
		if (bits == 32) {
			// the conversions read a W register as it is
			isSigned ? cc.scvtf(d, src.w()) : cc.ucvtf(d, src.w());
			return;
		}
		if (bits < 64) {
			// the source is extended to a register of its own: scvtf/ucvtf read the whole register
			Gp wide = cc.newInt64();
			if (bits == 8) {
				isSigned ? cc.sxtb(wide.x(), src.w()) : cc.uxtb(wide.w(), src.w());
			} else if (bits == 16) {
				isSigned ? cc.sxth(wide.x(), src.w()) : cc.uxth(wide.w(), src.w());
			} else {
				isSigned ? cc.sxtw(wide.x(), src.w()) : cc.mov(wide.w(), src.w());
			}
			src = wide;
		}
		isSigned ? cc.scvtf(d, src.x()) : cc.ucvtf(d, src.x());
	}

	/// fcvtzs and fcvtzu saturate and map NaN to 0 themselves (D11); results narrower than 32 bits are clamped.
	void lowerFloatToInt(uint32_t id, const nir::Inst& inst, bool isSigned) {
		const auto to = static_cast<TypeId>(inst.type);
		const unsigned bits = bitsOf(to);
		Vec x = vec(inst.a);
		Gp d = defGp(id);
		const unsigned ow = bits == 64 ? 64 : 32;
		isSigned ? cc.fcvtzs(view(d, ow), x) : cc.fcvtzu(view(d, ow), x);
		if (bits >= 32) {
			return;
		}
		Gp limit = cc.newInt64();
		if (isSigned) {
			const uint32_t hi = bits == 8 ? 127 : 32767;
			const uint64_t lo = bits == 8 ? 0xFFFFFF80u : 0xFFFF8000u;
			cc.mov(limit.w(), hi);
			cc.cmp(d.w(), limit.w());
			cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kLE)));
			cc.mov(limit.w(), static_cast<uint32_t>(lo));
			cc.cmp(d.w(), limit.w());
			cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kGE)));
		} else {
			cc.mov(limit.w(), bits == 8 ? 0xFFu : 0xFFFFu);
			cc.cmp(d.w(), limit.w());
			cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kLS)));
		}
	}

	// ---- memory -----------------------------------------------------------------------------------------------

	/// True when one of the next instructions sign-extends the loaded value: the load can do that itself, and whoever
	/// reads the value at its own width does not see it.
	/// True when `r` is a narrow value as its load left it: extended to the whole register, by sign or by zeros. An
	/// operation on it may leave anything above its width; the load does not.
	bool isLoadedExtended(Ref r, bool bySign) const {
		return nir::isValueRef(r) && static_cast<N>(f_->insts[r].op) == N::Load && f_->deferred[r] == 0 &&
		       f_->regs[r].isValid() && bitsOf(static_cast<TypeId>(f_->insts[r].type)) < 32 &&
		       static_cast<TypeId>(f_->insts[r].type) != TypeId::Bool && (f_->signExtended[r] != 0) == bySign;
	}

	bool isSignExtendedLater(uint32_t id) const {
		constexpr uint32_t MAX_DISTANCE = 8;
		const auto end = std::min(static_cast<uint32_t>(f_->insts.size()), id + MAX_DISTANCE);
		for (uint32_t i = id + 1; i < end; ++i) {
			const auto& inst = f_->insts[i];
			if (static_cast<N>(inst.op) == N::Cast && inst.a == id && (inst.flags & 15) == 0) {
				return static_cast<TypeId>(inst.type) == TypeId::I64;
			}
		}
		return false;
	}

	/// The operand of a load that is executed whether or not its block is: it reads `address` if `holds`, and the
	/// stack of this function otherwise, which can always be read (the 16 bytes at `sp` belong to this frame or to
	/// the one of the caller). What it read there is not used.
	Mem guardedOperand(Ref address, CC holds) {
		Gp target;
		if (isAddressPartDeferred(address)) {
			const auto parts = *matchAddress(address);
			target = cc.newInt64();
			emitAddressInto(target, parts, parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset));
		} else {
			target = gp(address).x();
		}
		const Gp stack = cc.newInt64(), chosen = cc.newInt64();
		cc.mov(stack, a64::sp);
		cc.csel(chosen, target, stack, Imm(static_cast<uint32_t>(holds)));
		++guardedLoadCount_;
		return a64::ptr(chosen);
	}

	void lowerLoad(uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		const auto mem = guardedLoads_.has_value() ? guardedOperand(inst.a, *guardedLoads_) : memOperand(inst.a);
		if (isFp(t)) {
			Vec d = defVec(id, t);
			cc.ldr(d, mem);
			return;
		}
		Gp d = defGp(id);
		if (t != TypeId::Bool && bitsOf(t) < 64 && isSignExtendedLater(id)) {
			F().signExtended[id] = 1;
			bitsOf(t) == 32 ? cc.ldrsw(d.x(), mem) : bitsOf(t) == 16 ? cc.ldrsh(d.x(), mem) : cc.ldrsb(d.x(), mem);
			return;
		}
		switch (bitsOf(t)) {
		case 8:
			cc.ldrb(d.w(), mem);
			break;
		case 16:
			cc.ldrh(d.w(), mem);
			break;
		case 32:
			cc.ldr(d.w(), mem);
			break;
		default:
			cc.ldr(d.x(), mem);
			break;
		}
	}

	void lowerStore(const nir::Inst& inst) {
		const auto t = typeOfRef(inst.b);
		if (isFp(t)) {
			Vec v = vec(inst.b);
			cc.str(v, memOperand(inst.a));
			return;
		}
		Gp v = gpOrZero(inst.b);
		const auto mem = memOperand(inst.a);
		switch (bitsOf(t)) {
		case 8:
			cc.strb(v.w(), mem);
			break;
		case 16:
			cc.strh(v.w(), mem);
			break;
		case 32:
			cc.str(v.w(), mem);
			break;
		default:
			cc.str(v.x(), mem);
			break;
		}
	}

	void lowerAlloca(uint32_t id, const nir::Inst& inst) {
		auto& slot = F().allocas.at(inst.a);
		const auto& record = m_.functionAllocas(F().index)[inst.a];
		if (!slot.has_value()) {
			slot = newAlignedStackSlot(cc, record.size, record.align);
		}
		loadStackSlotAddress(cc, defGp(id), *slot, record.align);
	}

	// ---- control flow -----------------------------------------------------------------------------------------

	struct Copy {
		BaseReg dst;
		Ref src;
		BaseReg reg {}; ///< read instead of the register of `src` when valid
	};

	void emitEdge(uint32_t target, std::span<const uint32_t> args) {
		std::vector<Copy> copies;
		copies.reserve(args.size());
		for (size_t i = 0; i < args.size(); ++i) {
			copies.push_back({argRegOf(target, static_cast<uint32_t>(i)), args[i]});
		}
		emitParallelCopy(std::move(copies));
	}

	void emitMoveRegs(const BaseReg& dst, const BaseReg& src) {
		if (dst.isGp()) {
			cc.mov(dst.as<Gp>().x(), src.as<Gp>().x());
		} else if (auto* extension = extensions_.ownerOf(dst)) {
			extension->move(dst, src);
		} else {
			moveVec(dst.as<Vec>(), src.as<Vec>());
		}
	}

	void emitParallelCopy(std::vector<Copy> copies) {
		struct Move {
			BaseReg dst;
			BaseReg src;
		};
		std::vector<Move> moves;
		std::vector<Copy> constants;
		for (auto& copy : copies) {
			if (!copy.reg.isValid() && constOf(copy.src).has_value()) {
				constants.push_back(copy);
			} else {
				const auto& src = copy.reg.isValid() ? copy.reg : regOf(copy.src);
				if (src.id() != copy.dst.id()) {
					moves.push_back({copy.dst, src});
				}
			}
		}
		std::vector<char> done(moves.size(), 0);
		size_t remaining = moves.size();
		auto pendingReads = [&](uint32_t regId) {
			int n = 0;
			for (size_t i = 0; i < moves.size(); ++i) {
				if (!done[i] && moves[i].src.id() == regId) {
					++n;
				}
			}
			return n;
		};
		while (remaining > 0) {
			bool progressed = false;
			for (size_t i = 0; i < moves.size(); ++i) {
				if (done[i] || pendingReads(moves[i].dst.id()) != 0) {
					continue;
				}
				emitMoveRegs(moves[i].dst, moves[i].src);
				done[i] = 1;
				--remaining;
				progressed = true;
			}
			if (progressed) {
				continue;
			}
			for (size_t i = 0; i < moves.size(); ++i) {
				if (done[i]) {
					continue;
				}
				const BaseReg dst = moves[i].dst;
				auto* extension = extensions_.ownerOf(dst);
				BaseReg temp = dst.isGp()             ? BaseReg(cc.newInt64())
				               : extension != nullptr ? extension->newRegisterLike(dst)
				               : dst.size() == 4      ? BaseReg(cc.newVecS())
				                                      : BaseReg(cc.newVecD());
				emitMoveRegs(temp, dst);
				for (size_t j = 0; j < moves.size(); ++j) {
					if (!done[j] && moves[j].src.id() == dst.id()) {
						moves[j].src = temp;
					}
				}
				break;
			}
		}
		for (const auto& copy : constants) {
			const auto bits = *constOf(copy.src);
			if (copy.dst.isGp()) {
				cc.mov(copy.dst.as<Gp>().x(), Imm(bits));
			} else {
				loadFloatConst(copy.dst.as<Vec>(), bits, typeOfRef(copy.src));
			}
		}
	}

	void lowerBr(const nir::Inst& inst) {
		auto& f = F();
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t target = inst.a;
		emitEdge(target, std::span<const uint32_t>(list + 1, list[0]));
		if (tryRotateLoop(target) || tryDuplicateTail(target)) {
			return;
		}
		if (target != f.nextBlock) {
			cc.b(f.labels[target]);
		}
	}

	/// See X64NirLowering.cpp: the header's test repeated at the end of the back edge.
	bool tryRotateLoop(uint32_t header) {
		auto& f = F();
		if (!branchFusion_ || !loopRotation_ || header >= f.block || f.inlined) {
			return false;
		}
		const auto& block = f.blocks[header];
		if (block.count < block.argCount + 2u) {
			return false;
		}
		const uint32_t cmpId = block.first + block.count - 2, brId = cmpId + 1;
		for (uint32_t i = block.first + block.argCount; i < cmpId; ++i) {
			if (!isComputedAhead(i) && f.fusedCompare[i] != kNotEmitted) { // (the compare emits its bit test)
				return false;
			}
		}
		const auto& cmp = f.insts[cmpId];
		const auto& br = f.insts[brId];
		if (static_cast<N>(cmp.op) != N::Cmp || static_cast<N>(br.op) != N::CondBr || br.a != cmpId ||
		    f.useCount[cmpId] != 1) {
			return false;
		}
		const uint32_t* list = m_.extra.data() + br.c;
		const uint32_t trueBlock = br.b, trueArgc = list[1];
		if (trueArgc != 0) {
			return false;
		}
		const uint32_t falseBlock = list[2], falseArgc = list[3];
		if (falseArgc != 0) {
			return false;
		}
		const auto test = emitCompare(cmp, true);
		emitBranchOn(test, true, f.labels[trueBlock]);
		cc.b(f.labels[falseBlock]);
		++rotatedLoops_;
		return true;
	}

	/// A diamond's arms both branch to the merge block, and only one of them can fall into it; the other pays a taken
	/// branch, on top of the one that entered it. When the merge block is small and ends in an unconditional branch,
	/// that arm lowers a copy of it instead. The copy writes the registers of the block's own lowering (a block that is
	/// lowered twice defines its values into the same registers, and reuses none), so everything that follows sees what
	/// it expects.
	bool tryDuplicateTail(uint32_t target) {
		auto& f = F();
		if (!tailDuplication_ || f.duplicating || f.inlined || target <= f.block || target == f.nextBlock) {
			return false;
		}
		const auto& block = f.blocks[target];
		constexpr uint32_t maxTailOperations = 6;
		if (block.count <= block.argCount || block.count - block.argCount > maxTailOperations + 1 ||
		    !f.invariants.at(target).empty()) {
			return false;
		}
		const auto& last = f.insts[block.first + block.count - 1];
		if (static_cast<N>(last.op) != N::Br) {
			return false;
		}
		for (uint32_t k = block.argCount; k + 1 < block.count; ++k) {
			switch (static_cast<N>(f.insts[block.first + k].op)) {
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::And:
			case N::Or:
			case N::Not:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
			case N::Shl:
			case N::Shr:
			case N::Cmp:
			case N::Select:
			case N::Load:
			case N::Cast:
				break;
			default:
				return false;
			}
		}
		f.shared[target] = 1;
		f.duplicating = true;
		for (uint32_t k = block.argCount; k < block.count; ++k) {
			if (!isComputedAhead(block.first + k)) {
				lowerInstruction(block.first + k);
			}
		}
		f.duplicating = false;
		++duplicatedTails_;
		return true;
	}

	/// The condition of a branch; as flags only unless `allowZeroTest`.
	Test emitBranchCondition(uint32_t id, const nir::Inst& inst, bool allowZeroTest) {
		if (F().fusedCompare[id] != 0) {
			++fusedBranches_;
			return emitCondition(inst.a, allowZeroTest);
		}
		Test test;
		if (allowZeroTest) {
			test.zeroReg = gp(inst.a).w();
			test.equalZero = false;
		} else {
			cc.cmp(gp(inst.a).w(), Imm(0));
			test.cond = CC::kNE;
		}
		return test;
	}

	/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
	/// computes them, if there is one.
	struct Arm {
		uint32_t join = nir::NONE;
		std::span<const uint32_t> args;
		uint32_t block = nir::NONE;
		bool loads = false; ///< the block reads memory
	};

	/// The side of an `if` that enters `target`; an arm of its own is a block that only this branch enters and that
	/// does nothing but a few cheap integer operations. `budget` is what is left for them.
	Arm armOf(uint32_t target, std::span<const uint32_t> args, uint32_t& budget) {
		auto& f = F();
		const Arm direct {target, args, nir::NONE};
		const auto& block = f.blocks[target];
		// (an address takes up to three instructions that become part of one operand)
		constexpr uint32_t maxInstructions = 8;
		if (f.preds[target] != 1 || block.argCount != 0 || block.count - 1u > maxInstructions || target <= f.block ||
		    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
			return direct;
		}
		const auto& last = f.insts[block.first + block.count - 1];
		if (static_cast<N>(last.op) != N::Br) {
			return direct;
		}
		uint32_t operations = 0;
		bool loads = false;
		for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
			const auto& inst = f.insts[i];
			if (isComputedAhead(i)) {
				continue;
			}
			if (isFp(static_cast<TypeId>(inst.type))) {
				return direct;
			}
			const bool inAddress =
			    f.useCount[i] > 0 && (f.addressUses[i] == f.useCount[i] || f.scaledUses[i] == f.useCount[i] ||
			                          (static_cast<N>(inst.op) == N::Cast && foldsIntoAddress(i, inst)));
			operations += inAddress ? 0 : 1;
			switch (static_cast<N>(inst.op)) {
			case N::Load:
				// One load, behind the condition (guardedOperand): free here, since it is what makes the branch
				// worth removing, and the result of a compare that read memory is seldom one that repeats.
				if (loads) {
					return direct;
				}
				loads = true;
				--operations;
				break;
			case N::Mul:
				// (a product takes three cycles, but waits for nothing that the loop carries; behind a load it is
				// `sum += price[i] * discount`, the body of a filtered aggregation)
				if (inAddress || loads || constOf(inst.b).has_value()) {
					break;
				}
				return direct;
			case N::Add:
			case N::Sub:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
				break;
			case N::Cast:
				if ((inst.flags & 15) <= 2) {
					break;
				}
				return direct;
			case N::Shl:
			case N::Shr:
				if (constOf(inst.b).has_value()) {
					break;
				}
				return direct;
			default:
				return direct;
			}
		}
		if (operations > budget) {
			return direct;
		}
		budget -= operations;
		const uint32_t* list = m_.extra.data() + last.c;
		return {last.a, std::span<const uint32_t>(list + 1, list[0]), target, loads};
	}

	/// An argument that one side of an `if` computes from the one that the other side passes: `base op amount`
	/// against `base`, where 0 as the amount leaves `base` as it is.
	struct ConditionalOp {
		uint32_t id = nir::NONE; ///< the operation; NONE if there is none
		Ref base = nir::NONE;
		Ref amount = nir::NONE;
		N op = N::Add;
		bool onTrue = false; ///< the side of the branch that computes it
		bool increment = false;

		bool isIncrement() const {
			return increment;
		}
	};

	ConditionalOp conditionalOpOf(const Arm& arm, Ref computed, Ref passed, bool onTrue) const {
		const auto& f = *f_;
		if (arm.block == nir::NONE || !nir::isValueRef(computed) || !nir::isValueRef(passed) ||
		    f.blockOf[computed] != arm.block || isComputedAhead(computed) || f.useCount[computed] != 1 ||
		    f.deferred[computed] != 0 || constOf(passed).has_value()) {
			return {};
		}
		const auto& inst = f.insts[computed];
		const auto t = static_cast<TypeId>(inst.type);
		const auto op = static_cast<N>(inst.op);
		if (isFp(t) || bitsOf(t) < 32 || typeOfRef(passed) != t) {
			return {};
		}
		Ref amount = nir::NONE;
		if (op == N::Add || op == N::BOr || op == N::BXor) {
			amount = inst.a == passed ? inst.b : inst.b == passed ? inst.a : nir::NONE;
		} else if (op == N::Sub && inst.a == passed) {
			amount = inst.b;
		}
		if (amount == nir::NONE || amount == passed) {
			return {};
		}
		const auto c = constOf(amount);
		return {computed, passed, amount, op, onTrue, op == N::Add && c.has_value() && *c == 1};
	}

	/// `if (c) x = x + 1;` and the like without a branch: the arms are computed ahead of the condition, and conditional
	/// moves choose the values that they pass to the block where they join. A few cycles at most, where a branch on
	/// data that does not repeat costs a misprediction every other time.
	bool tryConvertIf(uint32_t id, const nir::Inst& inst, std::pair<uint32_t, std::span<const uint32_t>> onTrue,
	                  std::pair<uint32_t, std::span<const uint32_t>> onFalse) {
		constexpr uint32_t MAX_OPERATIONS = 2, MAX_SELECTS = 2;
		auto& f = F();
		if (!ifConversion_) {
			return false;
		}
		// a branch that is known to go one way almost always is predicted
		const uint32_t probability = m_.extra[inst.c];
		if (probability != nir::NONE && (probability < (1u << 28) || probability > ~(1u << 28))) {
			return false;
		}
		uint32_t budget = MAX_OPERATIONS;
		const Arm yes = armOf(onTrue.first, onTrue.second, budget);
		const Arm no = armOf(onFalse.first, onFalse.second, budget);
		if (yes.join != no.join) {
			return false;
		}
		uint32_t selects = 0;
		for (size_t i = 0; i < yes.args.size(); ++i) {
			if (yes.args[i] != no.args[i]) {
				const auto type = typeOfRef(yes.args[i]);
				if (++selects > MAX_SELECTS || isFp(type) || nir::isExtension(type)) {
					return false;
				}
			}
		}
		// `if (c) s = s + x;`: one side passes `s op x` where the other passes `s`. Choosing between the two puts the
		// operation and the `csel` between one `s` and the next; choosing between `x` and 0 leaves the operation
		// alone there (and `x` = 1 is a `cinc`).
		std::array<ConditionalOp, MAX_SELECTS> conditional;
		selects = 0;
		for (size_t i = 0; i < yes.args.size(); ++i) {
			if (yes.args[i] != no.args[i]) {
				conditional[selects] = conditionalOpOf(yes, yes.args[i], no.args[i], true);
				if (conditional[selects].id == nir::NONE) {
					conditional[selects] = conditionalOpOf(no, no.args[i], yes.args[i], false);
				}
				++selects;
			}
		}
		// A side that loads needs the condition before it. Nothing that a side may consist of changes the flags, so
		// they are still there for the choices after it.
		std::optional<CC> early;
		if (yes.loads || no.loads) {
			early = emitBranchCondition(id, inst, false).cond;
		}
		const uint32_t here = f.block;
		for (const bool onTrueSide : {true, false}) {
			const Arm& arm = onTrueSide ? yes : no;
			if (arm.block == nir::NONE) {
				continue;
			}
			f.converted[arm.block] = 1; // lowered here, and never entered
			f.block = arm.block;
			if (arm.loads) {
				guardedLoads_ = onTrueSide ? *early : arm::negateCond(*early);
			}
			const auto& block = f.blocks[arm.block];
			for (uint32_t k = 0; k + 1 < block.count; ++k) {
				const uint32_t value = block.first + k;
				const bool isConditional = std::any_of(conditional.begin(), conditional.end(),
				                                       [&](const ConditionalOp& op) { return op.id == value; });
				if (!isComputedAhead(value) && !isConditional) {
					lowerInstruction(value);
				}
			}
			for (auto& op : conditional) {
				// an amount that has no register after all (it is part of an address, say): as before
				if (op.id != nir::NONE && f.blockOf[op.id] == arm.block && !constOf(op.amount).has_value() &&
				    !isExtendedIndexDeferred(op.amount) &&
				    !(nir::isValueRef(op.amount) && f.deferred[op.amount] == 0 && f.regs[op.amount].isValid())) {
					lowerInstruction(op.id);
					op.id = nir::NONE;
				}
			}
			guardedLoads_.reset();
			f.block = here;
		}
		std::vector<Copy> copies;
		copies.reserve(yes.args.size());
		std::array<Gp, MAX_SELECTS> onTrueReg, onFalseReg, chosen;
		std::array<unsigned, MAX_SELECTS> widths {};
		selects = 0;
		for (size_t i = 0; i < yes.args.size(); ++i) {
			Copy copy {argRegOf(yes.join, static_cast<uint32_t>(i)), yes.args[i]};
			if (yes.args[i] != no.args[i]) {
				const auto& op = conditional[selects];
				if (op.id != nir::NONE) {
					onTrueReg[selects] = gp(op.base);
					if (!op.isIncrement()) {
						onFalseReg[selects] = gp(op.amount);
					}
				} else {
					onTrueReg[selects] = gpOrZero(yes.args[i]);
					onFalseReg[selects] = gpOrZero(no.args[i]);
				}
				chosen[selects] = cc.newInt64();
				widths[selects] = opBitsOf(typeOfRef(yes.args[i]));
				copy.reg = chosen[selects];
				++selects;
			}
			copies.push_back(copy);
		}
		if (selects != 0) {
			const CC holdsIf = early.has_value() ? *early : emitBranchCondition(id, inst, false).cond;
			const Imm holds(static_cast<uint32_t>(holdsIf));
			for (uint32_t k = 0; k < selects; ++k) {
				const auto& op = conditional[k];
				const Gp d = view(chosen[k], widths[k]);
				if (op.id == nir::NONE) {
					cc.csel(d, view(onTrueReg[k], widths[k]), view(onFalseReg[k], widths[k]), holds);
					continue;
				}
				const Gp base = view(onTrueReg[k], widths[k]);
				const CC applies = op.onTrue ? holdsIf : arm::negateCond(holdsIf);
				if (op.isIncrement()) {
					cc.csinc(d, base, base, Imm(static_cast<uint32_t>(arm::negateCond(applies))));
					continue;
				}
				// (none of these changes the flags)
				const Gp amount = view(cc.newInt64(), widths[k]);
				cc.csel(amount, view(onFalseReg[k], widths[k]), view(Gp(xzr), widths[k]),
				        Imm(static_cast<uint32_t>(applies)));
				switch (op.op) {
				case N::Add:
					cc.add(d, base, amount);
					break;
				case N::Sub:
					cc.sub(d, base, amount);
					break;
				case N::BOr:
					cc.orr(d, base, amount);
					break;
				default:
					cc.eor(d, base, amount);
					break;
				}
			}
		}
		emitParallelCopy(std::move(copies));
		++convertedIfs_;
		f.nextBlock = blockAfter(here);
		if (tryRotateLoop(yes.join)) {
			return true;
		}
		if (yes.join != f.nextBlock) {
			cc.b(f.labels[yes.join]);
		}
		return true;
	}

	void lowerCondBr(uint32_t id, const nir::Inst& inst) {
		auto& f = F();
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t trueBlock = inst.b;
		const uint32_t trueArgc = list[1];
		const std::span<const uint32_t> trueArgs(list + 2, trueArgc);
		const uint32_t falseBlock = list[2 + trueArgc];
		const uint32_t falseArgc = list[3 + trueArgc];
		const std::span<const uint32_t> falseArgs(list + 4 + trueArgc, falseArgc);

		if (const auto c = constOf(inst.a)) {
			const bool value = (*c & 1) != 0;
			emitEdge(value ? trueBlock : falseBlock, value ? trueArgs : falseArgs);
			const auto target = value ? trueBlock : falseBlock;
			if (target != f.nextBlock) {
				cc.b(f.labels[target]);
			}
			return;
		}
		if (tryConvertIf(id, inst, {inst.b, trueArgs}, {falseBlock, falseArgs})) {
			return;
		}
		const Test test = emitBranchCondition(id, inst, true);

		if (trueArgc == 0 && falseArgc == 0) {
			if (trueBlock == f.nextBlock) {
				emitBranchOn(test, false, f.labels[falseBlock]);
			} else {
				emitBranchOn(test, true, f.labels[trueBlock]);
				if (falseBlock != f.nextBlock) {
					cc.b(f.labels[falseBlock]);
				}
			}
			return;
		}
		// edges with arguments: the copies follow the branch, and moves leave the flags alone
		Label elsePath = cc.newLabel();
		emitBranchOn(test, false, elsePath);
		emitEdge(trueBlock, trueArgs);
		cc.b(f.labels[trueBlock]);
		cc.bind(elsePath);
		emitEdge(falseBlock, falseArgs);
		if (falseBlock != f.nextBlock) {
			cc.b(f.labels[falseBlock]);
		}
	}

	void lowerRet(const nir::Inst& inst) {
		auto& f = F();
		if (f.inlined) {
			if (inst.a != nir::NONE) {
				const auto t = typeOfRef(inst.a);
				if (isFp(t)) {
					Vec r = newVec(t);
					emitMove(AsmReg(r), inst.a);
					f.inlineResult = AsmReg(r);
				} else {
					Gp r = cc.newInt64();
					emitMove(AsmReg(r), inst.a);
					f.inlineResult = AsmReg(r);
				}
			}
			return;
		}
		if (inst.a == nir::NONE) {
			cc.ret();
			return;
		}
		const auto result = m_.signatures[m_.functions[f.index].signature].result;
		if (isFp(nir::typeOf(result))) {
			cc.ret(vec(inst.a));
			return;
		}
		cc.ret(extendedForAbi(inst.a, result));
	}

	/// The bit pattern of constant `bits` of the type `word` as it crosses a native boundary.
	static uint64_t abiBits(uint64_t bits, nir::TypeWord word) {
		const auto t = nir::typeOf(word);
		if (nir::extKindOf(word) == nir::ExtKind::Sext && bitsOf(t) < 64) {
			const unsigned w = bitsOf(t);
			bits = static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - w)) >> (64 - w));
		}
		return bits;
	}

	/// The register of integer value `ref` extended to the full register as the extension kind of `word` says, for a
	/// value that crosses a native boundary (13 §4.5.1).
	Gp extendedForAbi(Ref ref, nir::TypeWord word) {
		const auto t = nir::typeOf(word);
		const auto kind = nir::extKindOf(word);
		if (const auto c = constOf(ref)) {
			return gpConst(abiBits(*c, word));
		}
		Gp g = gp(ref);
		if (bitsOf(t) == 64 || (t == TypeId::I32 && kind == nir::ExtKind::None) || nir::isFloat(t)) {
			return g;
		}
		Gp e = cc.newInt64();
		const bool sign = kind == nir::ExtKind::Sext;
		switch (bitsOf(t)) {
		case 8:
			sign ? cc.sxtb(e.x(), g.w()) : cc.uxtb(e.w(), g.w());
			break;
		case 16:
			sign ? cc.sxth(e.x(), g.w()) : cc.uxth(e.w(), g.w());
			break;
		default:
			sign ? cc.sxtw(e.x(), g.w()) : cc.mov(e.w(), g.w());
			break;
		}
		return e;
	}

	// ---- calls ------------------------------------------------------------------------------------------------

	struct CallRecord {
		std::span<const uint32_t> args;
		uint32_t unwind;
		uint32_t thunk;
	};

	CallRecord callRecord(const uint32_t* list) const {
		const uint32_t argc = list[0];
		return {std::span<const uint32_t>(list + 1, argc), list[1 + argc], list[2 + argc]};
	}

	Gp emitCurrentExceptionFrame() {
		FuncSignature sig;
		sig.setRet(::asmjit::TypeId::kUIntPtr);
		Gp function = cc.newIntPtr();
		cc.mov(function, reinterpret_cast<uint64_t>(&currentExceptionFrame));
		InvokeNode* node = nullptr;
		cc.invoke(&node, function, sig);
		// (a copy of its own, for a register that survives the calls)
		Gp result = cc.newIntPtr(), frame = cc.newIntPtr();
		node->setRet(0, result);
		cc.mov(frame, result);
		return frame;
	}

	void emitCheckPending(uint32_t unwind) {
		if (unwind == nir::NO_UNWIND) {
			return;
		}
		const Label target = unwindLabel(unwind);
		const Gp frame = F().exceptionFrame.isValid() ? F().exceptionFrame : emitCurrentExceptionFrame();
		Gp pending = cc.newIntPtr();
		cc.ldr(pending, a64::ptr(frame, static_cast<int32_t>(offsetof(ExceptionFrame, pending))));
		cc.cbnz(pending, target);
	}

	/// The arguments of a call, the integers extended by the extension kinds of the signature when the callee is
	/// native. A constant stays an immediate, which takes no virtual register. They are valid until the next call is
	/// lowered.
	const std::vector<Operand>& callArguments(const nir::SignatureRecord& sig, std::span<const uint32_t> args,
	                                          bool native) {
		callArgs_.clear();
		for (size_t i = 0; i < args.size(); ++i) {
			const auto word = m_.paramType(sig, static_cast<uint32_t>(i));
			if (nir::isFloat(nir::typeOf(word))) {
				callArgs_.emplace_back(vec(args[i]));
			} else if (const auto c = constOf(args[i])) {
				callArgs_.emplace_back(Imm(abiBits(*c, word)));
			} else {
				callArgs_.emplace_back(native ? extendedForAbi(args[i], word) : gp(args[i]));
			}
		}
		return callArgs_;
	}

	/// The argument registers of an intrinsic call (a handler reads registers): constants are materialised.
	std::vector<AsmReg> argumentRegisters(const nir::SignatureRecord& sig, std::span<const uint32_t> args) {
		std::vector<AsmReg> regs;
		regs.reserve(args.size());
		for (size_t i = 0; i < args.size(); ++i) {
			const auto word = m_.paramType(sig, static_cast<uint32_t>(i));
			if (nir::isFloat(nir::typeOf(word))) {
				regs.emplace_back(vec(args[i]));
			} else {
				regs.emplace_back(extendedForAbi(args[i], word));
			}
		}
		return regs;
	}

	void setInvokeArguments(InvokeNode* node, size_t first, const std::vector<Operand>& args) {
		for (size_t i = 0; i < args.size(); ++i) {
			node->_setArg(first + i, 0, args[i]);
		}
	}

	void bindCallResult(InvokeNode* node, uint32_t id, TypeId type) {
		if (type == TypeId::Void) {
			return;
		}
		if (isFp(type)) {
			Vec r = defVec(id, type);
			node->setRet(0, r);
		} else {
			Gp r = defGp(id);
			node->setRet(0, r);
			if (type == TypeId::Bool) {
				// the callee guarantees the low byte only
				cc.uxtb(r.w(), r.w());
			}
		}
	}

	/// Whether a plugin registered a handler for the native function of callee `index`; the answer is kept, so that a
	/// function called often is looked up once.
	bool hasHandler(uint32_t index, void* target) {
		if (index < handled_.size() && handled_[index] >= 0) {
			return handled_[index] != 0;
		}
		return lookUpHandler(index, target);
	}
	[[gnu::noinline]] bool lookUpHandler(uint32_t index, void* target) {
		if (handled_.empty()) {
			handled_.assign(m_.callees.size(), -1);
		}
		auto& known = handled_[index];
		if (known < 0) {
			known = intrinsics_.getIntrinsic(target) != nullptr;
		}
		return known != 0;
	}
	/// Lets the handler of `target` expand the call; false if it declines, and the call is a native one.
	bool tryHandler(void* target, const nir::SignatureRecord& sig, const CallRecord& record, uint32_t id) {
		const auto* handler = intrinsics_.getIntrinsic(target);
		const auto regs = argumentRegisters(sig, record.args);
		IntrinsicCallContext ctx {cc, regs, std::nullopt};
		if (!(*handler)(ctx)) {
			return false;
		}
		if (ctx.result.has_value()) {
			bindResult(id, *ctx.result);
		}
		return true;
	}

	void lowerCall(uint32_t id, const nir::Inst& inst) {
		const auto& callee = m_.callees.at(inst.a);
		const auto& sig = m_.signatures[callee.signature];
		const auto record = callRecord(m_.extra.data() + inst.c);
		const auto type = nir::typeOf(sig.result);
		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::Internal: {
			if (tryInline(callee.target, id, inst, record)) {
				return;
			}
			const auto& args = callArguments(sig, record.args, false);
			// blr takes a register: the label's address is built with adr
			Gp target = cc.newIntPtr();
			cc.adr(target, nodes_.at(callee.target)->label());
			InvokeNode* node = nullptr;
			cc.invoke(&node, target, signatureOf(sig));
			setInvokeArguments(node, 0, args);
			bindCallResult(node, id, type);
			emitCheckPending(record.unwind);
			return;
		}
		case CalleeKind::External: {
			void* target = nirbackend::resolvePointer(m_, callee.target, host_);
			// a traced call names its callee by address; the plugin that registered a handler for it does too
			if (hasHandler(inst.a, target) && tryHandler(target, sig, record, id)) {
				return;
			}
			void* thunk = nullptr;
			if (record.unwind != nir::NO_UNWIND) {
				if (record.thunk == nir::NONE) {
					throw RuntimeException("asmjit: a call that may throw names no capture thunk");
				}
				thunk = nirbackend::resolvePointer(m_, record.thunk, host_);
			}
			return emitNativeCall(sig, target, thunk, record, id, type);
		}
		case CalleeKind::Intrinsic: {
			const auto* info = nir::intrinsicOf(m_, callee);
			if (info == nullptr) {
				throw RuntimeException("asmjit: an intrinsic callee that is not registered");
			}
			if (hasHandler(inst.a, info->fallback) && tryHandler(info->fallback, sig, record, id)) {
				return;
			}
			void* thunk = record.unwind != nir::NO_UNWIND ? info->captureThunk : nullptr;
			if (record.unwind != nir::NO_UNWIND && thunk == nullptr) {
				throw RuntimeException("asmjit: an intrinsic that may throw has no capture thunk");
			}
			return emitNativeCall(sig, info->fallback, thunk, record, id, type);
		}
		case CalleeKind::Imported:
			return emitImportedCall(callee, sig, record, id, type);
		}
	}

	/// A call of an exported function of another module (13 §5.7): the entry point of the exporter's current code is
	/// read from the import slot with an acquire load and called with the C convention of the signature. One that may
	/// throw goes through the import's capture thunk, as an indirect call does, since the exporter may be code that
	/// throws natively.
	void emitImportedCall(const nir::CalleeRecord& callee, const nir::SignatureRecord& sig, const CallRecord& record,
	                      uint32_t id, TypeId type) {
		if (host_.imports == nullptr) {
			throw RuntimeException("asmjit: the module calls an imported function but was not linked");
		}
		Gp slot = cc.newIntPtr();
		cc.mov(slot, reinterpret_cast<uint64_t>(host_.imports->address(callee.target)));
		Gp entry = cc.newIntPtr();
		cc.ldar(entry, a64::ptr(slot));
		const auto& args = callArguments(sig, record.args, true);
		InvokeNode* node = nullptr;
		void* thunk = record.unwind != nir::NO_UNWIND ? host_.imports->captureThunk(callee.target) : nullptr;
		if (thunk != nullptr) {
			Gp thunkReg = cc.newIntPtr();
			cc.mov(thunkReg, reinterpret_cast<uint64_t>(thunk));
			cc.invoke(&node, thunkReg, signatureOf(sig, true));
			node->setArg(0, entry);
			setInvokeArguments(node, 1, args);
		} else {
			cc.invoke(&node, entry, signatureOf(sig));
			setInvokeArguments(node, 0, args);
		}
		bindCallResult(node, id, type);
		emitCheckPending(record.unwind);
	}

	void emitNativeCall(const nir::SignatureRecord& sig, void* target, void* thunk, const CallRecord& record,
	                    uint32_t id, TypeId type) {
		const auto& args = callArguments(sig, record.args, true);
		InvokeNode* node = nullptr;
		if (thunk != nullptr) {
			Gp thunkReg = cc.newIntPtr();
			cc.mov(thunkReg, reinterpret_cast<uint64_t>(thunk));
			cc.invoke(&node, thunkReg, signatureOf(sig, true));
			node->setArg(0, Imm(reinterpret_cast<uint64_t>(target)));
			setInvokeArguments(node, 1, args);
		} else {
			Gp targetReg = cc.newIntPtr();
			cc.mov(targetReg, reinterpret_cast<uint64_t>(target));
			cc.invoke(&node, targetReg, signatureOf(sig));
			setInvokeArguments(node, 0, args);
		}
		bindCallResult(node, id, type);
		emitCheckPending(record.unwind);
	}

	void lowerCallIndirect(uint32_t id, const nir::Inst& inst) {
		const auto& sig = m_.signatures[inst.b];
		const auto record = callRecord(m_.extra.data() + inst.c);
		const auto type = nir::typeOf(sig.result);
		Gp target = gp(inst.a);
		const auto& args = callArguments(sig, record.args, true);
		InvokeNode* node = nullptr;
		if (record.unwind != nir::NO_UNWIND) {
			if (record.thunk == nir::NONE) {
				throw RuntimeException("asmjit: an indirect call that may throw names no capture thunk");
			}
			Gp thunkReg = cc.newIntPtr();
			cc.mov(thunkReg, reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, record.thunk, host_)));
			cc.invoke(&node, thunkReg, signatureOf(sig, true));
			node->setArg(0, target);
			setInvokeArguments(node, 1, args);
		} else {
			cc.invoke(&node, target, signatureOf(sig));
			setInvokeArguments(node, 0, args);
		}
		bindCallResult(node, id, type);
		emitCheckPending(record.unwind);
	}

	void lowerFuncAddr(uint32_t id, const nir::Inst& inst) {
		const auto& callee = m_.callees.at(inst.a);
		switch (static_cast<CalleeKind>(callee.kind)) {
		case CalleeKind::Internal: {
			Gp d = defGp(id);
			cc.adr(d, nodes_.at(callee.target)->label());
			return;
		}
		case CalleeKind::External:
			return deferConstant(id, reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, callee.target, host_)));
		case CalleeKind::Imported:
			// the stub that calls through the import slot (13 §5.7) is not built by any backend yet; nothing in the C++
			// front end takes the address of an imported function
			throw NotImplementedException("asmjit: the address of an imported function (funcaddr) is not supported");
		case CalleeKind::Intrinsic:
			throw RuntimeException("asmjit: an intrinsic has no address");
		}
	}

	// ---- inlining (see X64NirLowering.cpp) --------------------------------------------------------------------

	bool isInlinable(uint32_t callee) {
		if (callee == F().index || F().inlined) {
			return false;
		}
		auto& cached = inlinable_[callee];
		if (cached >= 0) {
			return cached != 0;
		}
		cached = 0;
		const auto& record = m_.functions[callee];
		if (record.blockCount != 1 || record.allocaCount != 0) {
			return false;
		}
		const auto insts = m_.functionInsts(callee);
		const auto& block = m_.functionBlocks(callee)[0];
		if (insts.size() <= block.argCount || insts.size() - block.argCount > inliningMaxOperations_ ||
		    static_cast<N>(insts.back().op) != N::Ret) {
			return false;
		}
		for (size_t i = block.argCount; i + 1 < insts.size(); ++i) {
			const auto& inst = insts[i];
			switch (static_cast<N>(inst.op)) {
			case N::Div:
			case N::Rem:
				if ((inst.flags & 2) != 0) {
					return false;
				}
				break;
			case N::Add:
			case N::Sub:
			case N::Mul:
			case N::FNeg:
			case N::And:
			case N::Or:
			case N::Not:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
			case N::Shl:
			case N::Shr:
			case N::Cmp:
			case N::Select:
			case N::Cast:
			case N::Load:
			case N::Store:
			case N::DataAddr:
			case N::PtrConst:
				break;
			default:
				return false;
			}
		}
		cached = 1;
		return true;
	}

	bool tryInline(uint32_t calleeIndex, uint32_t id, const nir::Inst& inst, const CallRecord& record) {
		if (!inlining_ || record.unwind != nir::NO_UNWIND || !isInlinable(calleeIndex)) {
			return false;
		}
		const auto& block = m_.functionBlocks(calleeIndex)[0];
		if (block.argCount != record.args.size()) {
			return false;
		}
		Fn callee;
		Fn* caller = f_;
		prepare(callee, calleeIndex);
		callee.inlined = true;
		callee.nextBlock = nir::NONE;
		for (uint32_t k = 0; k < block.argCount; ++k) {
			const auto pid = block.first + k;
			const Ref arg = record.args[k];
			if (const auto c = constOf(arg); c.has_value() && !isFp(typeOfRef(arg))) {
				callee.deferred[pid] |= kConstValue;
				callee.constBits[pid] = *c;
			} else if (isFp(typeOfRef(arg))) {
				callee.regs[pid] = vec(arg);
			} else {
				callee.regs[pid] = gp(arg);
			}
		}
		f_ = &callee;
		analyzeAddresses();
		markFusedCompares();
		for (uint32_t k = block.argCount; k + 1 < block.count; ++k) {
			lowerInstruction(block.first + k);
		}
		lowerRet(callee.insts.back());
		auto result = std::move(callee.inlineResult);
		f_ = caller;
		if (result.has_value() && static_cast<TypeId>(inst.type) != TypeId::Void) {
			bindResult(id, *result);
		}
		++inlinedCalls_;
		return true;
	}
};

} // namespace

NirLowerResult lowerNirModule(const nir::Module& module, ::asmjit::JitRuntime& runtime, const engine::Options& options,
                              const DumpHandler& dumpHandler, CompilationStatistics* statistics,
                              const nirbackend::HostEnvironment& host) {
	CodeHolder code;
	code.init(runtime.environment(), runtime.cpuFeatures());
	ThrowOnError errHandler;
	code.setErrorHandler(&errHandler);

	const bool dumpAsmjitIR = dumpHandler.shouldDump("after_asmjit_generation");
	const bool dumpAssembly = dumpHandler.shouldDump("after_asmjit_assembly");
	StringLogger asmLogger;
	if (dumpAssembly) {
		code.setLogger(&asmLogger);
	}

	std::shared_ptr<const AsmJitIntrinsicManager> handlers;
	if (options.getOptionOrDefault<bool>("asmjit.enableIntrinsics", true)) {
		handlers = AsmJitIntrinsicPluginRegistry::instance().handlers();
	}
	static const AsmJitIntrinsicManager noHandlers;
	const auto& intrinsicManager = handlers != nullptr ? *handlers : noHandlers;

	Lowerer lowerer(module, code, options, statistics, intrinsicManager, host, dumpAsmjitIR || dumpAssembly);
	std::string asmjitIR;
	lowerer.run(dumpAsmjitIR ? &asmjitIR : nullptr);

	std::unordered_map<std::string, uint64_t> offsets;
	for (const auto& [name, node] : lowerer.functionNodes()) {
		offsets[name] = code.labelOffset(node->label());
	}
	const uint64_t codeSize = code.codeSize();

	void* basePtr = nullptr;
	if (runtime.add(&basePtr, &code)) {
		return {};
	}
	NirLowerResult result;
	result.basePtr = basePtr;
	result.codeSize = codeSize;
	for (const auto& [name, offset] : offsets) {
		result.jitPtrs[name] = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(basePtr) + offset);
	}
	result.asmjitIR = std::move(asmjitIR);
	result.marks = lowerer.takeMarks();
	if (!result.marks.empty()) {
		result.functionOffsets.assign(module.functions.size(), 0);
		for (uint32_t f = 0; f < module.functions.size(); ++f) {
			if (const auto it = offsets.find(std::string(module.name(module.functions[f].nameId)));
			    it != offsets.end()) {
				result.functionOffsets[f] = static_cast<uint32_t>(it->second);
			}
		}
	}
	if (dumpAssembly) {
		result.assembly.assign(asmLogger.data(), asmLogger.dataSize());
	}
	return result;
}

} // namespace nautilus::compiler::asmjit
