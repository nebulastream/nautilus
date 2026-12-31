#pragma once

#include "nautilus/Module.hpp"
#include "nautilus/Symbols.hpp"
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

/**
 * @file wasm.hpp
 * @brief WebAssembly from compiled modules (docs/wasm.md).
 *
 * A compiled module keeps its NIR. `compileModule` turns it into a WebAssembly module that computes the same as the
 * module does here: a binary for a browser, an edge runtime or any other WebAssembly engine, which this process does
 * not run.
 *
 * @code
 * nautilus::SymbolTable symbols;                       // the native functions the traced code calls, by name
 * symbols.add("hash", &hash);
 * engine.setSymbolNamer(symbols.namer());
 * engine.setSymbolResolver(symbols.resolver());        // the module runs here as well
 * auto compiled = module.compile();
 * auto wasm = nautilus::wasm::compileModule(compiled);  // wasm.bytes: the binary; wasm.imports: what it needs
 * @endcode
 *
 * The functions the module exports are the exports of the binary, under their names. What the module takes from this
 * process becomes an import, by name: a native function (the name a `SymbolNamer` gave it), an intrinsic of a plugin
 * (`name@version`), a runtime binding and a traced address (globals that hold their address). A module with an address
 * that has no name cannot leave the process, as for a portable image (`saveModule`): `WasmError` says which.
 */
namespace nautilus::wasm {

/// How the binary is laid out and what it expects of its host.
struct Options {
	/**
	 * @brief Addresses are 64-bit (the memory64 feature, WebAssembly 3.0) instead of 32-bit.
	 *
	 * Off, a `ptr` is an `i32` in the signatures of the binary and in the globals that hold addresses. Inside a
	 * function it has 64 bits in both modes, so that arithmetic on addresses is the one of NIR; the lower half
	 * addresses the memory. In memory a pointer has the 8 bytes that it has in NIR in both modes, so the layout of the
	 * data that the traced code reads is the one of the process that traced it.
	 */
	bool memory64 = false;
	/**
	 * @brief The binary imports its memory, stack pointer and function table instead of defining them.
	 *
	 * Off, the binary is self-contained: it defines and exports `memory`, `__stack_pointer`, `__heap_base` (the first
	 * address after its stack and data) and, if it uses function addresses, `__indirect_function_table`.
	 *
	 * On, several binaries can share one memory with a runtime. The binary imports `memory`, `__stack_pointer`,
	 * `__memory_base` (where the host put its data) and, if it uses function addresses, `__indirect_function_table`
	 * and `__table_base`, all from `importModule`. Its `dylink.0` section says how much memory and how many table
	 * elements it needs, as in the dynamic-linking convention of the WebAssembly tools.
	 */
	bool importMemory = false;
	/// The size in bytes of the stack that a self-contained binary reserves for the `alloca` slots of its functions.
	uint32_t stackSize = 64 * 1024;
	/// The module name of every import that is not a function of another Nautilus module.
	std::string importModule = "env";
	/// Write the names of the functions into the binary (the `name` section), for the stack traces of an engine.
	bool names = true;
	/// Describe the module in the section `nautilus`: the types of the signatures as NIR has them (the binary does not
	/// say which `i32` is a `bool`, unsigned or a pointer) and the objects that imported globals point to. The
	/// JavaScript library needs it.
	bool interfaceSection = true;
	/**
	 * @brief Intrinsics that WebAssembly has an instruction for are that instruction and not an import.
	 *
	 * `core.memcpy`, `core.memmove` and `core.memset` (bulk memory), and of the `std` plugin `fabs`, `sqrt`, `ceil`,
	 * `floor`, `trunc`, `rint`, `nearbyint`, `copysign`, `countl_zero`, `countr_zero`, `popcount`, and `rotl` and
	 * `rotr` of 32 and 64 bits. A prefetch of the `builtin` plugin is nothing. Off, each is an import as every other
	 * intrinsic.
	 */
	bool inlineIntrinsics = true;
};

/// A module that cannot be expressed in WebAssembly. `code()` is stable and short: `pointer.processLocal` (an address
/// without a name), `extension` (an extension type or operation that nothing expands), `level` (a function that is not
/// SSA), `module` (no NIR, an invalid image), `unsupported`.
class WasmError : public std::runtime_error {
public:
	WasmError(std::string code, const std::string& message)
	    : std::runtime_error("wasm: " + message), code_(std::move(code)) {
	}
	[[nodiscard]] const std::string& code() const noexcept {
		return code_;
	}

private:
	std::string code_;
};

/// (V128 is only in functions with vectors as parameters, which JavaScript cannot call.)
enum class ValueType : uint8_t { I32, I64, F32, F64, V128 };

/// The type of a function of the binary. A narrow integer is an `i32` that holds it extended as its NIR signature
/// says, a `bool` is 0 or 1, and a `ptr` is an `i32`, or an `i64` with `Options::memory64`.
struct FunctionType {
	std::vector<ValueType> params;
	std::optional<ValueType> result;
	/// `(i64, i32) -> f64`
	[[nodiscard]] std::string toString() const;
	bool operator==(const FunctionType&) const = default;
};

/// Something the host has to supply when it instantiates the binary.
struct Import {
	enum class Kind : uint8_t { Function, Global, Memory, Table };
	/// Why the binary needs it.
	enum class Role : uint8_t {
		NativeFunction, ///< a native function that the traced code calls, under the name of its `pointers` entry
		Intrinsic,      ///< the fallback of an intrinsic or of an extension operation of a plugin, `name@version`
		ModuleFunction, ///< a function of another Nautilus module; `module` is the name of that module
		Runtime,        ///< a function of the runtime: `nautilus_rt_throw_arith`, `fmod`
		Binding,        ///< the address of a runtime binding, a mutable global
		Address,        ///< a traced address that has a name, a mutable global
		Linkage,        ///< memory, stack pointer, table and their bases (`Options::importMemory`)
	};
	std::string module;
	std::string name;
	Kind kind = Kind::Function;
	Role role = Role::NativeFunction;
	/// For a function.
	FunctionType type;
	/// For a global: its type and whether it is mutable. For a binding, the size and alignment of the object.
	ValueType globalType = ValueType::I32;
	bool mutableGlobal = false;
	uint32_t size = 0, align = 1;
};

/// A function of the module that the host can call.
struct Export {
	std::string name;
	FunctionType type;
};

/// A WebAssembly module and what its host has to know about it.
struct Module {
	/// The binary.
	std::vector<uint8_t> bytes;
	/// Its imports, in the order of the binary.
	std::vector<Import> imports;
	/// The exported functions of the Nautilus module, in its order.
	std::vector<Export> exports;
	/// The bytes of the data objects and their alignment. With `Options::importMemory` the host reserves them and
	/// passes their address as `__memory_base`.
	uint64_t dataSize = 0;
	uint32_t dataAlign = 1;
	/// The number of elements the binary puts into the function table, from `__table_base` on if it imports the table.
	uint32_t tableSize = 0;
	/// The first address after the stack and the data of a self-contained binary (its export `__heap_base`): the host
	/// may put the buffers that it passes to the functions from here on. 0 with `Options::importMemory`.
	uint64_t heapBase = 0;

	/// One line per import and export, for a person.
	[[nodiscard]] std::string toString() const;
};

/**
 * @brief The WebAssembly module of a compiled module.
 *
 * Every module the compiled module imports from is bundled into it first, as for `saveModule`, so the binary does not
 * depend on another Nautilus module.
 *
 * @throws WasmError if the module has no NIR (it is interpreted), uses an address that has no name, or uses an
 *         extension that has neither an expansion nor a fallback.
 */
[[nodiscard]] Module compileModule(const engine::CompiledModule& module, const Options& options = {});

/// Like the above, naming the addresses that are still raw with @p namer first. The compiled module is unchanged.
[[nodiscard]] Module compileModule(const engine::CompiledModule& module, const SymbolNamer& namer,
                                   const Options& options = {});

/**
 * @brief The WebAssembly module of a NIR image (`saveModule`), without an engine and without tracing.
 *
 * The image must be portable. Its extensions need the plugins that registered them in this process.
 *
 * @throws WasmError as `compileModule`, and with the code `module` for bytes that are not a valid image.
 */
[[nodiscard]] Module compileImage(std::span<const uint8_t> image, const Options& options = {});

} // namespace nautilus::wasm
