# Lean verification of NIR

Machine-checked proofs, in [Lean 4](https://lean-lang.org), for the integer part of NIR: the rewrites of the conversion,
its constant evaluator, and the instruction sequence for a division by a constant. It is offline tooling: nothing here is
built, linked or run by Nautilus, and CI does not run Lean. CI does compare the C++ with vectors that the models compute.

| File | Content |
|---|---|
| `Nir/Semantics.lean` | integer and `bool` operations as `BitVec w` functions, written from `13-nir-spec.md` §5 |
| `Nir/Range.lean` | `urangeOf` and `divisionProvenSafe` of `Conversion.cpp`; `urange_sound`, `provenSafe_sound` |
| `Nir/Simplify.lean` | `simplify` for integers and `bool`; `simplifyBin_sound`, `simplifyCmp_sound`, `simplifySelect_sound` |
| `Nir/Division.lean` | `simplifyDivision`; `simplifyDivision_sound`, `simplifyDivision_defined` |
| `Nir/Convert.lean` | `combineConstants`, and the loop around all of them for a block of instructions, with the sharing of equal ones; `combine_sound`, `convert_correct` |
| `Nir/ConstEval.lean` | the integer part of `nir/Semantics.hpp`, on 64-bit registers; `evalBinary_eq`, `evalCompare_eq`, the casts |
| `Nir/Magic.lean`, `Nir/ConstantDivision.lean` | `ConstantDivision.hpp`, and `lowerConstantDivision` of both `asmjit` lowerings and of `tbc`; `lowering_correct` |
| `Nir/StrengthReduction.lean` | the address that `StrengthReduction.cpp` carries around a loop; `pointer_eq` |
| `Nir/Float.lean` | `f32` and `f64` with exact arithmetic and one rounding; a definition, without proofs |
| `Nir/Interp.lean`, `Main.lean` | an interpreter of NIR text (integers, floats, memory, calls, exceptions), and `nircheck` |
| `Nir/Vectors.lean` | what the models compute, for the C++ tests |

## Running it

Install Lean with [elan](https://github.com/leanprover/elan); it reads the version from `lean-toolchain`. There are no
other dependencies. In this directory:

```bash
lake build                    # checks every proof
lake test                     # runs nautilus/test/data/nir-run, and checks that the vectors are current
lake exe nircheck FILE...     # runs the `; run` directives of other files
lake exe nircheck --write     # writes the vectors
```

## What is proven

For every operand value, and unless noted every width and every analysis depth:

- **`convert_correct`**: a converted block of integer instructions and divisions returns the value of the source, or
  throws exactly when the source does. This covers simplification, the combining of constants, the sharing of
  equal instructions, the range analysis and the dropped division checks together, and assumes nothing but that operands
  are defined before their use.
- **`urange_sound`**, **`provenSafe_sound`**, **`simplifyDivision_sound`**, **`simplifyDivision_defined`** (a checked
  division never becomes an undefined one), **`combine_sound`** and **`simplify*_sound`**: its parts.
- **`evalBinary_eq`**, **`evalCompare_eq`**, **`evalCast_*`**, **`evalUnary_bnot`**: constant folding computes the bits
  that the spec defines, and folds no division that throws (widths 1 to 64).
- **`lowering_correct`**: the multiply-and-shift sequence for `div` and `rem` by a constant gives the quotient or the
  remainder, for 8, 16, 32 and 64 bits, signed and unsigned, every constant that the lowering accepts and every dividend.

The proofs use Lean's three standard axioms only (`propext`, `Classical.choice`, `Quot.sound`).

## How the C++ is held to it

The models are transcriptions, made by hand, and a proof about a model does not notice that the C++ has changed. The
vectors do. `nircheck --write` computes them with the same definitions that the proofs are about:

| File in `nautilus/test/data` | Compared with |
|---|---|
| `lean-vectors/conversion.*.nir` | `convert` of 1143 functions, instruction by instruction |
| `lean-vectors/arithmetic.txt` | `evalBinary`, `evalUnary`, `evalCompare` and `evalCast`, floats included |
| `lean-vectors/multipliers.txt` | `narrowMagic`, `unsignedMagic` and `signedMagic` |
| `nir-run/lean-division.nir` | the code of every backend for divisions by constants |

`nautilus/test/nir-tests/LeanVectorTest.cpp` has the first three, the `nir-run-*` tests the last. They run in CI without
Lean. **If one fails, either the C++ is wrong, or it was changed on purpose: then change the model, repair its proofs,
and write the vectors again.** Do not edit the vectors by hand. A vector is a sample, not a proof: a change of the C++
that none of them exercises stays unnoticed.

## What is not covered

- **Control flow.** `convert_correct` is about one block. In a control-flow graph the range analysis looks through
  definitions in other blocks, which the lemmas express as `Consistent`: a result still holds the value of its defining
  instruction where it is used. This follows from SSA. Say `x` uses `p`, and `x` dominates the use. If `p` were computed
  again after `x` and before the use, a path through `p` would reach the use without `x`, since `x` does not dominate
  `p`; that contradicts the dominance. Not modeled: the construction of SSA, loops, the sharing of a value with the
  blocks that its block dominates, the folding of branches (also of one that a branch above decided), the replacement of
  a branch that only sets a bool by its condition, and the merging of blocks.
- **Divisions that always throw, in a module that takes the address of a function.** There the conversion keeps their
  operands, as the function may be device code, which cannot throw. The model replaces the operands, which is what the
  conversion does in every other module. An instruction that stays as it is needs no proof, but no vector covers the
  choice.
- **Pointers.** The conversion also combines the constants of a pointer that is advanced twice; the model does integers.
- **The sweep of dead values** and the renumbering after the conversion: written in `Vectors.lean` for the comparison, not
  proven.
- **Machine code.** `lowering_correct` is about operations on registers. That the lowerings emit these instructions, and
  AsmJit encodes them, is tested by the `nir-run` files only.
- **Floats, memory, calls and exceptions** have an executable definition that the corpus runs on, but no proofs.
