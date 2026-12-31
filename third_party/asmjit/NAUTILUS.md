# AsmJit in Nautilus

This directory is AsmJit 1.25, upstream commit
[`dffe1b42b876b15014b0c4b5fb54b125e331ebdb`](https://github.com/asmjit/asmjit/commit/dffe1b42b876b15014b0c4b5fb54b125e331ebdb),
with the patches below. Without the upstream files that a build of Nautilus does not need (`.github`, `.gitignore`,
`.editorconfig`). The root `CMakeLists.txt` adds it with `ASMJIT_STATIC`, `ASMJIT_NO_FOREIGN` and `ASMJIT_NO_UJIT`.

Every patch is marked `[Nautilus]` in the source, and each is one commit, so `git log -- third_party/asmjit` after
the import shows them one by one with their measurements.

## Updating

1. Replace the directory with the new upstream tree and commit it unchanged ("Import AsmJit …").
2. Port the callers (`nautilus/src/nautilus/compiler/backends/asmjit`, the stitcher of `tbc`, the plugins `simd`,
   `builtin` and `std`) in a second commit.
3. Go through the table below patch by patch. For each: has upstream fixed it? If not, does the check in the last
   column still fail or get slower without it? Re-apply only those, one commit each.
4. Checks: `ctest --preset dev`; the same on AArch64 (CI, or a cross build under `qemu-aarch64`); the `asm-diff`
   skill (code size and loop instruction counts against the 0.3 baseline, the assembly of the `.nir` programs before
   and after); `tools/latency/run-callgrind-local.sh` for compile time.

Two things the 1.25 API does differently from 1.13 that are easy to miss:

- `new_gp32()`, `new_gp64()` and `new_gp_ptr()` make **unsigned** registers (`newInt32()` and `newInt64()` were
  signed). AsmJit sign-extends an incoming narrow argument only into a signed register, so the lowerings use
  `newInt32(cc)`, `newInt64(cc)` and `newIntPtr(cc)` of `AsmJitRegister.hpp`.
- The AArch64 assembler validates more: `add x, x, x, sxtw` and `ldrb x, [mem]` are `InvalidInstruction`; the
  extended operand must be the W register.

## Patches

Compile time is the instruction count of the backend under callgrind, on the asmjit cases of the latency corpus,
as a ratio to the tree without the patch.

### Correctness

| Patch | Files | Without it |
|---|---|---|
| `bt mem, reg`: the tested value must not become its spill slot, because the instruction then reads the bit string that starts there | `x86/x86_ra_pass.cpp` | `nir-run-asmjit-*bittests` fail |
| `vpsll*`/`vpsrl*`/`vpsra*`/`vpermil*`/`vpermq`/`vpermpd` with a register count: the second operand cannot be memory | `x86/x86_ra_pass.cpp` | `nir-run-asmjit-optional-avx2-spilled` fails |
| `kmovw r32, m16` does not exist and the assembler accepts it; rewritten to `movzx` like `kmovb` | `x86/x86_ra_pass.cpp` | `nir-run-asmjit-*vectors`, `-vectorloops` fail |
| x86: a `float` argument on the stack takes a whole slot (upstream advances by 4 bytes) | `x86/x86_func.cpp` | every stack argument after a `float` is read 4 bytes too low on x86-64 (the test of #675) |
| A frame larger than a page touches each of its pages from the top down | `x86/x86_emit_helper.cpp`, `arm/a64_emit_helper.cpp` | a large frame reaches past the guard page below the stack |
| AArch64 frame: FP and LR are counted together, as the prolog saves them (a bug of 1.25, not of 1.13) | `core/func.cpp` | stack arguments are read 16 bytes too low in a function with calls and an odd number of saved registers: `function-ptr-tests/convertingCalls` crashes on AArch64 |
| Liveness skips unreachable predecessors, which have no live bits (a bug of 1.25, not of 1.13) | `core/ra_pass.cpp` | null dereference in `build_liveness()`: "vectorized loops on every backend" (`asmjit auto constantBranches`) crashes on AArch64 |
| An unsigned 8, 16 or 32-bit stack argument is loaded into the W half of its register | `arm/a64_emit_helper.cpp` | `ldrb x12, [sp]`: `nir-run-asmjit-stackargs` fails on AArch64 |
| Apple AArch64: a stack argument occupies its own size and is aligned to it (upstream: at least 4 bytes) | `arm/a64_func.cpp` | arguments after an 8 or 16-bit stack argument are misplaced on macOS |
| A stack argument is stored with the width of its type | `arm/a64_ra_pass.cpp` | overwrites the packed arguments that follow on macOS |

### Generated code

| Patch | Files | Without it |
|---|---|---|
| Loop weights: a use in a loop counts for the times it runs | `core/ra_pass.cpp`, `core/ra_cfg_block_p.h`, `core/ra_reg_p.h` | inner loops reload from the stack ("the innermost loop keeps its values in registers" fails) |
| Call survival: a register that is live across a call prefers one the call preserves | `core/ra_pass.cpp` | `externalCallLoop`, `manyArgsNative`, `throwingCallLoop` spill around every call |
| Copy partners: registers that a move connects share a home | `core/ra_pass.cpp`, `core/ra_reg_p.h` | 28 of the 41 asm-diff kernels get longer loops (`countNonZero` 6 → 10) |
| A value without a home register gets a free register and stays there; `spill_regs_before_loop()` decides once, before a loop, what is in registers at its start (#698) | `core/ra_local.cpp`, `core/ra_local_p.h`, `core/ra_pass.cpp`, `core/ra_cfg_block_p.h` | loop variables go through the stack in every iteration (`filterAfterCall`) |
| A masked blend (`vpblendm*`, `vblendmp*`) does not read its destination | `x86/x86_inst_api.cpp` | AVX-512: loads of a slot nobody wrote, a register held around loops (`maskedloads` 239 → 289 lines) |

### Compile time

| Patch | Files | Ratio |
|---|---|---|
| Occupancy masks for bin packing instead of merged span lists | `core/ra_pass.cpp` | `loopBody 10000`: 252M → 63M |
| The read/write information of the last 64 instruction shapes is remembered | `x86/x86_ra_pass.cpp`, `core/ra_inst_p.h` | 0.905 |
| The local allocator stops after the first register group where an instruction has no other | `core/ra_local.cpp` | 0.973 |
| Immediate call arguments stay immediates until `emit_pre_call()` | `x86/x86_ra_pass.cpp`, `arm/a64_ra_pass.cpp` | calls 0.725 |
| The instructions that refer to a work register are not collected | `core/ra_pass.cpp` | 0.966 |
| The calls of a signature share one `FuncDetail` | `core/compiler.h`, `core/compiler.cpp` | calls 0.925 |
| Only assigned registers are looked at among those a call clobbers | `core/ra_local.cpp` | calls 0.94; without it the `calls` rows of the callgrind gate fail |
| `spill_after_allocation()` is skipped when every register has a home | `core/ra_pass.cpp` | 0.99; without it the `straight` and `loopBody` rows of the callgrind gate fail |
| The cost of spilling a work register is calculated once (#702) | `core/ra_local.cpp`, `core/ra_local_p.h` | matters with more live values than registers |
| Register assignments are copied and reset by the assigned registers only (#508) | `core/ra_assignment_p.h`, `core/ra_local.cpp` | 1,000 chained diamonds, 32 live values: 108.6M → 80.0M |

With all of them the backend executes 2% fewer instructions than with the patched 1.13 (geometric mean 0.98 of the 30
asmjit cases, each between 0.93 and 1.02). Unpatched 1.25 takes about 1.5 times as many.

## Patches of the 1.13 copy that were dropped

| Patch | Why it is not needed |
|---|---|
| A hook in `serialize_to` that recorded the offsets of code marks | the marks are labels now, read after assembly |
| Undefined behavior when `String` negates the smallest integer | fixed upstream |
| `_clobbered_regs` updated when a register is reassigned | upstream does it |
| LR is not allocatable around calls on AArch64 | upstream adds LR to the registers a call clobbers |
| No names for unnamed virtual registers | upstream no longer generates them |
| One allocation for the live bits of all blocks, word-wise bit operations | upstream restructured liveness; no measurable difference |
| Initial inline storage for live spans | no measurable difference |
| `break` in the argument pack loop | trivial |
| No `memset` for the unused operands of a new node | marginal: about 1% of the backend's instructions, nothing else changes, and the callgrind gate passes without it |
