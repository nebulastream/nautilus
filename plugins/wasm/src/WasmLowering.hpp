#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/wasm/wasm.hpp"

namespace nautilus::wasm::detail {

/// The WebAssembly module of `module`, which must be a valid SSA-level module without extension types and operations
/// (`passes::legalizeExtensions` removes them). Nothing of the process is read: a `pointers` entry is used by its
/// name, and one without a name is a `WasmError`.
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
Module lower(const nir::Module& module, const Options& options);

/// Runs the required passes of the plugins on `module`, removes its extension types and operations (each becomes its
/// expansion, or a call of its fallback, which the binary imports as `name@version`) and lowers it.
Module prepareAndLower(const nir::Module& module, const Options& options);

} // namespace nautilus::wasm::detail
