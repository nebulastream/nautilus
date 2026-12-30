# AGENTS.md: NIR (`nautilus/src/nautilus/nir/`)

NIR is the Nautilus IR of 0.4. The design is in `docs/plans/nautilus-0.4/` (start at `02-nir.md`); **the
normative definition is `13-nir-spec.md`**, and where code and spec differ the spec wins. A change to the format
follows the spec's change control (§11): change the spec first, in the same PR.

The engine traces to NIR and converts it to SSA (`tracing/nir/`, `conversion/`, driven by
`compiler/CompilationPipeline.cpp`), and every backend compiles it. It is the static library `nautilus-nir`; its tests are `nautilus-nir-tests`; the tool is `nautilus-nir-opt`.

## Files

| File | Content | Spec |
|---|---|---|
| `Opcodes.def`, `Diagnostics.def` | the opcode table and the diagnostic codes, as X-macros; `Diagnostics.def` is generated from the table of §6.6 | §5, §6.6 |
| `Types.hpp`, `Inst.hpp`, `Records.hpp` | types, the 16-byte `Inst`, value references, every section record with its `static_assert`ed size | §2-§4 |
| `Module.*`, `ConstPool.*`, `Builder.*`, `Uses.*`, `Operands.hpp` | the module as flat arrays, the interning tables, building, the CSR use table, the walker over an instruction's value operands | §3, §4 |
| `ControlFlow.hpp` | block lists, reverse post-order and dominator tree (`dominates` in constant time), for the conversion, the passes and the verifier | |
| `Verifier.*`, `VerifierFunction.cpp` | `verify`: module tables, then each function (structure, types, levels, dominance, layout) | §6 |
| `Printer.*`, `Parser.*` | the text form | §9 |
| `Graph.*` | the module as a Graphviz or Mermaid graph (`dump.graph`) | |
| `Canonicalize.*`, `Hash.*` | canonical form, structural hash (XXH3-128, vendored in `third_party/xxhash`), key of inlined imports | §7 |
| `Image.*`, `ImageLoader.*`, `Inspect.*` | the binary image: writer, loader (`NIR-L` codes; `LoadOptions::resolvePointer` is the `NIR-L015` check, `mapExtensions` off for tools), description without materializing (`InspectOptions::summary` adds pointer modes and table sizes) | §8 |
| `Eligibility.*` | `scanEligibility`: why a module cannot be persisted portably (raw pointers, raw and encoded-address constants, non-portable extensions); read the codes in `Eligibility.hpp` | 07 §5 |
| `../passes/*` | the optional copy passes (LICM, strength reduction, inlining) and the pass manager, `../passes/AGENTS.md` | 03 §5 |
| `../common/OptionRegistry.*` | the typed option registry; compiled into `nautilus-nir` for now | M1.4a |

## Rules that are easy to break

- **One opcode table.** A new opcode is a line in `Opcodes.def` (and the spec); the verifier, printer, parser and
  canonicalizer each have a `switch` over `Op` that the compiler will point at.
- **Codes are never renumbered or reused.** Every verifier check has a `NIR-V` code and a positive and a negative test
  (`nautilus/test/nir-tests/Verifier*Test.cpp`); a new check adds a code to the spec's table and to `Diagnostics.def`.
- **The verifier must survive any module.** It runs on bytes from the loader and the parser. Check a table index
  before you read through it, and gate analyses that follow lists (dominance, definite assignment) on a function that
  has no structural diagnostics (`clean()`). The garbage-record test in `ImageTest.cpp` and the fuzzer
  (`nautilus/test/fuzz/NirFuzzTarget.hpp`) have each already found a crash of this kind.
- **Loop attributes stay with the header** (`BlockRecord.loop`, §4.3.1; `MBlock::loop` in the passes). What the author
  of a loop said about it is in the record of the block its back edges enter: two hints (`vectorize`/`novectorize`,
  `unroll N`) and one promise (`nooverlap`). Code that copies a block copies the word, code that makes a block for
  another purpose (a preheader, a split edge) leaves it 0, and code that takes the back edges of a loop away or makes
  two loops of one says what becomes of it. Nothing derives it, so nothing can restore it. At the pre-SSA level a
  body can say it too (`loop.attributes`), and the conversion moves that to the header; SSA code never has the
  instruction, so no pass and no backend handles it.
- **Printing is a fixed function of the module**; `print(parse(t)) == t` for text the printer wrote. Change the printer
  and the corpus files in `nautilus/test/data/nir-conformance/text` change with it: regenerate them with
  `nautilus-nir-opt file.nir > file.nir`, in a commit of their own.
- **Canonical form is the hash input.** Anything that changes `canonicalize` or the image layout changes every cache key:
  that is a format change (spec §8.2), including the golden images (`NAUTILUS_UPDATE_GOLDEN=1 nautilus-nir-tests` rewrites
  them; review the diff).
- **Debug data is parallel to `insts`.** `debugInstRegions` and `debugInstLocations` have one entry per instruction of the
  module (all functions), so a pass that rebuilds the instruction array writes them anew; `Module::regionOf(function, id)`
  reads one. `Module::copyTables` copies them like every table, which is wrong for a module with other instructions: the
  conversion clears them before it writes its own. `print(module, PrintLines&)` is the text form plus the line of every
  instruction, block and function, for the backends that point debug information or a profile at the text.
- **Only SSA-level modules are canonicalized and hashed.** Pre-SSA modules are written as they are, for reproducers.

- **Persistence rules.** A `pointers` entry in mode 0 is a raw address and makes the module process-local (token, `PROCESS_LOCAL`
  bit); canonicalization decides that from what survives. A new kind of address in a module is a new case of
  `scanEligibility` and of `bundleImports` (`../passes/Bundle.cpp`), which copies every table an instruction can index:
  add the table there too, or an image of an importer loses it.
- **One mapping of attributes.** `AttributeBits.hpp` turns `FunctionAttributes` into guarantee bits and back (a declared
  `pure`/`readonly` implies `willReturn`; `AttrDeclared` marks a user declaration, which inference never overrides).
- **The sign is asked of the operation.** `ext::isUnsignedOp(inst)` (or `nir::isUnsignedCoreOp`); plugins never switch
  on a signed type (`cmake/CheckPluginSources.cmake` enforces it).
- **Flags are read by name.** `Inst.hpp` has the accessors for the flags of core operations: `castKind`, `cmpPredicate`,
  `cmpIsUnsigned`, `hasUnsignedBit` and `isChecked` (`div`, `rem`, `shr`), `alignmentCode` and `alignmentOf`. No
  `flags & 2` in new code: a mask without a name says nothing about which operation it belongs to.
- **Lists are read through their view.** `callList(list)` and `condBrList(list)` (`Inst.hpp`) name the words of the
  list of a call and of a `condbr`: `unwind()`, `thunk()`, `falseBlock()`, `falseArgs()`. No `list[2 + list[1]]`.

## Testing

```bash
cmake --build build/dev --target nautilus-nir-tests nautilus-nir-opt
./build/dev/nautilus/test/nir-tests/nautilus-nir-tests            # unit tests, corpus, golden images
ctest --test-dir build/dev -R '^nir-'                              # the .nir files, one ctest each
./build/dev/nautilus/test/nir-tests/nautilus-nir-tests "[verifier]"
```

`nautilus-nir-opt [--hash] [--image=FILE] [--inspect[=hex]] [file | -]` parses text or reads an image, verifies it
and prints it back; use it to write and canonicalize `.nir` tests.

The format readers are fuzzed: `nautilus-nir-fuzz` (libFuzzer, `-DENABLE_FUZZING=ON`) and `nautilus-nir-fuzz-replay`
(any compiler, `-DENABLE_FUZZER_REPLAY=ON`, `--mutate N` for a deterministic mutation run; build it with
`-DENABLE_ADDRESS_SANITIZER=ON` to make it useful). Seeds are in `nautilus/test/fuzz/corpus-nir`.
