#pragma once

#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Types.hpp"
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace nautilus::nir {
class Module;
}
namespace nautilus::tracing {
class TracingInterface;
struct TypedValueRef;
} // namespace nautilus::tracing

namespace nautilus::ext {

/// What a field a, b or c of an extension instruction holds (13-nir-spec.md §5.11.1).
enum class FieldKind : uint8_t { Unused, Value, Const, Imm, List };
/// What a word of the `extra` payload holds.
enum class WordKind : uint8_t { Value, Const, Imm, Pointer, Type };

/// The operand shape: the core verifier, canonicalizer, loader, printer and parser use only this, never plugin code.
/// A `list` payload is `[n, w0 ... wn-1]` with `n = prefix.size() + k * group.size()` for some k >= 0 (k = 0 without a
/// group).
struct OperandShape {
	FieldKind a = FieldKind::Unused, b = FieldKind::Unused, c = FieldKind::Unused;
	std::vector<WordKind> prefix;
	std::vector<WordKind> group;
};

enum OpTrait : uint8_t {
	TraitPure = 1,
	TraitCommutative = 2,
	TraitIdempotent = 4,
	/// No value of an extension type that was defined before the operation is used after it (`vzeroupper` clears the
	/// registers they are in). Passes do not move such values out of a loop that has the operation in it.
	TraitEndsExtensionValues = 8,
};
enum class EffectClass : uint8_t { None, Read, Write, ReadWrite };

/// Operand and result constraints, checked by the core verifier before the `verify` hook.
struct Signature {
	/// Number of value operands (`value` fields and `value` payload words, constants included).
	uint8_t operands = 0;
	/// The result type, or Void for none; `resultFromOperand` takes the type of that operand instead (255: unused).
	nir::TypeId result = nir::TypeId::Void;
	uint8_t resultFromOperand = 255;
	/// As `result`: the instruction says which type it has, and the `verify` hook checks it (a load, a cast).
	static constexpr auto ANY_RESULT = static_cast<nir::TypeId>(255);
	/// The type of each operand; empty: not checked by the core (only allowed for an operation without a native
	/// fallback, whose C signature they give).
	std::vector<nir::TypeId> operandTypes = {};
};

/// A name for a few operations that are recorded together, for callers that name operations and know neither flags nor
/// immediates: the C API and what is built on it (04 §3.3.1). It exists while code is recorded only, NIR has no
/// instruction for it.
struct ComposedOpInfo {
	std::string name;
	uint32_t version = 1;
	uint32_t minCompatibleVersion = 1;
	/// The result and the type of each operand, all of them stated.
	nir::TypeId result = nir::TypeId::Void;
	std::vector<nir::TypeId> operandTypes = {};
	/// What it records may throw. The C API then has it as a function, `nautilus_build_call_intrinsic`.
	bool mayThrow = false;
	/// Records the operations for operands of these types and returns the result (anything for Void).
	std::function<tracing::TypedValueRef(tracing::TracingInterface&, std::span<const tracing::TypedValueRef>)> record;
};

/// What the simplification hook of an operation sees of the function being converted (04 §3.3). The hook answers with a
/// value that replaces the instruction (one of its operands, an operand of a definition, or a constant), or `NONE`.
class SimplifyContext {
public:
	virtual ~SimplifyContext() = default;
	/// The value operands, constants included, in the order of the signature.
	std::span<const nir::Ref> operands;
	/// The `flags` of the instruction.
	uint8_t flags = 0;

	/// The instruction that defines a value, null for a parameter, a block argument and a constant. Valid until the
	/// next call of the hook; `extensionOperands` gives the operands of an extension instruction.
	[[nodiscard]] virtual const nir::Inst* definition(nir::Ref value) const = 0;
	[[nodiscard]] virtual std::vector<nir::Ref> extensionOperands(nir::Ref value) const = 0;
	/// The bits of a constant of a core type.
	[[nodiscard]] virtual std::optional<uint64_t> constant(nir::Ref value) const = 0;
	/// The bytes of a constant of an extension type, empty if `value` is not one.
	[[nodiscard]] virtual std::span<const std::byte> constantBytes(nir::Ref value) const = 0;
	virtual nir::Ref makeConstant(nir::TypeId type, uint64_t bits) = 0;
	/// A constant of an extension type: `bytes` has the size of the type.
	virtual nir::Ref makeConstant(nir::TypeId type, std::span<const std::byte> bytes) = 0;
};

/// The instructions an expansion emits in the place of an extension operation (04 §3.3). A value of a multi-part type
/// is its 64-bit parts, lowest first; a value of any other extension type is the address of its slot.
class ExpandContext {
public:
	virtual ~ExpandContext() = default;
	uint8_t flags = 0;

	/// Part `part` of the multi-part operand `operand`, or the operand itself for a core type (`part` 0).
	[[nodiscard]] virtual nir::Ref operand(uint32_t operand, uint32_t part = 0) const = 0;
	/// Appends a core instruction and returns its value. `c` may not be a list.
	virtual nir::Ref emit(nir::Op op, nir::TypeId type, uint8_t flags, uint32_t a, uint32_t b = 0, uint32_t c = 0) = 0;
	virtual nir::Ref constant(nir::TypeId type, uint64_t bits) = 0;
	/// Sets part `part` of the result (the result itself for a core type). Every part must be set.
	virtual void setResult(uint32_t part, nir::Ref value) = 0;
};

/// An extension operation (named ExtOpInfo: nir::OpInfo is the core opcode table row). Extension operations never throw
/// and are never terminators (13 §5.11).
struct ExtOpInfo {
	std::string name; // "simd.add"
	uint32_t version = 1;
	uint32_t minCompatibleVersion = 1;
	Signature sig;
	OperandShape shape;
	uint8_t traits = 0;
	/// The bits of the instruction's `flags` that select the unsigned form of the operation, if it has one (`div`-like
	/// operations: bit 0). `ext::isUnsignedOp` answers for an instruction from it, so a plugin never switches on the
	/// sign of a type: NIR values are signless (06 §4).
	uint8_t unsignedFlags = 0;
	EffectClass effects = EffectClass::None;
	/// Plugin check run after the core checks; returns an error message, empty if the instruction is valid.
	std::function<std::string(const nir::Module&, const nir::Inst&)> verify;
	/// Constant folding and algebraic simplification during the conversion (`Pure` operations only).
	std::function<nir::Ref(SimplifyContext&)> simplify;
	bool portable = true;
	/// The fallback is mandatory: a native function in the pointer convention (04 §3.3), or an expansion applied by
	/// legalization. Target-restricted operations (targets != 0) may omit both.
	void* nativeFallback = nullptr;
	/// Emits the operation as core instructions. Used where a backend has no handler of its own; an operation with a
	/// native fallback as well can be run both ways (`ir.expandExtensions`), which is how the two are compared.
	std::function<void(ExpandContext&)> expand;
	/// Stands for a fallback: the plugin has a required pass at `PassPoint::Legalization` that expands the operation
	/// where the backend does not lower it. For operations whose best expansion depends on the instructions around
	/// them.
	bool legalizedByPass = false;
	/// The intrinsic that stands for the native fallback, `intrinsic(id)` with the name of the operation: the calls
	/// that legalization makes name it, so they are as portable as the operation and the handlers of a backend find
	/// them by address. Set by the registry.
	uint32_t fallbackIntrinsic = nir::NONE;
	/// Bit set of targets the operation is valid on; 0 means all.
	uint32_t targets = 0;
};

/// An intrinsic: a function a plugin registers by name, with a native fallback (13 §4.6.1). Its identity does not
/// depend on any backend; backend lowerings attach by name.
struct IntrinsicInfo {
	std::string name; // "builtin.prefetch"
	uint32_t version = 1;
	uint32_t minCompatibleVersion = 1;
	/// The NIR signature as type words (13 §4.5.1): the result first, then the parameters.
	std::vector<uint32_t> signature;
	/// Attribute bits (13 §4.6.2).
	uint32_t attrs = 0;
	/// The native function that defines the semantics.
	void* fallback = nullptr;
	/// Calls the fallback and captures an exception it throws; required unless the attributes have `noUnwind`.
	void* captureThunk = nullptr;
	/// The link symbol of the fallback, for code that is compiled ahead of time (docs/plans/nautilus-0.4/21-aot.md
	/// §4.5): a function of the C library, or `nautilus_<plugin>_rt_*` in the library `nautilus-<plugin>-rt`, which
	/// does not depend on `nautilus`. Empty if there is none: such code then cannot call the intrinsic.
	std::string linkName;
};

} // namespace nautilus::ext
