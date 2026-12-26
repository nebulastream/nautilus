#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/ConstantDivision.hpp"
#include "nautilus/compiler/backends/ControlFlowEdges.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitCodeMarks.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitStackSlot.hpp"
#include "nautilus/compiler/backends/asmjit/LoopInvariants.hpp"
#include "nautilus/compiler/backends/asmjit/X64PostRAPeepholePass.hpp"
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
#include <asmjit/x86.h>
#include <bit>
#include <chrono>
#include <cstring>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>

// The x86-64 lowering of SSA NIR (docs/plans/nautilus-0.4/05-backends.md §4, M4.4): the instruction selection of the
// 0.3 lowering over AsmJit's `Compiler` and register allocator, reading the module's flat arrays instead of an
// `IRGraph`. Every per-value side table is an array indexed by the value id of the function.
//
// Integers live in 64-bit virtual registers and are not kept extended: an operation on a narrower type leaves garbage
// above its width, and each consumer that reads more than the low bits (division, right shifts, widening casts, calls,
// returns) extends what it needs. `bool` is a byte that holds 0 or 1.

namespace nautilus::compiler::asmjit {

using namespace ::asmjit;
using namespace ::asmjit::x86;
using nir::CalleeKind;
using N = nir::Op;
using nir::Ref;
using nir::TypeId;

namespace {

class ThrowOnError : public ::asmjit::ErrorHandler {
public:
	void handleError(::asmjit::Error err, const char* message, ::asmjit::BaseEmitter* /*origin*/) override {
		fprintf(stderr, "[AsmJit] Error %u: %s\n", err, message ? message : "(null)");
		throw std::runtime_error(std::string("AsmJit error: ") + (message ? message : "unknown"));
	}
};

bool isFp(TypeId t) {
	return t == TypeId::F32 || t == TypeId::F64;
}

/// The width of a value in bits; a `bool` is one byte.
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

Gp view(const Gp& r, unsigned bits) {
	switch (bits) {
	case 8:
		return r.r8();
	case 16:
		return r.r16();
	case 32:
		return r.r32();
	default:
		return r.r64();
	}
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

/// log2(`value`) for 1, 2, 4 and 8, the scales of an x86 address.
std::optional<uint32_t> addressScaleShift(uint64_t value) {
	switch (value) {
	case 1:
		return 0;
	case 2:
		return 1;
	case 4:
		return 2;
	case 8:
		return 3;
	default:
		return std::nullopt;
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

constexpr uint8_t kConstValue = 1;  ///< a constant that no code defines: consumers fold or rematerialise it
constexpr uint8_t kAddressPart = 2; ///< an address computation that every consumer folds into its memory operand
constexpr uint8_t kScaledIndex = 4; ///< a scaled index that every address add folds
constexpr uint8_t kFoldedAdd = 8;   ///< an add of a constant that its only user (an add of a constant) absorbs
constexpr uint8_t kFoldedLoad = 16; ///< a load that its only user reads as a memory operand
constexpr uint8_t kAlias = 32;      ///< a widening cast that shares the register of its operand
constexpr uint8_t kUpdate = 64;     ///< the load, the operation and the store of `*p = *p op x`: the store emits all

constexpr uint8_t kLowBits =
    128; ///< a widening cast of which only the bits of its operand are read; until it is lowered

constexpr uint8_t kEmitsCompare = 1; ///< a `condbr` or `select` that emits the compare of its condition itself
constexpr uint8_t kNotEmitted = 2;   ///< a compare (or an `and` / `or` of bools) that all of its users emit
constexpr uint8_t kRangeCheck = 4;   ///< an `and` / `or` whose compares are one check of a range (`Fn::ranges`)

constexpr uint8_t kSplit = 8;   ///< an `and` / `or` that leaves a loop: a jump for each of its operands
constexpr uint8_t kRotate = 16; ///< an `or` / `xor` of two shifts that is a rotation
constexpr uint8_t kBranch = 32; ///< a `select` of floats that a branch decides
constexpr uint8_t kFactor = 64; ///< a `select` of floats that is one operation on a choice (FactoredSelect)

constexpr uint8_t kEscapes = 4; ///< in `lastUse`: the value itself is used in another block

constexpr uint8_t kSignExtended = 1; ///< the 64-bit register of a narrow value holds it sign-extended
constexpr uint8_t kZeroExtended = 2; ///< ... zero-extended

/// `x >= lo && x <= hi` for constants is one unsigned compare, `x - lo <= hi - lo`; `x < lo || x > hi` is its negation.
struct RangeCheck {
	uint32_t id;          ///< the `and` or `or`
	Ref x;                ///< the value checked
	Ref left = nir::NONE; ///< the rest of a longer conjunction: the value is `left && range` (`left || range`)
	uint64_t lo, span;    ///< at the width of x
	bool negated;         ///< of an `or`: true outside of the range
};

/// `select(c, s + x, s)` is `s + select(c, x, -0.0)`, and `select(c, s + x, s + y)` is `s + select(c, x, y)`.
struct FactoredSelect {
	N op;
	Ref common;
	Ref x, y; ///< what is chosen if the condition holds, and if not; NONE for what `op` leaves `common` as it is with
};

/// The state of the function being lowered, in arrays indexed by value id (the position of the instruction within the
/// function) or block id.
struct Fn {
	uint32_t index = 0;
	std::span<const nir::Inst> insts;
	std::span<const nir::BlockRecord> blocks;
	std::vector<BaseReg> regs;
	std::vector<uint32_t> useCount;
	std::vector<uint8_t> lastUse;      ///< bit 0 / bit 1: operand a / b is not used again later in the block; kEscapes
	std::vector<uint32_t> blockOf;     ///< the block that computes the instruction: its own, or see `invariants`
	LoopInvariants invariants;         ///< the instructions that are computed ahead of a loop
	std::vector<uint32_t> addressUses; ///< uses as the address of a load or store that can fold it
	std::vector<uint32_t> scaledUses;  ///< uses as the scaled index of a foldable address add
	std::vector<uint8_t> deferred;
	std::vector<uint64_t> constBits;
	std::vector<uint32_t> foldRoot;    ///< for a kFoldedAdd value: the value its chain of constant adds starts from
	std::vector<uint32_t> soleUser;    ///< for a value with one use: the instruction that uses it
	std::vector<uint8_t> fusedLoad;    ///< a cast whose load already widened the value
	std::vector<uint8_t> fusedCompare; ///< kEmitsCompare on a branch or select, kNotEmitted on its compare; also
	                                   ///< kNotEmitted on the `and` and the shift of a bit test, and the shifts of a
	                                   ///< rotation (kRotate) or a choice (kFactor)
	std::vector<uint8_t> extended;     ///< kSignExtended or kZeroExtended: what the register of a narrow value holds
	std::vector<uint32_t> counters;    ///< block arguments that a widening cast reads
	std::vector<uint32_t> conditions;  ///< the compares, `and` and `or`, in order
	std::vector<uint32_t> selects;     ///< the selects of floats, in order
	std::vector<uint32_t> preds;       ///< the number of edges into each block
	std::vector<uint32_t> loopEnd;     ///< for a loop header: the last block that branches back to it, else 0
	std::vector<uint32_t> loopOf;      ///< the header of the innermost loop around each block, or 0
	std::vector<RangeCheck> ranges;    ///< the range checks, by id
	bool hasAddressConstants = false;  ///< there are values that are constant addresses
	uint32_t pendingChecks = 0;        ///< the calls after which a pending exception is looked for
	bool hasLoop = false;
	bool hasExtensions = false; ///< uses extension operations
	bool speculating = false;   ///< lowering the arm of an `if` ahead of its condition
	Gp exceptionFrame;          ///< the exception frame of this activation, if it is read once at the entry
	std::vector<Label> labels;
	std::vector<uint32_t> resolved; ///< a branch to block b goes to resolved[b]: blocks that only jump are threaded
	std::vector<uint8_t> threaded;  ///< blocks that are not emitted because every branch to them goes past them
	std::vector<std::optional<Mem>> allocas;
	std::vector<std::function<void()>> cold;
	Label exitLabel;
	uint32_t block = 0;
	uint32_t nextBlock = nir::NONE;
	bool inlined = false;
	std::optional<AsmReg> inlineResult;
};

class Lowerer final : private ExtensionOperands {
public:
	Lowerer(const nir::Module& module, CodeHolder& code, const engine::Options& options,
	        CompilationStatistics* statistics, const AsmJitIntrinsicManager& intrinsics,
	        const nirbackend::HostEnvironment& host)
	    : m_(module), cc(&code), intrinsics_(intrinsics), host_(host), statistics_(statistics),
	      extensions_(module, cc, *this, options),
	      bmi2_(code.cpuFeatures().x86().hasBMI2() && options.getOptionOrDefault<bool>("asmjit.enableBmi2", true)) {
		if (CodeMarks::wanted(options)) {
			marks_.attach(cc);
		}
		if (options.getOptionOrDefault<bool>("asmjit.enablePostRAPeephole", true)) {
			cc.addPassT<X64PostRAPeepholePass>(statistics);
		}
		branchFusion_ = options.getOptionOrDefault<bool>("asmjit.enableBranchFusion", true);
		constFolding_ = options.getOptionOrDefault<bool>("asmjit.enableConstFolding", true);
		selectCmov_ = options.getOptionOrDefault<bool>("asmjit.enableSelectCmov", true);
		lazyNarrowing_ = options.getOptionOrDefault<bool>("asmjit.enableLazyNarrowing", true);
		addressFusion_ = options.getOptionOrDefault<bool>("asmjit.enableAddressFusion", true);
		inlining_ = options.getOptionOrDefault<bool>("asmjit.enableInlining", true);
		invariantHoisting_ = options.getOptionOrDefault<bool>("asmjit.enableInvariantHoisting", true);
		loopRotation_ = options.getOptionOrDefault<bool>("asmjit.enableLoopRotation", true);
		loadFolding_ = options.getOptionOrDefault<bool>("asmjit.enableLoadFolding", true);
		constantDivision_ = options.getOptionOrDefault<bool>("asmjit.enableConstantDivision", true);
		ifConversion_ = options.getOptionOrDefault<bool>("asmjit.enableIfConversion", true);
		counterWidening_ = options.getOptionOrDefault<bool>("asmjit.enableCounterWidening", true);
		inliningMaxOperations_ =
		    static_cast<size_t>(options.getOptionOrDefault<int>("asmjit.inliningMaxOperations", 24));
	}

	void run(std::string* irDump) {
		if (m_.functions.empty()) {
			throw std::runtime_error("AsmJit: no functions found in the module");
		}
		// Pass 1: every function gets its node, so that calls and function addresses can refer to it in any order.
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
		// Pass 2: the bodies.
		for (uint32_t i = 0; i < m_.functions.size(); ++i) {
			lowerFunction(i);
		}

		if (statistics_ != nullptr && branchFusion_) {
			statistics_->add("asmjit.lowering.fusedBranches", fusedBranches_);
			statistics_->add("asmjit.lowering.rangeChecks", rangeChecks_);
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
			statistics_->add("asmjit.lowering.branchedSelects", branchedSelects_);
		}
		if (statistics_ != nullptr && loadFolding_) {
			statistics_->add("asmjit.lowering.foldedLoads", foldedLoads_);
			statistics_->add("asmjit.lowering.foldedUpdates", foldedUpdates_);
		}
		if (statistics_ != nullptr && constantDivision_) {
			statistics_->add("asmjit.lowering.constantDivisions", constantDivisions_);
		}
		if (statistics_ != nullptr && ifConversion_) {
			statistics_->add("asmjit.lowering.convertedIfs", convertedIfs_);
		}
		if (statistics_ != nullptr && counterWidening_) {
			statistics_->add("asmjit.lowering.wideCounters", wideCounters_);
		}

		// The builder node list, formatted while the virtual registers are still there.
		if (irDump != nullptr) {
			::asmjit::String sb;
			::asmjit::FormatOptions formatOptions;
			::asmjit::Formatter::formatNodeList(sb, formatOptions, &cc);
			irDump->assign(sb.data(), sb.size());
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
	x86::Compiler cc;
	const AsmJitIntrinsicManager& intrinsics_;
	std::vector<std::optional<FuncSignature>> signatures_; // per signature, without and with a leading target
	std::vector<Operand> callArgs_;                        // the arguments of the call that is being lowered
	std::vector<int8_t> handled_; // per callee: -1 unknown, else whether a handler expands calls of it
	const nirbackend::HostEnvironment& host_;
	CompilationStatistics* statistics_;
	ModuleExtensions extensions_;
	const bool bmi2_; ///< shifts by a register other than cl, and into another register

	CodeMarks marks_;
	std::vector<FuncNode*> nodes_;
	std::unordered_map<std::string, FuncNode*> nodesByName_;
	std::vector<int8_t> inlinable_;
	Fn* f_ = nullptr;
	Fn functionState_, calleeState_; ///< kept from one function to the next, for the capacity of their arrays

	bool branchFusion_ = true, constFolding_ = true, selectCmov_ = true, lazyNarrowing_ = true, addressFusion_ = true,
	     inlining_ = true, loopRotation_ = true, invariantHoisting_ = true, loadFolding_ = true,
	     counterWidening_ = true, constantDivision_ = true, ifConversion_ = true;
	size_t inliningMaxOperations_ = 24;
	int64_t factoredSelects_ = 0, branchedSelects_ = 0;
	int64_t foldedUpdates_ = 0, rangeChecks_ = 0, bitTests_ = 0, rotations_ = 0;
	int64_t fusedBranches_ = 0, foldedImmediates_ = 0, fusedAddresses_ = 0, inlinedCalls_ = 0, rotatedLoops_ = 0,
	        hoistedInvariants_ = 0, fusedSelects_ = 0, foldedLoads_ = 0, wideCounters_ = 0, constantDivisions_ = 0,
	        convertedIfs_ = 0;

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

	/// The immediate form of constant `r` for an instruction that works on `bits` bits, if it has one: a 64-bit
	/// instruction takes a sign-extended 32-bit immediate, narrower ones the low bits.
	std::optional<int32_t> immFor(Ref r, unsigned bits) {
		if (!constFolding_) {
			return std::nullopt;
		}
		const auto c = constOf(r);
		if (!c.has_value()) {
			return std::nullopt;
		}
		switch (bits) {
		case 8:
			return static_cast<int32_t>(static_cast<int8_t>(*c));
		case 16:
			return static_cast<int32_t>(static_cast<int16_t>(*c));
		case 32:
			return static_cast<int32_t>(static_cast<uint32_t>(*c));
		default: {
			const auto s = static_cast<int64_t>(*c);
			if (s >= INT32_MIN && s <= INT32_MAX) {
				return static_cast<int32_t>(s);
			}
			return std::nullopt;
		}
		}
	}

	// what the extension lowerings read
	Gp gpOperand(Ref r) override {
		return gp(r);
	}
	Vec floatOperand(Ref r) override {
		return xmm(r);
	}
	const BaseReg& extensionOperand(Ref r) override {
		return regOf(r);
	}
	Mem addressOperand(Ref r, uint32_t size) override {
		return memOperand(r, size);
	}
	std::optional<uint64_t> constantOperand(Ref r) const override {
		return constOf(r);
	}
	TypeId operandType(Ref r) const override {
		return typeOfRef(r);
	}

	Gp gpConst(uint64_t bits) {
		Gp g = cc.newInt64();
		cc.mov(g, Imm(static_cast<int64_t>(bits)));
		return g;
	}

	Mem floatConst(uint64_t bits, TypeId t) {
		if (t == TypeId::F32) {
			return cc.newFloatConst(ConstPoolScope::kLocal, std::bit_cast<float>(static_cast<uint32_t>(bits)));
		}
		return cc.newDoubleConst(ConstPoolScope::kLocal, std::bit_cast<double>(bits));
	}

	Xmm newXmm(TypeId t) {
		return t == TypeId::F32 ? cc.newXmmSs() : cc.newXmmSd();
	}

	/// The register of integer, pointer or bool value `r`; a constant is rematerialised into a fresh register.
	Gp gp(Ref r) {
		if (const auto c = constOf(r)) {
			return gpConst(*c);
		}
		return regOf(r).as<Gp>();
	}

	/// The register of float value `r`; a constant is loaded from the constant pool into a fresh register.
	Xmm xmm(Ref r) {
		const auto t = typeOfRef(r);
		if (const auto c = constOf(r)) {
			Xmm x = newXmm(t);
			if (*c == 0) {
				cc.xorps(x, x);
			} else if (t == TypeId::F32) {
				cc.movss(x, floatConst(*c, t));
			} else {
				cc.movsd(x, floatConst(*c, t));
			}
			return x;
		}
		return regOf(r).as<Xmm>();
	}

	AsmReg reg(Ref r) {
		return isFp(typeOfRef(r)) ? AsmReg(xmm(r)) : AsmReg(gp(r));
	}

	const BaseReg& regOf(Ref r) {
		auto& f = F();
		if (nir::isValueRef(r) && r < f.regs.size() && f.regs[r].isValid()) {
			return f.regs[r];
		}
		if (!isFoldedLoad(r)) {
			throw RuntimeException("asmjit: value %" + std::to_string(r) + " is used before it is lowered");
		}
		// the user of a deferred load cannot take a memory operand after all: load it here, right before the user
		f.deferred[r] &= static_cast<uint8_t>(~kFoldedLoad);
		emitLoad(r, f.insts[r]);
		return f.regs[r];
	}

	Gp defGp(uint32_t id) {
		Gp g = cc.newInt64();
		F().regs[id] = g;
		return g;
	}

	Xmm defXmm(uint32_t id, TypeId t) {
		Xmm x = newXmm(t);
		F().regs[id] = x;
		return x;
	}

	/// A virtual register is created for a value when it is first needed; only a value that is defined and dead within
	/// one block, with a single use, hands its register on to the result of the instruction that uses it.
	bool canReuse(Ref r) const {
		if (!nir::isValueRef(r) || (f_->inlined && f_->insts[r].op == static_cast<uint16_t>(N::BlockArg))) {
			return false;
		}
		return f_->deferred[r] == 0 && f_->useCount[r] == 1 && f_->blockOf[r] == f_->block && f_->regs[r].isValid();
	}

	/// The destination register for value `id`, the register of `candidate` when that dies here.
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

	Xmm destXmm(uint32_t id, Ref candidate, TypeId t, bool* reused = nullptr) {
		if (canReuse(candidate) && f_->regs[candidate].isVec() && typeOfRef(candidate) == t) {
			F().regs[id] = F().regs[candidate];
			if (reused != nullptr) {
				*reused = true;
			}
			return F().regs[id].as<Xmm>();
		}
		if (reused != nullptr) {
			*reused = false;
		}
		return defXmm(id, t);
	}

	void bindResult(uint32_t id, const AsmReg& r) {
		F().regs[id] = std::holds_alternative<Gp>(r) ? BaseReg(std::get<Gp>(r)) : BaseReg(std::get<Xmm>(r));
	}

	/// The register of block argument `k` of block `b`.
	BaseReg argRegOf(uint32_t b, uint32_t k) {
		const auto id = F().blocks[b].first + k;
		if (!F().regs[id].isValid()) {
			const auto t = static_cast<TypeId>(F().insts[id].type);
			F().regs[id] = nir::isExtension(t) ? extensions_.type(t).newRegister(t)
			               : isFp(t)           ? BaseReg(newXmm(t))
			                                   : BaseReg(cc.newInt64());
		}
		return F().regs[id];
	}

	// ---- analysis ---------------------------------------------------------------------------------------------

	void prepare(Fn& f, uint32_t function) {
		f.index = function;
		f.insts = m_.functionInsts(function);
		f.blocks = m_.functionBlocks(function);
		const auto n = f.insts.size();
		f.regs.assign(n, BaseReg());
		f.useCount.assign(n, 0);
		f.lastUse.assign(n, 0);
		f.blockOf.assign(n, 0);
		f.addressUses.assign(n, 0);
		f.scaledUses.assign(n, 0);
		f.deferred.assign(n, 0);
		f.constBits.assign(n, 0);
		f.fusedCompare.assign(n, 0);
		f.fusedLoad.assign(n, 0);
		f.extended.assign(n, 0);
		f.preds.assign(f.blocks.size(), 0);
		f.loopEnd.assign(f.blocks.size(), 0);
		f.loopOf.assign(f.blocks.size(), 0);
		f.counters.clear();
		f.conditions.clear();
		f.selects.clear();
		f.ranges.clear();
		f.labels.clear();
		f.cold.clear();
		f.hasAddressConstants = f.hasLoop = f.speculating = f.inlined = false;
		f.pendingChecks = f.block = 0;
		f.nextBlock = nir::NONE;
		f.exceptionFrame.reset();
		f.exitLabel.reset();
		f.inlineResult.reset();
		f.soleUser.assign(n, nir::NONE);
		f.foldRoot.assign(n, nir::NONE);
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
		// a block without arguments that holds nothing but a jump without arguments is skipped: branches go to the
		// block that it jumps to (`if (c) {...}` without else leaves such a block on the false edge)
		f.resolved.resize(f.blocks.size());
		f.threaded.assign(f.blocks.size(), 0);
		const auto onlyJumps = [&](uint32_t b) {
			const auto& block = f.blocks[b];
			if (b == 0 || block.argCount != 0 || block.count != 1 || (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
				return false;
			}
			const auto& only = f.insts[block.first];
			return static_cast<N>(only.op) == N::Br && m_.extra[only.c] == 0 && f.invariants.at(b).empty();
		};
		for (uint32_t b = 0; b < f.blocks.size(); ++b) {
			uint32_t target = b;
			for (int steps = 0; steps < 16 && onlyJumps(target); ++steps) {
				target = f.insts[f.blocks[target].first].a;
				if (steps == 15) {
					target = b; // a cycle of empty blocks: leave it alone
				}
			}
			f.resolved[b] = onlyJumps(target) ? b : target;
			f.threaded[b] = f.resolved[b] != b ? 1 : 0;
		}
		// per block, from the end: the operands that are not used again later in the block
		std::vector<uint32_t> seenIn(n, nir::NONE);
		for (uint32_t b = 0; b < f.blocks.size(); ++b) {
			const auto visit = [&](uint32_t id) {
				const auto& inst = f.insts[id];
				if (nir::isValueRef(inst.a) && inst.a < n && seenIn[inst.a] != b) {
					f.lastUse[id] |= 1;
				}
				if (nir::isValueRef(inst.b) && inst.b < n && seenIn[inst.b] != b) {
					f.lastUse[id] |= 2;
				}
				nir::forEachRef(inst, m_.extra.data(), nir::Level::SSA, [&](const uint32_t& ref) {
					if (nir::isValueRef(ref) && ref < n) {
						seenIn[ref] = b;
						f.lastUse[ref] |= f.blockOf[ref] != b ? kEscapes : 0;
						f.soleUser[ref] = ++f.useCount[ref] == 1 ? id : nir::NONE;
					}
				});
			};
			// (what is computed ahead of a loop comes right before the jump into it, which may be all of the block)
			const auto& block = f.blocks[b];
			const auto ahead = f.invariants.at(b);
			auto next = ahead.rbegin();
			for (uint32_t k = block.count; k > 0 || next != ahead.rend();) {
				uint32_t id = block.first + k - 1;
				if (k == block.count || next == ahead.rend()) {
					--k;
					if (f.invariants.contains(id, f.blocks, f.blockOf)) {
						continue;
					}
				} else {
					id = next->second;
					++next;
				}
				visit(id);
			}
		}
	}

	void countEdge(uint32_t from, uint32_t to) {
		auto& f = F();
		++f.preds[to];
		if (to <= f.blockOf[from]) {
			f.hasLoop = true;
			f.loopEnd[to] = std::max(f.loopEnd[to], f.blockOf[from]);
		}
	}

	/// The innermost loop of each block, from the branches back; headers come in order, so an inner loop overwrites.
	void findLoops() {
		auto& f = F();
		if (!f.hasLoop) {
			return;
		}
		for (uint32_t header = 0; header < f.blocks.size(); ++header) {
			for (uint32_t b = header; f.loopEnd[header] != 0 && b <= f.loopEnd[header]; ++b) {
				f.loopOf[b] = header;
			}
		}
	}

	/// Whether the register of value `r` is (probably) needed after the current instruction, `lastInBlock` saying that
	/// nothing else in the block reads it: another block does, or the next iteration if the value is from outside of
	/// the loop.
	bool livesOn(Ref r, bool lastInBlock) const {
		const auto& f = *f_;
		return !lastInBlock || (f.deferred[r] & kAlias) != 0 || f.speculating ||
		       (f.blockOf[r] == f.block ? (f.lastUse[r] & kEscapes) != 0 : f.blockOf[r] < f.loopOf[f.block]);
	}

	/// Whether operand `r` (bit `side` of `lastUse`) of `id` should give its place to the other one, `other`: `r` is
	/// needed later and `other` dies here, so that its register can take the result of a commutative operation.
	bool prefersOther(uint32_t id, Ref r, unsigned side, Ref other) const {
		return nir::isValueRef(r) && !canReuse(r) && canReuse(other) &&
		       livesOn(r, ((f_->lastUse[id] >> side) & 1) != 0);
	}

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

	bool isOnlyStored(uint32_t id) const {
		const uint32_t user = f_->soleUser[id];
		return user != nir::NONE && static_cast<N>(f_->insts[user].op) == N::Store;
	}

	/// Marks `*p = *p op x`, where `id` is the operation: one instruction updates the memory in place. It does if
	/// nothing in between writes to memory and nothing else reads the two values.
	bool markUpdate(uint32_t id, const nir::Inst& inst, bool commutative) {
		auto& f = F();
		const uint32_t user = f.soleUser[id]; // (a store: isOnlyStored)
		const auto& store = f.insts[user];
		const auto t = static_cast<TypeId>(inst.type);
		if (!loadFolding_ || f.blockOf[user] != f.blockOf[id] || store.b != id || store.a == id || isFp(t) ||
		    t == TypeId::Bool) {
			return false;
		}
		constexpr uint32_t MAX_DISTANCE = 16;
		for (const Ref load : {inst.a, commutative ? inst.b : nir::NONE}) {
			if (!nir::isValueRef(load) || f.soleUser[load] != id || f.blockOf[load] != f.blockOf[id] ||
			    static_cast<N>(f.insts[load].op) != N::Load || f.insts[load].a != store.a ||
			    user - load > MAX_DISTANCE || writesMemoryBetween(load, user)) {
				continue;
			}
			f.deferred[load] |= kUpdate;
			f.deferred[id] |= kUpdate;
			f.deferred[user] |= kUpdate;
			return true;
		}
		return false;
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

	bool writesMemoryBetween(uint32_t from, uint32_t to) const {
		for (uint32_t i = from + 1; i < to; ++i) {
			const auto op = static_cast<N>(f_->insts[i].op);
			if (op == N::Store || op == N::Call || op == N::CallIndirect ||
			    f_->insts[i].op >= nir::FIRST_EXTENSION_OP) {
				return true;
			}
		}
		return false;
	}

	/// Whether `r` is a sum that starts with a block argument, as `s` and `s + x` in `s = s + x + y * 2`. The next
	/// iteration waits for it, and a `lea` with a scaled index takes two cycles where an `add` takes one, so the shift
	/// is better off outside of this chain.
	bool accumulates(Ref r) const {
		constexpr int MAX_DEPTH = 8;
		for (int depth = 0; nir::isValueRef(r) && depth < MAX_DEPTH; ++depth) {
			const auto& inst = f_->insts[r];
			const auto op = static_cast<N>(inst.op);
			if (op == N::BlockArg) {
				return f_->blockOf[r] != 0;
			}
			if (op != N::Add || f_->soleUser[r] == nir::NONE) {
				return false;
			}
			r = inst.a;
		}
		return false;
	}

	/// The value of an instruction that is a constant address, known before anything is lowered.
	void deferAddressConstant(uint32_t id, const nir::Inst& inst) {
		uint64_t bits = 0;
		switch (static_cast<N>(inst.op)) {
		case N::BindAddr: {
			void* address = host_.bindingAddress ? host_.bindingAddress(m_, inst.a) : nullptr;
			if (address == nullptr) {
				throw RuntimeException("asmjit: the host supplies no address for binding #b" + std::to_string(inst.a));
			}
			bits = reinterpret_cast<uint64_t>(address);
			break;
		}
		case N::DataAddr:
			bits = reinterpret_cast<uint64_t>(m_.dataBytes.data() + m_.data.at(inst.a).byteOffset);
			break;
		default:
			bits = reinterpret_cast<uint64_t>(inst.a == nir::NONE ? nullptr
			                                                      : nirbackend::resolvePointer(m_, inst.a, host_));
			break;
		}
		deferConstant(id, bits);
		F().hasAddressConstants = true;
	}

	/// Calls `visit(target, args)` for every edge of the function.
	template <typename Visitor>
	void forEachEdge(Visitor&& visit) const {
		for (const auto& block : f_->blocks) {
			const auto& last = f_->insts[block.first + block.count - 1];
			const uint32_t* list = m_.extra.data() + last.c;
			if (static_cast<N>(last.op) == N::Br) {
				visit(last.a, std::span<const uint32_t>(list + 1, list[0]));
			} else if (static_cast<N>(last.op) == N::CondBr) {
				const uint32_t argc = list[1];
				visit(last.b, std::span<const uint32_t>(list + 2, argc));
				visit(list[2 + argc], std::span<const uint32_t>(list + 4 + argc, list[3 + argc]));
			}
		}
	}

	/// A pointer argument that every edge into its block passes the same address is that address. (`while (p !=
	/// nullptr)` carries the null pointer around the loop: each `nullptr` of the source is an instruction of its own.)
	void foldConstantArguments() {
		auto& f = F();
		if (!f.hasAddressConstants || f.blocks.size() < 2 || !constFolding_) {
			return;
		}
		constexpr uint8_t kSeen = 1, kVaries = 2;
		bool changed = true;
		for (int round = 0; changed && round < 3; ++round) { // an argument may be passed the argument of an outer loop
			changed = false;
			argumentState_.assign(f.insts.size(), 0);
			forEachEdge([&](uint32_t target, std::span<const uint32_t> args) {
				for (uint32_t k = 0; k < args.size(); ++k) {
					const uint32_t arg = f.blocks[target].first + k;
					if (static_cast<TypeId>(f.insts[arg].type) != TypeId::Ptr || args[k] == arg ||
					    f.deferred[arg] != 0) {
						continue;
					}
					const auto c = constOf(args[k]);
					if (!c.has_value() || (argumentState_[arg] == kSeen && f.constBits[arg] != *c)) {
						argumentState_[arg] = kVaries;
					} else if (argumentState_[arg] == 0) {
						argumentState_[arg] = kSeen;
						f.constBits[arg] = *c;
					}
				}
			});
			for (uint32_t b = 1; b < f.blocks.size(); ++b) {
				if ((f.blocks[b].flags & nir::BLOCK_LANDING_PAD) != 0) {
					continue; // entered by unwinding as well
				}
				for (uint32_t k = 0; k < f.blocks[b].argCount; ++k) {
					if (argumentState_[f.blocks[b].first + k] == kSeen) {
						deferConstant(f.blocks[b].first + k, f.constBits[f.blocks[b].first + k]);
						changed = true;
					}
				}
			}
		}
	}
	std::vector<uint8_t> argumentState_;

	/// Whether block argument `k` of `target` is a constant, which no edge has to pass.
	bool isConstantArgument(uint32_t target, size_t k) const {
		return (f_->deferred[f_->blocks[target].first + k] & kConstValue) != 0;
	}

	/// Counts the uses that fold into addresses, the edges of the blocks and the calls that may throw; needs `f_` to be
	/// `f`, because matching an address reads constants.
	void analyzeUses() {
		auto& f = F();
		for (uint32_t id = 0; id < f.insts.size(); ++id) {
			const auto& inst = f.insts[id];
			switch (static_cast<N>(inst.op)) {
			default:
				if (nir::isCoreOp(inst.op)) {
					break;
				}
				f.hasExtensions = true;
				if (!extensions_.operation(inst.op).accessesMemoryAtFirstOperand(inst.op)) {
					break;
				}
				[[fallthrough]];
			case N::Load:
			case N::Store:
				// (an address in another block only if it is a field, `p + 8`: it keeps one register alive, like the
				// sum)
				if (addressFusion_ && nir::isValueRef(inst.a) &&
				    (f.blockOf[inst.a] == f.blockOf[id] ||
				     (static_cast<N>(f.insts[inst.a].op) == N::Add && immFor(f.insts[inst.a].b, 64).has_value()))) {
					++f.addressUses[inst.a];
				}
				break;
			case N::Cast:
				if ((inst.flags & 15) <= 1 && nir::isValueRef(inst.a) && f.blockOf[inst.a] != 0 &&
				    static_cast<N>(f.insts[inst.a].op) == N::BlockArg && bitsOf(typeOfRef(inst.a)) < 64 &&
				    typeOfRef(inst.a) != TypeId::Bool) {
					f.counters.push_back(inst.a);
				}
				if ((inst.flags & 15) <= 1 && lazyNarrowing_ && nir::isValueRef(inst.a) &&
				    ((inst.flags & 15) == 1 || typeOfRef(inst.a) != TypeId::Bool) &&
				    onlyLowBitsUsed(id, bitsOf(typeOfRef(inst.a)))) {
					f.deferred[id] |= kLowBits;
				}
				break;
			case N::Cmp:
			case N::And:
			case N::Or:
				f.conditions.push_back(id);
				break;
			case N::Select:
				if (isFp(static_cast<TypeId>(inst.type))) {
					f.selects.push_back(id);
				}
				break;
			case N::Br:
				countEdge(id, inst.a);
				break;
			case N::CondBr: {
				const uint32_t* list = m_.extra.data() + inst.c;
				countEdge(id, inst.b);
				countEdge(id, list[2 + list[1]]);
				break;
			}
			case N::Call:
			case N::CallIndirect: {
				const uint32_t* list = m_.extra.data() + inst.c;
				f.pendingChecks += list[1 + list[0]] != nir::NO_UNWIND ? 1 : 0;
				break;
			}
			case N::PtrConst:
			case N::DataAddr:
			case N::BindAddr:
				deferAddressConstant(id, inst);
				break;
			case N::Sub:
				if (isOnlyStored(id)) {
					markUpdate(id, inst, false);
				}
				break;
			case N::BAnd:
			case N::BOr:
			case N::BXor:
				if (!(isOnlyStored(id) && markUpdate(id, inst, true)) && static_cast<N>(inst.op) != N::BAnd) {
					markRotation(id, inst);
				}
				break;
			case N::Add:
				if ((isOnlyStored(id) && markUpdate(id, inst, true)) || (!mayScale(inst.a) && !mayScale(inst.b))) {
					break;
				}
				if (const auto parts = matchAddress(id)) {
					// (in any block: the input of the index holds the same value wherever the index is defined, since
					// a block argument changes only on the way into its block, which leads through the index again)
					if (parts->scaledInput != nir::NONE &&
					    (static_cast<TypeId>(inst.type) == TypeId::Ptr || !accumulates(parts->base))) {
						++f.scaledUses[parts->offset];
					}
				}
				break;
			}
		}
		findLoops();
		foldConstantArguments();
	}

	// ---- loop counters ----------------------------------------------------------------------------------------
	// `for (int32_t i = a; i < n; i = i + 1) x[i]` widens i in every iteration. The counter cannot wrap: `i + 1` is
	// computed only where `i < n` holds. So the 64-bit register that counts it stays extended if it starts so, and the
	// widening cast is the register itself.

	/// The compare of `x` with something else that holds whenever `condition` does: the condition itself, or one of
	/// those that an `and` joins.
	uint32_t boundingCompare(Ref condition, uint32_t x) const {
		constexpr int MAX_DEPTH = 8;
		const auto& insts = f_->insts;
		const auto bounds = [&](Ref r) {
			if (!nir::isValueRef(r) || static_cast<N>(insts[r].op) != N::Cmp || insts[r].a == insts[r].b) {
				return false;
			}
			const unsigned predicate = insts[r].a == x   ? insts[r].flags & 7u
			                           : insts[r].b == x ? swapPredicate(insts[r].flags & 7u)
			                                             : 0u;
			return predicate == 2 || predicate == 3;
		};
		for (int depth = 0; nir::isValueRef(condition) && depth < MAX_DEPTH; ++depth) {
			if (bounds(condition)) {
				return condition;
			}
			if (static_cast<N>(insts[condition].op) != N::And) {
				return nir::NONE;
			}
			if (bounds(insts[condition].b)) {
				return insts[condition].b;
			}
			condition = insts[condition].a;
		}
		return nir::NONE;
	}

	/// Finds the counters among the block arguments that a widening cast reads and marks them, and their next values,
	/// as extended; the edges that enter the loop extend the start value (emitEdge).
	void analyzeCounters() {
		auto& f = F();
		// (an operation on a narrow value re-extends its register from 32 bits when lazy narrowing is off)
		if (f.counters.empty() || !counterWidening_ || !lazyNarrowing_) {
			return;
		}
		std::vector<ControlFlowEdge> edges;
		for (const uint32_t x : f.counters) {
			if (f.extended[x] != 0) {
				continue;
			}
			const uint32_t header = f.blockOf[x];
			const auto& block = f.blocks[header];
			const auto& branch = f.insts[block.first + block.count - 1];
			if (static_cast<N>(branch.op) != N::CondBr || !nir::isValueRef(branch.a)) {
				continue;
			}
			const uint32_t bounding = boundingCompare(branch.a, x);
			if (bounding == nir::NONE) {
				continue;
			}
			const auto& cmp = f.insts[bounding];
			const unsigned predicate = cmp.a == x ? cmp.flags & 7u : swapPredicate(cmp.flags & 7u);
			if (predicate != 2 && predicate != 3) {
				continue; // only `x < bound` and `x <= bound` keep `x + step` from wrapping
			}
			const bool isUnsigned = (cmp.flags & 8) != 0;
			const unsigned bits = bitsOf(typeOfRef(x));
			// the largest x inside the loop is the bound (minus one): unless the bound is constant, only `x < bound`
			// with a step of one stays in range
			const int64_t typeMax = static_cast<int64_t>((uint64_t {1} << (isUnsigned ? bits : bits - 1)) - 1);
			int64_t maxInLoop = predicate == 2 ? typeMax - 1 : typeMax;
			if (const auto bound = constOf(cmp.a == x ? cmp.b : cmp.a)) {
				maxInLoop = static_cast<int64_t>(extendBits(*bound, bits, !isUnsigned)) - (predicate == 2 ? 1 : 0);
			}
			const uint32_t trueBlock = branch.b;
			const uint32_t* list = m_.extra.data() + branch.c;
			if (list[2 + list[1]] == trueBlock) {
				continue;
			}
			if (edges.empty()) {
				edges = collectEdges(m_, f.insts, f.blocks);
			}
			const auto mode = isUnsigned ? kZeroExtended : kSignExtended;
			const uint32_t k = x - block.first;
			bool counts = false;
			for (auto e = firstEdgeTo(edges, header); e != edges.end() && e->to == header; ++e) {
				const Ref arg = e->args[k];
				if (!nir::isValueRef(arg) || arg == x) {
					continue;
				}
				const auto& inst = f.insts[arg];
				const auto step = static_cast<N>(inst.op) == N::Add && inst.a == x ? constOf(inst.b) : std::nullopt;
				if (!step.has_value()) {
					continue; // a start value: extended on its edge, whatever it is
				}
				const auto s = static_cast<int64_t>(extendBits(*step, bits, !isUnsigned));
				// (the add takes the step as an immediate that is sign-extended from the width)
				if (s <= 0 || s > static_cast<int64_t>((uint64_t {1} << (bits - 1)) - 1) || maxInLoop > typeMax - s ||
				    !onlyThrough(edges, header, trueBlock, f.blockOf[arg])) {
					continue; // extended on its edge as well
				}
				counts = true;
				f.extended[arg] = mode;
			}
			if (counts) {
				f.extended[x] = mode;
				++wideCounters_;
			}
		}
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
			sign ? cc.movsx(dst.r64(), src.r8()) : cc.movzx(dst.r32(), src.r8());
			break;
		case 16:
			sign ? cc.movsx(dst.r64(), src.r16()) : cc.movzx(dst.r32(), src.r16());
			break;
		default:
			sign ? cc.movsxd(dst.r64(), src.r32()) : cc.mov(dst.r32(), src.r32());
			break;
		}
	}

	/// The types of the adds and multiplications that an address computes: 64-bit ones, and 32-bit ones as far as they
	/// are values and not addresses (the upper half of the sum is garbage, as it is allowed to be).
	static bool isScalable(TypeId t) {
		return t == TypeId::I64 || t == TypeId::I32;
	}

	/// Whether `scaledOf` can match, for a cheap way out.
	bool mayScale(Ref r) const {
		if (!nir::isValueRef(r)) {
			return false;
		}
		const auto& inst = f_->insts[r];
		if (!isScalable(static_cast<TypeId>(inst.type))) {
			return false;
		}
		const auto isScale = [&](Ref k) {
			return nir::isConstRef(k) && addressScaleShift(m_.consts.record(k).bits).has_value();
		};
		const auto op = static_cast<N>(inst.op);
		return op == N::Shl || (op == N::Mul && (isScale(inst.b) || isScale(inst.a)));
	}

	std::optional<std::pair<Ref, uint32_t>> scaledOf(Ref candidate) {
		if (!nir::isValueRef(candidate)) {
			return std::nullopt;
		}
		const auto& c = F().insts[candidate];
		if (!isScalable(static_cast<TypeId>(c.type)) ||
		    (static_cast<N>(c.op) != N::Mul && static_cast<N>(c.op) != N::Shl)) {
			return std::nullopt;
		}
		if (static_cast<N>(c.op) == N::Mul) {
			for (int side = 0; side < 2; ++side) {
				const Ref x = side == 0 ? c.a : c.b, k = side == 0 ? c.b : c.a;
				const auto value = constOf(k);
				if (!value.has_value() || constOf(x).has_value()) {
					continue;
				}
				if (const auto shift = addressScaleShift(*value)) {
					return std::make_pair(x, *shift);
				}
			}
		} else if (static_cast<N>(c.op) == N::Shl) {
			const auto count = constOf(c.b);
			if (count.has_value() && *count <= 3 && !constOf(c.a).has_value()) {
				return std::make_pair(c.a, static_cast<uint32_t>(*count));
			}
		}
		return std::nullopt;
	}

	/// Structural match of the add `id` as an x86 address; nullopt when it is not a pointer or 64-bit add that fits.
	std::optional<AddressParts> matchAddress(uint32_t id) {
		if (!addressFusion_) {
			return std::nullopt;
		}
		const auto& add = F().insts[id];
		const auto type = static_cast<TypeId>(add.type);
		if (type != TypeId::Ptr && !isScalable(type)) {
			return std::nullopt;
		}
		Ref base = add.a, offset = add.b;
		if (constOf(base).has_value() && constOf(offset).has_value()) {
			return std::nullopt;
		}
		AddressParts parts;
		if (const auto disp = immFor(offset, opBitsOf(type))) {
			parts.base = base;
			parts.disp = *disp;
			// an integer add of a doubled value and a constant is one `lea [x + x + disp]`
			if (type != TypeId::Ptr) {
				if (const auto scaled = scaledOf(base); scaled.has_value() && scaled->second == 1) {
					parts.base = nir::NONE;
					parts.offset = base;
					parts.scaledInput = scaled->first;
					parts.shift = 1;
				}
			}
			return parts;
		}
		// for an integer add either side may be the scaled one
		auto scaled = scaledOf(offset);
		if (type != TypeId::Ptr && !scaled.has_value()) {
			if (const auto baseScaled = scaledOf(base)) {
				std::swap(base, offset);
				scaled = baseScaled;
			}
		}
		parts.base = base;
		parts.offset = offset;
		if (scaled.has_value()) {
			parts.scaledInput = scaled->first;
			parts.shift = scaled->second;
		}
		return parts;
	}

	bool isAddressPartDeferred(Ref r) const {
		return nir::isValueRef(r) && (f_->deferred[r] & kAddressPart) != 0;
	}
	bool isScaledIndexDeferred(Ref r) const {
		return nir::isValueRef(r) && (f_->deferred[r] & kScaledIndex) != 0;
	}

	Mem memFromParts(const AddressParts& parts) {
		if (parts.base == nir::NONE) {
			// `x * 2 + disp`: the doubling as base and index when folded, otherwise the doubled value plus the
			// displacement
			if (isScaledIndexDeferred(parts.offset)) {
				auto x = gp(parts.scaledInput);
				return x86::ptr(x, x, 0, parts.disp);
			}
			return x86::ptr(gp(parts.offset), parts.disp);
		}
		auto base = gp(parts.base);
		if (parts.offset == nir::NONE) {
			return x86::ptr(base, parts.disp);
		}
		if (parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset)) {
			return x86::ptr(base, gp(parts.scaledInput), parts.shift, parts.disp);
		}
		return x86::ptr(base, gp(parts.offset), 0, parts.disp);
	}

	/// The memory operand for the address of a load or a store.
	Mem memOperand(Ref address, uint32_t size) {
		Mem mem;
		if (isAddressPartDeferred(address)) {
			mem = memFromParts(*matchAddress(address));
			++fusedAddresses_;
		} else {
			mem = x86::ptr(gp(address));
		}
		mem.setSize(size);
		return mem;
	}

	// ---- functions --------------------------------------------------------------------------------------------

	void lowerFunction(uint32_t function) {
		Fn& fn = functionState_;
		prepare(fn, function);
		f_ = &fn;
		analyzeUses();
		analyzeCounters();
		markFusedCompares();
		markFloatSelects();
		const auto& record = m_.functions[function];
		cc.addFunc(nodes_[function]);
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->beginFunction(nodes_[function], fn.insts);
			}
		}

		fn.labels.reserve(fn.blocks.size());
		for (size_t b = 0; b < fn.blocks.size(); ++b) {
			fn.labels.push_back(cc.newLabel());
		}

		// the parameters: the arguments of the entry block, each copied out of its ABI register
		for (uint32_t k = 0; k < fn.blocks[0].argCount; ++k) {
			const auto id = fn.blocks[0].first + k;
			const auto t = static_cast<TypeId>(fn.insts[id].type);
			if (isFp(t)) {
				Xmm abi = newXmm(t);
				nodes_[function]->setArg(k, abi);
				Xmm value = defXmm(id, t);
				cc.movaps(value, abi);
			} else {
				Gp abi = cc.newInt64();
				nodes_[function]->setArg(k, abi);
				Gp value = defGp(id);
				cc.mov(value, abi);
			}
		}

		// the calls look for a pending exception in the frame of the activation, which stays the same until the
		// function returns: read once here unless there is a single such call, which the function may not even reach
		if (fn.pendingChecks > 1 || (fn.pendingChecks == 1 && fn.hasLoop)) {
			fn.exceptionFrame = emitCurrentExceptionFrame();
		}

		for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
			lowerBlock(b);
		}
		// cold code: failed checks and rare paths, after the body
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
		} while (b < f_->blocks.size() && f_->threaded[b] != 0);
		return b < f_->blocks.size() ? b : nir::NONE;
	}

	void lowerBlock(uint32_t b) {
		auto& f = F();
		f.block = b;
		if (f.threaded[b] != 0) {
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
			Xmm x = newXmm(t);
			cc.xorps(x, x);
			cc.ret(x);
		} else {
			Gp g = cc.newInt64();
			cc.xor_(g, g);
			cc.ret(g);
		}
	}

	Label exitLabel() {
		if (!F().exitLabel.isValid()) {
			F().exitLabel = cc.newLabel();
		}
		return F().exitLabel;
	}

	/// Where an exception raised at an instruction with unwind entry `unwind` continues: its landing pad, or the exit.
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
		const nir::Inst& inst = F().insts[id];
		const auto op = static_cast<N>(inst.op);
		if ((F().deferred[id] & kUpdate) != 0) {
			return op == N::Store ? lowerUpdate(inst) : void();
		}
		switch (op) {
		case N::Add:
		case N::Sub:
		case N::Mul:
			return lowerArithmetic(op, id, inst);
		case N::Div:
		case N::Rem:
			return lowerDivision(op, id, inst);
		case N::FNeg:
			return lowerFNeg(id, inst);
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
		case N::BindAddr:
		case N::DataAddr:
		case N::PtrConst:
			return; // a constant since the analysis (deferAddressConstant)
		case N::Br:
			return lowerBr(inst);
		case N::CondBr:
			return lowerCondBr(id, inst);
		case N::Ret:
			return lowerRet(inst);
		case N::Resume:
			cc.jmp(exitLabel());
			return;
		default:
			if (const BaseReg result = extensions_.operation(inst.op).lower(inst); result.isValid()) {
				F().regs[id] = result;
			}
			return;
		}
	}

	/// A value that is a constant address: nothing is emitted, each consumer takes the address as an immediate or
	/// rematerialises it.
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
			cc.movzx(g.r32(), g.r8());
			break;
		case 16:
			cc.movzx(g.r32(), g.r16());
			break;
		case 32:
			cc.mov(g.r32(), g.r32());
			break;
		default:
			break;
		}
	}

	// ---- arithmetic -------------------------------------------------------------------------------------------

	void lowerFloatBinary(N op, uint32_t id, const nir::Inst& inst) {
		if (F().fusedCompare[id] != 0) {
			return; // a side of a select that is lowered as this operation on a choice
		}
		const auto t = static_cast<TypeId>(inst.type);
		const bool single = t == TypeId::F32;
		Ref a = inst.a, b = inst.b;
		if ((op == N::Add || op == N::Mul) &&
		    (isFoldedLoad(a) || (!isFoldedLoad(b) && prefersOther(id, a, 0, b) && typeOfRef(b) == t))) {
			std::swap(a, b);
		}
		bool reused = false;
		Xmm d = destXmm(id, a, t, &reused);
		if (!reused) {
			cc.movaps(d, xmm(a));
		}
		// a constant operand is read straight from the constant pool, a loaded one from its address
		if (const auto mem = fpMemOperand(b)) {
			const Mem& operand = *mem;
			switch (op) {
			case N::Add:
				single ? cc.addss(d, operand) : cc.addsd(d, operand);
				break;
			case N::Sub:
				single ? cc.subss(d, operand) : cc.subsd(d, operand);
				break;
			case N::Mul:
				single ? cc.mulss(d, operand) : cc.mulsd(d, operand);
				break;
			default:
				single ? cc.divss(d, operand) : cc.divsd(d, operand);
				break;
			}
			return;
		}
		const Xmm r = xmm(b);
		switch (op) {
		case N::Add:
			single ? cc.addss(d, r) : cc.addsd(d, r);
			break;
		case N::Sub:
			single ? cc.subss(d, r) : cc.subsd(d, r);
			break;
		case N::Mul:
			single ? cc.mulss(d, r) : cc.mulsd(d, r);
			break;
		default:
			single ? cc.divss(d, r) : cc.divsd(d, r);
			break;
		}
	}

	void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (isFp(t)) {
			return lowerFloatBinary(op, id, inst);
		}
		const bool onlyAddress = F().addressUses[id] != 0 && F().addressUses[id] == F().useCount[id];
		if (op == N::Add && (t == TypeId::Ptr || isScalable(t)) &&
		    (onlyAddress || mayScale(inst.a) || mayScale(inst.b))) {
			const auto parts = matchAddress(id);
			if (parts.has_value() && onlyAddress) {
				// every consumer folds it into its own memory operand: nothing to emit
				F().deferred[id] |= kAddressPart;
				return;
			}
			if (parts.has_value() && ((parts->scaledInput != nir::NONE && isScaledIndexDeferred(parts->offset)) ||
			                          parts->base == nir::NONE)) {
				// a scaled index or a doubled value: one three-operand lea computes it; the register of an operand
				// that dies here takes the result. (A plain `a + b` or `a + c` takes the general path below: where an
				// operand dies the register allocator coalesces the two-address form, which a lea would not.)
				// (A folded scaled index is read again by every add that folds it, so its input dies here only when
				// this add is the index's sole consumer.)
				const bool foldsIndex = parts->scaledInput != nir::NONE && isScaledIndexDeferred(parts->offset);
				Ref dying = nir::NONE;
				for (const Ref candidate : {parts->base, foldsIndex ? parts->scaledInput : parts->offset}) {
					if (foldsIndex && candidate == parts->scaledInput && F().useCount[parts->offset] != 1) {
						continue;
					}
					if (dying == nir::NONE && canReuse(candidate)) {
						dying = candidate;
					}
				}
				const Mem mem = memFromParts(*parts);
				Gp d = destGp(id, dying);
				cc.lea(d, mem);
				if (parts->offset == nir::NONE) {
					++foldedImmediates_;
				}
				return;
			}
		}
		if (op == N::Mul || op == N::Shl) {
			// a scaled address index every consumer folds into its address
			if (addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
				F().deferred[id] |= kScaledIndex;
				return;
			}
		}
		// the operation runs on the whole register, whatever the width: the bits above it are never read, and a
		// 64-bit `add` of a loop counter is measurably faster than the 32-bit one (main's lowering never used it);
		// immediates are those of the type's width
		const unsigned ow = 64, iw = opBitsOf(t);
		if ((op == N::Add || op == N::Sub) && iw >= 8 && lowerAddChain(op, id, inst, t, iw)) {
			return;
		}
		Ref a = inst.a, b = inst.b;
		const bool commutative = op != N::Sub;
		if (commutative && !constOf(b).has_value() && (constOf(a).has_value() || isFoldedLoad(a))) {
			std::swap(a, b);
		}
		if (op == N::Mul) {
			if (const auto imm = immFor(b, iw)) {
				return lowerMulImmediate(id, a, *imm, ow);
			}
		}
		if (isFoldedLoad(b)) {
			// `op d, [mem]`, at the width of the load
			bool reused = false;
			Gp d = destGp(id, a, &reused);
			if (!reused) {
				cc.mov(d, gp(a));
			}
			const auto dv = view(d, iw);
			const auto mem = takeLoad(b);
			op == N::Add ? cc.add(dv, mem) : op == N::Sub ? cc.sub(dv, mem) : cc.imul(dv, mem);
			return;
		}
		const bool stays =
		    !canReuse(a) && nir::isValueRef(a) && livesOn(a, ((F().lastUse[id] >> (a == inst.a ? 0 : 1)) & 1) != 0);
		const bool swapped = stays && commutative && canReuse(b);
		if (swapped) {
			std::swap(a, b);
		}
		// an operand that stays alive cannot take the result: `a + b` and `a + c` are one `lea`, which saves the copy
		// that `mov d, a; add d, b` needs (for the sum of two 32-bit values the upper half is garbage anyway)
		// (an operand that dies here stays two-address: the register allocator coalesces `mov d, a; add d, b` into one
		// `add` when a is dead afterwards, as in `s = s + v` of a loop, which a `lea` would not)
		if (stays && !swapped && op != N::Mul && !constOf(a).has_value()) {
			const auto imm = immFor(b, iw);
			const int64_t disp = imm.has_value() ? (op == N::Sub ? -static_cast<int64_t>(*imm) : *imm) : 0;
			if (disp >= INT32_MIN && disp <= INT32_MAX && (imm.has_value() || op == N::Add)) {
				Gp av = gp(a);
				const Mem mem = imm.has_value() ? x86::ptr(av, static_cast<int32_t>(disp)) : x86::ptr(av, gp(b));
				Gp d = defGp(id);
				cc.lea(d, mem);
				if (imm.has_value()) {
					++foldedImmediates_;
				}
				narrowResult(d, t);
				return;
			}
		}
		bool reused = false;
		Gp d = destGp(id, a, &reused);
		if (!reused) {
			cc.mov(d, gp(a));
		}
		const auto dv = view(d, ow);
		if (const auto imm = immFor(b, iw)) {
			op == N::Add ? cc.add(dv, *imm) : op == N::Sub ? cc.sub(dv, *imm) : cc.imul(dv, dv, *imm);
			++foldedImmediates_;
		} else {
			const auto bv = view(gp(b), ow);
			op == N::Add ? cc.add(dv, bv) : op == N::Sub ? cc.sub(dv, bv) : cc.imul(dv, bv);
		}
		narrowResult(d, t);
	}

	/// `x + c1 + c2` of a narrow integer is `x + (c1 + c2)`: the sum wraps at the type's width, and the bits above it
	/// are never read. An add of a constant whose only user is another add of a constant in the same block is deferred
	/// (kFoldedAdd); the user adds the whole chain's constant to the chain's root in one instruction. An intermediate
	/// with other users is emitted as usual and not folded.
	bool lowerAddChain(N op, uint32_t id, const nir::Inst& inst, TypeId t, unsigned iw) {
		const auto imm = immFor(inst.b, iw);
		if (!imm.has_value() || !nir::isValueRef(inst.a) || constOf(inst.a).has_value()) {
			return false;
		}
		int64_t total = op == N::Sub ? -static_cast<int64_t>(*imm) : *imm;
		Ref root = inst.a;
		if ((F().deferred[root] & kFoldedAdd) != 0) {
			total += static_cast<int64_t>(F().constBits[root]);
			root = F().foldRoot[root];
		}
		if (iw < 64) {
			total = iw == 32   ? static_cast<int32_t>(total)
			        : iw == 16 ? static_cast<int16_t>(total)
			                   : static_cast<int8_t>(total);
		}
		const uint32_t user = F().soleUser[id];
		if (user != nir::NONE && F().blockOf[user] == F().blockOf[id]) {
			const auto& u = F().insts[user];
			const auto uop = static_cast<N>(u.op);
			const auto userImm = (uop == N::Add || uop == N::Sub) && u.a == id && u.b != id && u.type == inst.type
			                         ? immFor(u.b, iw)
			                         : std::nullopt;
			// at 64 bits the whole chain must stay a 32-bit displacement, and the user must not fold into an address
			const int64_t sum =
			    userImm.has_value() ? total + (uop == N::Sub ? -static_cast<int64_t>(*userImm) : *userImm) : 0;
			const bool fits =
			    iw < 64 || (total >= INT32_MIN && total <= INT32_MAX && sum >= INT32_MIN && sum <= INT32_MAX &&
			                !(addressFusion_ && F().useCount[user] > 0 && F().addressUses[user] == F().useCount[user]));
			if (userImm.has_value() && fits) {
				F().deferred[id] |= kFoldedAdd;
				F().constBits[id] = static_cast<uint64_t>(total);
				F().foldRoot[id] = root;
				return true;
			}
		}
		if (root == inst.a) {
			return false; // no chain: the general path
		}
		Gp d;
		if (canReuse(root)) {
			d = destGp(id, root);
			cc.add(view(d, 64), static_cast<int32_t>(total));
		} else {
			d = defGp(id);
			cc.lea(d, x86::ptr(gp(root), static_cast<int32_t>(total)));
		}
		++foldedImmediates_;
		narrowResult(d, t);
		return true;
	}

	void lowerMulImmediate(uint32_t id, Ref a, int32_t imm, unsigned ow) {
		const auto t = static_cast<TypeId>(F().insts[id].type);
		Gp src = gp(a);
		Gp d = destGp(id, a);
		// strength-reduce the 3-cycle imul: a power of two is a shift, and 3/5/9 are one lea (the low bits agree)
		if (imm > 1 && (imm & (imm - 1)) == 0) {
			cc.mov(d, src);
			cc.shl(view(d, ow), static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(imm))));
		} else if (imm == 3 || imm == 5 || imm == 9) {
			cc.lea(view(d, ow), x86::ptr(view(src, 64), view(src, 64),
			                             static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(imm - 1)))));
		} else {
			cc.imul(view(d, ow), view(src, ow), imm);
		}
		++foldedImmediates_;
		narrowResult(d, t);
	}

	void lowerFNeg(uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		// flip the sign bit with a mask, which is right for zero and NaN too
		bool reused = false;
		Xmm d = destXmm(id, inst.a, t, &reused);
		if (!reused) {
			cc.movaps(d, xmm(inst.a));
		}
		Xmm mask = newXmm(t);
		if (t == TypeId::F32) {
			cc.movss(mask, floatConst(0x80000000u, t));
			cc.xorps(d, mask);
		} else {
			cc.movsd(mask, floatConst(0x8000000000000000ULL, t));
			cc.xorpd(d, mask);
		}
	}

	void lowerBitwise(N op, uint32_t id, const nir::Inst& inst) {
		if (const auto fused = F().fusedCompare[id]; fused != 0) {
			if (fused == kRotate) {
				lowerRotation(id, inst);
			} else if ((fused & kNotEmitted) == 0) {
				materialiseCondition(id);
			}
			return;
		}
		const auto t = static_cast<TypeId>(inst.type);
		const unsigned ow = 64, iw = opBitsOf(t);
		Ref a = inst.a, b = inst.b;
		if (!constOf(b).has_value() &&
		    (constOf(a).has_value() || isFoldedLoad(a) || (!isFoldedLoad(b) && prefersOther(id, a, 0, b)))) {
			std::swap(a, b);
		}
		bool reused = false;
		Gp d = destGp(id, a, &reused);
		if (!reused) {
			cc.mov(d, gp(a));
		}
		const auto dv = view(d, ow);
		const bool isAnd = op == N::And || op == N::BAnd;
		const bool isOr = op == N::Or || op == N::BOr;
		if (const auto imm = immFor(b, iw)) {
			isAnd ? cc.and_(dv, *imm) : isOr ? cc.or_(dv, *imm) : cc.xor_(dv, *imm);
			++foldedImmediates_;
			if (const unsigned bits = bitsOf(t); isAnd && bits < 64 && *imm >= 0 && (*imm >> (bits - 1)) == 0) {
				// the bits above the mask are gone, the sign bit among them
				F().extended[id] = kSignExtended | kZeroExtended;
			}
		} else if (isFoldedLoad(b)) {
			const auto dl = view(d, iw);
			const auto mem = takeLoad(b);
			isAnd ? cc.and_(dl, mem) : isOr ? cc.or_(dl, mem) : cc.xor_(dl, mem);
		} else {
			const auto bv = view(gp(b), ow);
			isAnd ? cc.and_(dv, bv) : isOr ? cc.or_(dv, bv) : cc.xor_(dv, bv);
		}
	}

	/// The rotation that `id` and its two shifts are (markRotation).
	void lowerRotation(uint32_t id, const nir::Inst& inst) {
		auto& f = F();
		const auto& shift = f.insts[inst.a];
		const Ref x = shift.a;
		const unsigned bits = bitsOf(static_cast<TypeId>(inst.type));
		const auto amount = static_cast<uint32_t>(*constOf(shift.b) & (bits - 1));
		const uint32_t left = static_cast<N>(shift.op) == N::Shl ? amount : bits - amount;
		++rotations_;
		// the two shifts are the only users of x: its register takes the result, as in `canReuse`
		const bool dies = nir::isValueRef(x) && f.useCount[x] == 2 && f.deferred[x] == 0 && f.blockOf[x] == f.block &&
		                  f.regs[x].isValid() && !(f.inlined && f.insts[x].op == static_cast<uint16_t>(N::BlockArg));
		if (dies) {
			f.regs[id] = f.regs[x];
			cc.rol(view(f.regs[id].as<Gp>(), bits), left);
			return;
		}
		const Gp source = gp(x);
		const Gp d = defGp(id);
		if (bmi2_) {
			cc.rorx(view(d, bits), view(source, bits), bits - left);
		} else {
			cc.mov(d, source);
			cc.rol(view(d, bits), left);
		}
	}

	void lowerNot(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		const unsigned ow = 64;
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d, gp(inst.a));
		}
		if (op == N::Not) {
			// logical not of a bool: flips the low bit
			cc.xor_(view(d, 32), 1);
		} else {
			cc.not_(view(d, ow));
			narrowResult(d, t);
		}
	}

	// ---- shifts -----------------------------------------------------------------------------------------------

	void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (F().fusedCompare[id] != 0) {
			return; // part of a rotation or a bit test
		}
		const unsigned bits = bitsOf(t);
		const unsigned ow = opBitsOf(t);
		if (op == N::Shl && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
			F().deferred[id] |= kScaledIndex;
			return;
		}
		const bool isLeft = op == N::Shl;
		const bool isUnsigned = !isLeft && (inst.flags & 1) != 0;
		// a right shift pulls the bits above the width down, so the value is extended to the width of the shift first
		const auto count = constOf(inst.b);
		const bool threeOperands = bmi2_ && !count.has_value();
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		Gp source = d;
		if (!isLeft && bits < 32) {
			const auto src = gp(inst.a);
			if (isUnsigned) {
				bits == 8 ? cc.movzx(d.r32(), src.r8()) : cc.movzx(d.r32(), src.r16());
			} else {
				bits == 8 ? cc.movsx(d.r32(), src.r8()) : cc.movsx(d.r32(), src.r16());
			}
		} else if (threeOperands) {
			source = gp(inst.a);
		} else if (!reused) {
			cc.mov(d, gp(inst.a));
		}
		const auto dv = view(d, ow);
		if (count.has_value()) {
			// the amount is taken modulo the width (D10)
			const auto amount = static_cast<uint32_t>(*count & (bits - 1));
			if (amount != 0) {
				isLeft ? cc.shl(dv, amount) : isUnsigned ? cc.shr(dv, amount) : cc.sar(dv, amount);
				++foldedImmediates_;
				if (isUnsigned && bits < 64) {
					F().extended[id] = kSignExtended | kZeroExtended; // (a zero came in at the top)
				}
			}
		} else {
			Gp amount = gp(inst.b);
			if (bits < 32) {
				// the hardware masks the count modulo 32 for these registers, not modulo the width
				Gp masked = cc.newInt32();
				cc.mov(masked, view(amount, 32));
				cc.and_(masked, bits - 1);
				amount = masked.r64();
			}
			// x86 masks the count of 32- and 64-bit shifts by itself (mod 32, mod 64), as the width of the value
			if (threeOperands) {
				// any register holds the amount: a shift by cl moves whatever is in rcx away, and takes two cycles
				const auto sv = view(source, ow), av = view(amount, ow);
				isLeft ? cc.shlx(dv, sv, av) : isUnsigned ? cc.shrx(dv, sv, av) : cc.sarx(dv, sv, av);
				if (isLeft) {
					narrowResult(d, t);
				}
				return;
			}
			isLeft ? cc.shl(dv, amount.r8()) : isUnsigned ? cc.shr(dv, amount.r8()) : cc.sar(dv, amount.r8());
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
				return lowerFloatBinary(N::Div, id, inst);
			}
			// float rem is fmod, a call of a runtime helper
			Xmm d = defXmm(id, t);
			FuncSignature sig;
			sig.setRet(asmjitType(nir::makeTypeWord(t)));
			sig.addArg(asmjitType(nir::makeTypeWord(t)));
			sig.addArg(asmjitType(nir::makeTypeWord(t)));
			Xmm a = xmm(inst.a), b = xmm(inst.b);
			InvokeNode* node = nullptr;
			void* helper = t == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
			                                : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64);
			cc.invoke(&node, reinterpret_cast<uint64_t>(helper), sig);
			node->setArg(0, a);
			node->setArg(1, b);
			node->setRet(0, d);
			return;
		}
		const bool isUnsigned = (inst.flags & 1) != 0;
		const bool checked = (inst.flags & 2) != 0;
		const unsigned bits = bitsOf(t);
		const unsigned ow = opBitsOf(t);
		const bool isDiv = op == N::Div;
		if (constantDivision_) {
			if (const auto c = constOf(inst.b); c.has_value() && !constOf(inst.a).has_value()) {
				const uint64_t divisor = extendBits(*c, bits, !isUnsigned);
				// 0 and -1 may throw, or are not reached
				if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
					++constantDivisions_;
					return lowerConstantDivision(isDiv, id, inst, t, isUnsigned, divisor);
				}
			}
		}
		Gp left = gp(inst.a), right = gp(inst.b);
		if (checked) {
			// the divisor is zero, or the signed minimum is divided by -1: a compare and a branch to a cold block that
			// throws (13 §5.10)
			Label cold = cc.newLabel();
			cc.test(view(right, bits), view(right, bits));
			cc.jz(cold);
			if (!isUnsigned) {
				Label ok = cc.newLabel();
				cc.cmp(view(right, bits), -1);
				cc.jne(ok);
				// a - 1 overflows exactly for the minimum of the type
				cc.cmp(view(left, bits), 1);
				cc.jo(cold);
				cc.bind(ok);
			}
			const auto target = unwindLabel(inst.c);
			F().cold.push_back([this, cold, target]() {
				cc.bind(cold);
				emitThrowArith();
				cc.jmp(target);
			});
		}
		// the division works on 32 or 64 bits: narrower operands are extended first
		Gp quot = cc.newInt64(), rem = cc.newInt64();
		Gp divisor = right;
		if (bits < 32) {
			Gp extended = cc.newInt64();
			if (isUnsigned) {
				bits == 8 ? cc.movzx(quot.r32(), left.r8()) : cc.movzx(quot.r32(), left.r16());
				bits == 8 ? cc.movzx(extended.r32(), right.r8()) : cc.movzx(extended.r32(), right.r16());
			} else {
				bits == 8 ? cc.movsx(quot.r32(), left.r8()) : cc.movsx(quot.r32(), left.r16());
				bits == 8 ? cc.movsx(extended.r32(), right.r8()) : cc.movsx(extended.r32(), right.r16());
			}
			divisor = extended;
		} else {
			cc.mov(quot, left);
		}
		if (isUnsigned) {
			cc.xor_(rem.r32(), rem.r32());
			cc.div(view(rem, ow), view(quot, ow), view(divisor, ow));
		} else if (ow == 32) {
			cc.cdq(rem.r32(), quot.r32());
			cc.idiv(rem.r32(), quot.r32(), divisor.r32());
		} else {
			cc.cqo(rem.r64(), quot.r64());
			cc.idiv(rem.r64(), quot.r64(), divisor.r64());
		}
		F().regs[id] = isDiv ? quot : rem;
		narrowResult(F().regs[id].as<Gp>(), t);
	}

	/// `d op= bits` for a 64-bit `add`, `and`, ... of any constant.
	template <class F64>
	void withImmediate(uint64_t bits, F64&& emit) {
		const auto value = static_cast<int64_t>(bits);
		if (value >= INT32_MIN && value <= INT32_MAX) {
			emit(Imm(value));
		} else {
			emit(gpConst(bits));
		}
	}

	/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
	/// (ConstantDivision.hpp). All of it runs on 64-bit registers with the dividend extended.
	void lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, TypeId t, bool isUnsigned,
	                           uint64_t divisor) {
		const unsigned bits = bitsOf(t);
		const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
		const uint64_t magnitude = negative ? 0 - divisor : divisor;
		const bool powerOfTwo = std::has_single_bit(magnitude);
		const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
		if (bits < 64) {
			F().extended[id] = isUnsigned ? kZeroExtended : kSignExtended;
		}
		const Gp left = gp(inst.a);
		Gp result = cc.newInt64();
		if (powerOfTwo && isUnsigned && !isDiv) {
			// the bits above the width are garbage in the dividend, and gone after the mask
			cc.mov(result, left);
			withImmediate(magnitude - 1, [&](const auto& mask) { cc.and_(result, mask); });
			F().regs[id] = result;
			return;
		}
		Gp x = left;
		if (bits < 64) {
			x = cc.newInt64();
			emitExtend(x, left, t, !isUnsigned);
		}
		if (powerOfTwo) {
			if (isUnsigned) {
				cc.mov(result, x);
				if (log != 0) {
					cc.shr(result, log);
				}
			} else if (log == 0) {
				isDiv ? cc.mov(result, x) : cc.xor_(result.r32(), result.r32());
			} else {
				// round toward zero: a negative dividend is moved up by divisor - 1 first
				cc.mov(result, x);
				if (log > 1) {
					cc.sar(result, 63);
				}
				cc.shr(result, 64 - log);
				cc.add(result, x);
				if (isDiv) {
					cc.sar(result, log);
				} else {
					withImmediate(~(magnitude - 1), [&](const auto& mask) { cc.and_(result, mask); });
				}
			}
			if (isDiv && negative) {
				cc.neg(result);
			}
			if (!isDiv && !isUnsigned && log != 0) {
				Gp remainder = cc.newInt64();
				cc.mov(remainder, x);
				cc.sub(remainder, result);
				result = remainder;
			}
			F().regs[id] = result;
			return;
		}
		// the quotient by the magnitude, still rounded down for a negative dividend
		const auto narrow =
		    bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
		if (narrow.fits) {
			if (narrow.multiplier <= INT32_MAX) {
				cc.imul(result, x, Imm(static_cast<int64_t>(narrow.multiplier)));
			} else {
				cc.mov(result, Imm(static_cast<int64_t>(narrow.multiplier)));
				cc.imul(result, x);
			}
			isUnsigned ? cc.shr(result, narrow.shift) : cc.sar(result, narrow.shift);
		} else {
			// a 32-bit value is far below the precision of the 64-bit reciprocal: its product needs no correction
			const auto wide = bits < 64    ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
			                  : isUnsigned ? unsignedMagic(magnitude)
			                               : signedMagic(magnitude);
			Gp low = cc.newInt64();
			cc.mov(low, Imm(static_cast<int64_t>(wide.multiplier)));
			isUnsigned ? cc.mul(result, low, x) : cc.imul(result, low, x);
			unsigned shift = wide.shift;
			if (wide.add && isUnsigned) {
				Gp half = cc.newInt64();
				cc.mov(half, x);
				cc.sub(half, result);
				cc.shr(half, 1);
				cc.add(result, half);
				--shift;
			} else if (wide.add) {
				cc.add(result, x);
			}
			if (shift != 0) {
				isUnsigned ? cc.shr(result, shift) : cc.sar(result, shift);
			}
		}
		if (!isUnsigned) {
			Gp sign = cc.newInt64();
			cc.mov(sign, x);
			cc.shr(sign, 63);
			cc.add(result, sign);
		}
		if (isDiv) {
			if (negative) {
				cc.neg(result);
			}
		} else {
			// x - quotient * |d|, whatever the sign of the divisor
			withImmediate(magnitude, [&](const auto& factor) {
				if constexpr (std::is_same_v<std::decay_t<decltype(factor)>, Imm>) {
					cc.imul(result, result, factor);
				} else {
					cc.imul(result, factor);
				}
			});
			Gp remainder = cc.newInt64();
			cc.mov(remainder, x);
			cc.sub(remainder, result);
			result = remainder;
		}
		F().regs[id] = result;
	}

	/// The call of `nautilus_rt_throw_arith` through its capture thunk, which stores the exception for the pad.
	void emitThrowArith() {
		FuncSignature sig;
		sig.setRet(::asmjit::TypeId::kVoid);
		sig.addArg(::asmjit::TypeId::kUIntPtr);
		Gp target = cc.newIntPtr();
		cc.mov(target, reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()));
		InvokeNode* node = nullptr;
		cc.invoke(&node, reinterpret_cast<uint64_t>(nirbackend::throwArithThunk()), sig);
		node->setArg(0, target);
	}

	// ---- compare and select -----------------------------------------------------------------------------------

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

	static CondCode integerCondition(unsigned predicate, bool isUnsigned) {
		switch (predicate) {
		case 0:
			return CondCode::kEqual;
		case 1:
			return CondCode::kNotEqual;
		case 2:
			return isUnsigned ? CondCode::kUnsignedLT : CondCode::kSignedLT;
		case 3:
			return isUnsigned ? CondCode::kUnsignedLE : CondCode::kSignedLE;
		case 4:
			return isUnsigned ? CondCode::kUnsignedGT : CondCode::kSignedGT;
		case 5:
			return isUnsigned ? CondCode::kUnsignedGE : CondCode::kSignedGE;
		default:
			throw RuntimeException("asmjit: an invalid compare predicate");
		}
	}

	/// Whether a branch or a cmov can take the compare from the flags: one condition decides it. An equality of floats
	/// needs the parity flag as well.
	bool isOneCondition(const nir::Inst& cmp) const {
		const unsigned predicate = cmp.flags & 7;
		return !isFp(typeOfRef(cmp.a)) || (predicate >= 2 && predicate <= 5);
	}

	/// The flag-setting half of condition `id`, a compare that satisfies `isOneCondition` or an `and` / `or` of bools;
	/// returns the condition under which it holds.
	CondCode emitFlags(uint32_t id) {
		const nir::Inst& cmp = F().insts[id];
		if (static_cast<N>(cmp.op) != N::Cmp) {
			return emitLogicalFlags(id, cmp);
		}
		const auto type = typeOfRef(cmp.a);
		if (!isFp(type)) {
			return emitIntegerCompare(cmp);
		}
		// ucomis sets ZF, PF and CF for an unordered result: `lt` and `le` compare with the operands swapped and read
		// "above", which is false when unordered (and its negation, "below or equal", true)
		const unsigned predicate = cmp.flags & 7;
		const bool swapped = predicate <= 3;
		emitUcomis(swapped ? cmp.b : cmp.a, swapped ? cmp.a : cmp.b, type == TypeId::F32);
		return predicate == 2 || predicate == 4 ? CondCode::kUnsignedGT : CondCode::kUnsignedGE;
	}

	/// The flags of an operand of a split condition: of its compare, or of a test of the bool.
	CondCode emitOperandFlags(Ref r) {
		if (nir::isValueRef(r) && F().fusedCompare[r] == kNotEmitted) {
			return emitFlags(r);
		}
		const Gp value = gp(r);
		cc.test(value.r8(), value.r8());
		return CondCode::kNotZero;
	}

	/// The first jump of the split condition `id`, to `decided` if its left operand decides it, and the flags of the
	/// right one.
	CondCode emitSplitCondition(uint32_t id, const Label& decided) {
		const auto& inst = F().insts[id];
		const bool isAnd = static_cast<N>(inst.op) == N::And;
		const auto jump = [&](Ref left) {
			const auto cond = emitOperandFlags(left);
			cc.j(isAnd ? negateCond(cond) : cond, decided);
		};
		if ((F().fusedCompare[id] & kRangeCheck) == 0) {
			jump(inst.a);
			return emitOperandFlags(inst.b);
		}
		const auto& range = rangeCheckOf(id);
		if (range.left != nir::NONE) {
			jump(range.left);
		}
		return emitRangeCheck(range);
	}

	const RangeCheck& rangeCheckOf(uint32_t id) const {
		return *std::lower_bound(f_->ranges.begin(), f_->ranges.end(), id,
		                         [](const RangeCheck& r, uint32_t i) { return r.id < i; });
	}

	CondCode emitLogicalFlags(uint32_t id, const nir::Inst& inst) {
		const bool isAnd = static_cast<N>(inst.op) == N::And;
		Ref left = inst.a;
		Gp right;
		if ((F().fusedCompare[id] & kRangeCheck) != 0) {
			const auto& range = rangeCheckOf(id);
			if (range.left == nir::NONE) {
				return emitRangeCheck(range);
			}
			left = range.left;
			right = cc.newInt64();
			cc.xor_(right.r32(), right.r32());
			cc.set(emitRangeCheck(range), right.r8());
		} else {
			right = gp(inst.b);
		}
		if (isAnd) {
			cc.test(gp(left).r8(), right.r8());
			return CondCode::kNotZero;
		}
		Gp either = cc.newInt64();
		cc.mov(either, gp(left));
		cc.or_(either.r8(), right.r8());
		return CondCode::kNotZero;
	}

	CondCode emitRangeCheck(const RangeCheck& range) {
		++rangeChecks_;
		const unsigned bits = bitsOf(typeOfRef(range.x));
		Gp x = gp(range.x);
		if (range.lo != 0) {
			Gp moved = cc.newInt64();
			cc.lea(moved, x86::ptr(x, static_cast<int32_t>(0 - range.lo)));
			x = moved;
		}
		cc.cmp(view(x, bits), bits == 8 ? static_cast<int8_t>(range.span) : static_cast<int32_t>(range.span));
		return range.negated ? CondCode::kUnsignedGT : CondCode::kUnsignedLE;
	}

	/// The bound that compare `ref`, of a value and a constant, sets: `value` is at least (`isLower`) or at most
	/// `bound`. For an `or` the bound of the negated compare.
	struct Bound {
		Ref x;
		bool isLower, isUnsigned;
		int64_t bound;
	};
	std::optional<Bound> boundOf(uint32_t block, Ref ref, bool negate) const {
		const auto& f = *f_;
		if (!nir::isValueRef(ref) || f.useCount[ref] != 1 || f.blockOf[ref] != block ||
		    static_cast<N>(f.insts[ref].op) != N::Cmp) {
			return std::nullopt;
		}
		const auto& cmp = f.insts[ref];
		const auto type = typeOfRef(cmp.a);
		if (type != TypeId::I8 && type != TypeId::I16 && type != TypeId::I32 && type != TypeId::I64) {
			return std::nullopt;
		}
		unsigned predicate = cmp.flags & 7;
		Ref x = cmp.a;
		auto c = constOf(cmp.b);
		if (!c.has_value()) {
			x = cmp.b;
			c = constOf(cmp.a);
			predicate = swapPredicate(predicate);
		}
		if (!c.has_value() || constOf(x).has_value() || predicate < 2 || predicate > 5) {
			return std::nullopt;
		}
		const bool isUnsigned = (cmp.flags & 8) != 0;
		const unsigned bits = bitsOf(type);
		if (negate) {
			predicate = 7 - predicate; // lt <-> ge, le <-> gt
		}
		// 64-bit unsigned constants above the signed maximum do not fit anyway; `c - 1` and `c + 1` must not wrap
		const auto value = static_cast<int64_t>(extendBits(*c, bits, !isUnsigned));
		if (value == INT64_MIN || value == INT64_MAX || (isUnsigned && value < 0)) {
			return std::nullopt;
		}
		return Bound {x, predicate >= 4, isUnsigned, value + (predicate == 4 ? 1 : predicate == 2 ? -1 : 0)};
	}

	/// Whether the compares `a` and `b`, joined by an `and` (`or`), are one range check of the same value.
	std::optional<RangeCheck> rangeOf(uint32_t id, Ref a, Ref b, bool isOr) const {
		const uint32_t block = f_->blockOf[id];
		auto lower = boundOf(block, a, isOr);
		if (!lower.has_value()) {
			return std::nullopt;
		}
		auto upper = boundOf(block, b, isOr);
		if (!upper.has_value() || lower->x != upper->x || lower->isLower == upper->isLower ||
		    lower->isUnsigned != upper->isUnsigned) {
			return std::nullopt;
		}
		if (!lower->isLower) {
			std::swap(lower, upper);
		}
		const unsigned bits = bitsOf(typeOfRef(lower->x));
		const int64_t lo = lower->bound, hi = upper->bound;
		// (an empty range, or bounds outside of the type)
		if (lo > hi ||
		    lo < (lower->isUnsigned ? 0
		          : bits == 64      ? INT64_MIN
		                            : -(int64_t {1} << (bits - 1))) ||
		    (bits < 64 && hi >= int64_t {1} << (lower->isUnsigned ? bits : bits - 1))) {
			return std::nullopt;
		}
		const uint64_t span = static_cast<uint64_t>(hi) - static_cast<uint64_t>(lo);
		// immediates: the displacement of a `lea`, `-lo`, and the operand of a compare of the width (a 16-bit one
		// stalls the decoder)
		if (lo < -int64_t {INT32_MAX} || lo > -int64_t {INT32_MIN} ||
		    span > (bits == 16   ? 127
		            : bits == 64 ? INT32_MAX
		                         : UINT32_MAX)) {
			return std::nullopt;
		}
		return RangeCheck {id, lower->x, nir::NONE, static_cast<uint64_t>(lo), span, isOr};
	}

	/// Finds the range check in an `and` or `or` of bools: its two operands, or the right one and the end of the chain
	/// on the left, as `a && x >= 1 && x < 5` groups them.
	void findRangeCheck(uint32_t id) {
		auto& f = F();
		const auto& inst = f.insts[id];
		const bool isOr = static_cast<N>(inst.op) == N::Or;
		if (auto range = rangeOf(id, inst.a, inst.b, isOr)) {
			f.fusedCompare[inst.a] = f.fusedCompare[inst.b] = kNotEmitted;
			f.fusedCompare[id] = kRangeCheck;
			f.ranges.push_back(*range);
			return;
		}
		if (!nir::isValueRef(inst.a) || f.insts[inst.a].op != inst.op || f.useCount[inst.a] != 1 ||
		    f.blockOf[inst.a] != f.blockOf[id] || f.fusedCompare[inst.a] != 0) {
			return;
		}
		const auto& rest = f.insts[inst.a];
		if (auto range = rangeOf(id, rest.b, inst.b, isOr)) {
			f.fusedCompare[rest.b] = f.fusedCompare[inst.b] = f.fusedCompare[inst.a] = kNotEmitted;
			f.fusedCompare[id] = kRangeCheck;
			range->left = rest.a;
			f.ranges.push_back(*range);
		}
	}

	/// The bool of condition `id` in a register.
	void materialiseCondition(uint32_t id) {
		// `setcc` writes the low byte only: on a register that is not zeroed first it depends on the old value,
		// which the register allocator then keeps alive (around a loop, with a spill and a reload)
		Gp d = cc.newInt64();
		cc.xor_(d.r32(), d.r32());
		cc.set(emitFlags(id), d.r8());
		F().regs[id] = d;
	}

	void emitUcomis(Ref left, Ref right, bool single) {
		const Xmm l = xmm(left);
		if (const auto mem = fpMemOperand(right)) {
			single ? cc.ucomiss(l, *mem) : cc.ucomisd(l, *mem);
		} else {
			ucomis(single, l, xmm(right));
		}
	}

	/// Marks `(x & m) != 0`, `== 0` and, for a single bit, `== m`: the compare emits the `and` as a `test`, which
	/// writes no register. If the mask picks one bit by a shift, `(x >> n) & 1` or `x & (1 << n)`, the shift goes too.
	void markBitTest(uint32_t id) {
		auto& f = F();
		const auto& cmp = f.insts[id];
		const auto t = typeOfRef(cmp.a);
		if (!branchFusion_ || !constFolding_ || (cmp.flags & 7) > 1 || t == TypeId::Bool || t == TypeId::Ptr ||
		    isFp(t) || nir::isExtension(t)) {
			return;
		}
		const unsigned bits = bitsOf(t);
		const uint64_t all = extendBits(~uint64_t {0}, bits, false);
		const Ref tested = constOf(cmp.b).has_value() ? cmp.a : cmp.b;
		const auto expected = constOf(tested == cmp.a ? cmp.b : cmp.a);
		if (!expected.has_value() || !belongsTo(tested, id) || static_cast<N>(f.insts[tested].op) != N::BAnd) {
			return;
		}
		const auto& both = f.insts[tested];
		const auto mask = constOf(both.a).has_value() ? constOf(both.a) : constOf(both.b);
		if ((*expected & all) != 0 &&
		    (!mask.has_value() || !std::has_single_bit(*mask & all) || ((*expected ^ *mask) & all) != 0)) {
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

	/// Whether `shift & other` picks bits of the shifted value that a test finds where they are: `(x >> n) & 1` and
	/// `(1 << n) & x`, whose amount the hardware takes modulo 32 or 64, and `(x >> c) & m` if no bit of `m << c` is
	/// lost.
	bool isTestedShift(const nir::Inst& shift, Ref other, unsigned bits) const {
		const auto amount = constOf(shift.b);
		if (static_cast<N>(shift.op) == N::Shl) {
			return !amount.has_value() && bits >= 32 && constOf(shift.a) == uint64_t {1};
		}
		const auto mask = constOf(other);
		if (static_cast<N>(shift.op) != N::Shr || !mask.has_value()) {
			return false;
		}
		if (!amount.has_value()) {
			return bits >= 32 && *mask == 1;
		}
		const uint64_t m = extendBits(*mask, bits, false);
		const auto count = static_cast<unsigned>(*amount & (bits - 1));
		return extendBits(m << count, bits, false) >> count == m;
	}

	/// The flags of the bit test that `both`, an `and`, is (markBitTest); returns the condition under which a bit is
	/// set.
	CondCode emitBitTest(const nir::Inst& both) {
		++bitTests_;
		const unsigned bits = bitsOf(static_cast<TypeId>(both.type));
		Ref x = both.a, m = both.b;
		if (constOf(x).has_value()) {
			std::swap(x, m);
		}
		unsigned moved = 0; // the mask belongs this many bits further up
		for (const Ref r : {both.a, both.b}) {
			if (!nir::isValueRef(r) || F().fusedCompare[r] != kNotEmitted) {
				continue;
			}
			const auto& shift = F().insts[r];
			const bool isLeft = static_cast<N>(shift.op) == N::Shl;
			if (const auto amount = constOf(shift.b)) {
				moved = static_cast<unsigned>(*amount & (bits - 1));
				x = shift.a;
				break;
			}
			const Gp value = gp(isLeft ? (r == both.a ? both.b : both.a) : shift.a);
			cc.bt(view(value, bits), view(gp(shift.b), bits));
			return CondCode::kC;
		}
		const auto c = constOf(m);
		if (!c.has_value()) {
			const Gp other = view(gp(isFoldedLoad(x) ? m : x), bits);
			if (const Ref load = isFoldedLoad(x) ? x : m; isFoldedLoad(load)) {
				cc.test(takeLoad(load), other);
			} else {
				cc.test(other, view(gp(m), bits));
			}
			return CondCode::kNotZero;
		}
		++foldedImmediates_;
		const uint64_t mask = extendBits(*c << moved, bits, false);
		const bool isSigned32 = static_cast<int64_t>(mask) >= INT32_MIN && static_cast<int64_t>(mask) < 0;
		if (isFoldedLoad(x)) { // (of a mask that is an immediate: foldsIntoTest)
			Mem mem = takeLoad(x);
			if (mask <= 0xFF) {
				mem.setSize(1);
				cc.test(mem, static_cast<int8_t>(mask));
			} else {
				cc.test(mem, static_cast<int32_t>(mask));
			}
			return CondCode::kNotZero;
		}
		const Gp value = gp(x);
		if (mask <= 0xFF) {
			cc.test(value.r8(), static_cast<int8_t>(mask));
		} else if (mask <= UINT32_MAX) {
			cc.test(value.r32(), static_cast<int32_t>(mask));
		} else if (isSigned32) {
			cc.test(value.r64(), static_cast<int32_t>(mask));
		} else if (std::has_single_bit(mask)) {
			cc.bt(value.r64(), static_cast<uint32_t>(std::countr_zero(mask)));
			return CondCode::kC;
		} else {
			cc.test(value.r64(), gpConst(mask));
		}
		return CondCode::kNotZero;
	}

	/// Whether the bit test `both` can read its operand, a load of type `t`, from memory.
	bool foldsIntoTest(const nir::Inst& both, uint32_t load, TypeId t) const {
		const auto mask = constOf(both.a == load ? both.b : both.a);
		if (!mask.has_value()) {
			return true;
		}
		const uint64_t m = extendBits(*mask, bitsOf(t), false);
		// (a 16-bit immediate stalls the decoder)
		return m <= 0xFF || (bitsOf(t) == 32) || (bitsOf(t) == 64 && m <= INT32_MAX);
	}

	/// The flag-setting half of an integer compare at its own width; returns the condition under which it holds.
	CondCode emitIntegerCompare(const nir::Inst& cmp) {
		unsigned predicate = cmp.flags & 7;
		for (const Ref r : {cmp.a, cmp.b}) {
			if (nir::isValueRef(r) && F().fusedCompare[r] == kNotEmitted &&
			    static_cast<N>(F().insts[r].op) == N::BAnd) {
				const auto expected = constOf(r == cmp.a ? cmp.b : cmp.a);
				const bool wantsZero = extendBits(*expected, bitsOf(typeOfRef(r)), false) == 0;
				const auto isSet = emitBitTest(F().insts[r]);
				return (predicate == 0) == wantsZero ? negateCond(isSet) : isSet;
			}
		}
		const auto type = typeOfRef(cmp.a);
		const bool isUnsigned = (cmp.flags & 8) != 0 || type == TypeId::Ptr;
		const unsigned bits = bitsOf(type);
		Ref l = cmp.a, r = cmp.b;
		// a constant on the left goes to the right, with the swapped predicate
		if (constOf(l).has_value() && !constOf(r).has_value()) {
			std::swap(l, r);
			predicate = swapPredicate(predicate);
		}
		if (isFoldedLoad(l) && !isFoldedLoad(r)) {
			const auto imm = immFor(r, bits);
			const auto right = imm.has_value() ? Gp() : view(gp(r), bits);
			const auto mem = takeLoad(l);
			if (imm.has_value()) {
				cc.cmp(mem, *imm);
				++foldedImmediates_;
			} else {
				cc.cmp(mem, right);
			}
			return integerCondition(predicate, isUnsigned);
		}
		const auto left = view(gp(l), bits);
		if (isFoldedLoad(r)) {
			cc.cmp(left, takeLoad(r));
			return integerCondition(predicate, isUnsigned);
		}
		if (const auto c = constOf(r); c.has_value() && constFolding_) {
			const uint64_t mask = bits == 64 ? ~uint64_t {0} : (uint64_t {1} << bits) - 1;
			if ((*c & mask) == 0) {
				// `cmp x, 0` is `test x, x`: the same flags for every condition that is read here
				cc.test(left, left);
				++foldedImmediates_;
				return integerCondition(predicate, isUnsigned);
			}
			if (const auto imm = immFor(r, bits)) {
				cc.cmp(left, *imm);
				++foldedImmediates_;
				return integerCondition(predicate, isUnsigned);
			}
		}
		cc.cmp(left, view(gp(r), bits));
		return integerCondition(predicate, isUnsigned);
	}

	/// The `condbr` that the compare `id` hands its flags to, or NONE when the compare is materialised. That is the
	/// `condbr` right after the compare, or the one that is alone in the block which the jump after the compare enters:
	/// an explicit `If` records its condition in the block before the one that branches. The compare is then emitted
	/// in that block, where its operands are still defined, because the compare dominates it.
	uint32_t fusedCondBrOf(uint32_t id) const {
		const auto& f = *f_;
		const auto& cmp = f.insts[id];
		if (!branchFusion_ || id + 1 >= f.insts.size() || f.blockOf[id + 1] != f.blockOf[id] || f.useCount[id] != 1) {
			return nir::NONE;
		}
		if (!isOneCondition(cmp)) {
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

	/// Marks the branches that emit their compare themselves; needs `f_` to be the function.
	void markFusedCompares() {
		auto& f = F();
		for (const uint32_t id : f.conditions) {
			if (static_cast<N>(f.insts[id].op) == N::Cmp) {
				markBitTest(id);
			} else if (branchFusion_) {
				findRangeCheck(id);
			}
			if (const auto branch = fusedCondBrOf(id); branch != nir::NONE) {
				f.fusedCompare[branch] = kEmitsCompare;
				f.fusedCompare[id] |= kNotEmitted;
				if (static_cast<N>(f.insts[id].op) != N::Cmp && leavesLoop(id, branch)) {
					splitCondition(id);
				}
			} else if (branchFusion_ && selectCmov_ && isOneCondition(f.insts[id])) {
				fuseSelects(id);
			}
		}
	}

	/// Whether the loop ends where one operand of the `and` (`or`) `id` alone decides the branch: `while (a && b)`.
	/// Such a branch goes the same way until the last iteration, so a jump per operand is predicted, and cheaper than
	/// bringing the operands together. (Elsewhere, on data that does not repeat, one branch is.)
	bool leavesLoop(uint32_t id, uint32_t branch) const {
		const auto& f = *f_;
		const uint32_t block = f.blockOf[branch], header = f.loopOf[block];
		if (header == 0 && f.loopEnd[0] == 0) {
			return false;
		}
		const auto& inst = f.insts[branch];
		const uint32_t* list = m_.extra.data() + inst.c;
		const auto isInside = [&](uint32_t b) {
			return b >= header && b <= f.loopEnd[header];
		};
		const bool isAnd = static_cast<N>(f.insts[id].op) == N::And;
		const uint32_t decided = isAnd ? list[2 + list[1]] : inst.b, other = isAnd ? inst.b : list[2 + list[1]];
		// (the copies of an edge with arguments follow the last jump, which only the one to the false block can share)
		return isInside(other) && !isInside(decided) && (isAnd || list[1] == 0);
	}

	/// Leaves the compares that `id` joins to the jumps of its branch.
	void splitCondition(uint32_t id) {
		auto& f = F();
		f.fusedCompare[id] |= kSplit;
		if ((f.fusedCompare[id] & kRangeCheck) != 0) {
			return;
		}
		for (const Ref r : {f.insts[id].a, f.insts[id].b}) {
			if (nir::isValueRef(r) && f.useCount[r] == 1 && f.blockOf[r] == f.blockOf[id] &&
			    static_cast<N>(f.insts[r].op) == N::Cmp && f.fusedCompare[r] == 0 && isOneCondition(f.insts[r])) {
				f.fusedCompare[r] = kNotEmitted;
			}
		}
	}

	/// Marks compare `id` as emitted by its users if they all are selects of the same block on it. Each of them repeats
	/// the compare: that costs one instruction, the materialised condition three (`setcc`, the zeroing, `test`).
	void fuseSelects(uint32_t id) {
		auto& f = F();
		const auto isUser = [&](uint32_t user) {
			const auto& u = f.insts[user];
			return static_cast<N>(u.op) == N::Select && u.a == id && u.b != id && u.c != id;
		};
		if (f.useCount[id] == 1) {
			const uint32_t user = f.soleUser[id];
			if (f.blockOf[user] == f.blockOf[id] && isUser(user)) {
				f.fusedCompare[user] = kEmitsCompare;
				f.fusedCompare[id] |= kNotEmitted;
			}
			return;
		}
		if (static_cast<N>(f.insts[id].op) != N::Cmp) {
			return; // (more than the one instruction)
		}
		constexpr uint32_t MAX_USERS = 3, MAX_DISTANCE = 16;
		if (f.useCount[id] == 0 || f.useCount[id] > MAX_USERS) {
			return;
		}
		std::array<uint32_t, MAX_USERS> users {};
		uint32_t found = 0;
		const auto& block = f.blocks[f.blockOf[id]];
		const uint32_t end = std::min(block.first + block.count, id + MAX_DISTANCE);
		for (uint32_t user = id + 1; user < end && found < f.useCount[id]; ++user) {
			if (isUser(user)) {
				users[found++] = user;
			}
		}
		if (found != f.useCount[id]) {
			return;
		}
		for (uint32_t k = 0; k < found; ++k) {
			f.fusedCompare[users[k]] = kEmitsCompare;
		}
		f.fusedCompare[id] = kNotEmitted;
	}

	void lowerCompare(uint32_t id, const nir::Inst& inst) {
		if ((F().fusedCompare[id] & kNotEmitted) != 0) {
			return; // its users emit it (a branch may be lowered before the compare)
		}
		const auto type = typeOfRef(inst.a);
		if (isOneCondition(inst)) {
			if (canReuse(inst.a) && F().regs[inst.a].isGp()) {
				const auto cond = emitFlags(id);
				Gp d = destGp(id, inst.a);
				cc.set(cond, d.r8());
				cc.movzx(d.r32(), d.r8());
				return;
			}
			return materialiseCondition(id);
		}
		// `eq` and `ne` of floats read the parity flag, set for an unordered result, on top of ZF
		Gp d = cc.newInt64(), ordered = cc.newInt64();
		cc.xor_(d.r32(), d.r32());
		cc.xor_(ordered.r32(), ordered.r32());
		emitUcomis(inst.a, inst.b, type == TypeId::F32);
		switch (inst.flags & 7) {
		case 0:
			cc.sete(d.r8());
			cc.setnp(ordered.r8());
			cc.and_(d.r32(), ordered.r32());
			break;
		case 1:
			cc.setne(d.r8());
			cc.setp(ordered.r8());
			cc.or_(d.r32(), ordered.r32());
			break;
		default:
			throw RuntimeException("asmjit: an invalid compare predicate");
		}
		F().regs[id] = d;
	}

	/// `a < b ? a : b` and its variants are one `minss`/`maxss`, which returns the second operand when the compare is
	/// false: for equal values (zeros of either sign) and for NaN.
	bool lowerMinMax(uint32_t id, const nir::Inst& inst, const nir::Inst& cmp, TypeId t) {
		const unsigned predicate = cmp.flags & 7;
		if (predicate != 2 && predicate != 4) {
			return false;
		}
		bool isMin = predicate == 2;
		if (cmp.a == inst.c && cmp.b == inst.b) {
			isMin = !isMin; // a < b ? b : a  is  b > a ? b : a
		} else if (cmp.a != inst.b || cmp.b != inst.c) {
			return false;
		}
		const bool single = t == TypeId::F32;
		Xmm d = newXmm(t);
		cc.movaps(d, xmm(inst.b));
		if (const auto mem = constOf(inst.c).has_value() ? fpMemOperand(inst.c) : std::nullopt) {
			isMin ? (single ? cc.minss(d, *mem) : cc.minsd(d, *mem)) : (single ? cc.maxss(d, *mem) : cc.maxsd(d, *mem));
		} else {
			const Xmm r = xmm(inst.c);
			isMin ? (single ? cc.minss(d, r) : cc.minsd(d, r)) : (single ? cc.maxss(d, r) : cc.maxsd(d, r));
		}
		F().regs[id] = d;
		return true;
	}

	void lowerSelect(uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		const bool fused = (F().fusedCompare[id] & kEmitsCompare) != 0;
		const nir::Inst* cmp = fused ? &F().insts[inst.a] : nullptr;
		// the flags of the condition: of its compare, or of a test of the bool
		const auto emitCondition = [&]() {
			if (fused) {
				++fusedSelects_;
				return emitFlags(inst.a);
			}
			Gp cond = gp(inst.a);
			cc.test(cond.r8(), cond.r8());
			return CondCode::kNotZero;
		};
		if (selectCmov_ && !isFp(t)) {
			// both values are computed already: a cmov replaces the two-way branch and its misprediction risk
			const unsigned ow = opBitsOf(t);
			if (const auto flag = zeroOrOne(inst.b, inst.c)) {
				Gp d = cc.newInt64();
				cc.xor_(d.r32(), d.r32());
				const auto cond = emitCondition();
				cc.set(*flag ? cond : negateCond(cond), d.r8());
				F().regs[id] = d;
				return;
			}
			Gp falseValue = gp(inst.c);
			Gp d;
			if (fused && diesInSelect(inst, *cmp)) {
				d = F().regs[inst.b].as<Gp>();
				F().regs[id] = d;
			} else {
				bool reused = false;
				d = destGp(id, inst.b, &reused);
				if (!reused) {
					cc.mov(d, gp(inst.b));
				}
			}
			const auto cond = emitCondition();
			cc.cmov(negateCond(cond), view(d, ow), view(falseValue, ow));
			return;
		}
		if (fused && isFp(t) && isFp(typeOfRef(cmp->a)) && lowerMinMax(id, inst, *cmp, t)) {
			++fusedSelects_;
			return;
		}
		if ((F().fusedCompare[id] & kBranch) != 0) {
			++branchedSelects_;
		} else if (selectCmov_ && isFp(t)) {
			const Xmm mask = emitSelectMask(cmp, t, emitCondition);
			if ((F().fusedCompare[id] & kFactor) != 0) {
				return lowerFactoredSelect(id, inst, mask, t);
			}
			return chooseByMask(id, inst, mask, t);
		}
		Label falsePath = cc.newLabel(), done = cc.newLabel();
		AsmReg d = isFp(t) ? AsmReg(defXmm(id, t)) : AsmReg(defGp(id));
		cc.j(negateCond(emitCondition()), falsePath);
		emitMove(d, inst.b);
		cc.jmp(done);
		cc.bind(falsePath);
		emitMove(d, inst.c);
		cc.bind(done);
	}

	/// What the two sides of `select` have in common, if anything.
	std::optional<FactoredSelect> factorsOf(const nir::Inst& select) const {
		const auto opOf = [&](Ref r) {
			return nir::isValueRef(r) ? static_cast<N>(f_->insts[r].op) : N::BlockArg;
		};
		const auto isFactor = [](N op) {
			return op == N::Add || op == N::Sub || op == N::Mul;
		};
		// the other operand of `r`, an operation on `common`
		const auto otherOf = [&](Ref r, Ref common) -> Ref {
			const auto& inst = f_->insts[r];
			return inst.a == common ? inst.b : inst.b == common && opOf(r) != N::Sub ? inst.a : nir::NONE;
		};
		const Ref b = select.b, c = select.c;
		if (b == c) {
			return std::nullopt;
		}
		if (const N op = opOf(b); isFactor(op) && !constOf(c).has_value()) {
			if (const Ref x = otherOf(b, c); x != nir::NONE) {
				return FactoredSelect {op, c, x, nir::NONE};
			}
			if (opOf(c) == op) {
				for (const Ref common : {f_->insts[b].a, f_->insts[b].b}) {
					const Ref x = otherOf(b, common), y = otherOf(c, common);
					if (x != nir::NONE && y != nir::NONE && !constOf(common).has_value()) {
						return FactoredSelect {op, common, x, y};
					}
				}
			}
		}
		if (const N op = opOf(c); isFactor(op) && !constOf(b).has_value()) {
			if (const Ref y = otherOf(c, b); y != nir::NONE) {
				return FactoredSelect {op, b, nir::NONE, y};
			}
		}
		return std::nullopt;
	}

	/// Decides how the selects of floats are lowered. A mask makes the next iteration of a loop that carries the result
	/// wait for the condition and both values, where a predicted branch does not. So what the sides have in common is
	/// taken out of the choice, and if the loop still computes something with the result, a branch decides.
	void markFloatSelects() {
		auto& f = F();
		if (!selectCmov_ || f.selects.empty()) {
			return;
		}
		EdgeArguments incoming;
		for (const uint32_t id : f.selects) {
			const auto& select = f.insts[id];
			if (const auto factored = factorsOf(select)) {
				const auto isOnlyChosen = [&](Ref r) {
					return r == factored->common || belongsTo(r, id);
				};
				if (isOnlyChosen(select.b) && isOnlyChosen(select.c) &&
				    !isCarried(id, {select.a, factored->x, factored->y}, false, incoming)) {
					for (const Ref r : {select.b, select.c}) {
						if (r != factored->common) {
							f.fusedCompare[r] = kNotEmitted;
						}
					}
					f.fusedCompare[id] |= kFactor;
					continue;
				}
			}
			if (isCarried(id, {select.a}, false, incoming) || isCarried(id, {select.b, select.c}, true, incoming)) {
				f.fusedCompare[id] |= kBranch;
			}
		}
	}

	/// The arguments of the edges into each block, sorted by the block; collected when they are first asked for.
	using EdgeArguments = std::vector<std::pair<uint32_t, std::span<const uint32_t>>>;

	/// Whether one of `values` depends on the result that `id` had in the previous iteration of the innermost loop
	/// around it; with `computed`, only if something else than a choice was computed with it on the way.
	bool isCarried(uint32_t id, std::initializer_list<Ref> values, bool computed, EdgeArguments& incoming) const {
		const auto& f = *f_;
		const uint32_t header = f.loopOf[f.blockOf[id]];
		if (f.loopEnd[header] == 0) {
			return false;
		}
		if (incoming.empty()) {
			forEachEdge([&](uint32_t target, std::span<const uint32_t> args) {
				if (!args.empty()) {
					incoming.emplace_back(target, args);
				}
			});
			std::stable_sort(incoming.begin(), incoming.end(),
			                 [](const auto& a, const auto& b) { return a.first < b.first; });
		}
		struct Step {
			Ref value;
			bool computed;
			bool operator==(const Step&) const = default;
		};
		constexpr uint32_t MAX_STEPS = 64; // (beyond, the select is a small part of what the iteration waits for)
		std::array<Step, MAX_STEPS> steps;
		uint32_t count = 0;
		bool found = false;
		const auto visit = [&](Ref r, bool through) {
			if (!nir::isValueRef(r) || f.blockOf[r] < header || f.blockOf[r] > f.loopEnd[header]) {
				return;
			}
			if (r == id) {
				found |= through || !computed;
				return;
			}
			const Step step {r, through};
			if (count < MAX_STEPS && std::find(steps.begin(), steps.begin() + count, step) == steps.begin() + count) {
				steps[count++] = step;
			}
		};
		for (const Ref r : values) {
			visit(r, false);
		}
		for (uint32_t next = 0; next < count && !found; ++next) {
			const auto [value, through] = steps[next];
			const auto& inst = f.insts[value];
			const auto op = static_cast<N>(inst.op);
			if (op == N::BlockArg) {
				const uint32_t block = f.blockOf[value], position = value - f.blocks[block].first;
				auto edge = std::lower_bound(incoming.begin(), incoming.end(), block,
				                             [](const auto& e, uint32_t b) { return e.first < b; });
				for (; edge != incoming.end() && edge->first == block; ++edge) {
					visit(edge->second[position], through);
				}
				continue;
			}
			nir::forEachRef(inst, m_.extra.data(), nir::Level::SSA,
			                [&](const uint32_t& ref) { visit(ref, through || op != N::Select); });
		}
		return found;
	}

	/// The operation that a select is (kFactor) on the choice by `mask`: `s - (-x & mask)` for `select(c, s + x, s)`,
	/// since `s - 0.0` is `s` for a negative zero, too.
	void lowerFactoredSelect(uint32_t id, const nir::Inst& select, const Xmm& mask, TypeId t) {
		const bool single = t == TypeId::F32;
		const auto [op, common, x, y] = *factorsOf(select);
		++factoredSelects_;
		bool subtracts = op == N::Sub;
		if (x != nir::NONE && y != nir::NONE) {
			const Xmm chosen = newXmm(t);
			emitMove(AsmReg(chosen), x);
			cc.andps(chosen, mask);
			cc.andnps(mask, xmm(y));
			cc.orps(mask, chosen);
		} else {
			const uint64_t one = single ? 0x3F800000u : 0x3FF0000000000000ULL;
			const uint64_t sign = single ? 0x80000000u : 0x8000000000000000ULL;
			const uint64_t flipped = op == N::Mul ? one : op == N::Add ? sign : 0;
			const Ref operand = x != nir::NONE ? x : y;
			Xmm value = newXmm(t), bits = newXmm(t);
			if (flipped == 0) {
				value = xmm(operand);
			} else {
				emitMove(AsmReg(value), operand);
				single ? cc.movss(bits, floatConst(flipped, t)) : cc.movsd(bits, floatConst(flipped, t));
				cc.xorps(value, bits);
			}
			x != nir::NONE ? cc.andps(mask, value) : cc.andnps(mask, value);
			if (op == N::Mul) {
				cc.xorps(mask, bits);
			}
			subtracts |= op == N::Add;
		}
		const Xmm d = defXmm(id, t);
		cc.movaps(d, xmm(common));
		if (op == N::Mul) {
			single ? cc.mulss(d, mask) : cc.mulsd(d, mask);
		} else if (subtracts) {
			single ? cc.subss(d, mask) : cc.subsd(d, mask);
		} else {
			single ? cc.addss(d, mask) : cc.addsd(d, mask);
		}
	}

	/// The condition of a choice between floats, of the fused compare `cmp` if there is one, as a mask. (There is no
	/// conditional move of float registers.)
	template <typename EmitCondition>
	Xmm emitSelectMask(const nir::Inst* cmp, TypeId t, EmitCondition&& emitCondition) {
		const bool single = t == TypeId::F32;
		Xmm mask = newXmm(t);
		// (the SIMD plugin has no VEX form for this one in a function with vectors)
		if (cmp != nullptr && static_cast<N>(cmp->op) == N::Cmp && typeOfRef(cmp->a) == t && !F().hasExtensions) {
			++fusedSelects_;
			// `lt` and `le` are false for an unordered result, and `gt` and `ge` are the same with the operands swapped
			const unsigned predicate = cmp->flags & 7;
			const bool swapped = predicate >= 4;
			const Imm code(predicate == 2 || predicate == 4 ? 1 : 2);
			const Ref left = swapped ? cmp->b : cmp->a, right = swapped ? cmp->a : cmp->b;
			emitMove(AsmReg(mask), left);
			if (const auto mem = fpMemOperand(right)) {
				single ? cc.cmpss(mask, *mem, code) : cc.cmpsd(mask, *mem, code);
			} else {
				const Xmm r = xmm(right);
				single ? cc.cmpss(mask, r, code) : cc.cmpsd(mask, r, code);
			}
			return mask;
		}
		Gp bits = cc.newInt64();
		cc.xor_(bits.r32(), bits.r32());
		const auto cond = emitCondition();
		cc.set(cond, bits.r8());
		cc.neg(bits.r64());
		single ? cc.movd(mask, bits.r32()) : cc.movq(mask, bits.r64());
		return mask;
	}

	/// `select` by the mask of its condition: `(b & mask) | (c & ~mask)`, where zero needs no register.
	void chooseByMask(uint32_t id, const nir::Inst& select, const Xmm& mask, TypeId t) {
		if (constOf(select.c) == uint64_t {0}) {
			cc.andps(mask, xmm(select.b));
			F().regs[id] = mask;
			return;
		}
		if (constOf(select.b) == uint64_t {0}) {
			cc.andnps(mask, xmm(select.c));
			F().regs[id] = mask;
			return;
		}
		const Xmm other = xmm(select.c);
		bool reused = false;
		Xmm d = destXmm(id, select.b, t, &reused);
		if (!reused) {
			emitMove(AsmReg(d), select.b);
		}
		cc.andps(d, mask);
		cc.andnps(mask, other);
		cc.orps(d, mask);
	}

	/// Whether a choice between `yes` and `no` is the condition itself (true) or its negation (false) as a number.
	std::optional<bool> zeroOrOne(Ref yes, Ref no) const {
		const auto a = constOf(yes), b = constOf(no);
		if (!a.has_value() || !b.has_value() || !constFolding_ || isFp(typeOfRef(yes)) || *a + *b != 1 || *a > 1) {
			return std::nullopt;
		}
		return *a == 1;
	}

	/// Whether the true value of `select`, which emits its compare `cmp` itself, is used by nothing but the two of
	/// them: its register then takes the result, after the compare has read it.
	bool diesInSelect(const nir::Inst& select, const nir::Inst& cmp) const {
		const Ref v = select.b;
		if (static_cast<N>(cmp.op) != N::Cmp || !nir::isValueRef(v) || f_->deferred[v] != 0 ||
		    f_->blockOf[v] != f_->block || !f_->regs[v].isGp() || f_->useCount[select.a] != 1 || select.c == v ||
		    (f_->inlined && f_->insts[v].op == static_cast<uint16_t>(N::BlockArg))) {
			return false;
		}
		return f_->useCount[v] == 1u + (cmp.a == v ? 1u : 0u) + (cmp.b == v ? 1u : 0u);
	}

	/// `dst = value of src`: a register move, or the constant loaded directly.
	void emitMove(const AsmReg& dst, Ref src) {
		if (std::holds_alternative<Xmm>(dst)) {
			const auto d = std::get<Xmm>(dst);
			const auto c = constOf(src);
			if (c.has_value()) {
				const auto t = typeOfRef(src);
				if (*c == 0) {
					cc.xorps(d, d);
				} else if (t == TypeId::F32) {
					cc.movss(d, floatConst(*c, t));
				} else {
					cc.movsd(d, floatConst(*c, t));
				}
			} else {
				cc.movaps(d, regOf(src).as<Xmm>());
			}
		} else {
			const auto d = std::get<Gp>(dst);
			if (const auto c = constOf(src)) {
				cc.mov(d, Imm(static_cast<int64_t>(*c)));
			} else {
				cc.mov(d, regOf(src).as<Gp>());
			}
		}
	}

	// ---- casts ------------------------------------------------------------------------------------------------

	/// Makes the register of `operand` the one of `id`, a cast of it that has nothing to do.
	void shareRegister(uint32_t id, Ref operand) {
		if (canReuse(operand)) {
			F().regs[id] = F().regs[operand]; // the cast is the last to need it
			return;
		}
		// (the register of a block argument changes only on an edge to its block, past every use of the cast)
		F().deferred[id] |= kAlias;
		F().regs[id] = regOf(operand);
	}

	void lowerCast(uint32_t id, const nir::Inst& inst) {
		const bool onlyLowBits = (F().deferred[id] & kLowBits) != 0;
		F().deferred[id] &= static_cast<uint8_t>(~kLowBits);
		if (F().fusedLoad[id] != 0) {
			return;
		}
		const auto kind = inst.flags & 15;
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		if (onlyLowBits) {
			return shareRegister(id, inst.a);
		}
		if (kind <= 1 && bitsOf(to) < 64) {
			// (a value that is zero-extended from fewer bits has a clear sign bit)
			F().extended[id] = kind == 0 ? kSignExtended : kSignExtended | kZeroExtended;
		}
		// (the sign extension of a bool is 0 or -1, whatever the register holds)
		if (kind <= 1 && nir::isValueRef(inst.a) && (kind == 1 || from != TypeId::Bool) &&
		    (F().extended[inst.a] & (kind == 0 ? kSignExtended : kZeroExtended)) != 0) {
			return shareRegister(id, inst.a); // it holds the widened value already
		}
		switch (kind) {
		case 0: { // sext
			Gp src = gp(inst.a);
			Gp d = destGp(id, inst.a);
			switch (bitsOf(from)) {
			case 8:
				if (from == TypeId::Bool) {
					// 0 or -1
					cc.movzx(d.r32(), src.r8());
					cc.neg(d.r64());
				} else {
					cc.movsx(d.r64(), src.r8());
				}
				break;
			case 16:
				cc.movsx(d.r64(), src.r16());
				break;
			case 32:
				cc.movsxd(d.r64(), src.r32());
				break;
			default:
				cc.mov(d, src);
				break;
			}
			return;
		}
		case 1: { // zext
			Gp src = gp(inst.a);
			Gp d = destGp(id, inst.a);
			switch (bitsOf(from)) {
			case 8:
				cc.movzx(d.r32(), src.r8());
				break;
			case 16:
				cc.movzx(d.r32(), src.r16());
				break;
			case 32:
				cc.mov(d.r32(), src.r32());
				break;
			default:
				cc.mov(d, src);
				break;
			}
			return;
		}
		case 2: { // trunc: the low bits stay where they are
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d, gp(inst.a));
			}
			narrowResult(d, to);
			return;
		}
		case 3: // sitofp
		case 4: // uitofp
			return lowerIntToFloat(id, inst, kind == 3);
		case 5: // fptosi
		case 6: // fptoui
			return lowerFloatToInt(id, inst, kind == 5);
		case 7: { // fpext
			Xmm src = xmm(inst.a);
			Xmm d = defXmm(id, to);
			cc.cvtss2sd(d, src);
			return;
		}
		case 8: { // fptrunc
			Xmm src = xmm(inst.a);
			Xmm d = defXmm(id, to);
			cc.cvtsd2ss(d, src);
			return;
		}
		case 9: { // bitcast
			if (isFp(to)) {
				Gp src = gp(inst.a);
				Xmm d = defXmm(id, to);
				to == TypeId::F32 ? cc.movd(d, src.r32()) : cc.movq(d, src.r64());
			} else if (isFp(from)) {
				Xmm src = xmm(inst.a);
				Gp d = defGp(id);
				from == TypeId::F32 ? cc.movd(d.r32(), src) : cc.movq(d.r64(), src);
			} else {
				bool reused = false;
				Gp d = destGp(id, inst.a, &reused);
				if (!reused) {
					cc.mov(d, gp(inst.a));
				}
			}
			return;
		}
		case 10:   // ptrtoint
		case 11: { // inttoptr
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d, gp(inst.a));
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
		const bool single = to == TypeId::F32;
		Gp src = gp(inst.a);
		Gp wide = src;
		Xmm d = defXmm(id, to);
		// cvtsi2s* writes the low lane only: without this it waits for whatever the register held before
		cc.xorps(d, d);
		const unsigned bits = bitsOf(from);
		// the conversion reads 32 or 64 bits: narrower values are extended, an unsigned 32-bit one to 64
		if (bits < 32 || (bits == 32 && !isSigned)) {
			wide = cc.newInt64();
			if (bits == 8) {
				isSigned ? cc.movsx(wide.r32(), src.r8()) : cc.movzx(wide.r32(), src.r8());
			} else if (bits == 16) {
				isSigned ? cc.movsx(wide.r32(), src.r16()) : cc.movzx(wide.r32(), src.r16());
			} else {
				cc.mov(wide.r32(), src.r32());
			}
		}
		if (bits < 32) {
			single ? cc.cvtsi2ss(d, wide.r32()) : cc.cvtsi2sd(d, wide.r32());
			return;
		}
		if (bits == 32) {
			if (isSigned) {
				single ? cc.cvtsi2ss(d, wide.r32()) : cc.cvtsi2sd(d, wide.r32());
			} else {
				single ? cc.cvtsi2ss(d, wide.r64()) : cc.cvtsi2sd(d, wide.r64());
			}
			return;
		}
		if (isSigned) {
			single ? cc.cvtsi2ss(d, src.r64()) : cc.cvtsi2sd(d, src.r64());
			return;
		}
		// unsigned 64-bit: cvtsi2s* reads the source as signed, so values from 2^63 on halve first, keeping the low
		// bit, and double after
		Label done = cc.newLabel(), big = cc.newLabel();
		Gp tmp = cc.newInt64(), lowBit = cc.newInt64();
		cc.test(src, src);
		cc.js(big);
		single ? cc.cvtsi2ss(d, src.r64()) : cc.cvtsi2sd(d, src.r64());
		cc.jmp(done);
		cc.bind(big);
		cc.mov(tmp, src);
		cc.mov(lowBit, src);
		cc.and_(lowBit, 1);
		cc.shr(tmp, 1);
		cc.or_(tmp, lowBit);
		if (single) {
			cc.cvtsi2ss(d, tmp.r64());
			cc.addss(d, d);
		} else {
			cc.cvtsi2sd(d, tmp.r64());
			cc.addsd(d, d);
		}
		cc.bind(done);
	}

	void ucomis(bool single, const Xmm& a, const Xmm& b) {
		single ? cc.ucomiss(a, b) : cc.ucomisd(a, b);
	}

	/// Saturating float to integer conversion (D11): the truncating `cvtt` plus a fixup. The instruction yields the
	/// "integer indefinite" (the minimum) for NaN and every value out of range; a compare with 1 overflows exactly for
	/// the minimum, and only then does a cold block tell NaN (0), too large (maximum) and too small (the minimum
	/// that is already there) apart.
	void lowerFloatToInt(uint32_t id, const nir::Inst& inst, bool isSigned) {
		const auto from = typeOfRef(inst.a);
		const auto to = static_cast<TypeId>(inst.type);
		const bool single = from == TypeId::F32;
		const unsigned bits = bitsOf(to);
		Xmm x = xmm(inst.a);
		Gp d = defGp(id);
		auto cvtt = [&](const Gp& g) {
			single ? cc.cvttss2si(g, x) : cc.cvttsd2si(g, x);
		};
		// the conversion is carried out in 64 bits for every unsigned result and for 64-bit ones, else in 32
		const bool wide = !isSigned || bits == 64;
		const unsigned convBits = wide ? 64 : 32;
		const Gp dc = view(d, convBits);

		if (!isSigned && bits == 64) {
			// below 2^63 the signed conversion is exact; from there subtract 2^63 in the float domain (exact),
			// convert and set bit 63 back
			Label done = cc.newLabel(), big = cc.newLabel(), negative = cc.newLabel(), max = cc.newLabel();
			const Mem threshold = single ? cc.newFloatConst(ConstPoolScope::kLocal, 9223372036854775808.0f)
			                             : cc.newDoubleConst(ConstPoolScope::kLocal, 9223372036854775808.0);
			single ? cc.ucomiss(x, threshold) : cc.ucomisd(x, threshold);
			cc.jae(big);
			cvtt(d);
			cc.test(d, d);
			cc.js(negative);
			cc.bind(done);
			F().cold.push_back([=, this]() {
				// NaN and everything below -1
				cc.bind(negative);
				cc.xor_(d.r32(), d.r32());
				cc.jmp(done);
				cc.bind(big);
				Xmm adjusted = single ? cc.newXmmSs() : cc.newXmmSd();
				single ? cc.movss(adjusted, x) : cc.movsd(adjusted, x);
				single ? cc.subss(adjusted, threshold) : cc.subsd(adjusted, threshold);
				single ? cc.cvttss2si(d, adjusted) : cc.cvttsd2si(d, adjusted);
				cc.test(d, d);
				cc.js(max);
				cc.btc(d, 63);
				cc.jmp(done);
				// 2^64 and more
				cc.bind(max);
				cc.mov(d, Imm(-1));
				cc.jmp(done);
			});
			return;
		}

		cvtt(dc);
		Label cold = cc.newLabel(), back = cc.newLabel();
		cc.cmp(dc, 1);
		cc.jo(cold);
		cc.bind(back);
		F().cold.push_back([=, this]() {
			cc.bind(cold);
			Label nan = cc.newLabel(), positive = cc.newLabel();
			ucomis(single, x, x);
			cc.jp(nan);
			Xmm zero = single ? cc.newXmmSs() : cc.newXmmSd();
			cc.xorps(zero, zero);
			ucomis(single, x, zero);
			cc.ja(positive);
			cc.jmp(back); // below the range: the minimum is there already
			cc.bind(positive);
			convBits == 64 ? cc.mov(d, Imm(INT64_MAX)) : cc.mov(d.r32(), Imm(INT32_MAX));
			cc.jmp(back);
			cc.bind(nan);
			cc.xor_(d.r32(), d.r32());
			cc.jmp(back);
		});

		if (bits >= 32 && (isSigned || bits == 64)) {
			return;
		}
		// the range of a narrower result: clamp with conditional moves
		Gp limit = cc.newInt64();
		if (isSigned) {
			const int32_t hi = bits == 8 ? 127 : 32767, lo = bits == 8 ? -128 : -32768;
			cc.mov(limit.r32(), hi);
			cc.cmp(d.r32(), hi);
			cc.cmovg(d.r32(), limit.r32());
			cc.mov(limit.r32(), lo);
			cc.cmp(d.r32(), lo);
			cc.cmovl(d.r32(), limit.r32());
		} else {
			// negative values (and NaN, already 0) clamp to 0, large ones to the maximum of the width
			Gp zero = cc.newInt64();
			cc.xor_(zero.r32(), zero.r32());
			cc.test(d, d);
			cc.cmovs(d, zero);
			const uint64_t maxValue = bits == 8 ? 0xFF : bits == 16 ? 0xFFFF : 0xFFFFFFFFu;
			cc.mov(limit.r32(), static_cast<uint32_t>(maxValue));
			cc.cmp(d, limit);
			cc.cmova(d, limit);
		}
	}

	// ---- memory -----------------------------------------------------------------------------------------------

	bool isFoldedLoad(Ref r) const {
		return nir::isValueRef(r) && r < f_->deferred.size() && (f_->deferred[r] & kFoldedLoad) != 0;
	}

	/// The memory operand of the deferred load `r`, for the instruction that is its only user.
	Mem takeLoad(Ref r) {
		++foldedLoads_;
		return memOperand(F().insts[r].a, std::max(bitsOf(typeOfRef(r)), 8u) / 8);
	}

	/// The memory operand of float value `r`: a constant of the pool or a deferred load.
	std::optional<Mem> fpMemOperand(Ref r) {
		if (const auto c = constOf(r)) {
			return *c != 0 ? std::optional<Mem>(floatConst(*c, typeOfRef(r))) : std::nullopt;
		}
		return isFoldedLoad(r) ? std::optional<Mem>(takeLoad(r)) : std::nullopt;
	}

	/// Whether the only user of load `id` reads it as a memory operand: an arithmetic operation or a compare of the
	/// same block, with nothing in between that may write memory. One instruction and one register less for the
	/// allocator. The load then happens at the user; a user that needs it in a register after all loads it there
	/// (regOf).
	bool foldsIntoUser(uint32_t id, TypeId t) {
		auto& f = F();
		const uint32_t user = f.soleUser[id];
		if (!loadFolding_ || user == nir::NONE || f.blockOf[user] != f.blockOf[id]) {
			return false;
		}
		const auto& u = f.insts[user];
		const auto op = static_cast<N>(u.op);
		if (t == TypeId::Bool) {
			// a flag of a record that decides a branch
			constexpr uint32_t MAX_DISTANCE = 16;
			return op == N::CondBr && u.a == id && user - id <= MAX_DISTANCE && !writesMemoryBetween(id, user);
		}
		if ((f.deferred[user] & kUpdate) != 0) {
			return false; // the memory operand is the one that is updated
		}
		const Ref other = u.a == id ? u.b : u.a;
		uint32_t position = user;
		switch (op) {
		case N::BAnd:
			if (f.fusedCompare[user] == kNotEmitted) {
				// a bit test, which its compare emits, or what emits that
				position = f.soleUser[user];
				if ((f.fusedCompare[position] & kNotEmitted) != 0) {
					position = f.soleUser[position];
				}
				if (position == nir::NONE || f.blockOf[position] != f.blockOf[id] || !foldsIntoTest(u, id, t)) {
					return false;
				}
				break;
			}
			[[fallthrough]];
		case N::Add:
		case N::Mul:
		case N::BOr:
		case N::BXor:
		case N::Sub:
		case N::Div:
			if (f.fusedCompare[user] == kNotEmitted) {
				return false; // the select that it is a part of emits it
			}
			if (!isFp(t)) {
				// (an operation on 8 or 16 bits would write a part of its register)
				if (op == N::Div || bitsOf(t) < 32 || constOf(other).has_value() ||
				    (f.addressUses[user] != 0 && f.addressUses[user] == f.useCount[user]) ||
				    (f.scaledUses[user] != 0 && f.scaledUses[user] == f.useCount[user])) {
					return false;
				}
			}
			if (op == N::Sub || op == N::Div ? u.b != id : constOf(other).has_value()) {
				return false; // (the constant is the operand that is read from memory)
			}
			break;
		case N::Cmp:
			if (isFp(t)) {
				// the operand that ucomis reads from memory is the left one of `lt` and `le`
				if ((u.b == id) == ((u.flags & 7) == 2 || (u.flags & 7) == 3)) {
					return false;
				}
			} else if (bitsOf(t) == 16 && constOf(other).has_value()) {
				return false; // a 16-bit immediate stalls the decoder
			}
			if ((f.fusedCompare[user] & kNotEmitted) != 0) {
				position = f.soleUser[user];
				if (position == nir::NONE || f.blockOf[position] != f.blockOf[id]) {
					return false;
				}
			}
			break;
		default:
			return false;
		}
		// of two loads the right one is folded
		if (u.a == id && nir::isValueRef(other) && static_cast<N>(f.insts[other].op) == N::Load &&
		    f.soleUser[other] == user && f.blockOf[other] == f.blockOf[id]) {
			return false;
		}
		constexpr uint32_t MAX_DISTANCE = 16;
		return position - id <= MAX_DISTANCE && !writesMemoryBetween(id, position);
	}

	/// Whether one of the next few instructions sign-extends value `id`, which has other users as well.
	bool isSignExtendedLater(uint32_t id) const {
		constexpr uint32_t MAX_DISTANCE = 8;
		if (f_->useCount[id] < 2) {
			return false;
		}
		const auto end = std::min(static_cast<uint32_t>(f_->insts.size()), id + MAX_DISTANCE);
		for (uint32_t i = id + 1; i < end; ++i) {
			const auto& inst = f_->insts[i];
			if (static_cast<N>(inst.op) == N::Cast && inst.a == id && (inst.flags & 15) == 0) {
				return true;
			}
		}
		return false;
	}

	void lowerLoad(uint32_t id, const nir::Inst& inst) {
		if (foldsIntoUser(id, static_cast<TypeId>(inst.type))) {
			F().deferred[id] |= kFoldedLoad;
			return;
		}
		emitLoad(id, inst);
	}

	void emitLoad(uint32_t id, const nir::Inst& inst) {
		const auto t = static_cast<TypeId>(inst.type);
		if (isFp(t)) {
			const auto mem = memOperand(inst.a, t == TypeId::F32 ? 4 : 8);
			Xmm d = defXmm(id, t);
			t == TypeId::F32 ? cc.movss(d, mem) : cc.movsd(d, mem);
			return;
		}
		const unsigned bits = bitsOf(t);
		const auto mem = memOperand(inst.a, bits / 8);
		Gp d = canReuse(inst.a) && F().regs[inst.a].isGp() && !isAddressPartDeferred(inst.a) ? destGp(id, inst.a)
		                                                                                     : defGp(id);
		// the load and the widening of its value are one movsx or movzx from memory (the extension is the load's only
		// use, in the same block, so its value is the same wherever it is computed)
		if (bits < 64 && F().soleUser[id] != nir::NONE && F().blockOf[F().soleUser[id]] == F().blockOf[id] &&
		    t != TypeId::Bool) {
			const uint32_t castId = F().soleUser[id];
			const auto& cast = F().insts[castId];
			const auto kind = cast.flags & 15;
			if (static_cast<N>(cast.op) == N::Cast && cast.a == id && (kind == 0 || kind == 1) &&
			    bitsOf(static_cast<TypeId>(cast.type)) > bits) {
				F().regs[castId] = d;
				F().fusedLoad[castId] = 1;
				if (bitsOf(static_cast<TypeId>(cast.type)) < 64) {
					F().extended[castId] = kind == 0 ? kSignExtended : kSignExtended | kZeroExtended;
				}
				if (kind == 0) {
					bits == 32 ? cc.movsxd(d.r64(), mem) : cc.movsx(d.r64(), mem);
				} else {
					bits == 32 ? cc.mov(d.r32(), mem) : cc.movzx(d.r32(), mem);
				}
				return;
			}
		}
		if (bits < 64 && t != TypeId::Bool) {
			// the register is written as a whole anyway: extended as a later widening cast wants it
			const bool sign = isSignExtendedLater(id);
			F().extended[id] = sign ? kSignExtended : kZeroExtended;
			if (sign) {
				bits == 32 ? cc.movsxd(d.r64(), mem) : cc.movsx(d.r64(), mem);
				return;
			}
		}
		switch (bits) {
		case 8:
			cc.movzx(d.r32(), mem);
			break;
		case 16:
			cc.movzx(d.r32(), mem);
			break;
		case 32:
			cc.mov(d.r32(), mem);
			break;
		default:
			cc.mov(d.r64(), mem);
			break;
		}
	}

	/// `*p = *p op x` (markUpdate).
	void lowerUpdate(const nir::Inst& store) {
		const auto& operation = F().insts[store.b];
		const auto op = static_cast<N>(operation.op);
		const unsigned bits = bitsOf(static_cast<TypeId>(operation.type));
		const Ref x =
		    nir::isValueRef(operation.a) && (F().deferred[operation.a] & kUpdate) != 0 ? operation.b : operation.a;
		const auto emit = [&](const Mem& mem, const auto& operand) {
			switch (op) {
			case N::Add:
				cc.add(mem, operand);
				break;
			case N::Sub:
				cc.sub(mem, operand);
				break;
			case N::BAnd:
				cc.and_(mem, operand);
				break;
			case N::BOr:
				cc.or_(mem, operand);
				break;
			default:
				cc.xor_(mem, operand);
				break;
			}
		};
		++foldedUpdates_;
		// (a 16-bit immediate stalls the decoder)
		if (const auto imm = bits != 16 ? immFor(x, bits) : std::nullopt) {
			++foldedImmediates_;
			return emit(memOperand(store.a, bits / 8), *imm);
		}
		const Gp value = view(gp(x), bits);
		emit(memOperand(store.a, bits / 8), value);
	}

	void lowerStore(const nir::Inst& inst) {
		const auto t = typeOfRef(inst.b);
		if (isFp(t)) {
			Xmm v = xmm(inst.b);
			const auto mem = memOperand(inst.a, t == TypeId::F32 ? 4 : 8);
			t == TypeId::F32 ? cc.movss(mem, v) : cc.movsd(mem, v);
			return;
		}
		const unsigned bits = bitsOf(t);
		if (const auto imm = immFor(inst.b, bits)) {
			const auto mem = memOperand(inst.a, bits / 8);
			cc.mov(mem, *imm);
			++foldedImmediates_;
			return;
		}
		Gp v = gp(inst.b);
		const auto mem = memOperand(inst.a, bits / 8);
		cc.mov(mem, view(v, bits));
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
		BaseReg reg {};                  ///< read instead of the register of `src` when valid
		std::optional<uint64_t> bits {}; ///< the value of a constant `src` when it differs from the constant's bits
	};

	/// The copy of `src` into argument `k` of block `target`.
	Copy edgeCopy(uint32_t target, uint32_t k, Ref src) {
		Copy copy {argRegOf(target, k), src};
		const uint32_t arg = F().blocks[target].first + k;
		if (const auto mode = F().extended[arg]; mode != 0 && src != arg) {
			// the register of a loop counter is kept extended: the start value is extended here
			const auto t = typeOfRef(arg);
			if (const auto c = constOf(src)) {
				copy.bits = extendBits(*c, bitsOf(t), mode == kSignExtended);
			} else if ((F().extended[src] & mode) == 0) {
				Gp wide = cc.newInt64();
				emitExtend(wide, regOf(src).as<Gp>(), t, mode == kSignExtended);
				copy.reg = wide;
			}
		}
		return copy;
	}

	/// Copies the arguments of an edge into the argument registers of `target`: a parallel copy, since an argument may
	/// be an argument of the target itself.
	void emitEdge(uint32_t target, std::span<const uint32_t> args) {
		std::vector<Copy> copies;
		copies.reserve(args.size());
		for (size_t i = 0; i < args.size(); ++i) {
			if (!isConstantArgument(target, i)) {
				copies.push_back(edgeCopy(target, static_cast<uint32_t>(i), args[i]));
			}
		}
		emitParallelCopy(std::move(copies));
	}

	void emitMoveRegs(const BaseReg& dst, const BaseReg& src) {
		if (dst.isGp()) {
			cc.mov(dst.as<Gp>(), src.as<Gp>());
		} else if (auto* extension = extensions_.ownerOf(dst)) {
			extension->move(dst, src);
		} else {
			cc.movaps(dst.as<Xmm>(), src.as<Xmm>());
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
			// a cycle: stash one destination in a temporary, the readers of it read the temporary
			for (size_t i = 0; i < moves.size(); ++i) {
				if (done[i]) {
					continue;
				}
				const BaseReg dst = moves[i].dst;
				auto* extension = extensions_.ownerOf(dst);
				BaseReg temp = dst.isGp()             ? BaseReg(cc.newInt64())
				               : extension != nullptr ? extension->newRegisterLike(dst)
				               : F().hasExtensions    ? BaseReg(cc.newXmm())
				                                      : BaseReg(cc.newXmmSd());
				emitMoveRegs(temp, dst);
				for (size_t j = 0; j < moves.size(); ++j) {
					if (!done[j] && moves[j].src.id() == dst.id()) {
						moves[j].src = temp;
					}
				}
				break;
			}
		}
		// constants last: nothing reads a destination any more
		for (const auto& copy : constants) {
			const auto bits = copy.bits.has_value() ? *copy.bits : *constOf(copy.src);
			if (copy.dst.isGp()) {
				cc.mov(copy.dst.as<Gp>(), Imm(static_cast<int64_t>(bits)));
				continue;
			}
			const auto t = typeOfRef(copy.src);
			const Xmm x = copy.dst.as<Xmm>();
			if (bits == 0) {
				cc.xorps(x, x);
			} else if (t == TypeId::F32) {
				cc.movss(x, floatConst(bits, t));
			} else {
				cc.movsd(x, floatConst(bits, t));
			}
		}
	}

	void lowerBr(const nir::Inst& inst) {
		auto& f = F();
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t target = f.resolved[inst.a];
		emitEdge(target, std::span<const uint32_t>(list + 1, list[0]));
		if (tryRotateLoop(target)) {
			return;
		}
		if (target != f.nextBlock) {
			cc.jmp(f.labels[target]);
		}
	}

	/// A loop's back edge normally jumps to the header, which tests the exit condition and branches into the body: two
	/// jumps per iteration, one of them taken. When the header holds nothing but that test (a compare feeding its
	/// `condbr`, no arguments on either edge), the test is repeated at the end of the back edge instead, jumping
	/// straight into the body (taken) or out of the loop. The header still handles the first entry. The compare reads
	/// the header's argument registers, which the edge's copies have just written.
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
		    f.useCount[cmpId] != 1 || !isOneCondition(cmp)) {
			return false;
		}
		const uint32_t* list = m_.extra.data() + br.c;
		const uint32_t trueBlock = f.resolved[br.b], trueArgc = list[1];
		if (trueArgc != 0) {
			return false;
		}
		const uint32_t falseBlock = f.resolved[list[2]], falseArgc = list[3];
		if (falseArgc != 0) {
			return false;
		}
		const auto cond = emitFlags(cmpId);
		cc.j(cond, f.labels[trueBlock]);
		cc.jmp(f.labels[falseBlock]);
		++rotatedLoops_;
		return true;
	}

	CondCode emitBranchCondition(uint32_t id, const nir::Inst& inst) {
		if (F().fusedCompare[id] != 0) {
			++fusedBranches_;
			return emitFlags(inst.a);
		}
		if (isFoldedLoad(inst.a)) {
			cc.cmp(takeLoad(inst.a), 0);
			return CondCode::kNotZero;
		}
		Gp c = gp(inst.a);
		cc.test(c.r8(), c.r8());
		return CondCode::kNotZero;
	}

	/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
	/// computes them, if there is one.
	struct Arm {
		uint32_t join = nir::NONE;
		std::span<const uint32_t> args;
		uint32_t block = nir::NONE;
	};

	/// The side of an `if` that enters `target`; an arm of its own is a block that only this branch enters and that
	/// does nothing but a few cheap integer operations. `budget` is what is left for them.
	Arm armOf(uint32_t target, std::span<const uint32_t> args, uint32_t& budget) {
		auto& f = F();
		const Arm direct {f.resolved[target], args, nir::NONE};
		const auto& block = f.blocks[target];
		if (f.preds[target] != 1 || block.argCount != 0 || block.count - 1u > budget || target <= f.block ||
		    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
			return direct;
		}
		const auto& last = f.insts[block.first + block.count - 1];
		if (static_cast<N>(last.op) != N::Br) {
			return direct;
		}
		for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
			const auto& inst = f.insts[i];
			if (isComputedAhead(i)) {
				continue;
			}
			if (isFp(static_cast<TypeId>(inst.type))) {
				return direct;
			}
			switch (static_cast<N>(inst.op)) {
			case N::Add:
			case N::Sub:
			case N::BAnd:
			case N::BOr:
			case N::BXor:
			case N::BNot:
			case N::PtrConst:
			case N::DataAddr:
			case N::BindAddr:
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
		budget -= block.count - 1u;
		const uint32_t* list = m_.extra.data() + last.c;
		return {f.resolved[last.a], std::span<const uint32_t>(list + 1, list[0]), target};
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
			if (yes.args[i] != no.args[i] && !isConstantArgument(yes.join, i)) {
				const uint32_t arg = f.blocks[yes.join].first + static_cast<uint32_t>(i);
				const auto type = typeOfRef(yes.args[i]);
				if (++selects > MAX_SELECTS || isFp(type) || nir::isExtension(type) || f.extended[arg] != 0) {
					return false;
				}
			}
		}
		const uint32_t here = f.block;
		for (const Arm& arm : {yes, no}) {
			if (arm.block == nir::NONE) {
				continue;
			}
			f.threaded[arm.block] = 1; // lowered here, and never entered
			f.block = arm.block;
			f.speculating = true;
			const auto& block = f.blocks[arm.block];
			for (uint32_t k = 0; k + 1 < block.count; ++k) {
				if (!isComputedAhead(block.first + k)) {
					lowerInstruction(block.first + k);
				}
			}
			f.speculating = false;
			f.block = here;
		}
		std::array<Gp, MAX_SELECTS> chosen, other;
		std::array<std::optional<bool>, MAX_SELECTS> flags {}; ///< the choice is the condition or its negation
		std::array<unsigned, MAX_SELECTS> widths {};
		std::vector<Copy> copies;
		copies.reserve(yes.args.size());
		selects = 0;
		for (size_t i = 0; i < yes.args.size(); ++i) {
			if (isConstantArgument(yes.join, i)) {
				continue;
			}
			Copy copy = edgeCopy(yes.join, static_cast<uint32_t>(i), no.args[i]);
			if (yes.args[i] != no.args[i]) {
				chosen[selects] = cc.newInt64();
				flags[selects] = zeroOrOne(yes.args[i], no.args[i]);
				if (flags[selects].has_value()) {
					cc.xor_(chosen[selects].r32(), chosen[selects].r32());
				} else {
					other[selects] = gp(yes.args[i]);
					emitMove(AsmReg(chosen[selects]), no.args[i]);
				}
				widths[selects] = opBitsOf(typeOfRef(yes.args[i]));
				copy.src = yes.args[i];
				copy.reg = chosen[selects];
				++selects;
			}
			copies.push_back(copy);
		}
		if (selects != 0) {
			const auto cond = emitBranchCondition(id, inst);
			for (uint32_t k = 0; k < selects; ++k) {
				if (flags[k].has_value()) {
					cc.set(*flags[k] ? cond : negateCond(cond), chosen[k].r8());
					continue;
				}
				cc.cmov(cond, view(chosen[k], widths[k]), view(other[k], widths[k]));
			}
		}
		emitParallelCopy(std::move(copies));
		++convertedIfs_;
		f.nextBlock = blockAfter(here);
		if (tryRotateLoop(yes.join)) {
			return true;
		}
		if (yes.join != f.nextBlock) {
			cc.jmp(f.labels[yes.join]);
		}
		return true;
	}

	void lowerCondBr(uint32_t id, const nir::Inst& inst) {
		auto& f = F();
		const uint32_t* list = m_.extra.data() + inst.c;
		const uint32_t trueBlock = f.resolved[inst.b];
		const uint32_t trueArgc = list[1];
		const std::span<const uint32_t> trueArgs(list + 2, trueArgc);
		const uint32_t falseBlock = f.resolved[list[2 + trueArgc]];
		const uint32_t falseArgc = list[3 + trueArgc];
		const std::span<const uint32_t> falseArgs(list + 4 + trueArgc, falseArgc);

		if (const auto c = constOf(inst.a)) {
			// a constant condition is an unconditional edge
			const bool value = (*c & 1) != 0;
			emitEdge(value ? trueBlock : falseBlock, value ? trueArgs : falseArgs);
			const auto target = value ? trueBlock : falseBlock;
			if (target != f.nextBlock) {
				cc.jmp(f.labels[target]);
			}
			return;
		}
		if (tryConvertIf(id, inst, {inst.b, trueArgs}, {list[2 + trueArgc], falseArgs})) {
			return;
		}
		// (made only where it is needed: a label costs the register allocator a block)
		Label elsePath;
		if (trueArgc != 0 || falseArgc != 0) {
			elsePath = cc.newLabel();
		}
		CondCode cond;
		if (F().fusedCompare[id] != 0 && (F().fusedCompare[inst.a] & kSplit) != 0) {
			++fusedBranches_;
			const bool isAnd = static_cast<N>(F().insts[inst.a].op) == N::And;
			cond = emitSplitCondition(inst.a, !isAnd               ? f.labels[trueBlock]
			                                  : elsePath.isValid() ? elsePath
			                                                       : f.labels[falseBlock]);
		} else {
			cond = emitBranchCondition(id, inst);
		}

		if (trueArgc == 0 && falseArgc == 0) {
			if (trueBlock == f.nextBlock) {
				cc.j(negateCond(cond), f.labels[falseBlock]);
			} else {
				cc.j(cond, f.labels[trueBlock]);
				if (falseBlock != f.nextBlock) {
					cc.jmp(f.labels[falseBlock]);
				}
			}
			return;
		}
		// edges with arguments: the copies sit after the conditional jump, so they cannot disturb the flags
		cc.j(negateCond(cond), elsePath);
		emitEdge(trueBlock, trueArgs);
		cc.jmp(f.labels[trueBlock]);
		cc.bind(elsePath);
		emitEdge(falseBlock, falseArgs);
		if (falseBlock != f.nextBlock) {
			cc.jmp(f.labels[falseBlock]);
		}
	}

	void lowerRet(const nir::Inst& inst) {
		auto& f = F();
		if (f.inlined) {
			if (inst.a != nir::NONE) {
				const auto t = typeOfRef(inst.a);
				if (isFp(t)) {
					Xmm r = newXmm(t);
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
		const auto t = nir::typeOf(result);
		if (isFp(t)) {
			cc.ret(xmm(inst.a));
			return;
		}
		cc.ret(extendedForAbi(inst.a, result));
	}

	/// The register of integer value `ref` extended to the full register as the extension kind of `word` says, for
	/// a value that crosses a native boundary (13 §4.5.1); the other types keep their register.
	/// The bit pattern of constant `bits` of the type `word` as it crosses a native boundary.
	static uint64_t abiBits(uint64_t bits, nir::TypeWord word) {
		const auto t = nir::typeOf(word);
		if (nir::extKindOf(word) == nir::ExtKind::Sext && bitsOf(t) < 64) {
			const unsigned w = bitsOf(t);
			bits = static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - w)) >> (64 - w));
		}
		return bits;
	}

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
		if (canReuse(ref) && (F().extended[ref] & (kind == nir::ExtKind::Sext ? kSignExtended : kZeroExtended)) != 0) {
			return g;
		}
		Gp e = cc.newInt64();
		emitExtend(e, g, t, kind == nir::ExtKind::Sext);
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

	/// The exception frame of the activation. It is never null inside a function that the engine invoked: the wrapper
	/// pushes one, and whatever a callee pushes it pops before it returns.
	Gp emitCurrentExceptionFrame() {
		FuncSignature sig;
		sig.setRet(::asmjit::TypeId::kUIntPtr);
		InvokeNode* node = nullptr;
		cc.invoke(&node, reinterpret_cast<uint64_t>(&currentExceptionFrame), sig);
		Gp result = cc.newIntPtr(), frame = cc.newIntPtr();
		node->setRet(0, result);
		// (a copy of its own: the allocator would otherwise keep the frame in the return register, and move it before
		// every call)
		cc.mov(frame, result);
		return frame;
	}

	/// After a call that may throw: continue at the pad, or leave the function, if an exception is pending.
	void emitCheckPending(uint32_t unwind) {
		if (unwind == nir::NO_UNWIND) {
			return;
		}
		const Label target = unwindLabel(unwind);
		const Gp frame = F().exceptionFrame.isValid() ? F().exceptionFrame : emitCurrentExceptionFrame();
		cc.cmp(x86::qword_ptr(frame, offsetof(ExceptionFrame, pending)), 0);
		cc.jne(target);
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
				callArgs_.emplace_back(xmm(args[i]));
			} else if (const auto c = constOf(args[i])) {
				callArgs_.emplace_back(Imm(abiBits(*c, word)));
			} else {
				Gp value = native ? extendedForAbi(args[i], word) : gp(args[i]);
				if (nir::isValueRef(args[i]) && (F().deferred[args[i]] & kAlias) != 0) {
					// the register of a loop counter lives across the call: handed over itself, the allocator would put
					// it into the argument register and spill it around the call
					const Gp copy = cc.newInt64();
					cc.mov(copy, value);
					value = copy;
				}
				callArgs_.emplace_back(value);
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
				regs.emplace_back(xmm(args[i]));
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
			Xmm r = defXmm(id, type);
			node->setRet(0, r);
		} else {
			Gp r = defGp(id);
			node->setRet(0, r);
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
			known = intrinsics_.getIntrinsic(ir::IntrinsicRegistry::instance().lookup(target)).has_value();
		}
		return known != 0;
	}
	/// Lets the handler of `target` expand the call; false if it declines, and the call is a native one.
	bool tryHandler(void* target, const nir::SignatureRecord& sig, const CallRecord& record, uint32_t id) {
		const auto handler = intrinsics_.getIntrinsic(ir::IntrinsicRegistry::instance().lookup(target));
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
			InvokeNode* node = nullptr;
			cc.invoke(&node, nodes_.at(callee.target)->label(), signatureOf(sig));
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
			// no lowering: call the fallback, through the intrinsic's capture thunk if it may throw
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
	/// read from the import slot (a load is an acquire on x86-64) and called with the C convention of the signature.
	/// One that may throw goes through the import's capture thunk, as an indirect call does, since the exporter may be
	/// code that throws natively.
	void emitImportedCall(const nir::CalleeRecord& callee, const nir::SignatureRecord& sig, const CallRecord& record,
	                      uint32_t id, TypeId type) {
		if (host_.imports == nullptr) {
			throw RuntimeException("asmjit: the module calls an imported function but was not linked");
		}
		Gp slot = cc.newIntPtr();
		cc.mov(slot, reinterpret_cast<uint64_t>(host_.imports->address(callee.target)));
		Gp entry = cc.newIntPtr();
		cc.mov(entry, x86::qword_ptr(slot));
		void* thunk = record.unwind != nir::NO_UNWIND ? host_.imports->captureThunk(callee.target) : nullptr;
		const auto& args = callArguments(sig, record.args, true);
		InvokeNode* node = nullptr;
		if (thunk != nullptr) {
			cc.invoke(&node, reinterpret_cast<uint64_t>(thunk), signatureOf(sig, true));
			node->setArg(0, entry);
			setInvokeArguments(node, 1, args);
		} else {
			cc.invoke(&node, entry, signatureOf(sig));
			setInvokeArguments(node, 0, args);
		}
		bindCallResult(node, id, type);
		emitCheckPending(record.unwind);
	}

	/// A call of a native function; one that may throw goes through a capture thunk, a real C++ frame, so that the
	/// exception is caught before it crosses the JIT frame, with the target as the thunk's first argument.
	void emitNativeCall(const nir::SignatureRecord& sig, void* target, void* thunk, const CallRecord& record,
	                    uint32_t id, TypeId type) {
		const auto& args = callArguments(sig, record.args, true);
		InvokeNode* node = nullptr;
		if (thunk != nullptr) {
			cc.invoke(&node, reinterpret_cast<uint64_t>(thunk), signatureOf(sig, true));
			node->setArg(0, Imm(reinterpret_cast<uint64_t>(target)));
			setInvokeArguments(node, 1, args);
		} else {
			cc.invoke(&node, reinterpret_cast<uint64_t>(target), signatureOf(sig));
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
			void* thunk = nirbackend::resolvePointer(m_, record.thunk, host_);
			cc.invoke(&node, reinterpret_cast<uint64_t>(thunk), signatureOf(sig, true));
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
			// the JIT function's own address, through a RIP-relative lea resolved when the code is finalized
			Gp d = defGp(id);
			cc.lea(d, x86::ptr(nodes_.at(callee.target)->label()));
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

	// ---- inlining ---------------------------------------------------------------------------------------------
	// A small leaf callee costs far more in call overhead (argument shuffling, the call/ret pair, the caller's values
	// forced into callee-saved registers) than its body, so a body of one block of plain value operations is lowered
	// in place. The callee is still compiled for its other callers and as an export.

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
				// a checked division has a cold path with an unwind target of its own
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
		Fn& callee = calleeState_;
		Fn* caller = f_;
		prepare(callee, calleeIndex);
		callee.inlined = true;
		callee.nextBlock = nir::NONE;
		// the parameters read the caller's registers, or are constants the body folds
		for (uint32_t k = 0; k < block.argCount; ++k) {
			const auto pid = block.first + k;
			const Ref arg = record.args[k];
			if (const auto c = constOf(arg); c.has_value() && !isFp(typeOfRef(arg))) {
				callee.deferred[pid] |= kConstValue;
				callee.constBits[pid] = *c;
			} else if (isFp(typeOfRef(arg))) {
				callee.regs[pid] = xmm(arg);
			} else {
				callee.regs[pid] = gp(arg);
			}
		}
		f_ = &callee;
		analyzeUses();
		markFusedCompares();
		markFloatSelects();
		for (uint32_t k = block.argCount; k + 1 < block.count; ++k) {
			lowerInstruction(block.first + k);
		}
		lowerRet(callee.insts.back());
		f_ = caller;
		// what the body branches to out of line goes after the caller's own body
		std::move(callee.cold.begin(), callee.cold.end(), std::back_inserter(caller->cold));
		if (callee.inlineResult.has_value() && static_cast<TypeId>(inst.type) != TypeId::Void) {
			bindResult(id, *callee.inlineResult);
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

	// Only pay the formatting/logging cost when the corresponding dump is requested.
	const bool dumpAsmjitIR = dumpHandler.shouldDump("after_asmjit_generation");
	const bool dumpAssembly = dumpHandler.shouldDump("after_asmjit_assembly");
	StringLogger asmLogger;
	if (dumpAssembly) {
		code.setLogger(&asmLogger);
	}

	// Gated by `asmjit.enableIntrinsics` (default true); when off there are no handlers and every intrinsic call is
	// the ordinary call of its fallback.
	std::shared_ptr<const AsmJitIntrinsicManager> handlers;
	if (options.getOptionOrDefault<bool>("asmjit.enableIntrinsics", true)) {
		handlers = AsmJitIntrinsicPluginRegistry::instance().handlers();
	}
	static const AsmJitIntrinsicManager noHandlers;
	const auto& intrinsicManager = handlers != nullptr ? *handlers : noHandlers;

	Lowerer lowerer(module, code, options, statistics, intrinsicManager, host);
	std::string asmjitIR;
	lowerer.run(dumpAsmjitIR ? &asmjitIR : nullptr);

	// label offsets while the code is still in the CodeHolder (before the runtime takes it)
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
