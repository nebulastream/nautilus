import Nir.Semantics
/-!
# The local simplifications of the conversion

A model of `FunctionConverter::simplify` (`nautilus/src/nautilus/conversion/Conversion.cpp`) for the integer and `bool`
operations, case by case and in the order of the C++. Divisions are in `Division.lean`. Left out: what `simplify` does
not touch either (float algebra, pointer arithmetic), float constant folding, and the provenance of the constants.
-/
namespace Nir

def Ref.const? : Ref w → Option (BitVec w)
  | .const v => some v
  | .temp _ => none

theorem Ref.eval_const (env : Env) (v : BitVec w) : (Ref.const v).eval env = v := rfl

theorem Ref.eval_of_const? {r : Ref w} {v : BitVec w} (h : r.const? = some v) (env : Env) : r.eval env = v := by
  cases r <;> simp_all [Ref.const?, Ref.eval]

/-- The binary operations except `div` and `rem`. `none`: the instruction stays. -/
def simplifyBin (op : BinOp) (a b : Ref w) : Option (Ref w) :=
  let aIs (v : BitVec w) : Bool := a.const? = some v
  let bIs (v : BitVec w) : Bool := b.const? = some v
  let zero := 0#w
  let one := 1#w
  let ones := BitVec.allOnes w
  match a.const?, b.const? with
  | some x, some y => (op.eval x y).map .const
  | _, _ =>
    match op with
    | .add => if bIs zero then some a else if aIs zero then some b else none
    | .sub => if bIs zero then some a else none
    | .mul =>
      if aIs zero || bIs zero then some (.const zero)
      else if bIs one then some a else if aIs one then some b else none
    | .band =>
      if aIs zero || bIs zero then some (.const zero)
      else if bIs ones then some a else if aIs ones then some b else none
    | .bor =>
      if aIs ones || bIs ones then some (.const ones)
      else if bIs zero then some a else if aIs zero then some b else none
    | .bxor => if bIs zero then some a else if aIs zero then some b else none
    | .shl | .shr _ => if bIs zero then some a else none
    | .div _ | .rem _ => none

/-- **A simplified operation has the value of the original.** -/
theorem simplifyBin_sound (env : Env) (op : BinOp) (a b r : Ref w) (h : simplifyBin op a b = some r) :
    op.eval (a.eval env) (b.eval env) = some (r.eval env) := by
  unfold simplifyBin at h
  simp only [decide_eq_true_eq, Bool.or_eq_true] at h
  split at h
  · rename_i x y hx hy
    rw [Ref.eval_of_const? hx, Ref.eval_of_const? hy]
    simp only [Option.map_eq_some_iff] at h
    obtain ⟨v, hv, rfl⟩ := h
    simpa [Ref.eval] using hv
  · have ha := fun v (hv : a.const? = some v) => Ref.eval_of_const? hv env
    have hb := fun v (hv : b.const? = some v) => Ref.eval_of_const? hv env
    cases op <;> simp only at h <;> (try rename_i u; cases u) <;>
      (repeat' split at h) <;> simp only [Option.some.injEq, reduceCtorEq] at h <;> subst h <;>
      rename_i hc <;> (try rcases hc with hc | hc) <;>
      first
      | simp [BinOp.eval, Ref.eval_const, ha _ hc]
      | simp [BinOp.eval, Ref.eval_const, hb _ hc]

/-- `cmp`: constants, and the same integer value on both sides. -/
def simplifyCmp (p : Pred) (unsigned : Bool) (a b : Ref w) : Option (Ref 1) :=
  match a.const?, b.const? with
  | some x, some y => some (.const (.ofBool (p.eval unsigned x y)))
  | _, _ =>
    if a = b then some (.const (.ofBool (p = .eq || p = .le || p = .ge))) else none

theorem simplifyCmp_sound (env : Env) (p : Pred) (u : Bool) (a b : Ref w) (r : Ref 1)
    (h : simplifyCmp p u a b = some r) : BitVec.ofBool (p.eval u (a.eval env) (b.eval env)) = r.eval env := by
  unfold simplifyCmp at h
  split at h
  · rename_i x y hx hy
    simp only [Option.some.injEq] at h
    subst h
    rw [Ref.eval_of_const? hx, Ref.eval_of_const? hy]; rfl
  · split at h
    · rename_i hab
      simp only [Option.some.injEq] at h
      subst h hab
      cases p <;> cases u <;> simp [Pred.eval, Ref.eval, BitVec.ult, BitVec.slt]
    · simp at h

def simplifySelect (c : Ref 1) (a b : Ref w) : Option (Ref w) :=
  match c.const? with
  | some v => some (if v = 1#1 then a else b)
  | none => if a = b then some a else none

theorem simplifySelect_sound (env : Env) (c : Ref 1) (a b r : Ref w) (h : simplifySelect c a b = some r) :
    (Inst.select c a b).eval env = some (r.eval env) := by
  unfold simplifySelect at h
  split at h
  · rename_i v hv
    simp only [Option.some.injEq] at h
    subst h
    simp only [Inst.eval, Ref.eval_of_const? hv]
    split <;> rfl
  · split at h <;> simp_all [Inst.eval]

end Nir
