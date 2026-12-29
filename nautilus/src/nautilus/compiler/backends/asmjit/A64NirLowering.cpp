#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/analysis/BranchThreading.hpp"
#include "nautilus/compiler/backends/analysis/ConstantDivision.hpp"
#include "nautilus/compiler/backends/analysis/LoopInvariants.hpp"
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
#include <asmjit/arm/arm_utils.h>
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
	void handle_error(::asmjit::Error err, const char* message, ::asmjit::BaseEmitter* /*origin*/) override {
		fprintf(stderr, "[AsmJit/A64] Error %u: %s\n", static_cast<uint32_t>(err), message ? message : "(null)");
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
			throw NotImplementedException("asmjit: values of extension types are not supported");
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
constexpr uint8_t kIncrement = 32;   ///< a condition as a number, 0 or 1, that the `add` which reads it emits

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
	std::vector<Reg> regs;
	std::vector<uint32_t> useCount;
	std::vector<uint32_t> blockOf;     ///< the block that computes the instruction: its own, or see `invariants`
	BranchThreading threading;         ///< the edges that pass blocks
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
			marks_.attach();
		}
		// Runs after the register allocator whatever the options: without it a large frame puts stack slots out of
		// reach of a load's or store's offset (#602)
		cc.add_pass<A64MemOffsetLegalizationPass>(statistics);
		if (options.getOptionOrDefault<bool>("asmjit.enablePostRAPeephole", true)) {
			cc.add_pass<A64PostRAPeepholePass>(statistics);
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
		branchThreading_ = options.getOptionOrDefault<bool>("asmjit.enableBranchThreading", true);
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
			nodes_[i] = cc.new_func(signatureOf(m_.signatures[record.signature]));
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
			statistics_->add("asmjit.lowering.fusedIncrements", fusedIncrements_);
			statistics_->add("asmjit.lowering.factoredSelects", factoredSelects_);
		}
		if (statistics_ != nullptr && constantDivision_) {
			statistics_->add("asmjit.lowering.constantDivisions", constantDivisions_);
		}
		if (statistics_ != nullptr && threadedBranches_ != 0) {
			statistics_->add("asmjit.lowering.threadedBranches", threadedBranches_);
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
			::asmjit::Formatter::format_node_list(sb, formatOptions, &cc);
			irDump->assign(sb.data(), sb.size());
		}
		if (branchesOnBit_) {
			// the last pass: it depends on where the code of the others ends up
			cc.add_pass<A64BranchRangeLegalizationPass>(statistics_);
		}
		const auto finalizeStart = std::chrono::steady_clock::now();
		marks_.finalize<a64::Compiler, a64::Assembler>(cc);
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
	     branchThreading_ = true, constantDivision_ = true, ifConversion_ = true;
	size_t inliningMaxOperations_ = 24;
	std::optional<CC> guardedLoads_; ///< set while the side of a converted `if` is lowered: when its loads may read
	int64_t guardedLoadCount_ = 0;
	bool branchesOnBit_ = false; ///< a `tbz` or `tbnz` was emitted
	int64_t factoredSelects_ = 0, chainedCompares_ = 0, bitTests_ = 0, rotations_ = 0;
	int64_t fusedBranches_ = 0, foldedImmediates_ = 0, fusedAddresses_ = 0, inlinedCalls_ = 0, rotatedLoops_ = 0,
	        hoistedInvariants_ = 0, duplicatedTails_ = 0, fusedSelects_ = 0, fusedIncrements_ = 0,
	        constantDivisions_ = 0, convertedIfs_ = 0, threadedBranches_ = 0;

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
		out.set_ret(asmjitType(sig.result));
		if (withTarget) {
			out.add_arg(::asmjit::TypeId::kUIntPtr);
		}
		for (uint32_t p = 0; p < sig.paramCount; ++p) {
			out.add_arg(asmjitType(m_.paramType(sig, p)));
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
	const Reg& extensionOperand(Ref r) override {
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
		Gp g = newInt64(cc);
		cc.mov(g, Imm(bits));
		return g;
	}

	Vec newVec(TypeId t) {
		return t == TypeId::F32 ? cc.new_vec_s() : cc.new_vec_d();
	}

	/// A float constant, built through a general register (`fmov` takes W for S and X for D).
	void loadFloatConst(const Vec& v, uint64_t bits, TypeId t) {
		if (t == TypeId::F32) {
			Gp tmp = cc.new_gp32();
			cc.mov(tmp, static_cast<uint32_t>(bits));
			cc.fmov(v, tmp);
		} else {
			Gp tmp = cc.new_gp64();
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
			const Gp wide = newInt64(cc);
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

	const Reg& regOf(Ref r) {
		if (!nir::isValueRef(r) || r >= F().regs.size() || !F().regs[r].is_valid()) {
			throw RuntimeException("asmjit: value %" + std::to_string(r) + " is used before it is lowered");
		}
		return F().regs[r];
	}

	/// The register of value `id`: a value of a block that is lowered twice keeps the register of its first lowering.
	Gp defGp(uint32_t id) {
		if (F().regs[id].is_valid()) {
			return F().regs[id].as<Gp>();
		}
		Gp g = newInt64(cc);
		F().regs[id] = g;
		return g;
	}

	Vec defVec(uint32_t id, TypeId t) {
		if (F().regs[id].is_valid()) {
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
		return f_->deferred[r] == 0 && f_->useCount[r] == 1 && f_->blockOf[r] == f_->block && f_->regs[r].is_valid();
	}

	Gp destGp(uint32_t id, Ref candidate, bool* reused = nullptr) {
		if (canReuse(candidate) && f_->regs[candidate].is_gp()) {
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
		if (canReuse(candidate) && f_->regs[candidate].is_vec() && typeOfRef(candidate) == t) {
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
		F().regs[id] = std::holds_alternative<Gp>(r) ? Reg(std::get<Gp>(r)) : Reg(std::get<Vec>(r));
	}

	Reg argRegOf(uint32_t b, uint32_t k) {
		const auto id = F().blocks[b].first + k;
		if (!F().regs[id].is_valid()) {
			const auto t = static_cast<TypeId>(F().insts[id].type);
			F().regs[id] = nir::isExtension(t) ? extensions_.type(t).newRegister(t)
			               : isFp(t)           ? Reg(newVec(t))
			                                   : Reg(newInt64(cc));
		}
		return F().regs[id];
	}

	// ---- immediates -------------------------------------------------------------------------------------------

	static bool isAddSubImm(uint64_t value) {
		return arm::Utils::is_add_sub_imm(value);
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
			Gp tmp = newInt64(cc);
			cc.mov(tmp, Imm(magnitude));
			cc.add(dst, src, view(tmp, ow));
		}
	}

#include "A64LoweringAnalysis.inc.hpp"

	// ---- functions --------------------------------------------------------------------------------------------

	void lowerFunction(uint32_t function) {
		Fn fn;
		prepare(fn, function);
		f_ = &fn;
		analyzeAddresses();
		threadBranches();
		markFusedCompares();
		markFloatSelects();
		const auto& record = m_.functions[function];
		cc.add_func(nodes_[function]);
		fn.hasExtensions =
		    std::any_of(fn.insts.begin(), fn.insts.end(), [](const auto& inst) { return !nir::isCoreOp(inst.op); });
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->beginFunction(nodes_[function], fn.insts);
			}
		}

		fn.labels.reserve(fn.blocks.size());
		for (size_t b = 0; b < fn.blocks.size(); ++b) {
			fn.labels.push_back(cc.new_label());
		}

		for (uint32_t k = 0; k < fn.blocks[0].argCount; ++k) {
			const auto id = fn.blocks[0].first + k;
			const auto t = static_cast<TypeId>(fn.insts[id].type);
			if (isFp(t)) {
				Vec abi = newVec(t);
				nodes_[function]->set_arg(k, abi);
				Vec value = defVec(id, t);
				cc.fmov(value, abi);
			} else {
				Gp abi = newInt64(cc);
				nodes_[function]->set_arg(k, abi);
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
		if (fn.exitLabel.is_valid()) {
			cc.bind(fn.exitLabel);
			emitDefaultReturn(nir::typeOf(m_.signatures[record.signature].result));
		}
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->endFunction(nodes_[function]);
			}
		}
		cc.end_func();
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
		if (!f.threading.empty()) {
			// (an edge that comes later may be the first that writes them)
			for (uint32_t k = 0; k < block.argCount; ++k) {
				argRegOf(b, k);
			}
		}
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
			Gp tmp = t == TypeId::F32 ? cc.new_gp32() : cc.new_gp64();
			cc.mov(tmp, 0);
			cc.fmov(v, tmp);
			cc.ret(v);
		} else {
			Gp g = newInt64(cc);
			cc.mov(g, 0);
			cc.ret(g);
		}
	}

	Label exitLabel() {
		if (!F().exitLabel.is_valid()) {
			F().exitLabel = cc.new_label();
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
		// an extension operation; the switch below names every core operation, so that a new one does not compile
		// until it is lowered here
		if (!nir::isCoreOp(inst.op)) {
			if (const Reg result = extensions_.operation(inst.op).lower(inst); !result.is_valid()) {
				return;
			} else if (F().regs[id].is_valid()) {
				emitMoveRegs(F().regs[id], result); // a block that is lowered twice
			} else {
				F().regs[id] = result;
			}
			return;
		}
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
			return lowerBr(id, inst);
		case N::CondBr:
			return lowerCondBr(id, inst);
		case N::Ret:
			return lowerRet(inst);
		case N::Resume:
			cc.b(exitLabel());
			return;
		case N::BlockArg:
		case N::Assign:
		case N::Var:
		case N::LoopAttributes:
			throw NotImplementedException("asmjit: the operation " + std::string(nir::coreOpInfo(inst.op)->name) +
			                              " is not lowered as an instruction");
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

#include "A64LoweringArithmetic.inc.hpp"
#include "A64LoweringCalls.inc.hpp"
#include "A64LoweringCompare.inc.hpp"
#include "A64LoweringControlFlow.inc.hpp"
#include "A64LoweringMemory.inc.hpp"
};

} // namespace

NirLowerResult lowerNirModule(const nir::Module& module, ::asmjit::JitRuntime& runtime, const engine::Options& options,
                              const DumpHandler& dumpHandler, CompilationStatistics* statistics,
                              const nirbackend::HostEnvironment& host) {
	CodeHolder code;
	code.init(runtime.environment(), runtime.cpu_features());
	ThrowOnError errHandler;
	code.set_error_handler(&errHandler);

	const bool dumpAsmjitIR = dumpHandler.shouldDump("after_asmjit_generation");
	const bool dumpAssembly = dumpHandler.shouldDump("after_asmjit_assembly");
	StringLogger asmLogger;
	if (dumpAssembly) {
		code.set_logger(&asmLogger);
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
		offsets[name] = code.label_offset(node->label());
	}
	const uint64_t codeSize = code.code_size();

	void* basePtr = nullptr;
	if (runtime.add(&basePtr, &code) != Error::kOk) {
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
		result.assembly.assign(asmLogger.data(), asmLogger.data_size());
	}
	return result;
}

} // namespace nautilus::compiler::asmjit
