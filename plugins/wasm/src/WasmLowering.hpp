#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/passes/Legalization.hpp"
#include "nautilus/wasm/wasm.hpp"
#include <array>
#include <cstdint>
#include <functional>

namespace nautilus::wasm::detail {

/// What the lowering needs of the process if the binary runs in the process that makes it, which is a WebAssembly
/// program itself (plugins/wasm/engine). An address is a constant of the code then, and not an import by name. The
/// address of a function is its index in the function table of the process, and a function is imported from `MODULE`
/// under that index as its name.
struct HostProcess {
	static constexpr const char* MODULE = "table";

	/// The address of a `pointers` entry.
	std::function<const void*(uint32_t)> pointer;
	/// The address of a runtime binding.
	std::function<const void*(uint32_t)> binding;
	/// The native function that an intrinsic callee is.
	std::function<const void*(uint32_t)> intrinsic;
	/// The address that function `f` of the module will have.
	std::function<const void*(uint32_t)> function;
	/// The cell that holds the address of an imported callee, and a function that a call which may throw goes through:
	/// it takes that address before the arguments. The function can be null.
	struct ImportSlot {
		const void* cell = nullptr;
		const void* thunk = nullptr;
	};
	std::function<ImportSlot(uint32_t)> import;
	/// `nautilus_rt_throw_arith` and `fmod`.
	const void* throwArith = nullptr;
	const void* fmod = nullptr;
	/// `PACK_TABLE`, or null.
	const void* packTable = nullptr;
};

/// For each set of lanes of 4 bytes, the operand of `i8x16.swizzle` that moves them to the front. Bit k of the index
/// stands for lane k.
constexpr auto PACK_TABLE = [] {
	std::array<std::array<uint8_t, 16>, 16> table {};
	for (uint32_t mask = 0; mask < 16; ++mask) {
		uint32_t to = 0;
		for (uint32_t from = 0; from < 16; ++from) {
			if ((mask >> (from / 4) & 1) != 0) {
				table[mask][to++] = static_cast<uint8_t>(from);
			}
		}
		while (to < 16) {
			table[mask][to++] = 0x80; // a zero
		}
	}
	return table;
}();

/// The WebAssembly module of `module`, which must be a valid SSA-level module without extension types and operations
/// but those of `extensionTarget` (`passes::legalizeExtensions` removes the others). Nothing of the process is read: a
/// `pointers` entry is used by its name, and one without a name is a `WasmError`.
///
/// What the lowering does with NIR:
///
///  - **Values** are locals. `bool`, `i8`, `i16` and `i32` are `i32`, with the unused upper bits of a narrow integer
///    kept 0; `i64` is `i64`, and so is a `ptr`, whose arithmetic is that of NIR then. An address is an `i32`, or an
///    `i64` with `Options::memory64`, only where it accesses memory, in signatures, and in globals. An `i64` or a
///    `ptr` of which every use reads the lower 32 bits only, as most of what becomes a 32-bit address, is computed in
///    `i32`. A value with one use in its block stays on the operand stack instead of in a local, if nothing between
///    the two can change what it computes.
///  - **Control flow** is structured from the dominator tree (N. Ramsey, "Beyond Relooper", ICFP 2022): a block that
///    several forward edges enter follows a `block`, a loop header opens a `loop`, every other block is written where
///    the one edge to it is. A function with an irreducible loop gets a `loop` around a `br_table` instead.
///  - **Exceptions** are those of WebAssembly (`try_table`, `throw_ref`): an instruction with a landing pad runs in a
///    `try_table` that catches everything and continues at the pad, `resume` rethrows. A failing check of a division
///    calls the import `nautilus_rt_throw_arith`, which throws.
///  - **Stack slots** (`alloca`) are in linear memory, below `__stack_pointer`, which grows down as in the C ABI of
///    WebAssembly. A function that moved it puts it back when it returns and when an exception leaves or enters it.
///
/// With `process`, the binary is one for that process, whose pointers have 64 bits: `options` must import the memory, a
/// `ptr` in a signature and `__stack_pointer` are `i64`, and `Options::memory64` says which addresses the memory and
/// which indices the function table has. The data objects are those in `module`, and every function is an export, under
/// its index. `module` must outlive the instance.
Module lower(const nir::Module& module, const Options& options, const HostProcess* process = nullptr);

/// The extension types and operations that `lower` takes: those of the SIMD plugin, if Nautilus is built with it.
passes::ExtensionTarget extensionTarget();

/// Runs the required passes of the plugins on `module`, removes the extension types and operations that `lower` does
/// not take (each becomes its expansion, or a call of its fallback, which the binary imports as `name@version`) and
/// lowers it.
Module prepareAndLower(const nir::Module& module, const Options& options);

} // namespace nautilus::wasm::detail
