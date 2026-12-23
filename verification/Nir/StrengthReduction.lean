/-!
# The pointer of the strength reduction

`StrengthReduction.cpp` (`nautilus/src/nautilus/passes/`) replaces `base + iv * stride` in a counted loop by a pointer
that starts at `base + iv0 * stride` and advances by the constant `step * stride`. The addresses are the same in every
iteration, also when the products wrap. That the pass finds the right loop, and wires the edges, is not modeled.
-/
namespace Nir.StrengthReduction

/-- The induction variable after `k` back edges. -/
def iv (iv0 step : BitVec 64) : Nat → BitVec 64
  | 0 => iv0
  | k + 1 => iv iv0 step k + step

/-- The loop-carried pointer after `k` back edges. -/
def pointer (base iv0 step stride : BitVec 64) : Nat → BitVec 64
  | 0 => base + iv0 * stride
  | k + 1 => pointer base iv0 step stride k + step * stride

theorem pointer_eq (base iv0 step stride : BitVec 64) (k : Nat) :
    pointer base iv0 step stride k = base + iv iv0 step k * stride := by
  induction k with
  | zero => rfl
  | succ k ih => simp only [pointer, iv, ih, BitVec.add_mul, BitVec.add_assoc]

end Nir.StrengthReduction
