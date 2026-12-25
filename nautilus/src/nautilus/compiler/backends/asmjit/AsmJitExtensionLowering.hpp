#pragma once

// How a plugin lowers its extension operations and types (04-extensions.md §3.4) in the asmjit backend. The function
// lowering (X64NirLowering.cpp, A64NirLowering.cpp) knows integers, addresses and scalar floats; the values of
// extension types are registers it only passes on. The SIMD plugin lowers its vectors this way.

#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include <memory>
#include <optional>
#include <span>
#include <vector>
#if defined(__x86_64__) || defined(_M_X64)
#include <asmjit/x86.h>
#else
#include <asmjit/a64.h>
#endif

namespace nautilus::compiler::asmjit {

/// The instruction set that the backend is built for.
#if defined(__x86_64__) || defined(_M_X64)
namespace arch = ::asmjit::x86;
#else
namespace arch = ::asmjit::a64;
#endif

/// How an extension lowering reads the operands of an instruction; the function lowering implements it.
class ExtensionOperands {
public:
	virtual ~ExtensionOperands() = default;
	/// An integer, bool or pointer in a 64-bit register, with garbage above the width of its type.
	virtual arch::Gp gpOperand(nir::Ref r) = 0;
	/// A scalar float, in the low lane of the register.
	virtual arch::Vec floatOperand(nir::Ref r) = 0;
	/// The register of a value of an extension type.
	virtual const ::asmjit::BaseReg& extensionOperand(nir::Ref r) = 0;
	/// The memory of `size` bytes at the pointer `r`. Folds the computation of the address into the operand if
	/// `ExtensionLowering::accessesMemoryAtFirstOperand` holds for the operation and the target can.
	virtual arch::Mem addressOperand(nir::Ref r, uint32_t size) = 0;
	[[nodiscard]] virtual std::optional<uint64_t> constantOperand(nir::Ref r) const = 0;
	[[nodiscard]] virtual nir::TypeId operandType(nir::Ref r) const = 0;
};

/// The lowering of the operations and types of one plugin, for one module. The methods are called while the functions
/// of the module are emitted, one after the other.
class ExtensionLowering {
public:
	virtual ~ExtensionLowering() = default;

	/// Whether the operation reads or writes memory at its field `a` and asks for it with `addressOperand`.
	[[nodiscard]] virtual bool accessesMemoryAtFirstOperand(uint16_t opcode) const = 0;

	/// Before the first instruction of a function that uses extension operations of any plugin, and behind the last
	/// one.
	virtual void beginFunction(::asmjit::FuncNode* function, std::span<const nir::Inst> insts) = 0;
	virtual void endFunction(::asmjit::FuncNode* function) = 0;
	/// Before each block: what is only known within one is forgotten here.
	virtual void beginBlock() {
	}

	/// A register for a value of a type of this lowering.
	virtual ::asmjit::BaseReg newRegister(nir::TypeId type) = 0;
	/// Whether the register needs `move` to be copied: it is no general one and holds more than a scalar float does.
	[[nodiscard]] virtual bool ownsRegister(const ::asmjit::BaseReg& r) const = 0;
	/// Another register like `r`, and a copy between two.
	virtual ::asmjit::BaseReg newRegisterLike(const ::asmjit::BaseReg& r) = 0;
	virtual void move(const ::asmjit::BaseReg& dst, const ::asmjit::BaseReg& src) = 0;

	/// Emits an instruction; returns the register of its result, invalid if it has none.
	virtual ::asmjit::BaseReg lower(const nir::Inst& inst) = 0;
};

/// What a plugin registers: which operations and types it lowers, and how to make the lowering of a module. What
/// nobody lowers, the backend legalizes before (passes/Legalization.hpp).
struct ExtensionLoweringFactory {
	bool (*lowersOperation)(uint16_t opcode) = nullptr;
	bool (*lowersType)(nir::TypeId type) = nullptr;
	std::unique_ptr<ExtensionLowering> (*create)(const nir::Module& module, arch::Compiler& compiler,
	                                             ExtensionOperands& operands, const engine::Options& options) = nullptr;
};

/// The extension lowerings of the process. Plugins register theirs from static initializers, before the first engine.
class ExtensionLowerings {
public:
	static ExtensionLowerings& instance();
	void registerFactory(const ExtensionLoweringFactory& factory) {
		factories_.push_back(factory);
	}
	[[nodiscard]] const std::vector<ExtensionLoweringFactory>& factories() const {
		return factories_;
	}
	[[nodiscard]] bool lowersOperation(uint16_t opcode) const;
	[[nodiscard]] bool lowersType(nir::TypeId type) const;

private:
	std::vector<ExtensionLoweringFactory> factories_;
};

/// The extension lowerings of one module: none unless it uses extension operations.
class ModuleExtensions {
public:
	ModuleExtensions(const nir::Module& module, arch::Compiler& compiler, ExtensionOperands& operands,
	                 const engine::Options& options);

	/// The lowering of the operation or type; throws if there is none.
	[[nodiscard]] ExtensionLowering& operation(uint16_t opcode) const;
	[[nodiscard]] ExtensionLowering& type(nir::TypeId type) const;
	/// The lowering that has to copy the register, or null.
	[[nodiscard]] ExtensionLowering* ownerOf(const ::asmjit::BaseReg& r) const;

	[[nodiscard]] auto begin() const {
		return lowerings_.begin();
	}
	[[nodiscard]] auto end() const {
		return lowerings_.end();
	}

private:
	std::vector<std::unique_ptr<ExtensionLowering>> lowerings_; ///< in the order of the factories
};

} // namespace nautilus::compiler::asmjit
