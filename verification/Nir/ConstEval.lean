import Nir.Semantics
/-!
# The constant evaluator of the C++

A model of the integer part of `nautilus/src/nautilus/nir/Semantics.hpp`, which folds constants in the conversion and
runs the test evaluator. It keeps a value of any width as its zero-extended bits in a `uint64_t`; the theorems say that
on such bits it computes what §5 of the spec defines, for every width from 1 to 64.
-/
namespace Nir.ConstEval

abbrev Bits := BitVec 64

/-- The `uint64_t` that holds a value. -/
def pack (x : BitVec w) : Bits := x.setWidth 64

def mask (w : Nat) : Bits := if w = 64 then BitVec.allOnes 64 else (1#64 <<< w) - 1#64
def canon (w : Nat) (v : Bits) : Bits := v &&& mask w

/-- `sext`: `((v & mask) ^ sign) - sign`. -/
def sext (w : Nat) (v : Bits) : Bits :=
  if w = 64 then v else
    let sign := 1#64 <<< (w - 1)
    ((v &&& mask w) ^^^ sign) - sign

def divisionIsSafe (unsigned : Bool) (w : Nat) (a b : Bits) : Bool :=
  if canon w b = 0#64 then false
  else if !unsigned && sext w b = BitVec.allOnes 64 && sext w a = sext w (1#64 <<< (w - 1)) then false
  else true

def evalBinary (op : BinOp) (w : Nat) (a b : Bits) : Option Bits :=
  match op with
  | .add => some (canon w (a + b))
  | .sub => some (canon w (a - b))
  | .mul => some (canon w (a * b))
  | .band => some (a &&& b)
  | .bor => some (a ||| b)
  | .bxor => some (a ^^^ b)
  | .shl => some (canon w (a <<< ((canon w b).toNat % w)))
  | .shr true => some (canon w (canon w a >>> ((canon w b).toNat % w)))
  | .shr false => some (canon w ((sext w a).sshiftRight ((canon w b).toNat % w)))
  | .div u =>
    if !divisionIsSafe u w a b then none
    else if u then some (canon w (canon w a / canon w b)) else some (canon w ((sext w a).sdiv (sext w b)))
  | .rem u =>
    if !divisionIsSafe u w a b then none
    else if u then some (canon w (canon w a % canon w b)) else some (canon w ((sext w a).srem (sext w b)))

/-- `evalCompare` for integers. -/
def evalCompare (p : Pred) (unsigned : Bool) (w : Nat) (a b : Bits) : Bool :=
  let eq : Bool := canon w a = canon w b
  let lt := if unsigned then (canon w a).ult (canon w b) else (sext w a).slt (sext w b)
  match p with
  | .eq => eq
  | .ne => !eq
  | .lt => lt
  | .le => lt || eq
  | .gt => !lt && !eq
  | .ge => !lt

/-! ## The representation -/

variable {w : Nat}

theorem mask_toNat (hw : w ≤ 64) : (mask w).toNat = 2 ^ w - 1 := by
  unfold mask
  split
  · subst w; rfl
  · have h1 : 2 ^ w < 2 ^ 64 := Nat.pow_lt_pow_right (by decide) (by omega)
    have h2 := Nat.two_pow_pos w
    simp only [BitVec.toNat_sub, BitVec.toNat_shiftLeft, BitVec.toNat_ofNat, Nat.shiftLeft_eq]
    omega

theorem canon_eq (hw : w ≤ 64) (v : Bits) : canon w v = pack (v.setWidth w) := by
  apply BitVec.eq_of_toNat_eq
  have h1 := Nat.mod_lt v.toNat (Nat.two_pow_pos w)
  have h2 : 2 ^ w ≤ 2 ^ 64 := Nat.pow_le_pow_right (by decide) hw
  simp only [canon, pack, BitVec.toNat_and, mask_toNat hw, Nat.and_two_pow_sub_one_eq_mod, BitVec.toNat_setWidth]
  omega

theorem unpack (hw : w ≤ 64) (x : BitVec w) : (pack x).setWidth w = x := by
  apply BitVec.eq_of_toNat_eq
  have h2 : 2 ^ w ≤ 2 ^ 64 := Nat.pow_le_pow_right (by decide) hw
  have := x.isLt
  simp only [pack, BitVec.toNat_setWidth]
  rw [Nat.mod_eq_of_lt (Nat.lt_of_lt_of_le this h2), Nat.mod_eq_of_lt this]

theorem canon_pack (hw : w ≤ 64) (x : BitVec w) : canon w (pack x) = pack x := by rw [canon_eq hw, unpack hw]

theorem pack_toNat (hw : w ≤ 64) (x : BitVec w) : (pack x).toNat = x.toNat := by
  simp only [pack, BitVec.toNat_setWidth]
  exact Nat.mod_eq_of_lt (Nat.lt_of_lt_of_le x.isLt (Nat.pow_le_pow_right (by decide) hw))

theorem pack_inj (hw : w ≤ 64) {x y : BitVec w} : pack x = pack y ↔ x = y :=
  ⟨fun h => by rw [← unpack hw x, h, unpack hw], fun h => by rw [h]⟩

/-- Exclusive or with the sign bit moves the sign bit: `x < 2^k` gains it, the others lose it. -/
theorem xor_two_pow {x k : Nat} (hx : x < 2 ^ (k + 1)) :
    x ^^^ 2 ^ k = if x < 2 ^ k then x + 2 ^ k else x - 2 ^ k := by
  split
  · rename_i h
    rw [Nat.xor_comm, Nat.add_comm]
    have := Nat.two_pow_add_eq_or_of_lt h 1
    simp only [Nat.mul_one] at this
    rw [this]
    apply Nat.eq_of_testBit_eq; intro i
    simp only [Nat.testBit_xor, Nat.testBit_or, Nat.testBit_two_pow]
    by_cases hi : k = i
    · subst hi; simp [Nat.testBit_lt_two_pow h]
    · simp [hi]
  · rename_i h
    obtain ⟨y, rfl⟩ := Nat.exists_eq_add_of_le (Nat.le_of_not_lt h)
    rw [Nat.pow_succ] at hx
    have hy : y < 2 ^ k := by omega
    rw [Nat.add_sub_cancel_left]
    have := Nat.two_pow_add_eq_or_of_lt hy 1
    simp only [Nat.mul_one] at this
    rw [this]
    apply Nat.eq_of_testBit_eq; intro i
    simp only [Nat.testBit_xor, Nat.testBit_or, Nat.testBit_two_pow]
    by_cases hi : k = i
    · subst hi; simp [Nat.testBit_lt_two_pow hy]
    · simp [hi]

theorem sext_eq (h1 : 1 ≤ w) (hw : w ≤ 64) (x : BitVec w) : sext w (pack x) = x.signExtend 64 := by
  unfold sext
  split
  · subst w; simp [pack]
  · have hc : pack x &&& mask w = pack x := canon_pack hw x
    simp only [hc]
    obtain ⟨k, rfl⟩ : ∃ k, w = k + 1 := ⟨w - 1, by omega⟩
    have hx := x.isLt
    have hk : 2 ^ (k + 1) ≤ 2 ^ 63 := Nat.pow_le_pow_right (by decide) (by omega)
    have hp : 2 ^ (k + 1) = 2 * 2 ^ k := by rw [Nat.pow_succ]; omega
    apply BitVec.eq_of_toInt_eq
    rw [BitVec.toInt_signExtend_of_le hw, BitVec.toInt_eq_toNat_cond x, BitVec.toInt_eq_toNat_cond]
    simp only [Nat.add_sub_cancel, BitVec.toNat_sub, BitVec.toNat_xor, pack_toNat hw, BitVec.toNat_shiftLeft,
      BitVec.toNat_ofNat, Nat.shiftLeft_eq]
    rw [show 1 % 2 ^ 64 * 2 ^ k % 2 ^ 64 = 2 ^ k by omega, xor_two_pow hx]
    generalize 2 ^ k = p at *
    generalize 2 ^ (k + 1) = q at *
    split <;> split <;> split <;> omega

theorem sext_inj (h1 : 1 ≤ w) (hw : w ≤ 64) {x y : BitVec w} : sext w (pack x) = sext w (pack y) ↔ x = y := by
  rw [sext_eq h1 hw, sext_eq h1 hw]
  refine ⟨fun h => BitVec.eq_of_toInt_eq ?_, fun h => by rw [h]⟩
  rw [← BitVec.toInt_signExtend_of_le hw, h, BitVec.toInt_signExtend_of_le hw]

theorem setWidth_ofInt (hw : w ≤ 64) (z : Int) : (BitVec.ofInt 64 z).setWidth w = BitVec.ofInt w z := by
  apply BitVec.eq_of_toNat_eq
  have hdvd : ((2 ^ w : Nat) : Int) ∣ ((2 ^ 64 : Nat) : Int) := by exact_mod_cast Nat.pow_dvd_pow 2 hw
  have h3 : (0 : Int) ≤ z % ((2 ^ w : Nat) : Int) := Int.emod_nonneg _ (by have := Nat.two_pow_pos w; omega)
  have h4 : (0 : Int) ≤ z % ((2 ^ 64 : Nat) : Int) := Int.emod_nonneg _ (by decide)
  simp only [BitVec.toNat_setWidth, BitVec.toNat_ofInt]
  apply Int.ofNat.inj
  simp only [Int.ofNat_eq_natCast, Int.natCast_emod, Int.toNat_of_nonneg h3, Int.toNat_of_nonneg h4]
  exact Int.emod_emod_of_dvd z hdvd

/-! ## The operations -/

theorem divisionIsSafe_iff (h1 : 1 ≤ w) (hw : w ≤ 64) (u : Bool) (a b : BitVec w) :
    divisionIsSafe u w (pack a) (pack b) = true ↔ ¬ divThrows u a b := by
  have hz : canon w (pack b) = 0#64 ↔ b = 0#w := by
    rw [canon_pack hw, show (0#64) = pack (0#w) by simp [pack], pack_inj hw]
  have hm : sext w (pack b) = BitVec.allOnes 64 ↔ b = BitVec.allOnes w := by
    have : BitVec.allOnes 64 = sext w (pack (BitVec.allOnes w)) := by
      rw [sext_eq h1 hw]
      apply BitVec.eq_of_toInt_eq
      rw [BitVec.toInt_signExtend_of_le hw]
      simp [BitVec.toInt_allOnes, show 0 < w by omega]
    rw [this, sext_inj h1 hw]
  have hi : sext w (pack a) = sext w (1#64 <<< (w - 1)) ↔ a = BitVec.intMin w := by
    have : 1#64 <<< (w - 1) = pack (BitVec.intMin w) := by
      apply BitVec.eq_of_toNat_eq
      have h2 : 2 ^ (w - 1) < 2 ^ w := Nat.pow_lt_pow_right (by decide) (by omega)
      have h3 : 2 ^ w ≤ 2 ^ 64 := Nat.pow_le_pow_right (by decide) hw
      rw [pack_toNat hw, BitVec.toNat_intMin, BitVec.toNat_shiftLeft, BitVec.toNat_ofNat, Nat.shiftLeft_eq,
        Nat.mod_eq_of_lt h2]
      omega
    rw [this, sext_inj h1 hw]
  unfold divisionIsSafe divThrows
  simp only [hz, hm, hi, Bool.and_eq_true, Bool.not_eq_true', decide_eq_true_eq]
  split
  · simp_all
  · split <;> grind

/-- **Folding a binary operation gives the bits of its value**, and nothing exactly when it would throw. -/
theorem evalBinary_eq (h1 : 1 ≤ w) (hw : w ≤ 64) (op : BinOp) (a b : BitVec w) :
    evalBinary op w (pack a) (pack b) = (op.eval a b).map pack := by
  have hsafe := fun u => divisionIsSafe_iff h1 hw u a b
  have hsw : ∀ x : BitVec w, (x.signExtend 64).toInt = x.toInt := fun x => BitVec.toInt_signExtend_of_le hw
  have hback : ∀ x : Bits, x.setWidth w = BitVec.ofInt w x.toInt := fun x => by
    rw [← setWidth_ofInt hw, BitVec.ofInt_toInt]
  cases op with
  | add =>
    simp only [evalBinary, BinOp.eval, Option.map_some, canon_eq hw, BitVec.setWidth_add _ _ hw, unpack hw]
  | sub =>
    simp only [evalBinary, BinOp.eval, Option.map_some, canon_eq hw, BitVec.sub_eq_add_neg,
      BitVec.setWidth_add _ _ hw, BitVec.setWidth_neg_of_le hw, unpack hw]
  | mul =>
    simp only [evalBinary, BinOp.eval, Option.map_some, canon_eq hw, BitVec.setWidth_mul _ _ hw, unpack hw]
  | band => simp only [evalBinary, BinOp.eval, Option.map_some, pack, BitVec.setWidth_and]
  | bor => simp only [evalBinary, BinOp.eval, Option.map_some, pack, BitVec.setWidth_or]
  | bxor => simp only [evalBinary, BinOp.eval, Option.map_some, pack, BitVec.setWidth_xor]
  | shl =>
    simp only [evalBinary, BinOp.eval, Option.map_some, canon_pack hw, pack_toNat hw, canon_eq hw (_ <<< _)]
    congr 2
    apply BitVec.eq_of_toNat_eq
    simp only [BitVec.toNat_setWidth, BitVec.toNat_shiftLeft, pack_toNat hw]
    exact Nat.mod_mod_of_dvd _ (Nat.pow_dvd_pow 2 hw)
  | shr u =>
    cases u
    · simp only [evalBinary, BinOp.eval, Option.map_some, canon_pack hw, pack_toNat hw, sext_eq h1 hw,
        canon_eq hw (BitVec.sshiftRight _ _)]
      congr 2
      rw [hback, BitVec.toInt_sshiftRight, hsw, ← BitVec.toInt_sshiftRight, BitVec.ofInt_toInt]
    · simp only [evalBinary, BinOp.eval, Option.map_some, canon_pack hw, pack_toNat hw, canon_eq hw (_ >>> _)]
      congr 2
      apply BitVec.eq_of_toNat_eq
      simp only [BitVec.toNat_setWidth, BitVec.toNat_ushiftRight, pack_toNat hw]
      exact Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (Nat.shiftRight_le _ _) a.isLt)
  | div u =>
    simp only [evalBinary, BinOp.eval, Bool.not_eq_true']
    by_cases h : divThrows u a b
    · have : divisionIsSafe u w (pack a) (pack b) = false := by
        rw [← Bool.not_eq_true, hsafe]; exact fun h' => h' h
      simp [this, h]
    · have := (hsafe u).mpr h
      cases u
      · simp only [this, h, Bool.true_eq_false, ite_false, Bool.false_eq_true, Option.map_some, sext_eq h1 hw,
          canon_eq hw (BitVec.sdiv _ _)]
        congr 2
        rw [hback, BitVec.toInt_sdiv, hsw, hsw, ← BitVec.toInt_ofInt, ← hback, setWidth_ofInt hw]
        apply BitVec.eq_of_toInt_eq
        rw [BitVec.toInt_ofInt, BitVec.toInt_sdiv]
      · simp only [this, h, Bool.true_eq_false, ite_false, ite_true, Option.map_some, canon_pack hw,
          canon_eq hw (_ / _)]
        congr 2
        apply BitVec.eq_of_toNat_eq
        simp only [BitVec.toNat_setWidth, BitVec.toNat_udiv, pack_toNat hw, BitVec.udiv_eq]
        exact Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (Nat.div_le_self _ _) a.isLt)
  | rem u =>
    simp only [evalBinary, BinOp.eval, Bool.not_eq_true']
    by_cases h : divThrows u a b
    · have : divisionIsSafe u w (pack a) (pack b) = false := by
        rw [← Bool.not_eq_true, hsafe]; exact fun h' => h' h
      simp [this, h]
    · have := (hsafe u).mpr h
      cases u
      · simp only [this, h, Bool.true_eq_false, ite_false, Bool.false_eq_true, Option.map_some, sext_eq h1 hw,
          canon_eq hw (BitVec.srem _ _)]
        congr 2
        rw [hback, BitVec.toInt_srem, hsw, hsw, ← BitVec.toInt_srem, BitVec.ofInt_toInt]
      · simp only [this, h, Bool.true_eq_false, ite_false, ite_true, Option.map_some, canon_pack hw,
          canon_eq hw (_ % _)]
        congr 2
        apply BitVec.eq_of_toNat_eq
        simp only [BitVec.toNat_setWidth, BitVec.toNat_umod, pack_toNat hw, BitVec.umod_eq]
        exact Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (Nat.mod_le _ _) a.isLt)

theorem evalCompare_eq (h1 : 1 ≤ w) (hw : w ≤ 64) (p : Pred) (u : Bool) (a b : BitVec w) :
    evalCompare p u w (pack a) (pack b) = p.eval u a b := by
  have heq : (decide (canon w (pack a) = canon w (pack b)) : Bool) = (a == b) := by
    rw [canon_pack hw, canon_pack hw, Bool.eq_iff_iff]; simp [pack_inj hw]
  have hlt : (if u then (canon w (pack a)).ult (canon w (pack b)) else (sext w (pack a)).slt (sext w (pack b)))
      = (if u then a.ult b else a.slt b) := by
    cases u
    · simp only [Bool.false_eq_true, ite_false, sext_eq h1 hw, BitVec.slt, BitVec.toInt_signExtend_of_le hw]
    · simp only [ite_true, canon_pack hw, BitVec.ult, pack_toNat hw]
  simp only [evalCompare, Pred.eval, heq, hlt]
  cases p <;> simp [bne]

/-- `evalCast` for the kinds between integers, and `evalUnary` for `bnot`. -/
theorem evalCast_sext {v : Nat} (h1 : 1 ≤ v) (hv : v ≤ 64) (hw : w ≤ 64) (hvw : v ≤ w) (x : BitVec v) :
    canon w (sext v (pack x)) = pack (x.signExtend w) := by
  rw [sext_eq h1 hv, canon_eq hw]
  congr 1
  rw [← BitVec.ofInt_toInt (x := x.signExtend 64), setWidth_ofInt hw, BitVec.toInt_signExtend_of_le hv,
    ← BitVec.toInt_signExtend_of_le hvw, BitVec.ofInt_toInt]

theorem evalCast_zext {v : Nat} (hv : v ≤ 64) (hw : w ≤ 64) (x : BitVec v) :
    canon w (pack x) = pack (x.setWidth w) := by
  rw [canon_eq hw]
  congr 1
  apply BitVec.eq_of_toNat_eq
  simp only [BitVec.toNat_setWidth, pack_toNat hv]

theorem evalUnary_bnot (hw : w ≤ 64) (x : BitVec w) : canon w (~~~pack x) = pack (~~~x) := by
  rw [canon_eq hw]
  congr 1
  apply BitVec.eq_of_getLsbD_eq
  intro i hi
  simp only [pack, BitVec.getLsbD_setWidth, BitVec.getLsbD_not, hi, show i < 64 by omega, decide_true,
    Bool.true_and]

end Nir.ConstEval
