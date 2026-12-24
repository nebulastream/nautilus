import Nir.Range
import Nir.Simplify
/-!
# Division: when the conversion may drop the check

A model of `FunctionConverter::simplifyDivision` (`nautilus/src/nautilus/conversion/Conversion.cpp`). This is the
rewrite where a mistake does the most harm: an unchecked division with an unsafe divisor is undefined (§5.10), and on
x86-64 it raises `#DE` in the host process.
-/
namespace Nir

/-- An integer `div` (`rem = false`) or `rem`, with bits 0 and 1 of its flags. -/
structure Division (w : Nat) where
  rem : Bool
  unsigned : Bool
  checked : Bool
  a : Ref w
  b : Ref w

inductive Outcome (w : Nat) where
  | value (v : BitVec w)
  | throws
  | undefined

def Division.op (i : Division w) : BinOp := if i.rem then .rem i.unsigned else .div i.unsigned

def Division.run (env : Env) (i : Division w) : Outcome w :=
  match i.op.eval (i.a.eval env) (i.b.eval env) with
  | some v => .value v
  | none => if i.checked then .throws else .undefined

/-- What the conversion emits: a value it already has, or a division. -/
inductive Rewrite (w : Nat) where
  | value (r : Ref w)
  | division (i : Division w)

def Rewrite.run (env : Env) : Rewrite w → Outcome w
  | .value r => .value (r.eval env)
  | .division i => i.run env

/-- `semantics::divisorIsAlwaysSafe`. -/
def alwaysSafe (unsigned : Bool) (b : BitVec w) : Bool :=
  if b = 0#w then false else unsigned || b != BitVec.allOnes w

def dropCheckIfProven (defs : Defs) (i : Division w) : Rewrite w :=
  if i.checked && provenSafe defs i.unsigned i.a i.b then .division { i with checked := false } else .division i

def simplifyDivision (defs : Defs) (i : Division w) : Rewrite w :=
  match i.a.const?, i.b.const? with
  | some x, some y =>
    match i.op.eval x y with
    | some v => .value (.const v)
    | none =>
      -- the unconditional throw, written as 0 / 0
      if i.checked && y != 0#w then .division { i with a := .const 0#w, b := .const 0#w } else .division i
  | _, some y =>
    if y = 0#w then
      if i.checked then .division { i with a := .const 0#w } else .division i
    else if alwaysSafe i.unsigned y then
      if y = 1#w then .value (if i.rem then .const 0#w else i.a)
      else .division { i with checked := false }
    else dropCheckIfProven defs i
  | _, none => dropCheckIfProven defs i

theorem Division.eval_eq_none_iff (i : Division w) (x y : BitVec w) :
    i.op.eval x y = none ↔ divThrows i.unsigned x y := by
  unfold Division.op
  cases i.rem <;> simp [BinOp.eval]

theorem Division.run_unchecked (env : Env) (i : Division w)
    (h : ¬ divThrows i.unsigned (i.a.eval env) (i.b.eval env)) :
    ({ i with checked := false } : Division w).run env = i.run env := by
  have hs : i.op.eval (i.a.eval env) (i.b.eval env) ≠ none := fun hn => h ((i.eval_eq_none_iff _ _).mp hn)
  obtain ⟨v, hv⟩ := Option.ne_none_iff_exists'.mp hs
  have hv' : ({ i with checked := false } : Division w).op.eval (i.a.eval env) (i.b.eval env) = some v := hv
  simp only [Division.run, hv, hv']

theorem alwaysSafe_sound {u : Bool} {y : BitVec w} (h : alwaysSafe u y = true) (x : BitVec w) : ¬ divThrows u x y := by
  unfold alwaysSafe at h
  rintro (h0 | ⟨hu, _, h1⟩)
  · simp [h0] at h
  · simp [hu, h1] at h

theorem dropCheckIfProven_sound (defs : Defs) (env : Env) (hc : Consistent defs env) (i : Division w) :
    (dropCheckIfProven defs i).run env = i.run env := by
  unfold dropCheckIfProven
  split
  · rename_i h
    simp only [Bool.and_eq_true] at h
    exact i.run_unchecked env (provenSafe_sound defs env hc _ _ _ h.2)
  · rfl

/-- A checked division that throws, written differently, still throws. -/
theorem Division.run_throws (env : Env) (i : Division w) (hc : i.checked = true)
    (h : divThrows i.unsigned (i.a.eval env) (i.b.eval env)) : i.run env = .throws := by
  simp only [Division.run, (i.eval_eq_none_iff _ _).mpr h, hc, ite_true]

/-- **The rewrite of a division behaves as the division**: same value, or it throws exactly when the original does. -/
theorem simplifyDivision_sound (defs : Defs) (env : Env) (hc : Consistent defs env) (i : Division w) :
    (simplifyDivision defs i).run env = i.run env := by
  unfold simplifyDivision
  split
  · rename_i x y hx hy
    have ex := Ref.eval_of_const? hx env
    have ey := Ref.eval_of_const? hy env
    split
    · rename_i v hv
      simp only [Rewrite.run, Division.run, ex, ey, hv, Ref.eval_const]
    · rename_i hn
      split
      · rename_i h
        simp only [Bool.and_eq_true] at h
        rw [i.run_throws env h.1 (by rw [ex, ey]; exact (i.eval_eq_none_iff _ _).mp hn)]
        exact Division.run_throws env _ h.1 (Or.inl rfl)
      · rfl
  · rename_i y hy _
    have ey := Ref.eval_of_const? hy env
    split
    · rename_i h0
      split
      · rename_i hch
        rw [i.run_throws env hch (Or.inl (by rw [ey, h0]))]
        exact Division.run_throws env _ hch (Or.inl (by simp only [ey, h0]))
      · rfl
    · split
      · rename_i hsafe
        have hs := alwaysSafe_sound hsafe
        split
        · rename_i h1
          subst h1
          have hns := hs (i.a.eval env)
          simp only [Rewrite.run, Division.run, Division.op, ey]
          cases hr : i.rem <;> cases hu : i.unsigned <;>
            simp_all [BinOp.eval, Ref.eval, BitVec.sdiv_one, BitVec.srem_one]
        · exact i.run_unchecked env (by rw [ey]; exact hs _)
      · exact dropCheckIfProven_sound defs env hc i
  · exact dropCheckIfProven_sound defs env hc i

/-- **The conversion never makes a checked division undefined.** -/
theorem simplifyDivision_defined (defs : Defs) (env : Env) (hc : Consistent defs env) (i : Division w)
    (hch : i.checked = true) : (simplifyDivision defs i).run env ≠ .undefined := by
  rw [simplifyDivision_sound defs env hc i]
  unfold Division.run
  split <;> simp [hch]

/-! The theorems are not vacuous: `x /s ((y & 7) + 1)` and `x /u (y | 1)` lose
their check, `x /s (y | 1)` (it may be -1) and `x /s (y & 7)` keep it. -/
section Examples

private def defs (divisor : Inst 32) : Defs
  | 32, 2 => some (.bin .band (.temp 1) (.const 7#32))
  | 32, 3 => some divisor
  | _, _ => none

private def keepsCheck (unsigned : Bool) (divisor : Inst 32) : Bool :=
  match simplifyDivision (w := 32) (defs divisor) ⟨false, unsigned, true, .temp 0, .temp 3⟩ with
  | .division i => i.checked
  | .value _ => false

example : keepsCheck false (.bin .add (.temp 2) (.const 1#32)) = false := by decide
example : keepsCheck true (.bin .bor (.temp 1) (.const 1#32)) = false := by decide
example : keepsCheck false (.bin .bor (.temp 1) (.const 1#32)) = true := by decide
example : keepsCheck false (.bin .add (.temp 2) (.const 0#32)) = true := by decide

end Examples

end Nir
