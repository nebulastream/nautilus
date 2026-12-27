#pragma once

#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/options.hpp"
#include <functional>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/MLIRContext.h>
#include <mlir/IR/OwningOpRef.h>
#include <string>
#include <vector>

namespace nautilus::compiler::mlir {

/// The hook for the types and operations of extensions (the SIMD plugin maps `!simd.vec` and friends through it): the
/// MLIR type of an extension `TypeId`, and the lowering of an extension instruction. Plugins register theirs from
/// static initializers, before the first engine.
class NirExtensionHooks {
public:
	using TypeMapper = std::function<::mlir::Type(::mlir::MLIRContext&)>;
	/// Lowers extension instruction `inst` of module `m` given its lowered operands, the values of its fields
	/// and then of its list; returns its result (null for
	/// `void`). The builder is positioned at the instruction.
	using OpLowering = std::function<::mlir::Value(::mlir::OpBuilder&, ::mlir::Location, const nir::Module& m,
	                                               const nir::Inst& inst, llvm::ArrayRef<::mlir::Value> operands)>;

	static NirExtensionHooks& instance();
	void registerType(nir::TypeId type, TypeMapper mapper);
	void registerOp(uint16_t op, OpLowering lowering);
	[[nodiscard]] const TypeMapper* type(nir::TypeId type) const;
	[[nodiscard]] const OpLowering* op(uint16_t op) const;

private:
	std::unordered_map<uint8_t, TypeMapper> types_;
	std::unordered_map<uint16_t, OpLowering> ops_;
};

/// Whether the value is the constant null pointer, as `ptr.const null` is lowered.
bool isNullPointer(::mlir::Value pointer);

/// The MLIR module of a NIR module and the native functions it calls: the JIT resolves `proxySymbols[i]` to
/// `proxyAddresses[i]`.
struct MLIRNirModule {
	::mlir::OwningOpRef<::mlir::ModuleOp> module;
	std::vector<std::string> proxySymbols;
	std::vector<void*> proxyAddresses;
	/// Of a persistable lowering: what the external symbols of the module refer to. `proxySymbols` is empty then.
	std::vector<nir::PayloadImport> imports;
};

/// How the lowering refers to what lies outside the module.
enum class NirLinkage {
	/// Host addresses as constants, for code that this process compiles and runs.
	InProcess,
	/// Every reference is an external symbol that the import table describes (07 §2.1), for a native payload.
	Persistable,
};

/// The personality routine of a persistable module.
constexpr const char* PAYLOAD_PERSONALITY = "nautilus_rt_personality";
constexpr const char* PAYLOAD_THROW_ARITH = "nautilus_rt_throw_arith";
/// Before the name that a plugin registered for what its code refers to (`ImportClass::RegisteredSymbol`).
constexpr const char* PAYLOAD_REGISTERED_PREFIX = "__nautilus_sym_";

/// What the lowering needs to point DWARF at the text form of the module (D14). The text is written to `sourceFile` by
/// the caller; `lines` says where each instruction, block and function of the module lies in it (the side output of the
/// NIR printer, which replaces 0.3's `IRLocationPass`).
struct NirDebugInfo {
	/// The file the locations name.
	std::string sourceFile;
	const nir::PrintLines* lines = nullptr;
	/// `debug`: every value gets a shadow slot and a `dbg.declare`, so that a debugger can print it. Without it
	/// (`perf`, `perf.sample`) the locations give a line table and region scopes only.
	bool storeValues = false;
};

/// Lowers every function of the SSA module `module` to `func.func` (blocks and terminators to `cf`, arithmetic to
/// `arith`, memory and pointers to `llvm`), with the checks of D10 and the saturating casts of D11 spelled out.
/// `intrinsics` may be null. With `debug`, every operation carries a location in the text form and, in a function
/// traced inside `region()`s, the nesting of the region (the module's debug sections, 13 §4.9). Verifies the result
/// once. Throws if the module cannot be lowered. A `Persistable` lowering needs a module without imports.
MLIRNirModule lowerNirToMLIR(::mlir::MLIRContext& context, const nir::Module& module,
                             const nirbackend::HostEnvironment& host, const engine::Options& options,
                             const MLIRIntrinsicManager* intrinsics, const NirDebugInfo* debug = nullptr,
                             NirLinkage linkage = NirLinkage::InProcess);

} // namespace nautilus::compiler::mlir
