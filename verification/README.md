# Lean verification of NIR (pilot)

Machine-checked proofs, in [Lean 4](https://lean-lang.org), for the integer part of NIR and for the rewrites that the
conversion applies to it. It is offline tooling: nothing here is built, linked or run by Nautilus, and CI does not run it.

| File | Content |
|---|---|
| `Nir/Semantics.lean` | integer and `bool` operations as `BitVec w` functions, written from `13-nir-spec.md` §5 |
| `Nir/Range.lean` | `urangeOf` and `divisionProvenSafe` of `Conversion.cpp`; `urange_sound`, `provenSafe_sound` |
| `Nir/Simplify.lean` | `simplify` for integers and `bool`; `simplifyBin_sound`, `simplifyCmp_sound`, `simplifySelect_sound` |
| `Nir/Division.lean` | `simplifyDivision`; `simplifyDivision_sound`, `simplifyDivision_defined` |
| `Nir/Interp.lean`, `Main.lean` | an interpreter of integer NIR text on the same semantics, and `nircheck`, which runs the corpus |

## Running it

Install Lean with [elan](https://github.com/leanprover/elan); it reads the version from `lean-toolchain`. There are no
other dependencies. In this directory:

```bash
lake build   # checks every proof
lake test    # runs the `; run` directives of nautilus/test/data/nir-run
```

`lake exe nircheck FILE...` runs other files. Functions with floats, pointers, memory or calls are skipped, and the
output counts the reasons.

## What is proven

For every width, all operand values and every analysis depth:

- **`urange_sound`**: a value lies in the range the analysis computes for it.
- **`provenSafe_sound`**: a division whose check the analysis drops cannot throw.
- **`simplifyDivision_sound`**: the rewritten division gives the same value, or throws exactly when the original does.
  **`simplifyDivision_defined`**: a checked division never becomes an undefined one.
- **`simplify*_sound`**: the other integer rewrites preserve the value.

The proofs use Lean's three standard axioms only (`propext`, `Classical.choice`, `Quot.sound`).

## What is not

- **The C++ itself.** The Lean functions are transcriptions of `Conversion.cpp`, made by hand. A change to the C++ does
  not break a proof: **whoever changes `simplify`, `simplifyDivision`, `urangeOf` or `divisionProvenSafe` changes the
  model too.** `urangeOf` has no case for the `bool` operations `and` and `or`; the model treats them as `band` and
  `bor` at width 1, which gives a tighter range than the C++ uses.
- **`Consistent`.** The theorems assume that a result still holds the value of its defining instruction where it is used.
  This follows from SSA. Say `x` uses `p`, and `x` dominates the use. If `p` were computed again after `x` and before
  the use, a path through `p` would reach the use without `x`, since `x` does not dominate `p`; that contradicts the
  dominance. The argument needs a control-flow graph, which this pilot does not model.
- **Everything else in the conversion** (SSA construction, branch folding, dead code), floats, pointers, memory, calls and
  the backends.
