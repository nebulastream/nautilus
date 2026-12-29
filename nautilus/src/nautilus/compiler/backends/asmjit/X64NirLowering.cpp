#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/analysis/BranchThreading.hpp"
#include "nautilus/compiler/backends/analysis/ConstantDivision.hpp"
#include "nautilus/compiler/backends/analysis/ControlFlowEdges.hpp"
#include "nautilus/compiler/backends/analysis/LoopInvariants.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitCodeMarks.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitExtensionLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirLowering.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitStackSlot.hpp"
#include "nautilus/compiler/backends/asmjit/CarriedSelects.hpp"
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

// The x86-64 lowering of SSA NIR (docs/plans/nautilus-0.4/05-backends.md §4, M4.4): the instruction selection over
// AsmJit's `Compiler` and register allocator, which reads the module's flat arrays. Every per-value side table is an
// array indexed by the value id of the function.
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
	void handle_error(::asmjit::Error err, const char* message, ::asmjit::BaseEmitter* /*origin*/) override {
		fprintf(stderr, "[AsmJit] Error %u: %s\n", static_cast<uint32_t>(err), message ? message : "(null)");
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
			throw NotImplementedException("asmjit: values of extension types are not supported");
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

/// The state of the function being lowered, in arrays indexed by value id (the position of the instruction within the
/// function) or block id.
struct Fn {
	uint32_t index = 0;
	std::span<const nir::Inst> insts;
	std::span<const nir::BlockRecord> blocks;
	std::vector<Reg> regs;
	std::vector<uint32_t> useCount;
	std::vector<uint8_t> lastUse;      ///< bit 0 / bit 1: operand a / b is not used again later in the block; kEscapes
	std::vector<uint32_t> blockOf;     ///< the block that computes the instruction: its own, or see `invariants`
	BranchThreading threading;         ///< the edges that pass blocks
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
	        const nirbackend::HostEnvironment& host, bool dumped)
	    : m_(module), cc(&code), intrinsics_(intrinsics), host_(host), statistics_(statistics),
	      extensions_(module, cc, *this, options),
	      bmi2_(code.cpu_features().x86().has_bmi2() && options.getOptionOrDefault<bool>("asmjit.enableBmi2", true)),
	      notes_(module, cc, dumped) {
		if (CodeMarks::wanted(options)) {
			marks_.attach();
		}
		if (options.getOptionOrDefault<bool>("asmjit.enablePostRAPeephole", true)) {
			cc.add_pass<X64PostRAPeepholePass>(statistics);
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
		branchThreading_ = options.getOptionOrDefault<bool>("asmjit.enableBranchThreading", true);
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
			nodes_[i] = cc.new_func(signatureOf(m_.signatures[record.signature]));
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
		if (statistics_ != nullptr && threadedBranches_ != 0) {
			statistics_->add("asmjit.lowering.threadedBranches", threadedBranches_);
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
			::asmjit::Formatter::format_node_list(sb, formatOptions, &cc);
			irDump->assign(sb.data(), sb.size());
		}
		const auto finalizeStart = std::chrono::steady_clock::now();
		marks_.finalize<x86::Compiler, x86::Assembler>(cc);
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
	SourceNotes notes_;
	std::vector<FuncNode*> nodes_;
	std::unordered_map<std::string, FuncNode*> nodesByName_;
	std::vector<int8_t> inlinable_;
	Fn* f_ = nullptr;
	Fn functionState_, calleeState_; ///< kept from one function to the next, for the capacity of their arrays

	bool branchFusion_ = true, constFolding_ = true, selectCmov_ = true, lazyNarrowing_ = true, addressFusion_ = true,
	     inlining_ = true, loopRotation_ = true, invariantHoisting_ = true, loadFolding_ = true,
	     counterWidening_ = true, constantDivision_ = true, ifConversion_ = true, branchThreading_ = true;
	size_t inliningMaxOperations_ = 24;
	int64_t factoredSelects_ = 0, branchedSelects_ = 0;
	int64_t foldedUpdates_ = 0, rangeChecks_ = 0, bitTests_ = 0, rotations_ = 0;
	int64_t fusedBranches_ = 0, foldedImmediates_ = 0, fusedAddresses_ = 0, inlinedCalls_ = 0, rotatedLoops_ = 0,
	        hoistedInvariants_ = 0, fusedSelects_ = 0, foldedLoads_ = 0, wideCounters_ = 0, constantDivisions_ = 0,
	        convertedIfs_ = 0, threadedBranches_ = 0;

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
	const Reg& extensionOperand(Ref r) override {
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
		Gp g = newInt64(cc);
		cc.mov(g, Imm(static_cast<int64_t>(bits)));
		return g;
	}

	Mem floatConst(uint64_t bits, TypeId t) {
		if (t == TypeId::F32) {
			return cc.new_float_const(ConstPoolScope::kLocal, std::bit_cast<float>(static_cast<uint32_t>(bits)));
		}
		return cc.new_double_const(ConstPoolScope::kLocal, std::bit_cast<double>(bits));
	}

	Vec newXmm(TypeId t) {
		return t == TypeId::F32 ? cc.new_xmm_ss() : cc.new_xmm_sd();
	}

	/// The register of integer, pointer or bool value `r`; a constant is rematerialised into a fresh register.
	Gp gp(Ref r) {
		if (const auto c = constOf(r)) {
			return gpConst(*c);
		}
		return regOf(r).as<Gp>();
	}

	/// The register of float value `r`; a constant is loaded from the constant pool into a fresh register.
	Vec xmm(Ref r) {
		const auto t = typeOfRef(r);
		if (const auto c = constOf(r)) {
			Vec x = newXmm(t);
			if (*c == 0) {
				cc.xorps(x, x);
			} else if (t == TypeId::F32) {
				cc.movss(x, floatConst(*c, t));
			} else {
				cc.movsd(x, floatConst(*c, t));
			}
			return x;
		}
		return regOf(r).as<Vec>();
	}

	AsmReg reg(Ref r) {
		return isFp(typeOfRef(r)) ? AsmReg(xmm(r)) : AsmReg(gp(r));
	}

	const Reg& regOf(Ref r) {
		auto& f = F();
		if (nir::isValueRef(r) && r < f.regs.size() && f.regs[r].is_valid()) {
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
		Gp g = newInt64(cc);
		F().regs[id] = g;
		return g;
	}

	Vec defXmm(uint32_t id, TypeId t) {
		Vec x = newXmm(t);
		F().regs[id] = x;
		return x;
	}

	/// A virtual register is created for a value when it is first needed; only a value that is defined and dead within
	/// one block, with a single use, hands its register on to the result of the instruction that uses it.
	bool canReuse(Ref r) const {
		if (!nir::isValueRef(r) || (f_->inlined && f_->insts[r].op == static_cast<uint16_t>(N::BlockArg))) {
			return false;
		}
		return f_->deferred[r] == 0 && f_->useCount[r] == 1 && f_->blockOf[r] == f_->block && f_->regs[r].is_valid();
	}

	/// The destination register for value `id`, the register of `candidate` when that dies here.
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

	Vec destXmm(uint32_t id, Ref candidate, TypeId t, bool* reused = nullptr) {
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
		return defXmm(id, t);
	}

	void bindResult(uint32_t id, const AsmReg& r) {
		F().regs[id] = std::holds_alternative<Gp>(r) ? Reg(std::get<Gp>(r)) : Reg(std::get<Vec>(r));
	}

	/// The register of block argument `k` of block `b`.
	Reg argRegOf(uint32_t b, uint32_t k) {
		const auto id = F().blocks[b].first + k;
		if (!F().regs[id].is_valid()) {
			const auto t = static_cast<TypeId>(F().insts[id].type);
			F().regs[id] = nir::isExtension(t) ? extensions_.type(t).newRegister(t)
			               : isFp(t)           ? Reg(newXmm(t))
			                                   : Reg(newInt64(cc));
		}
		return F().regs[id];
	}

#include "X64LoweringAnalysis.inc.hpp"

	// ---- functions --------------------------------------------------------------------------------------------

	void lowerFunction(uint32_t function) {
		Fn& fn = functionState_;
		prepare(fn, function);
		f_ = &fn;
		analyzeUses();
		analyzeCounters();
		threadBranches();
		markFusedCompares();
		markFloatSelects();
		const auto& record = m_.functions[function];
		cc.add_func(nodes_[function]);
		if (fn.hasExtensions) {
			for (const auto& extension : extensions_) {
				extension->beginFunction(nodes_[function], fn.insts);
			}
		}

		fn.labels.reserve(fn.blocks.size());
		for (size_t b = 0; b < fn.blocks.size(); ++b) {
			fn.labels.push_back(cc.new_label());
		}

		// the parameters: the arguments of the entry block, each copied out of its ABI register
		for (uint32_t k = 0; k < fn.blocks[0].argCount; ++k) {
			const auto id = fn.blocks[0].first + k;
			const auto t = static_cast<TypeId>(fn.insts[id].type);
			if (isFp(t)) {
				Vec abi = newXmm(t);
				nodes_[function]->set_arg(k, abi);
				Vec value = defXmm(id, t);
				cc.movaps(value, abi);
			} else {
				Gp abi = newInt64(cc);
				nodes_[function]->set_arg(k, abi);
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
		if (!f.threading.empty()) {
			// (an edge that comes later may be the first that writes them)
			for (uint32_t k = 0; k < block.argCount; ++k) {
				if (!isConstantArgument(b, k)) {
					argRegOf(b, k);
				}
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
			Vec x = newXmm(t);
			cc.xorps(x, x);
			cc.ret(x);
		} else {
			Gp g = newInt64(cc);
			cc.xor_(g, g);
			cc.ret(g);
		}
	}

	Label exitLabel() {
		if (!F().exitLabel.is_valid()) {
			F().exitLabel = cc.new_label();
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
		const SourceNotes::Scope note(notes_, F().index, id);
		const nir::Inst& inst = F().insts[id];
		const auto op = static_cast<N>(inst.op);
		if ((F().deferred[id] & kUpdate) != 0) {
			return op == N::Store ? lowerUpdate(inst) : void();
		}
		// an extension operation; the switch below names every core operation, so that a new one does not compile
		// until it is lowered here
		if (!nir::isCoreOp(inst.op)) {
			if (const Reg result = extensions_.operation(inst.op).lower(inst); result.is_valid()) {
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
			return lowerBr(id, inst);
		case N::CondBr:
			return lowerCondBr(id, inst);
		case N::Ret:
			return lowerRet(inst);
		case N::Resume:
			cc.jmp(exitLabel());
			return;
		case N::BlockArg:
		case N::Assign:
		case N::Var:
		case N::LoopAttributes:
			throw NotImplementedException("asmjit: the operation " + std::string(nir::coreOpInfo(inst.op)->name) +
			                              " is not lowered as an instruction");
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

// The parts in the order of their declarations, which the formatter would sort by name.
// clang-format off
#include "X64LoweringArithmetic.inc.hpp"
#include "X64LoweringCompare.inc.hpp"
#include "X64LoweringMemory.inc.hpp"
#include "X64LoweringControlFlow.inc.hpp"
#include "X64LoweringCalls.inc.hpp"
	// clang-format on
};

} // namespace

NirLowerResult lowerNirModule(const nir::Module& module, ::asmjit::JitRuntime& runtime, const engine::Options& options,
                              const DumpHandler& dumpHandler, CompilationStatistics* statistics,
                              const nirbackend::HostEnvironment& host) {
	CodeHolder code;
	code.init(runtime.environment(), runtime.cpu_features());
	ThrowOnError errHandler;
	code.set_error_handler(&errHandler);

	// Only pay the formatting/logging cost when the corresponding dump is requested.
	const bool dumpAsmjitIR = dumpHandler.shouldDump("after_asmjit_generation");
	const bool dumpAssembly = dumpHandler.shouldDump("after_asmjit_assembly");
	StringLogger asmLogger;
	if (dumpAssembly) {
		code.set_logger(&asmLogger);
	}

	// Gated by `asmjit.enableIntrinsics` (default true); when off there are no handlers and every intrinsic call is
	// the ordinary call of its fallback.
	std::shared_ptr<const AsmJitIntrinsicManager> handlers;
	if (options.getOptionOrDefault<bool>("asmjit.enableIntrinsics", true)) {
		handlers = AsmJitIntrinsicPluginRegistry::instance().handlers();
	}
	static const AsmJitIntrinsicManager noHandlers;
	const auto& intrinsicManager = handlers != nullptr ? *handlers : noHandlers;

	Lowerer lowerer(module, code, options, statistics, intrinsicManager, host, dumpAsmjitIR || dumpAssembly);
	std::string asmjitIR;
	lowerer.run(dumpAsmjitIR ? &asmjitIR : nullptr);

	// label offsets while the code is still in the CodeHolder (before the runtime takes it)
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
