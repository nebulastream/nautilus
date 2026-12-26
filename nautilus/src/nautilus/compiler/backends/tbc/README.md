# TBC — Threaded Bytecode Interpreter Backend

`tbc` is a from-scratch bytecode interpreter backend built for high execution
performance and portability. It runs on x86-64 and ARM64 (Linux/macOS). The
interpreter generates **no machine code at runtime**: build it with
`ENABLE_FFI_CLOSURES`, select `tbc.mode = interp` (or build without
`ENABLE_TBC_JIT`), and it allocates no executable memory at all, so it also
works on platforms that forbid runtime code generation (iOS).

Select it with `options.setOption("engine.backend", "tbc")`. It is built when
`ENABLE_TBC_BACKEND` is on (default, dependent on `ENABLE_TRACING`).

On top of the interpreter, tbc has a **copy-and-patch JIT** execution mode
(`tbc.mode`, see [jit/](#copy-and-patch-jit-tbcmode--jit)), the default where
the build and the system support it, that
stitches pre-compiled per-opcode machine-code stencils into executable memory,
which removes the dispatch and keeps the hot values in machine registers. It
shares the bytecode and the lowering with the interpreter.

## Design goals

`tbc` replaced the register-bytecode interpreter `bc` (removed in 0.4). That
backend dispatched every instruction through an indirect function-pointer call,
routed *every* call, including Nautilus-to-Nautilus calls in the same module,
through the dyncall FFI plus a dyncallback trampoline into a nested interpreter,
copied its whole register file on every invocation, and heap-allocated alloca
buffers per call. dyncallback also allocates runtime-executable trampolines,
which made it unusable on iOS.

`tbc` starts from the state of the art instead:

| | tbc |
|---|---|
| dispatch | tail-call threading (`musttail`) / computed goto |
| code layout | one flat stream, fixed 8-byte words |
| internal calls | native `CALL`/`RET` in the dispatch loop |
| frames | contiguous VM stack, in-frame allocas |
| fusion / immediates | on by default |
| executable memory | none under `ENABLE_FFI_CLOSURES` |

On the loop kernels of `test/benchmark/ExecutionBenchmark.cpp` (Release, x86-64)
it was ~3–4× faster than `bc`'s best configuration when `bc` was removed, and
per-call entry ~1.7× faster.

## Design

### Instruction encoding (`TBCOpcodes.hpp`, `TBCCode.hpp`)

One flat `std::vector<Instr>` per function. `Instr` is a fixed 8-byte word:

```
struct Instr { uint16_t op, a, b, c; };   // a = dst, b/c = srcs | imm16
```

- Branch targets are signed 32-bit *relative* instruction offsets packed as
  `b | c<<16` (`JMP`, `CJMP`) or in the second word of 2-word forms (fused
  compare-and-branch, `SELECT`), so dispatch needs only the instruction
  pointer — no code-base register.
- Opcodes are fully type-monomorphized (no runtime type tags). Numeric
  families expand over a canonical 10-type order via X-macros; the lowering
  computes `family base + type index` instead of per-type switches, and
  static_asserts pin the layout.
- Opcodes that do the work of two (`TBCOpcodes.hpp` documents them) are what
  makes the interpreter fast: a loop that sums up an array is `ADDX` (load the
  element and add it) and `LOOP` (step the counter, compare and branch).
- Every consumer of the opcode list — the `Op` enum, all three dispatch
  skins, and the disassembler name table — expands the same X-macros, so they
  cannot drift.

### Dispatch (`TBCInterpreter.cpp`)

Three skins, selected via `tbc.dispatch = auto | tailcall | goto | switch`
(default `auto` = strongest supported; unavailable requests degrade silently):

1. **Tail-call threading** (Clang, incl. iOS): each opcode is its own handler
   function with the shared signature
   `uint64_t(const Instr* ip, uint64_t* fp, VMContext* ctx)`; every handler
   ends in `[[clang::musttail]] return kDispatchTable[ip->op](ip, fp, ctx)`.
   The three hot values stay pinned in argument registers, each opcode gets
   its own BTB-friendly indirect-branch site, and the compiler optimizes each
   handler in isolation (the wasm3 / upb / CPython 3.14 technique).
2. **Token-threaded computed goto** (GCC/Clang): `goto *labels[ip->op]`.
3. **Portable `for(;;) switch`** (any compiler).

### Values and frames

Register slots are untyped 64 bits with the normalization convention:
bools stored 0/1, narrow integers zero-extended, floats/pointers
bit-exact. Consumers always read their exact declared width, so upper-bit
garbage (e.g. from native callers of trampolines) is unobservable.

Frames live on one contiguous per-thread `uint64_t` stack:

```
base[0..2]                      caller fp, return ip, caller dst register
fp[0 .. regSlots)               value + constant registers   (fp = base + 3)
fp[regSlots .. frameSlots-3)    alloca area (16-aligned, zeroed per call)
```

Frame setup is one bounds check + one `memcpy` of the function's *constant
image* (constants live in pinned register slots) + alloca pointer fixups.
The stack is reentrancy-safe: an external call that calls back into TBC code
simply pushes further frames at `sp`.

### Calls

- **Internal** (`Call` to a function in the same module): resolved at
  lowering to a function index; the `CALL` handler pushes a frame, copies the
  argument registers, and continues in the same dispatch loop. `RET` writes
  the result into the caller's destination register and pops. Entry frames
  return to a static `HALT` instruction. No FFI, no C++ recursion.
- **External** (`invoke`): `classifyCallSite` looks at the signature. Up to six
  integers or pointers are called through one function pointer type per argument
  count (`CALLN_<n>`), and anything else whose arguments fit into the argument
  registers and a few stack slots through a type that loads all of them
  (`CALL_EXT`). Only signatures with more arguments, and platforms other than
  x86-64 and AArch64 Linux/macOS, go through dyncall, which builds the call
  dynamically. None of the three needs executable memory.
- **Indirect** (`CALL_IND`): the target register always holds a real native
  pointer (see native entry points below), so it uses the external path.
- A call that may throw is followed by `CHECK_PENDING`, two loads and a test of
  the innermost exception frame (`common/PendingException.hpp`).

### Native entry points (`TBCClosure.hpp`)

Two things need a real C function pointer for a function that has no machine
code: the module entry point, and `FunctionAddressOf` when a Nautilus function's
address escapes to native code (e.g.
`invoke(applyFnPtr, nautilusAdd.getFuncPtr(), …)`).

Both come from one **`NativeClosure`** per function
(`backends/NativeClosure.hpp`), built before lowering so calls and
`FunctionAddressOf` resolve in any lowering order. The component owns the mechanism choice in a single place:

- default: a dyncall callback (`dcbNewCallback`), which writes a thunk into RWX
  memory at runtime;
- `ENABLE_FFI_CLOSURES`: a **libffi static-trampoline closure** — a read-only
  code page plus a separate writable data page, no runtime `PROT_EXEC` — which
  is what keeps the backend usable where runtime codegen is banned.

Every argument and return type is supported, at any arity, in both execution
modes: the closure body decodes its arguments into raw register slots and calls
`invoke()`, which forks to stitched code by itself when the program was
JIT-compiled.

### Entry path (`TBCExecutable.cpp`)

`getInvocableFunctionPtr()` returns the function's closure pointer, but
`hasInvocableFunctionPtr()` is deliberately `false`, so callers go through the
`GenericInvocable` machinery in `include/nautilus/Executable.hpp`. The hot route
is the allocation-free `invokeRaw` fast path (raw 64-bit slots on the stack);
the boxed `std::any` route remains as fallback and for exotic types.

Measured (Release, arm64, clang 21): entering through the closure instead costs
~11 ns per call — `exec_tbc_add` 28.7 → 40.3 ns, ~1.4× — because every call then
pays FFI argument marshalling. Loop and internal-call kernels are unaffected
(`exec_tbc_sum`, `exec_tbc_internalCall` within 1.03–1.07×), confirming the cost
is entry-only. Flip the flag if a caller ever needs a native-pointer entry more
than it needs per-call latency.

### Lowering (`TBCNirLowering.cpp`)

The default pipeline lowers SSA NIR in one pass over the blocks. What it does
beyond selecting opcodes, to keep the number of dispatches down:

- a cast that only drops upper bits, or adds ones that nobody reads, is no
  instruction: its users read the register of its operand (`isAlias`);
- constants that are added one after the other are one addition (`addsToPrevious`);
- constant offsets, scaled and widened indexes fold into the loads and stores
  (`foldsIntoUsers`), an addition into the load or multiplication in front of
  it (`accumulate`), comparisons into branches and selects, also when a scaled
  index is computed in one block and used in others;
- `x >= lo && x <= hi` is one comparison of `x - lo` (`rangeCheck`);
- a loop `while (a && b)` has a jump per operand in stitched code
  (`leavesLoop`). The interpreter computes the address of its next instruction
  in every branch, so two of them take longer than `a && b`;
- a multiplication or other slow operation that does not change in a loop is
  computed ahead of it (`backends/LoopInvariants.hpp`, shared with `asmjit`);
- a loop-carried value is computed in the register of its block parameter
  (`coalesceBlockArguments`), empty blocks disappear (`threadBlocks`), and the
  test of a loop is repeated at its end;
- a small `if` is computed on both sides and selected (`convertibleArms`), which
  saves the misprediction on data that does not repeat;
- a call of a function that is one small block computes it in place
  (`lowerInlined`);
- a division by a constant is a shift, or for stitched code a multiplication
  (`backends/ConstantDivision.hpp`, shared with `asmjit`).

`TBCProgram::forJit` tells the two modes apart: instructions that only save a
dispatch are for the interpreter, and sequences that replace a slow machine
instruction by several fast ones, or keep a loop counter sign-extended, are for
stitched code. `TBCNirLoweringShapeTest.cpp` pins the result for small loops.

### 0.3 lowering (`TBCLoweringProvider.cpp`)

Used with `tracing.nirTracer=false`. Ports the proven structure of `BCLoweringProvider` (block-argument edges as
parallel copies, per-arm landing pads for `IfOp`, free-list linear register
allocation with global use counts, merge-parameter register reuse — issue
#321) and then **flattens** the block-structured code into the final stream:
jumps to the next block in emission order fall through, and branch offsets
are patched once all block positions are known.

Optimizations are **on by default** (flags exist only for A/B benchmarking):

- `tbc.superinstructions` — a single-use comparison feeding a conditional
  branch fuses into one 2-word compare-and-branch instruction.
- `tbc.immediates` — small constant right operands of i32/i64 add/sub/mul
  fold into the 16-bit immediate field; small integer constants materialize
  via `MOV_imm` without occupying a constant slot at all.
- `tbc.coalescing` — block-edge parallel copies emit the minimum number of
  MOVs (one temp only for a genuine permutation cycle).

Other options: `tbc.dispatch` (see above), `tbc.stackSizeKb` (default 1024),
`tbc.registerAllocator` (default true).

## Testing

- The whole execution/val/tracing suite runs on `tbc` via
  `test/common/ExecutionTest.hpp::availableBackends()`.
- `test/execution-tests/backends/tbc/TBCDispatchModeTest.cpp` pins every
  dispatch skin × lowering-option combination against a de-optimized switch
  reference.
- The differential fuzz harness (`test/fuzz/Harness.hpp`) includes `tbc`,
  continuously cross-checking it against the interpreter and all other
  backends.
- `test/benchmark/{Execution,Tracing}Benchmark.cpp` include `tbc`.

## Copy-and-patch JIT (`tbc.mode = jit`)

The `jit/` subdirectory implements a copy-and-patch JIT (Xu & Kjølstad 2021;
the CPython 3.13+ technique) as an execution mode over the exact same
bytecode, frames, calling convention, and lowering as the interpreter.

**Offline**, `tools/stencils/build_stencils.py` compiles every value opcode
into machine-code *stencils* with *holes*: fields that the runtime fills in
(`jit/generated/stencils_<arch>_<fmt>.inc`, checked in; regenerate with the
`tbc-regen-stencils` target, Clang ≥ 19 needed only for that). There is one
variant per place an operand can be in (a register, the frame, a small
constant), and the register numbers are holes as well, so one variant serves
every register. The operations are written once, in `jit/TBCStencilOps.hpp`,
over the same X-macro lists as the interpreter's handlers.

**At compile time** the stitcher (`jit/TBCStitcher.cpp`) walks over the
bytecode of a function twice:

1. It finds the loops, computes live ranges, and gives the slots that are used
   most, weighted by loop depth, a machine register for the whole function
   (*pins*; slots that are not live at the same time share one). If a slot that
   a loop uses gets none, the loop is assigned on its own: it may have another
   slot in a pin, which moves through the frame on the edges into and out of
   the loop. Of a loop nest, the loop or the loops are chosen that save most
   accesses of the frame.
2. It copies the stencil that matches the places of the operands of each
   instruction and patches the holes. Moves, jumps, selects, calls and returns
   are not stencils; `jit/TBCEmitter.hpp` encodes them for x86-64 and AArch64.
   Nor are integer operations and comparisons with a constant that fits into the
   instruction, which then needs neither a register nor a slot. On x86-64 that
   also holds for all other integer arithmetic, loads, stores and addresses, so
   that they can read a slot in the frame directly. Three of the ten integer pins
   there (rbx, rbp and r10) are registers that no stencil touches;
   `build_stencils.py` checks that.

On x86-64 a loop starts at a multiple of 32 bytes and ends in a short jump that
does not cross one (the JCC erratum).

The code goes into one executable span (asmjit's `JitAllocator`/`VirtMem` own
W^X, MAP_JIT, and icache flushing).

- **Modes**: `tbc.mode = auto` (default: jit when available, interpreter
  otherwise) | `jit` (strict: throws when stitched code cannot run, so tests
  never silently run the wrong engine) | `interp`. Availability
  requires a generated stencil table for the target, a Clang 19+ host build
  (the entry shim calls through a `preserve_none` pointer), no ASan, and a
  system that gives the process executable memory.
- **Calls**: an internal `CALL` is a machine call, so that returns are
  predicted; the frame of the callee is at a fixed distance on the VM stack,
  and the callee checks that it fits. The machine stack grows by at most a
  quarter of that, so `invokeJit` lowers the limit if less than that is left on
  the thread: recursion that is too deep throws in both modes. Native functions are called directly
  with the C convention; only what `classifyCallSite` calls dynamic goes through
  a helper and dyncall. Pins that a callee may overwrite are saved around the
  call. Trampolines and reentrancy work as in the interpreter (both modes share
  the VM stack; `invoke()` dispatches per program).
- **Entry**: `invokeJit` prepares the context for what the code may call. A
  function that calls nothing (`TBCJitCode::leaves`) skips most of that.
- **Exceptions**: stitched code carries no unwind info. The capture thunks of
  `invoke` store an exception in the innermost frame, and `CHECK_PENDING`
  branches to the landing pad or the exit; a failure in a helper (stack
  overflow) leaves all stitched frames at once through the unwind stub, and the
  entry shim rethrows.
- **Safety**: stencil tables resolve by opcode *name*; a stale table makes
  stitching bail out to the interpreter (module-level), never mis-execute. The
  extractor hard-fails at generation time on any unexpected relocation, symbol,
  or section, and drops a variant whose registers it cannot patch; the stitcher
  then uses one with operands in the frame.
- **Targets**: x86-64 ELF, AArch64 ELF, arm64 Mach-O; CI runs the tests on all
  three. The loads and stores of the AArch64 stencils reach 4096 slots; code out
  of line does it for those beyond (`Emitter::accessFarSlot`).
- **Testing**: the whole execution/val/tracing suite runs on stitched code
  via the `"tbc-jit"` pseudo-backend (`ExecutionTest.hpp`), the differential
  fuzzer includes it as a peer, `TBCJitModeTest.cpp` pins jit against a
  de-optimized interpreter reference (with the default lowering and, for the
  0.3 IR, across its option combinations) and overflows the stack,
  and `TBCJitWhiteBoxTest.cpp` runs hand-authored programs: every opcode with
  its operands in every combination of places against the interpreter, the
  exception bridge and the stale-table bail-out. `test/data/nir-run/pressure.nir`
  has more live values than registers, and `loops.nir` loops that share too few.
- **Measuring**: `nautilus-asm-kernels compare 5` (`ENABLE_BENCHMARKS`) prints the
  time of each kernel next to that of `asmjit`.

## Follow-ups / future work

- **`invokeRaw`-style typed entry for tiered compilation**: `tbc` is a
  natural `engine.tier0.backend`; measure and tune the tier-0 handoff.
- **Instruction-stream prefetch hints / handler layout experiments** once
  real query workloads are profiled.

### Copy-and-patch JIT follow-ups

- **Ranges within a loop**: a slot has one place in a loop, so a long loop body
  with more live values than registers keeps some of them in memory, also where
  a register is free for a part of the body.
- **Tiering measurement**: stitching is a linear pass over the bytecode, so
  `tbc` + `tbc.mode=jit` is a candidate for *both* tiers — measure tier-0
  latency (stitch time vs. lowering time) and the handoff against the
  current `asmjit`/`tbc` tier-0 defaults before changing any default.
- **Native-ABI entry stencils**: per-function entry shims with real C
  signatures would let `hasInvocableFunctionPtr()` return true and skip the
  `GenericInvocable` layer on the entry path; deferred because `invokeRaw`
  is already the allocation-free hot path and per-signature marshalling is
  asmjit-backend territory.
- **Windows/MSVC**: out of scope (COFF extraction, different calling
  conventions, no `musttail` guarantee); `tbc.mode=auto` degrades to the
  interpreter there by construction.
