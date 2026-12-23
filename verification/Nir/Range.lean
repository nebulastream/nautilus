import Nir.Semantics
/-!
# The range analysis of the conversion

`urange` models `FunctionConverter::urangeOf` (`nautilus/src/nautilus/conversion/Conversion.cpp`), `provenSafe` models
`FunctionConverter::divisionProvenSafe`. The bounds are `Nat` here and `uint64_t` there: where the C++ asks
`__builtin_*_overflow || hi > full`, the model asks `hi > full`, which is the same question for widths up to 64.
-/
namespace Nir

/-- An inclusive interval of the unsigned value. -/
structure Range where
  lo : Nat
  hi : Nat
  deriving Repr, DecidableEq

def full (w : Nat) : Nat := 2 ^ w - 1

def Range.any (w : Nat) : Range := ⟨0, full w⟩

def Range.Contains (r : Range) (x : BitVec w) : Prop := r.lo ≤ x.toNat ∧ x.toNat ≤ r.hi

/-- `top == 0 ? 0 : ~0 >> countl_zero(top)`: all ones up to the highest bit of `top`. -/
def ones (top : Nat) : Nat := if top = 0 then 0 else 2 ^ (top.log2 + 1) - 1

/-- One step of `urangeOf`, with `rec` for the operands. -/
def Inst.range (rec : {v : Nat} → Ref v → Range) : Inst w → Range
  | .sext (v := v) _ a => if (rec a).hi < 2 ^ (v - 1) then rec a else .any w
  | .zext _ a => rec a
  | .trunc _ a => if (rec a).hi ≤ full w then rec a else .any w
  | .bin op a b =>
    match op, b with
    | .band, b => if w = 1 then .any w else ⟨0, min (rec a).hi (rec b).hi⟩ -- `and` on `bool` has no case
    | .bor, b =>
      if w = 1 then .any w
      else ⟨max (rec a).lo (rec b).lo, ones (max (rec a).hi (rec b).hi) &&& full w⟩
    | .add, b =>
      if (rec a).hi + (rec b).hi > full w then .any w else ⟨(rec a).lo + (rec b).lo, (rec a).hi + (rec b).hi⟩
    | .mul, b =>
      if (rec a).hi * (rec b).hi > full w then .any w else ⟨(rec a).lo * (rec b).lo, (rec a).hi * (rec b).hi⟩
    | .shr true, .const c => ⟨(rec a).lo >>> (c.toNat % w), (rec a).hi >>> (c.toNat % w)⟩
    | .shl, .const c =>
      if (rec a).hi ≤ full w >>> (c.toNat % w) then ⟨(rec a).lo <<< (c.toNat % w), (rec a).hi <<< (c.toNat % w)⟩
      else .any w
    | .div true, _ => ⟨0, (rec a).hi⟩
    | .rem true, b => ⟨0, if (rec b).hi = 0 then (rec a).hi else min (rec a).hi ((rec b).hi - 1)⟩
    | _, _ => .any w
  | .select _ a b => ⟨min (rec a).lo (rec b).lo, max (rec a).hi (rec b).hi⟩
  | .cmp .. | .not _ => .any w

def urange (defs : Defs) : (depth : Nat) → {w : Nat} → Ref w → Range
  | _, _, .const c => ⟨c.toNat, c.toNat⟩
  | 0, w, .temp _ => .any w
  | depth + 1, w, .temp id =>
    match defs w id with
    | none => .any w
    | some i => i.range (urange defs depth)

theorem Range.any_contains (x : BitVec w) : (Range.any w).Contains x := by
  have := x.isLt
  simp only [Range.Contains, Range.any, full]; omega

theorem le_ones {x top : Nat} (h : x < 2 ^ (top.log2 + 1)) (h0 : top = 0 → x = 0) : x ≤ ones top := by
  unfold ones; split
  · simp [h0 ‹_›]
  · omega

theorem lt_log2 {x top : Nat} (h : x ≤ top) : x < 2 ^ (top.log2 + 1) :=
  Nat.lt_of_le_of_lt h Nat.lt_log2_self

/-- One step is sound if the ranges of the operands are. -/
theorem Inst.range_sound (rec : {v : Nat} → Ref v → Range) (env : Env)
    (hrec : ∀ {v} (r : Ref v), (rec r).Contains (r.eval env))
    (i : Inst w) (x : BitVec w) (hx : i.eval env = some x) : (i.range rec).Contains x := by
  have contains_any : ∀ y : BitVec w, (Range.any w).Contains y := Range.any_contains
  have hw : 0 < 2 ^ w := Nat.two_pow_pos w
  cases i with
  | sext h a =>
    rename_i v
    simp only [Inst.eval, Option.some.injEq] at hx
    simp only [Inst.range]
    split
    · rename_i hlt
      have ha := hrec a
      subst hx
      have hmsb : (a.eval env).msb = false := by
        rw [BitVec.msb_eq_false_iff_two_mul_lt]
        have h2 := ha.2
        cases v with
        | zero => have := (a.eval env).isLt; omega
        | succ n => simp only [Nat.add_sub_cancel] at hlt; rw [Nat.pow_succ]; omega
      rw [BitVec.signExtend_eq_setWidth_of_msb_false hmsb]
      simp only [Range.Contains, BitVec.toNat_setWidth] at ha ⊢
      rw [Nat.mod_eq_of_lt (Nat.lt_of_lt_of_le (a.eval env).isLt (Nat.pow_le_pow_right (by decide) (Nat.le_of_lt h)))]
      exact ha
    · exact contains_any _
  | zext h a =>
    simp only [Inst.eval, Option.some.injEq] at hx
    subst hx
    have ha := hrec a
    simp only [Inst.range, Range.Contains, BitVec.truncate_eq_setWidth, BitVec.toNat_setWidth] at ha ⊢
    rw [Nat.mod_eq_of_lt (Nat.lt_of_lt_of_le (a.eval env).isLt (Nat.pow_le_pow_right (by decide) (Nat.le_of_lt h)))]
    exact ha
  | trunc h a =>
    simp only [Inst.eval, Option.some.injEq] at hx
    simp only [Inst.range]
    split
    · rename_i hle
      subst hx
      have ha := hrec a
      simp only [Range.Contains, full, BitVec.truncate_eq_setWidth, BitVec.toNat_setWidth] at ha hle ⊢
      rw [Nat.mod_eq_of_lt (by omega)]
      exact ha
    · exact contains_any _
  | select c a b =>
    simp only [Inst.eval, Option.some.injEq] at hx
    have ha := hrec a
    have hb := hrec b
    simp only [Inst.range, Range.Contains] at ha hb ⊢
    subst hx
    split <;> omega
  | cmp _ _ _ a b => exact contains_any _
  | not a => exact contains_any _
  | bin op a b =>
    have ha := hrec a
    have hb := hrec b
    have hal := (a.eval env).isLt
    have hbl := (b.eval env).isLt
    simp only [Inst.eval] at hx
    simp only [Inst.range]
    split
    · -- band
      split
      · exact contains_any _
      simp only [BinOp.eval, Option.some.injEq] at hx
      subst hx
      simp only [Range.Contains, BitVec.toNat_and] at ha hb ⊢
      have h1 : (a.eval env).toNat &&& (b.eval env).toNat ≤ (a.eval env).toNat := Nat.and_le_left
      have h2 : (a.eval env).toNat &&& (b.eval env).toNat ≤ (b.eval env).toNat := Nat.and_le_right
      omega
    · -- bor
      split
      · exact contains_any _
      simp only [BinOp.eval, Option.some.injEq] at hx
      subst hx
      simp only [Range.Contains, BitVec.toNat_or] at ha hb ⊢
      have h1 : (a.eval env).toNat ≤ (a.eval env).toNat ||| (b.eval env).toNat := Nat.left_le_or
      have h2 : (b.eval env).toNat ≤ (a.eval env).toNat ||| (b.eval env).toNat := Nat.right_le_or
      refine ⟨by omega, ?_⟩
      have hor : (a.eval env).toNat ||| (b.eval env).toNat < 2 ^ w := Nat.or_lt_two_pow hal hbl
      generalize htop : max (rec a).hi (rec b).hi = top
      have hones : (a.eval env).toNat ||| (b.eval env).toNat ≤ ones top := by
        apply le_ones
        · exact Nat.or_lt_two_pow (lt_log2 (by omega)) (lt_log2 (by omega))
        · intro h0
          have hx0 : (a.eval env).toNat = 0 := by omega
          have hy0 : (b.eval env).toNat = 0 := by omega
          simp [hx0, hy0]
      unfold ones full at *
      split at hones
      · simp_all
      · rename_i htop0
        simp only [htop0, ite_false]
        rw [Nat.and_two_pow_sub_one_eq_mod]
        by_cases hn : top.log2 + 1 ≤ w
        · rw [Nat.mod_eq_of_lt]
          · exact hones
          · have := Nat.pow_le_pow_right (n := 2) (by decide) hn
            have := Nat.two_pow_pos (top.log2 + 1)
            omega
        · have hmod : (2 ^ (top.log2 + 1) - 1) % 2 ^ w = 2 ^ w - 1 := by
            rw [← Nat.and_two_pow_sub_one_eq_mod, Nat.and_comm, Nat.and_two_pow_sub_one_eq_mod]
            have := Nat.pow_lt_pow_right (a := 2) (by decide) (Nat.lt_of_not_le hn)
            exact Nat.mod_eq_of_lt (by omega)
          omega
    · -- add
      simp only [BinOp.eval, Option.some.injEq] at hx
      split
      · exact contains_any _
      · subst hx
        simp only [Range.Contains, full, BitVec.toNat_add] at *
        rw [Nat.mod_eq_of_lt (by omega)]
        omega
    · -- mul
      simp only [BinOp.eval, Option.some.injEq] at hx
      split
      · exact contains_any _
      · subst hx
        simp only [Range.Contains, full, BitVec.toNat_mul] at *
        have hhi := Nat.mul_le_mul ha.2 hb.2
        have hlo := Nat.mul_le_mul ha.1 hb.1
        rw [Nat.mod_eq_of_lt (by omega)]
        exact ⟨hlo, hhi⟩
    · -- shr.u by a constant
      rename_i c
      have hc : (Ref.const c).eval env = c := rfl
      simp only [BinOp.eval, hc, Option.some.injEq] at hx
      subst hx
      simp only [Range.Contains, BitVec.toNat_ushiftRight, Nat.shiftRight_eq_div_pow] at ha ⊢
      exact ⟨Nat.div_le_div_right ha.1, Nat.div_le_div_right ha.2⟩
    · -- shl by a constant
      rename_i c
      have hc : (Ref.const c).eval env = c := rfl
      simp only [BinOp.eval, hc, Option.some.injEq] at hx
      split
      · rename_i hle
        subst hx
        simp only [Range.Contains, full, BitVec.toNat_shiftLeft, Nat.shiftLeft_eq,
          Nat.shiftRight_eq_div_pow] at ha hle ⊢
        generalize c.toNat % w = k at *
        have hhi := Nat.mul_le_mul_right (2 ^ k) ha.2
        have hlo := Nat.mul_le_mul_right (2 ^ k) ha.1
        have hfull := (Nat.le_div_iff_mul_le (Nat.two_pow_pos _)).mp hle
        rw [Nat.mod_eq_of_lt (by omega)]
        exact ⟨hlo, hhi⟩
      · exact contains_any _
    · -- div.u
      simp only [BinOp.eval] at hx
      split at hx
      · simp at hx
      · simp only [ite_true, Option.some.injEq] at hx
        subst hx
        simp only [Range.Contains, BitVec.udiv_eq, BitVec.toNat_udiv] at *
        exact ⟨Nat.zero_le _, Nat.le_trans (Nat.div_le_self _ _) ha.2⟩
    · -- rem.u
      simp only [BinOp.eval] at hx
      split at hx
      · simp at hx
      · rename_i hthrows
        simp only [ite_true, Option.some.injEq] at hx
        subst hx
        have hne : (b.eval env).toNat ≠ 0 := fun h0 => hthrows (Or.inl (by
          apply BitVec.eq_of_toNat_eq; simpa using h0))
        simp only [Range.Contains, BitVec.umod_eq, BitVec.toNat_umod] at *
        have h1 := Nat.mod_le (a.eval env).toNat (b.eval env).toNat
        have h2 := Nat.mod_lt (a.eval env).toNat (Nat.pos_of_ne_zero hne)
        split <;> omega
    · exact contains_any _

/-- **The range analysis is sound**: the value of a reference is in the range the analysis gives it, at every depth. -/
theorem urange_sound (defs : Defs) (env : Env) (hc : Consistent defs env) :
    ∀ (depth : Nat) {w : Nat} (r : Ref w), (urange defs depth r).Contains (r.eval env)
  | depth, _, .const c => by cases depth <;> simp [urange, Range.Contains, Ref.eval]
  | 0, _, .temp _ => by simp only [urange]; exact Range.any_contains _
  | depth + 1, w, .temp id => by
    simp only [urange]
    split
    · exact Range.any_contains _
    · rename_i i hi
      exact i.range_sound _ env (fun r => urange_sound defs env hc depth r) _ (hc w id i hi)

/-- `divisionProvenSafe`. -/
def provenSafe (defs : Defs) (unsigned : Bool) (a b : Ref w) : Bool :=
  let divisor := urange defs 4 b
  if divisor.lo = 0 then false
  else if unsigned || divisor.hi < full w then true
  else
    let dividend := urange defs 4 a
    dividend.hi < 2 ^ (w - 1) || dividend.lo > 2 ^ (w - 1)

/-- **A division that the analysis calls safe does not throw**, so its check may be dropped. -/
theorem provenSafe_sound (defs : Defs) (env : Env) (hc : Consistent defs env) (unsigned : Bool) (a b : Ref w)
    (h : provenSafe defs unsigned a b = true) : ¬ divThrows unsigned (a.eval env) (b.eval env) := by
  have hb := urange_sound defs env hc 4 b
  have ha := urange_sound defs env hc 4 a
  have hal := (a.eval env).isLt
  unfold provenSafe at h
  simp only [Range.Contains, full] at *
  rintro (h0 | ⟨hu, hmin, hones⟩)
  · rw [h0] at hb
    simp only [BitVec.toNat_ofNat, Nat.zero_mod] at hb
    simp [show (urange defs 4 b).lo = 0 by omega] at h
  · rw [hones, BitVec.toNat_allOnes] at hb
    rw [hmin, BitVec.toNat_intMin] at ha
    cases w with
    | zero => simp at hb; simp [hb] at h
    | succ n =>
      have hp : 2 ^ n < 2 ^ (n + 1) := Nat.pow_lt_pow_right (by decide) (Nat.lt_succ_self n)
      simp only [Nat.add_sub_cancel, Nat.mod_eq_of_lt hp, hu, Bool.false_or] at h ha
      split at h
      · simp at h
      · split at h
        · have := of_decide_eq_true ‹decide _ = true›; omega
        · simp only [Bool.or_eq_true, decide_eq_true_eq] at h; omega

end Nir
