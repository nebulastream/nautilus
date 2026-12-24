# Copy-and-Patch Stencil Toolchain

`build_stencils.py` regenerates the checked-in stencil tables used by the tbc
backend's copy-and-patch JIT (`tbc.mode=jit`):

```
nautilus/src/nautilus/compiler/backends/tbc/jit/generated/
  stencils_x86_64_elf.inc      x86-64 Linux (ELF)
  stencils_aarch64_elf.inc     aarch64 Linux (ELF)
  stencils_arm64_macho.inc     arm64 macOS (Mach-O)
```

Each table holds, per opcode, the machine code of the operation (a *stencil*) in
one variant per place its operands can be in: a register, the frame, or a
constant. Each has a list of *holes*, which the runtime stitcher
(`jit/TBCStitcher.cpp`) fills in per instruction: register numbers, frame
offsets, constants and branch targets.

## Regenerating

Normal builds never run this tool: the `.inc` files are committed. Regenerate
after changing `jit/TBCStencilSource.cpp`, `jit/TBCStencilOps.hpp`, `TBCOpcodes.hpp`'s opcode lists, or
the pinned compile flags:

```bash
python3 tools/stencils/build_stencils.py          # all targets
python3 tools/stencils/build_stencils.py --only x86_64_elf
cmake --build build --target tbc-regen-stencils   # same, via CMake
```

The `stencil-check` job of `pr.yml` runs `build_stencils.py --check`: it regenerates all three tables into a
scratch directory and fails if a checked-in table differs (the `// compiler:` line is ignored). A stale table is
regenerated in a commit of its own.

Requirements: **clang++ ≥ 19** (`preserve_none`) and a matching
`llvm-readobj` and `llvm-objdump` on PATH (auto-detected, override with `--clang`/`--readobj`/`--objdump`).
Cross-compilation needs no sysroots — the stencil TU is freestanding.

## How it works

1. `jit/TBCStencilSource.cpp` is compiled per target triple with a pinned flag
   set (`CFLAGS` in the script). It has one function per opcode and placement of
   the operands. The values that live in registers are parameters of the function
   and of its tail call to the next instruction, which keeps them where they are
   (`preserve_none`). Slot offsets, constants and branch targets are undefined
   `_JIT_*` symbols or, on AArch64, magic numbers, whose fields become holes.
2. It is compiled a second time with the operands in different registers. A
   register field that holds the register of an operand in both versions is a
   hole for that operand. Everything outside of the holes has to be identical,
   otherwise the variant is dropped and the stitcher uses another placement.
3. The object file is parsed (llvm-readobj for ELF, a built-in parser for Mach-O,
   llvm-objdump for the instruction boundaries). The extractor is **strict**: an
   unexpected relocation kind, undefined symbol, section or use of the frame
   pointer is a hard error at generation time, so compiler-output surprises can
   never reach the runtime.
4. The `.inc` tables are emitted keyed by opcode *name*. `TBCStencils.cpp`
   resolves the names against the current `Op` enum when it is compiled, so a stale table degrades safely: a
   program touching an opcode with no stencil falls back to the interpreter
   (see `TBCStitcher.cpp`'s bail-out), it never mis-executes.

The jump to the next instruction at the end of a stencil is removed, since
instructions are stitched adjacently.
