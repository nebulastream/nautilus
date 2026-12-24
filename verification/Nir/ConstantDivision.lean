import Nir.Semantics
import Nir.Magic
/-!
# The instruction sequence of a division by a constant

A model of `lowerConstantDivision` in `asmjit/X64NirLowering.cpp`, `asmjit/A64NirLowering.cpp` and
`tbc/TBCNirLowering.cpp` (`nautilus/src/nautilus/compiler/backends/`), as operations on 64-bit registers. The three pick
different instructions for the same arithmetic; `tbc` has all of it for its JIT only. `lowering_correct`: the sequence computes the division of §5.10, for every
constant that the lowering accepts and every dividend. What is not modeled is the machine code itself: that `imul` is
`*`, or that AsmJit encodes it.
-/
namespace Nir.ConstantDivision

open Nir.Magic

abbrev Reg := BitVec 64

/-- The upper half of the product (`mul`/`umulh`, `imul`/`smulh`). -/
def umulh (x y : Reg) : Reg := BitVec.ofNat 64 (x.toNat * y.toNat / 2 ^ 64)
def smulh (x y : Reg) : Reg := BitVec.ofInt 64 (x.toInt * y.toInt / 2 ^ 64)

def shiftRight (unsigned : Bool) (x : Reg) (n : Nat) : Reg := if unsigned then x >>> n else x.sshiftRight n

/-- The quotient by a magnitude that is no power of two. `x` is the extended dividend. -/
def magicQuotient (bits : Nat) (unsigned : Bool) (magnitude : Nat) (x : Reg) : Reg :=
  let narrow :=
    if bits < 64 then narrowMagic magnitude (if unsigned then bits else bits - 1) (!unsigned) else ⟨0, 0, false⟩
  let quotient :=
    if narrow.fits then shiftRight unsigned (x * BitVec.ofNat 64 narrow.multiplier) narrow.shift
    else
      let wide :=
        if bits < 64 then ⟨(2 ^ 64 - 1) / magnitude + 1, 0, false⟩
        else if unsigned then unsignedMagic magnitude else signedMagic magnitude
      let multiplier := BitVec.ofNat 64 wide.multiplier
      let high := if unsigned then umulh x multiplier else smulh x multiplier
      if wide.add && unsigned then shiftRight unsigned (high + (x - high) >>> 1) (wide.shift - 1)
      else if wide.add then shiftRight unsigned (high + x) wide.shift
      else shiftRight unsigned high wide.shift
  if unsigned then quotient else quotient + x >>> 63

/-- The dividend moved up by `2^log - 1` if it is negative. -/
def roundedUp (log : Nat) (x : Reg) : Reg := x + (x.sshiftRight 63) >>> (64 - log)

/-- The sequence on registers; `rem = false` is a `div`. -/
def lowerExtended (bits : Nat) (rem unsigned : Bool) (divisor : Int) (x : Reg) : Reg :=
  let magnitude := divisor.natAbs
  let log := magnitude.log2
  if magnitude = 2 ^ log then
    if unsigned then if rem then x &&& BitVec.ofNat 64 (magnitude - 1) else x >>> log
    else if log = 0 then if rem then 0#64 else x
    else if rem then x - (roundedUp log x &&& ~~~BitVec.ofNat 64 (magnitude - 1))
    else
      let quotient := (roundedUp log x).sshiftRight log
      if divisor < 0 then -quotient else quotient
  else
    let quotient := magicQuotient bits unsigned magnitude x
    if rem then x - quotient * BitVec.ofNat 64 magnitude
    else if divisor < 0 then -quotient else quotient

def lower (rem unsigned : Bool) (a c : BitVec bits) : BitVec bits :=
  let divisor : Int := if unsigned then c.toNat else c.toInt
  let x : Reg := if unsigned then a.zeroExtend 64 else a.signExtend 64
  (lowerExtended bits rem unsigned divisor x).truncate bits

/-! ## Registers as integers -/

theorem ofNat_eq_ofInt (n : Nat) : BitVec.ofNat 64 n = BitVec.ofInt 64 n := (BitVec.ofInt_natCast 64 n).symm

theorem toInt_ofInt_of_bounds {z : Int} (h1 : -2 ^ 63 ≤ z) (h2 : z < 2 ^ 63) : (BitVec.ofInt 64 z).toInt = z :=
  BitVec.toInt_ofInt_eq_self (by decide) h1 h2

theorem sshiftRight_ofInt {z : Int} (h1 : -2 ^ 63 ≤ z) (h2 : z < 2 ^ 63) (n : Nat) :
    (BitVec.ofInt 64 z).sshiftRight n = BitVec.ofInt 64 (z / 2 ^ n) := by
  rw [← BitVec.ofInt_toInt (x := (BitVec.ofInt 64 z).sshiftRight n), BitVec.toInt_sshiftRight,
    toInt_ofInt_of_bounds h1 h2, Int.shiftRight_eq_div_pow]
  simp

theorem ofInt_sub (a b : Int) : BitVec.ofInt 64 a - BitVec.ofInt 64 b = BitVec.ofInt 64 (a - b) := by
  rw [Int.sub_eq_add_neg, BitVec.ofInt_add, BitVec.ofInt_neg, BitVec.sub_eq_add_neg]

theorem truncate_ofInt {b : Nat} (hb : b ≤ 64) (z : Int) : (BitVec.ofInt 64 z).truncate b = BitVec.ofInt b z := by
  apply BitVec.eq_of_toNat_eq
  have h1 : (0 : Int) ≤ z % 2 ^ 64 := Int.emod_nonneg _ (by decide)
  have hdvd : ((2 ^ b : Nat) : Int) ∣ ((2 ^ 64 : Nat) : Int) := by
    exact_mod_cast Nat.pow_dvd_pow 2 hb
  have h2 := Int.emod_emod_of_dvd z hdvd
  have h3 : (0 : Int) ≤ z % ((2 ^ b : Nat) : Int) := Int.emod_nonneg _ (by have := Nat.two_pow_pos b; omega)
  have h4 : (0 : Int) ≤ z % ((2 ^ 64 : Nat) : Int) := Int.emod_nonneg _ (by decide)
  simp only [BitVec.truncate_eq_setWidth, BitVec.toNat_setWidth, BitVec.toNat_ofInt]
  apply Int.ofNat.inj
  simp only [Int.ofNat_eq_natCast, Int.natCast_emod, Int.toNat_of_nonneg h3, Int.toNat_of_nonneg h4]
  exact h2

/-- The sign bit, as the lowering adds it. -/
theorem sign_bit (x : Reg) : x >>> 63 = BitVec.ofInt 64 (if x.toInt < 0 then 1 else 0) := by
  have h := x.isLt
  have hi := BitVec.toInt_eq_toNat_cond x
  apply BitVec.eq_of_toNat_eq
  rw [BitVec.toNat_ushiftRight, Nat.shiftRight_eq_div_pow]
  split at hi <;> split <;> first | omega | (simp; omega)

/-! ## A magnitude that is no power of two -/

theorem noPower_of {m : Nat} (h0 : m ≠ 0) (h : m ≠ 2 ^ m.log2) : NoPower m := by
  have h1 := Nat.log2_self_le h0
  refine ⟨?_, by omega⟩
  rcases Nat.eq_zero_or_pos m.log2 with h2 | h2
  · have := Nat.lt_log2_self (n := m)
    rw [h2] at this h1 h
    omega
  · exact h2

theorem magic_unsigned {bits m : Nat} (hb : bits ≤ 32 ∨ bits = 64) (hm : NoPower m) (hlt : m < 2 ^ bits)
    (x : Reg) (hx : x.toNat < 2 ^ bits) : (magicQuotient bits true m x).toNat = x.toNat / m := by
  have hx64 := x.isLt
  unfold magicQuotient
  simp only [ite_true, Bool.not_true, Bool.and_true, shiftRight]
  rcases hb with hb | hb
  · simp only [show bits < 64 by omega, ite_true]
    split
    · rename_i hfits
      have ⟨h1, h2⟩ := narrow_unsigned (by omega) hm.pos hx hfits
      have hmul : (narrowMagic m bits false).multiplier < 2 ^ 64 ∨ x.toNat = 0 := by
        rcases Nat.eq_zero_or_pos x.toNat with h | h
        · exact Or.inr h
        · exact Or.inl (Nat.lt_of_le_of_lt (Nat.le_mul_of_pos_left _ h) h1)
      rw [BitVec.toNat_ushiftRight, BitVec.toNat_mul, BitVec.toNat_ofNat, Nat.shiftRight_eq_div_pow, ← h2]
      rcases hmul with h | h
      · rw [Nat.mod_eq_of_lt h, Nat.mod_eq_of_lt h1]
      · simp [h]
    · simp only [Bool.false_eq_true, ite_false, umulh]
      have hp : 2 ^ bits ≤ 2 ^ 32 := Nat.pow_le_pow_right (by decide) hb
      have h3 : 2 ≤ m := by have := hm.2; have := Nat.pow_le_pow_right (n := 2) (by decide) hm.1; omega
      have ⟨h1, h2⟩ := reciprocal h3 (by omega) (Nat.lt_of_lt_of_le hx hp)
      simp only [BitVec.toNat_ushiftRight, BitVec.toNat_ofNat, Nat.shiftRight_zero, Nat.mod_eq_of_lt h1, h2]
      exact Nat.mod_eq_of_lt (Nat.lt_of_le_of_lt (Nat.div_le_self _ _) hx64)
  · subst hb
    simp only [Nat.lt_irrefl, ite_false, Bool.false_eq_true, umulh]
    have h := unsigned_magic hm hlt hx64
    have hmlt : (unsignedMagic m).multiplier < 2 ^ 64 := by
      unfold unsignedMagic wideMagic
      dsimp only
      split <;> exact Nat.mod_lt _ (by decide)
    generalize unsignedMagic m = r at *
    simp only [BitVec.toNat_ofNat, Nat.mod_eq_of_lt hmlt] at *
    have hhigh : x.toNat * r.multiplier / 2 ^ 64 < 2 ^ 64 := by
      apply (Nat.div_lt_iff_lt_mul (by decide)).mpr
      exact Nat.mul_lt_mul'' hx64 hmlt
    split at h
    · rename_i hadd
      simp only [hadd, ite_true]
      obtain ⟨h1, _, h3⟩ := h
      rw [← h3]
      simp only [BitVec.toNat_ushiftRight, BitVec.toNat_add, BitVec.toNat_sub, BitVec.toNat_ofNat,
        Nat.mod_eq_of_lt hhigh, Nat.shiftRight_eq_div_pow]
      congr 1
      generalize x.toNat * r.multiplier / 2 ^ 64 = high at *
      omega
    · rename_i hadd
      simp only [hadd, Bool.false_eq_true, ite_false]
      rw [← h, BitVec.toNat_ushiftRight, BitVec.toNat_ofNat, Nat.mod_eq_of_lt hhigh, Nat.shiftRight_eq_div_pow]

theorem magic_signed {bits m : Nat} (hb : 2 ≤ bits ∧ bits ≤ 32 ∨ bits = 64) (hm : NoPower m)
    (hle : m ≤ 2 ^ (bits - 1)) (x : Reg) (h1 : -2 ^ (bits - 1) ≤ x.toInt) (h2 : x.toInt < 2 ^ (bits - 1)) :
    magicQuotient bits false m x = BitVec.ofInt 64 (x.toInt.tdiv m) := by
  have hx1 : -2 ^ 63 ≤ x.toInt := BitVec.le_toInt x
  have hx2 : x.toInt < 2 ^ 63 := BitVec.toInt_lt
  unfold magicQuotient
  simp only [Bool.false_eq_true, ite_false, Bool.not_false, Bool.and_false, shiftRight]
  rw [sign_bit]
  rcases hb with hb | hb
  · simp only [show bits < 64 by omega, ite_true]
    have hfits := narrow_signed_fits (d := m) (N := bits - 1) (by omega) hm hle
    simp only [hfits, ite_true]
    have habs : x.toInt.natAbs ≤ 2 ^ (bits - 1) := by
      have : ((2 ^ (bits - 1) : Nat) : Int) = 2 ^ (bits - 1) := by simp
      omega
    have ⟨h3, h4⟩ := narrow_signed (by omega) hm.pos habs h2 hfits
    generalize narrowMagic m (bits - 1) true = r at *
    have hprod : (x.toInt * r.multiplier).natAbs < 2 ^ 63 := by rw [Int.natAbs_mul]; simpa using h3
    have hx : x * BitVec.ofNat 64 r.multiplier = BitVec.ofInt 64 (x.toInt * r.multiplier) := by
      rw [BitVec.ofInt_mul, BitVec.ofInt_toInt, ofNat_eq_ofInt]
    rw [hx, sshiftRight_ofInt (by omega) (by omega), ← BitVec.ofInt_add]
    congr 1
  · subst hb
    simp only [Nat.lt_irrefl, ite_false, Bool.false_eq_true]
    have h := signed_magic hm hle hx1 hx2
    generalize signedMagic m = r at *
    obtain ⟨h3, h4, h5, h6⟩ := h
    have hmul : (BitVec.ofNat 64 r.multiplier).toInt
        = (if r.add then (r.multiplier : Int) - 2 ^ 64 else (r.multiplier : Int) : Int) := by
      rw [BitVec.toInt_ofNat', Int.bmod_def]
      split at h4 <;> split <;> simp_all <;> omega
    have hhigh : ∀ y : Int, y = (if r.add then (r.multiplier : Int) - 2 ^ 64 else (r.multiplier : Int) : Int) →
        -2 ^ 62 ≤ x.toInt * y / 2 ^ 64 ∧ x.toInt * y / 2 ^ 64 ≤ 2 ^ 62 := by
      intro y hy
      have hyb : y.natAbs ≤ 2 ^ 63 := by split at h4 <;> simp_all <;> omega
      have hxb : x.toInt.natAbs ≤ 2 ^ 63 := by omega
      have := Nat.mul_le_mul hxb hyb
      rw [← Int.natAbs_mul] at this
      generalize x.toInt * y = p at *
      omega
    have hb1 := hhigh _ rfl
    simp only [smulh, hmul]
    split
    · rename_i hadd
      simp only [hadd, ite_true] at *
      generalize hh : x.toInt * ((r.multiplier : Int) - 2 ^ 64) / 2 ^ 64 = high at *
      have hadd' : BitVec.ofInt 64 high + x = BitVec.ofInt 64 (high + x.toInt) := by
        rw [BitVec.ofInt_add, BitVec.ofInt_toInt]
      -- the product by the true multiplier is below 2^63, so the sum does not wrap
      have hsum : high + x.toInt = x.toInt * r.multiplier / 2 ^ 64 := by
        rw [← hh]
        have : x.toInt * ((r.multiplier : Int) - 2 ^ 64) = x.toInt * r.multiplier + (-x.toInt) * 2 ^ 64 := by grind
        rw [this, Int.add_mul_ediv_right _ _ (by decide)]; omega
      have hbound : (x.toInt * r.multiplier).natAbs ≤ 2 ^ 63 * r.multiplier := by
        rw [Int.natAbs_mul]; exact Nat.mul_le_mul_right _ (by omega)
      have hpos : 0 ≤ x.toInt → 0 ≤ x.toInt * (r.multiplier : Int) := fun h => Int.mul_nonneg h (by omega)
      have hlt' : x.toInt * r.multiplier / 2 ^ 64 < 2 ^ 63 := by
        have : 2 ^ 63 * r.multiplier < 2 ^ 63 * 2 ^ 64 := Nat.mul_lt_mul_of_pos_left h3 (by decide)
        generalize x.toInt * (r.multiplier : Int) = p at *
        omega
      have hge' : -2 ^ 63 ≤ x.toInt * r.multiplier / 2 ^ 64 := by
        have : 2 ^ 63 * r.multiplier < 2 ^ 63 * 2 ^ 64 := Nat.mul_lt_mul_of_pos_left h3 (by decide)
        generalize x.toInt * (r.multiplier : Int) = p at *
        omega
      rw [hadd', sshiftRight_ofInt (by omega) (by omega), ← BitVec.ofInt_add, h6]
    · rename_i hadd
      simp only [hadd, Bool.false_eq_true, ite_false, Int.add_zero] at *
      rw [sshiftRight_ofInt (by omega) (by omega), ← BitVec.ofInt_add, h6]

/-! ## Powers of two -/

theorem tdiv_two_pow (x : Int) (k : Nat) :
    (x + (if x < 0 then 2 ^ k - 1 else 0)) / 2 ^ k = x.tdiv (2 ^ k : Nat) := by
  have hp : (0 : Int) < 2 ^ k := Int.pow_pos (by decide)
  have hc : ((2 ^ k : Nat) : Int) = 2 ^ k := by simp
  rw [hc]
  by_cases hx : x < 0
  · obtain ⟨n, rfl⟩ : ∃ n : Nat, x = -n := ⟨x.natAbs, by omega⟩
    simp only [hx, ite_true, Int.neg_tdiv]
    rw [Int.tdiv_eq_ediv_of_nonneg (by omega : (0 : Int) ≤ n)]
    have hq := Int.mul_ediv_add_emod (n : Int) (2 ^ k)
    have hr1 := Int.emod_nonneg (n : Int) (by omega : (2 ^ k : Int) ≠ 0)
    have hr2 := Int.emod_lt_of_pos (n : Int) hp
    generalize (n : Int) / 2 ^ k = q at *
    generalize (n : Int) % 2 ^ k = r at *
    generalize (2 : Int) ^ k = p at *
    have : -(n : Int) + (p - 1) = (p - 1 - r) + (-q) * p := by grind
    rw [this, Int.add_mul_ediv_right _ _ (by omega), Int.ediv_eq_zero_of_lt (by omega) (by omega)]
    omega
  · simp only [hx, ite_false, Int.add_zero]
    rw [Int.tdiv_eq_ediv_of_nonneg (by omega)]

theorem roundedUp_eq {k : Nat} (h1 : 1 ≤ k) (h2 : k ≤ 63) (x : Reg) :
    roundedUp k x = BitVec.ofInt 64 (x.toInt + (if x.toInt < 0 then 2 ^ k - 1 else 0)) := by
  have hx1 : -2 ^ 63 ≤ x.toInt := BitVec.le_toInt x
  have hx2 : x.toInt < 2 ^ 63 := BitVec.toInt_lt
  unfold roundedUp
  rw [BitVec.ofInt_add, BitVec.ofInt_toInt]
  congr 1
  have hs : x.sshiftRight 63 = BitVec.ofInt 64 (x.toInt / 2 ^ 63) := by
    rw [← sshiftRight_ofInt hx1 hx2, BitVec.ofInt_toInt]
  rw [hs]
  split
  · rename_i hneg
    rw [show x.toInt / 2 ^ 63 = -1 by omega]
    apply BitVec.eq_of_toNat_eq
    have hpow : 2 ^ (64 - k) * 2 ^ k = 2 ^ 64 := by rw [← Nat.pow_add]; congr 1; omega
    have hk : 2 ^ k ≤ 2 ^ 63 := Nat.pow_le_pow_right (by decide) h2
    have hk0 := Nat.two_pow_pos k
    have hall : (BitVec.ofInt 64 (-1)).toNat = 2 ^ 64 - 1 := by decide
    have hrhs : BitVec.ofInt 64 ((2 : Int) ^ k - 1) = BitVec.ofNat 64 (2 ^ k - 1) := by
      rw [ofNat_eq_ofInt]; congr 1
      have : ((2 ^ k : Nat) : Int) = 2 ^ k := by simp
      omega
    rw [hrhs, BitVec.toNat_ushiftRight, hall, BitVec.toNat_ofNat, Nat.mod_eq_of_lt (by omega),
      Nat.shiftRight_eq_div_pow]
    apply Nat.div_eq_of_lt_le
    · rw [Nat.sub_mul, Nat.mul_comm, hpow]; have := Nat.two_pow_pos (64 - k); omega
    · rw [Nat.sub_add_cancel hk0, Nat.mul_comm, hpow]; decide
  · rw [show x.toInt / 2 ^ 63 = 0 by omega]
    simp

theorem clear_low_bits {k : Nat} (hk : k ≤ 63) (s : Int) :
    BitVec.ofInt 64 s &&& ~~~BitVec.ofNat 64 (2 ^ k - 1) = BitVec.ofInt 64 (s / 2 ^ k * 2 ^ k) := by
  have h1 : BitVec.ofInt 64 s &&& ~~~BitVec.ofNat 64 (2 ^ k - 1) = (BitVec.ofInt 64 s >>> k) <<< k := by
    apply BitVec.eq_of_getLsbD_eq
    intro i hi
    simp only [BitVec.getLsbD_and, BitVec.getLsbD_not, BitVec.getLsbD_ofNat, Nat.testBit_two_pow_sub_one,
      BitVec.getLsbD_shiftLeft, BitVec.getLsbD_ushiftRight, hi, decide_true, Bool.true_and]
    by_cases h : i < k
    · simp [h]
    · simp [h, show k + (i - k) = i by omega]
  rw [h1]
  have hdvd : ((2 : Int) ^ k) ∣ ((2 ^ 64 : Nat) : Int) := by
    have := Nat.pow_dvd_pow 2 (show k ≤ 64 by omega)
    have := Int.natCast_dvd_natCast.mpr this
    simpa using this
  have hnat : ((BitVec.ofInt 64 s).toNat : Int) = s % (2 ^ 64 : Nat) := by
    rw [BitVec.toNat_ofInt]; exact Int.toNat_of_nonneg (Int.emod_nonneg _ (by decide))
  have h2 : (BitVec.ofInt 64 s >>> k) <<< k
      = BitVec.ofInt 64 ((BitVec.ofInt 64 s).toNat / 2 ^ k * 2 ^ k) := by
    apply BitVec.eq_of_toNat_eq
    have hc : (((BitVec.ofInt 64 s).toNat : Int) / 2 ^ k * 2 ^ k)
        = ((BitVec.ofInt 64 s).toNat / 2 ^ k * 2 ^ k : Nat) := by
      simp
    rw [hc, BitVec.ofInt_natCast, BitVec.toNat_ofNat, BitVec.toNat_shiftLeft, BitVec.toNat_ushiftRight,
      Nat.shiftLeft_eq, Nat.shiftRight_eq_div_pow]
  rw [h2, hnat]
  -- both are `s` less its low bits, modulo 2^64
  have hp : (0 : Int) < 2 ^ k := Int.pow_pos (by decide)
  have h3 := Int.mul_ediv_add_emod (s % (2 ^ 64 : Nat)) (2 ^ k)
  have h4 := Int.mul_ediv_add_emod s (2 ^ k)
  have h5 := Int.emod_emod_of_dvd s hdvd
  have h6 := Int.mul_ediv_add_emod s (2 ^ 64 : Nat)
  have h7 : s / 2 ^ k * 2 ^ k = s % (2 ^ 64 : Nat) / 2 ^ k * 2 ^ k + (2 ^ 64 : Nat) * (s / (2 ^ 64 : Nat)) := by
    grind
  have h8 : BitVec.ofInt 64 ((2 ^ 64 : Nat) * (s / (2 ^ 64 : Nat))) = 0#64 := by
    apply BitVec.eq_of_toNat_eq
    rw [BitVec.toNat_ofInt, Int.mul_emod_right]; rfl
  rw [h7, BitVec.ofInt_add, h8, BitVec.add_zero]

/-! ## The whole sequence -/

theorem lowerExtended_unsigned {bits m : Nat} (hb : bits ≤ 32 ∨ bits = 64) (hm0 : m ≠ 0) (hlt : m < 2 ^ bits)
    (x : Reg) (hx : x.toNat < 2 ^ bits) (rem : Bool) :
    (lowerExtended bits rem true m x).toNat = if rem then x.toNat % m else x.toNat / m := by
  have hx64 := x.isLt
  have hm64 : m < 2 ^ 64 := Nat.lt_of_lt_of_le hlt (Nat.pow_le_pow_right (by decide) (by omega))
  unfold lowerExtended
  simp only [Int.natAbs_natCast, ite_true, show ¬((m : Int) < 0) by omega, ite_false]
  split
  · rename_i hpow
    cases rem
    · simp only [Bool.false_eq_true, ite_false, BitVec.toNat_ushiftRight, Nat.shiftRight_eq_div_pow, ← hpow]
    · simp only [ite_true, BitVec.toNat_and, BitVec.toNat_ofNat, Nat.mod_eq_of_lt (show m - 1 < 2 ^ 64 by omega)]
      rw [hpow, Nat.and_two_pow_sub_one_eq_mod]
  · rename_i hpow
    have hq := magic_unsigned hb (noPower_of hm0 hpow) hlt x hx
    cases rem
    · simpa using hq
    · simp only [ite_true, BitVec.toNat_sub, BitVec.toNat_mul, hq, BitVec.toNat_ofNat, Nat.mod_eq_of_lt hm64]
      have h1 := Nat.div_mul_le_self x.toNat m
      have h2 := Nat.div_add_mod x.toNat m
      have h3 : m * (x.toNat / m) = x.toNat / m * m := Nat.mul_comm _ _
      generalize x.toNat / m * m = p at *
      omega

theorem lowerExtended_signed {bits : Nat} {d : Int} (hb : 2 ≤ bits ∧ bits ≤ 32 ∨ bits = 64) (hd0 : d ≠ 0)
    (hd1 : d ≠ -1) (hd2 : d.natAbs ≤ 2 ^ (bits - 1)) (x : Reg) (h1 : -2 ^ (bits - 1) ≤ x.toInt)
    (h2 : x.toInt < 2 ^ (bits - 1)) (rem : Bool) :
    lowerExtended bits rem false d x = BitVec.ofInt 64 (if rem then x.toInt.tmod d else x.toInt.tdiv d) := by
  -- the quotient by the magnitude determines both results
  have hdiv : x.toInt.tdiv d = if d < 0 then -(x.toInt.tdiv d.natAbs) else x.toInt.tdiv d.natAbs := by
    split
    · rw [← Int.tdiv_neg]; congr 1; omega
    · congr 1; omega
  have hmod : x.toInt.tmod d = x.toInt - x.toInt.tdiv d.natAbs * d.natAbs := by
    have : x.toInt.tmod d = x.toInt.tmod d.natAbs := by
      by_cases h : d < 0
      · rw [← Int.tmod_neg]; congr 1; omega
      · congr 1; omega
    rw [this, Int.tmod_def, Int.mul_comm]
  have hx1 : -2 ^ 63 ≤ x.toInt := BitVec.le_toInt x
  have hx2 : x.toInt < 2 ^ 63 := BitVec.toInt_lt
  rw [hdiv, hmod]
  unfold lowerExtended
  simp only [Bool.false_eq_true, ite_false]
  generalize hm : d.natAbs = m at *
  have hm0 : m ≠ 0 := by omega
  split
  · rename_i hpow
    have hlog : m.log2 ≤ 63 := by
      have : 2 ^ m.log2 ≤ 2 ^ (bits - 1) := by omega
      have := (Nat.pow_le_pow_iff_right (by decide)).mp this
      omega
    split
    · rename_i hz
      have hm1 : m = 1 := by rw [hz] at hpow; simpa using hpow
      have : ¬ d < 0 := by omega
      cases rem <;> simp [hm1, this]
    · rename_i hz
      have hru := roundedUp_eq (k := m.log2) (by omega) hlog x
      have ht := tdiv_two_pow x.toInt m.log2
      have hp63 : (2 : Int) ^ m.log2 ≤ 2 ^ 63 := by
        have : ((2 ^ m.log2 : Nat) : Int) ≤ (2 ^ 63 : Nat) := by
          exact_mod_cast Nat.pow_le_pow_right (by decide) hlog
        simpa using this
      have hp0 : (0 : Int) < 2 ^ m.log2 := Int.pow_pos (by decide)
      rw [← hpow] at ht
      cases rem
      · simp only [Bool.false_eq_true, ite_false]
        rw [hru, sshiftRight_ofInt (by split <;> omega) (by split <;> omega), ht]
        split
        · rw [BitVec.ofInt_neg]
        · rfl
      · simp only [ite_true]
        have hc : BitVec.ofNat 64 (m - 1) = BitVec.ofNat 64 (2 ^ m.log2 - 1) := by rw [← hpow]
        rw [hru, hc, clear_low_bits hlog, ht, ← ofInt_sub, BitVec.ofInt_toInt]
        congr 2
        have : ((2 ^ m.log2 : Nat) : Int) = 2 ^ m.log2 := by simp
        rw [← this, ← hpow]
  · rename_i hpow
    have hq := magic_signed hb (noPower_of hm0 hpow) hd2 x h1 h2
    rw [hq]
    cases rem
    · simp only [Bool.false_eq_true, ite_false]
      split
      · rw [BitVec.ofInt_neg]
      · rfl
    · simp only [ite_true]
      rw [← ofInt_sub, BitVec.ofInt_mul, BitVec.ofInt_toInt, ofNat_eq_ofInt]

/-- **The sequence computes the division**, for the four integer widths, every constant divisor that cannot make it
throw (the lowering takes no other) and every dividend. -/
theorem lowering_correct (hb : bits = 8 ∨ bits = 16 ∨ bits = 32 ∨ bits = 64) (rem unsigned : Bool)
    (a c : BitVec bits) (h0 : c ≠ 0#bits) (h1 : unsigned = true ∨ c ≠ BitVec.allOnes bits) :
    (if rem then BinOp.rem unsigned else BinOp.div unsigned).eval a c = some (lower rem unsigned a c) := by
  have hbpos : 0 < bits := by omega
  have hb64 : bits ≤ 64 := by omega
  have hsafe : ¬ divThrows unsigned a c := by
    rintro (h | ⟨h, _, h'⟩)
    · exact h0 h
    · rcases h1 with h1 | h1
      · simp [h] at h1
      · exact h1 h'
  cases unsigned
  · -- signed
    have hd0 : c.toInt ≠ 0 := fun h => h0 (BitVec.eq_of_toInt_eq (by simpa using h))
    have hd1 : c.toInt ≠ -1 := by
      rcases h1 with h1 | h1
      · simp at h1
      · exact fun h => h1 (BitVec.eq_of_toInt_eq (by simpa [BitVec.toInt_allOnes, hbpos] using h))
    have hd2 : c.toInt.natAbs ≤ 2 ^ (bits - 1) := by
      have := BitVec.le_toInt c
      have := BitVec.toInt_lt (x := c)
      have : ((2 ^ (bits - 1) : Nat) : Int) = 2 ^ (bits - 1) := by simp
      omega
    have hx : (a.signExtend 64).toInt = a.toInt := BitVec.toInt_signExtend_of_le hb64
    have h := lowerExtended_signed (by omega) hd0 hd1 hd2 (a.signExtend 64)
      (by rw [hx]; exact BitVec.le_toInt a) (by rw [hx]; exact BitVec.toInt_lt) rem
    simp only [lower, Bool.false_eq_true, ite_false, h, hx, truncate_ofInt hb64]
    cases rem
    · simp only [BinOp.eval, hsafe, ite_false, Bool.false_eq_true, Option.some.injEq]
      rw [← BitVec.ofInt_toInt (x := a.sdiv c), BitVec.toInt_sdiv]
      apply BitVec.eq_of_toInt_eq; simp
    · simp only [BinOp.eval, hsafe, ite_false, ite_true, Bool.false_eq_true, Option.some.injEq]
      rw [← BitVec.ofInt_toInt (x := a.srem c), BitVec.toInt_srem]
  · -- unsigned
    have hc0 : c.toNat ≠ 0 := fun h => h0 (BitVec.eq_of_toNat_eq (by simpa using h))
    have hx : (a.zeroExtend 64).toNat = a.toNat := by
      simp only [BitVec.truncate_eq_setWidth, BitVec.toNat_setWidth]
      exact Nat.mod_eq_of_lt (Nat.lt_of_lt_of_le a.isLt (Nat.pow_le_pow_right (by decide) hb64))
    have h := lowerExtended_unsigned (by omega) hc0 c.isLt (a.zeroExtend 64) (by rw [hx]; exact a.isLt) rem
    have hlow : (lower rem true a c).toNat = if rem then a.toNat % c.toNat else a.toNat / c.toNat := by
      simp only [lower, ite_true, BitVec.truncate_eq_setWidth, BitVec.toNat_setWidth] at h hx ⊢
      rw [h, hx]
      apply Nat.mod_eq_of_lt
      split
      · exact Nat.lt_of_le_of_lt (Nat.mod_le _ _) a.isLt
      · exact Nat.lt_of_le_of_lt (Nat.div_le_self _ _) a.isLt
    cases rem
    · simp only [BinOp.eval, hsafe, ite_false, ite_true, Bool.false_eq_true, Option.some.injEq]
      apply BitVec.eq_of_toNat_eq
      simpa using hlow.symm
    · simp only [BinOp.eval, hsafe, ite_false, ite_true, Option.some.injEq]
      apply BitVec.eq_of_toNat_eq
      simpa using hlow.symm

end Nir.ConstantDivision
