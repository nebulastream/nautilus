/-!
# Division by a constant as a multiplication

A model of `nautilus/src/nautilus/compiler/backends/ConstantDivision.hpp`, which computes the multipliers that
the asmjit and tbc lowerings use, and the proof that they give the quotient for **every** divisor and dividend. The `uint64_t`
arithmetic of the C++ is written as `Nat` arithmetic modulo 2^64 where it can wrap. `ConstantDivision.lean` has the
instruction sequences.
-/
namespace Nir.Magic

/-! ## The arithmetic -/

/-- A multiplier `m` with `P ≤ m * d` and an error small enough for `x` gives the quotient rounded down. -/
theorem mul_div_eq {P d m x : Nat} (hd : 0 < d) (hlo : P ≤ m * d) (herr : x * (m * d - P) < P) :
    x * m / P = x / d := by
  obtain ⟨e, he⟩ := Nat.exists_eq_add_of_le hlo
  rw [he, Nat.add_sub_cancel_left] at herr
  have hP : 0 < P := Nat.lt_of_le_of_lt (Nat.zero_le _) herr
  have hx := Nat.div_add_mod x d
  have hr := Nat.mod_lt x hd
  generalize x / d = q at *
  generalize x % d = r at *
  have key : d * (x * m) = x * P + x * e := by grind
  apply Nat.div_eq_of_lt_le
  · apply Nat.le_of_mul_le_mul_left _ hd
    have : d * q * P ≤ x * P := Nat.mul_le_mul_right P (by omega)
    grind
  · apply Nat.lt_of_mul_lt_mul_left (a := d)
    have : (x + 1) * P ≤ (d * q + d) * P := Nat.mul_le_mul_right P (by omega)
    grind

/-- The same for a negative dividend `-n`: the product rounds away from the quotient, by exactly one. -/
theorem mul_div_bounds {P d m n : Nat} (hd : 0 < d) (hn : 0 < n) (hlo : P < m * d) (herr : n * (m * d - P) ≤ P) :
    n / d * P < n * m ∧ n * m ≤ (n / d + 1) * P := by
  obtain ⟨e, he⟩ := Nat.exists_eq_add_of_le (Nat.le_of_lt hlo)
  rw [he, Nat.add_sub_cancel_left] at herr
  have hepos : 0 < e := by omega
  have hx := Nat.div_add_mod n d
  have hr := Nat.mod_lt n hd
  generalize n / d = q at *
  generalize n % d = r at *
  have key : d * (n * m) = n * P + n * e := by grind
  have hne : 0 < n * e := Nat.mul_pos hn hepos
  constructor
  · apply Nat.lt_of_mul_lt_mul_left (a := d)
    have : d * q * P ≤ n * P := Nat.mul_le_mul_right P (by omega)
    grind
  · apply Nat.le_of_mul_le_mul_left _ hd
    have : (n + 1) * P ≤ (d * q + d) * P := Nat.mul_le_mul_right P (by omega)
    grind

/-- The signed form: the rounded-down product, plus one for a negative dividend, is the quotient rounded to zero. -/
theorem signed_mul_div_eq {P d m : Nat} {x : Int} (hd : 0 < d) (hlo : P < m * d)
    (herr : x.natAbs * (m * d - P) ≤ P) (hpos : 0 ≤ x → x.natAbs * (m * d - P) < P) :
    x * m / P + (if x < 0 then 1 else 0) = x.tdiv d := by
  by_cases hx : x < 0
  · obtain ⟨n, rfl⟩ : ∃ n : Nat, x = -n := ⟨x.natAbs, by omega⟩
    have hn : 0 < n := by omega
    simp only [Int.natAbs_neg, Int.natAbs_natCast] at herr
    have ⟨h1, h2⟩ := mul_div_bounds hd hn hlo herr
    have hP : 0 < P := by
      rcases Nat.eq_zero_or_pos P with h | h
      · subst h; simp at h1 h2; omega
      · exact h
    simp only [hx, ite_true, Int.neg_tdiv, ← Int.ofNat_tdiv]
    have : (-(n : Int) * m) / P = -((n / d : Nat) + 1 : Int) := by
      have h1' : ((n / d : Nat) : Int) * P < n * m := by exact_mod_cast h1
      have h2' : (n : Int) * m ≤ ((n / d : Nat) + 1) * P := by exact_mod_cast h2
      apply Int.le_antisymm
      · apply Int.le_of_lt_add_one
        apply Int.ediv_lt_of_lt_mul (by omega)
        grind
      · apply (Int.le_ediv_iff_mul_le (by omega)).mpr
        grind
    omega
  · obtain ⟨n, rfl⟩ : ∃ n : Nat, x = n := ⟨x.natAbs, by omega⟩
    have h := mul_div_eq hd (Nat.le_of_lt hlo) (hpos (by omega))
    simp only [Int.natAbs_natCast] at h
    simp only [hx, ite_false, Int.add_zero, ← Int.ofNat_tdiv]
    exact_mod_cast h

/-! ## `narrowMagic`: values of up to 32 bits, a product of 64 bits -/

structure Narrow where
  multiplier : Nat
  shift : Nat
  fits : Bool
  deriving Repr, DecidableEq

/-- The loop, from `shift` on. -/
def narrowSearch (divisor magnitude : Nat) : (fuel shift : Nat) → Option (Nat × Nat)
  | 0, _ => none
  | fuel + 1, shift =>
    let power := 2 ^ shift
    let multiplier := power / divisor + 1
    if multiplier * divisor - power ≤ 2 ^ (shift - magnitude) then some (multiplier, shift)
    else narrowSearch divisor magnitude fuel (shift + 1)

def narrowMagic (divisor magnitude : Nat) (signed : Bool) : Narrow :=
  match narrowSearch divisor magnitude (64 - magnitude) magnitude with
  | some (multiplier, shift) =>
    ⟨multiplier, shift, multiplier.log2 + 1 + magnitude ≤ if signed then 63 else 64⟩
  | none => ⟨0, 0, false⟩

theorem lt_succ_div_mul (P : Nat) {d : Nat} (hd : 0 < d) : P < (P / d + 1) * d := by
  have := Nat.div_add_mod P d
  have := Nat.mod_lt P hd
  grind

theorem succ_div_mul_sub_le (P : Nat) {d : Nat} : (P / d + 1) * d - P ≤ d := by
  have := Nat.div_mul_le_self P d
  grind

theorem narrowSearch_spec {d N fuel s m t : Nat} (hs : N ≤ s) (h : narrowSearch d N fuel s = some (m, t)) :
    s ≤ t ∧ t < s + fuel ∧ m = 2 ^ t / d + 1 ∧ m * d - 2 ^ t ≤ 2 ^ (t - N) := by
  induction fuel generalizing s with
  | zero => simp [narrowSearch] at h
  | succ fuel ih =>
    simp only [narrowSearch] at h
    split at h
    · simp only [Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      exact ⟨Nat.le_refl _, by omega, rfl, by assumption⟩
    · have := ih (by omega) h
      omega

theorem narrow_spec {d N : Nat} {signed : Bool} (hN : N ≤ 64) (h : (narrowMagic d N signed).fits = true) :
    let r := narrowMagic d N signed
    N ≤ r.shift ∧ r.shift < 64 ∧ r.multiplier = 2 ^ r.shift / d + 1 ∧
      r.multiplier * d - 2 ^ r.shift ≤ 2 ^ (r.shift - N) ∧
      r.multiplier * 2 ^ N < 2 ^ (if signed then 63 else 64) := by
  unfold narrowMagic at h ⊢
  split at h
  · rename_i m t hm
    simp only [decide_eq_true_eq] at h
    have ⟨h1, h2, h3, h4⟩ := narrowSearch_spec (Nat.le_refl _) hm
    refine ⟨h1, show t < 64 by omega, h3, h4, ?_⟩
    calc m * 2 ^ N < 2 ^ (m.log2 + 1) * 2 ^ N := Nat.mul_lt_mul_of_pos_right Nat.lt_log2_self (Nat.two_pow_pos _)
      _ = 2 ^ (m.log2 + 1 + N) := (Nat.pow_add ..).symm
      _ ≤ _ := Nat.pow_le_pow_right (by decide) h
  · simp at h

/-- **Unsigned, up to 32 bits**: the product does not overflow 64 bits and its upper bits are the quotient. -/
theorem narrow_unsigned {d N x : Nat} (hN : N ≤ 64) (hd : 0 < d) (hx : x < 2 ^ N)
    (h : (narrowMagic d N false).fits = true) :
    let r := narrowMagic d N false
    x * r.multiplier < 2 ^ 64 ∧ x * r.multiplier / 2 ^ r.shift = x / d := by
  have ⟨h1, _, h3, h4, h5⟩ := narrow_spec hN h
  generalize narrowMagic d N false = r at *
  simp only [Bool.false_eq_true, ite_false] at h5
  refine ⟨?_, ?_⟩
  · have := Nat.mul_le_mul_right r.multiplier (Nat.le_of_lt hx)
    grind
  · have hlo := lt_succ_div_mul (2 ^ r.shift) hd
    rw [← h3] at hlo
    apply mul_div_eq hd (Nat.le_of_lt hlo)
    calc x * (r.multiplier * d - 2 ^ r.shift) ≤ x * 2 ^ (r.shift - N) := Nat.mul_le_mul_left x h4
      _ < 2 ^ N * 2 ^ (r.shift - N) := Nat.mul_lt_mul_of_pos_right hx (Nat.two_pow_pos _)
      _ = 2 ^ r.shift := by rw [← Nat.pow_add]; congr 1; omega

/-- **Signed, up to 32 bits** (`N` is the width less one). -/
theorem narrow_signed {d N : Nat} {x : Int} (hN : N ≤ 64) (hd : 0 < d) (hx : x.natAbs ≤ 2 ^ N) (hx' : x < 2 ^ N)
    (h : (narrowMagic d N true).fits = true) :
    let r := narrowMagic d N true
    x.natAbs * r.multiplier < 2 ^ 63 ∧
      x * r.multiplier / (2 ^ r.shift : Nat) + (if x < 0 then 1 else 0) = x.tdiv d := by
  have ⟨h1, _, h3, h4, h5⟩ := narrow_spec hN h
  generalize narrowMagic d N true = r at *
  simp only [ite_true] at h5
  have hpow : 2 ^ N * 2 ^ (r.shift - N) = 2 ^ r.shift := by rw [← Nat.pow_add]; congr 1; omega
  refine ⟨?_, ?_⟩
  · have := Nat.mul_le_mul_right r.multiplier hx
    grind
  · have hlo := lt_succ_div_mul (2 ^ r.shift) hd
    rw [← h3] at hlo
    apply signed_mul_div_eq hd hlo
    · calc _ ≤ x.natAbs * 2 ^ (r.shift - N) := Nat.mul_le_mul_left _ h4
        _ ≤ 2 ^ N * 2 ^ (r.shift - N) := Nat.mul_le_mul_right _ hx
        _ = _ := hpow
    · intro h0
      have hlt : x.natAbs < 2 ^ N := by
        have : ((2 ^ N : Nat) : Int) = 2 ^ N := by simp
        omega
      calc _ ≤ x.natAbs * 2 ^ (r.shift - N) := Nat.mul_le_mul_left _ h4
        _ < 2 ^ N * 2 ^ (r.shift - N) := Nat.mul_lt_mul_of_pos_right hlt (Nat.two_pow_pos _)
        _ = _ := hpow

/-- `d` is at least 3 and no power of two: strictly between two of them. -/
def NoPower (d : Nat) : Prop := 1 ≤ d.log2 ∧ 2 ^ d.log2 < d

theorem NoPower.pos {d : Nat} (h : NoPower d) : 0 < d := Nat.lt_of_le_of_lt (Nat.zero_le _) h.2

theorem narrowSearch_finds {d N fuel s k : Nat} (hk : s ≤ k) (hf : k < s + fuel) (hd : d ≤ 2 ^ (k - N)) :
    ∃ m t, narrowSearch d N fuel s = some (m, t) ∧ t ≤ k := by
  induction fuel generalizing s with
  | zero => omega
  | succ fuel ih =>
    simp only [narrowSearch]
    split
    · exact ⟨_, _, rfl, hk⟩
    · rename_i hc
      by_cases hsk : s = k
      · subst hsk
        exact absurd (Nat.le_trans (succ_div_mul_sub_le _) hd) hc
      · exact ih (by omega) (by omega)

/-- The signed narrow form always fits: the lowering never needs its fallback for a signed type. -/
theorem narrow_signed_fits {d N : Nat} (hN : 1 ≤ N ∧ N ≤ 31) (hd : NoPower d) (hle : d ≤ 2 ^ N) :
    (narrowMagic d N true).fits = true := by
  have hlog : d.log2 < N := by
    have := Nat.lt_of_lt_of_le hd.2 hle
    exact (Nat.pow_lt_pow_iff_right (by decide)).mp this
  have hlt : d < 2 ^ (d.log2 + 1) := Nat.lt_log2_self
  obtain ⟨m, t, hm, ht⟩ := narrowSearch_finds (d := d) (N := N) (fuel := 64 - N) (s := N) (k := N + (d.log2 + 1))
    (by omega) (by omega) (by rw [Nat.add_sub_cancel_left]; omega)
  have ⟨h1, h2, h3, h4⟩ := narrowSearch_spec (Nat.le_refl _) hm
  unfold narrowMagic
  simp only [hm, ite_true, decide_eq_true_eq]
  -- the multiplier is below 2^(N + 1)
  have hq : 2 ^ t / d < 2 ^ (N + 1) - 1 := by
    apply (Nat.div_lt_iff_lt_mul hd.pos).mpr
    have hp : 2 ^ t ≤ 2 ^ (N + 1) * 2 ^ d.log2 := by
      rw [← Nat.pow_add]; exact Nat.pow_le_pow_right (by decide) (by omega)
    have h6 : 2 ^ (N + 1) * (2 ^ d.log2 + 1) ≤ 2 ^ (N + 1) * d := Nat.mul_le_mul_left _ hd.2
    have h7 : 2 ^ (N + 1) = 2 * 2 ^ N := by rw [Nat.pow_succ]; omega
    have h8 : 0 < 2 ^ N := Nat.two_pow_pos _
    rw [Nat.sub_mul]
    generalize 2 ^ (N + 1) * d = A at *
    rw [Nat.mul_add] at h6
    omega
  have : m.log2 < N + 1 := by
    generalize 2 ^ t / d = q at *
    exact (Nat.log2_lt (by omega)).mpr (by omega)
  omega

/-- **The fallback of an unsigned 32-bit division**: `~0 / d + 1`, and the upper half of the product. -/
theorem reciprocal {d x : Nat} (hd : 2 ≤ d) (hd' : d < 2 ^ 32) (hx : x < 2 ^ 32) :
    let m := (2 ^ 64 - 1) / d + 1
    m < 2 ^ 64 ∧ x * m / 2 ^ 64 = x / d := by
  intro m
  have h1 : (2 ^ 64 - 1) / d ≤ (2 ^ 64 - 1) / 2 := Nat.div_le_div_left hd (by decide)
  have hlo := lt_succ_div_mul (2 ^ 64 - 1) (by omega : 0 < d)
  have hhi := succ_div_mul_sub_le (2 ^ 64 - 1) (d := d)
  have hm : m = (2 ^ 64 - 1) / d + 1 := rfl
  rw [← hm] at hlo hhi
  have h2 : m * d - 2 ^ 64 < 2 ^ 32 := by omega
  have h3 : m < 2 ^ 64 := by
    generalize (2 ^ 64 - 1) / d = q at *
    omega
  refine ⟨h3, mul_div_eq (by omega) (by omega) ?_⟩
  calc x * (m * d - 2 ^ 64) ≤ x * 2 ^ 32 := Nat.mul_le_mul_left _ (Nat.le_of_lt h2)
    _ < 2 ^ 32 * 2 ^ 32 := Nat.mul_lt_mul_of_pos_right hx (by decide)
    _ = 2 ^ 64 := by decide

/-! ## `unsignedMagic`, `signedMagic`: 64 bits, the upper half of a 128-bit product -/

/-- One round of `detail::divideShifted` on `(high, quotient)`. -/
def divideRound (d : Nat) (s : Nat × Nat) : Nat × Nat :=
  let carry := s.1 ≥ 2 ^ 63
  let high := 2 * s.1 % 2 ^ 64
  let quotient := 2 * s.2 % 2 ^ 64
  if carry ∨ high ≥ d then ((high + 2 ^ 64 - d) % 2 ^ 64, quotient + 1) else (high, quotient)

def divideRounds (d : Nat) : Nat → Nat × Nat → Nat × Nat
  | 0, s => s
  | n + 1, s => divideRounds d n (divideRound d s)

/-- The quotient and the remainder of `high * 2^64 / divisor`. -/
def divideShifted (high divisor : Nat) : Nat × Nat :=
  let s := divideRounds divisor 64 (high, 0)
  (s.2, s.1)

theorem divideRounds_spec {d : Nat} (hd : d < 2 ^ 64) (n : Nat) :
    ∀ (h q k : Nat), h < d → q < 2 ^ k → k + n ≤ 64 →
      let r := divideRounds d n (h, q)
      r.1 < d ∧ r.2 * d + r.1 = (q * d + h) * 2 ^ n := by
  induction n with
  | zero => intro h q k hh _ _; simp [divideRounds, hh]
  | succ n ih =>
    intro h q k hh hq hk
    have hqk : 2 * q < 2 ^ (k + 1) := by rw [Nat.pow_succ]; omega
    have hk64 : 2 ^ (k + 1) ≤ 2 ^ 64 := Nat.pow_le_pow_right (by decide) (by omega)
    have hq2 : 2 * q % 2 ^ 64 = 2 * q := Nat.mod_eq_of_lt (by omega)
    have hround : divideRound d (h, q) = if 2 * h ≥ d then (2 * h - d, 2 * q + 1) else (2 * h, 2 * q) := by
      simp only [divideRound, hq2]
      by_cases hc : 2 * h ≥ d
      · rw [ite_eq_left hc, ite_eq_left (by omega)]
        simp only [Prod.mk.injEq, and_true]
        omega
      · rw [ite_eq_right hc, ite_eq_right (by omega)]
        simp only [Prod.mk.injEq, and_true]
        omega
    simp only [divideRounds, hround]
    split
    · have := ih (2 * h - d) (2 * q + 1) (k + 1) (by omega) (by omega) (by omega)
      refine ⟨this.1, this.2.trans ?_⟩
      have hs : (2 * q + 1) * d + (2 * h - d) = 2 * (q * d + h) := by grind
      rw [hs, Nat.pow_succ]; grind
    · have := ih (2 * h) (2 * q) (k + 1) (by omega) (by omega) (by omega)
      refine ⟨this.1, this.2.trans ?_⟩
      rw [Nat.pow_succ]; grind

theorem divideShifted_spec {high d : Nat} (hd : d < 2 ^ 64) (hh : high < d) :
    (divideShifted high d).2 < d ∧
      (divideShifted high d).1 * d + (divideShifted high d).2 = high * 2 ^ 64 := by
  have := divideRounds_spec hd 64 high 0 0 hh (by decide) (by decide)
  simpa [divideShifted] using this

structure Wide where
  multiplier : Nat
  shift : Nat
  add : Bool
  deriving Repr, DecidableEq

/-- The part that `unsignedMagic` and `signedMagic` share: `high = 2^(shift)`, `log = floor(log2 d)`. -/
def wideMagic (divisor shift : Nat) : Wide :=
  let (quotient, remainder) := divideShifted (2 ^ shift) divisor
  if divisor - remainder < 2 ^ divisor.log2 then ⟨(quotient + 1) % 2 ^ 64, shift, false⟩
  else
    let twice := 2 * remainder % 2 ^ 64
    let up := if twice ≥ divisor ∨ twice < remainder then 1 else 0
    ⟨(quotient * 2 + up + 1) % 2 ^ 64, shift + 1, true⟩

def unsignedMagic (divisor : Nat) : Wide := wideMagic divisor divisor.log2
def signedMagic (divisor : Nat) : Wide := wideMagic divisor (divisor.log2 - 1)

/-- The multiplier with its lost top bit, `M`, and the error it has. -/
theorem wide_spec {d s : Nat} (hd : NoPower d) (h64 : d < 2 ^ 64) (hs : s ≤ d.log2) :
    let r := wideMagic d s
    if r.add then
      ∃ M, r.shift = s + 1 ∧ r.multiplier = M % 2 ^ 64 ∧ M = 2 ^ (64 + s + 1) / d + 1 ∧
        2 ^ (64 + s + 1) < M * d ∧ M * d - 2 ^ (64 + s + 1) ≤ d
    else
      ∃ M, r.shift = s ∧ r.multiplier = M % 2 ^ 64 ∧ M = 2 ^ (64 + s) / d + 1 ∧
        2 ^ (64 + s) < M * d ∧ M * d - 2 ^ (64 + s) < 2 ^ d.log2 := by
  have hhigh : 2 ^ s < d := Nat.lt_of_le_of_lt (Nat.pow_le_pow_right (by decide) hs) hd.2
  have ⟨hr, hq⟩ := divideShifted_spec h64 hhigh
  rw [← Nat.pow_add, Nat.add_comm s 64] at hq
  unfold wideMagic
  generalize divideShifted (2 ^ s) d = qr at *
  obtain ⟨q, r⟩ := qr
  simp only at hq hr ⊢
  have hdiv : 2 ^ (64 + s) / d = q := by
    rw [← hq]; exact Nat.div_eq_of_lt_le (by omega) (by grind)
  split
  · rename_i hlt
    simp only [Bool.false_eq_true, ite_false]
    refine ⟨q + 1, trivial, rfl, by rw [hdiv], ?_, ?_⟩ <;> grind
  · simp only [ite_true]
    have hup : (2 * r % 2 ^ 64 ≥ d ∨ 2 * r % 2 ^ 64 < r) ↔ 2 * r ≥ d := by omega
    simp only [hup]
    have hpow : 2 ^ (64 + s + 1) = 2 * 2 ^ (64 + s) := by rw [Nat.pow_succ]; omega
    refine ⟨q * 2 + (if 2 * r ≥ d then 1 else 0) + 1, trivial, rfl, ?_, ?_, ?_⟩
    · congr 1
      rw [hpow, ← hq]
      split
      · exact (Nat.div_eq_of_lt_le (by grind) (by grind)).symm
      · exact (Nat.div_eq_of_lt_le (by grind) (by grind)).symm
    · rw [hpow, ← hq]; split <;> grind
    · rw [hpow, ← hq]; split <;> grind

theorem two_pow_le_mul {d s : Nat} (hd : NoPower d) : 2 ^ (s + d.log2) < 2 ^ s * d := by
  rw [Nat.pow_add]; exact Nat.mul_lt_mul_of_pos_left hd.2 (Nat.two_pow_pos _)

/-- `2^(k + log d) / d + 1` stays below `2^k`, for a divisor below that. -/
theorem multiplier_lt {d k n : Nat} (hd : NoPower d) (hk : d ≤ 2 ^ k) (hn : n ≤ k + d.log2) :
    2 ^ n / d + 1 < 2 ^ k + 1 ∧ (d < 2 ^ k → 2 ^ n / d + 1 < 2 ^ k) := by
  have hle : 2 ^ n ≤ 2 ^ k * 2 ^ d.log2 := by
    rw [← Nat.pow_add]; exact Nat.pow_le_pow_right (by decide) hn
  have hmul : 2 ^ k * (2 ^ d.log2 + 1) ≤ 2 ^ k * d := Nat.mul_le_mul_left _ hd.2
  rw [Nat.mul_add] at hmul
  constructor
  · have : 2 ^ n / d < 2 ^ k := (Nat.div_lt_iff_lt_mul hd.pos).mpr (by have := Nat.two_pow_pos k; omega)
    omega
  · intro hlt
    have : 2 ^ n / d < 2 ^ k - 1 := by
      apply (Nat.div_lt_iff_lt_mul hd.pos).mpr
      rw [Nat.sub_mul]; omega
    omega

theorem le_multiplier {d k n : Nat} (hd : 0 < d) (h : 2 ^ k * d ≤ 2 ^ n) : 2 ^ k ≤ 2 ^ n / d :=
  (Nat.le_div_iff_mul_le hd).mpr h

/-- **Unsigned 64 bits**: `high >> shift`, or `(((x - high) >> 1) + high) >> (shift - 1)`, is the quotient. -/
theorem unsigned_magic {d x : Nat} (hd : NoPower d) (hd' : d < 2 ^ 64) (hx : x < 2 ^ 64) :
    let r := unsignedMagic d
    let high := x * r.multiplier / 2 ^ 64
    if r.add then high ≤ x ∧ 1 ≤ r.shift ∧ ((x - high) / 2 + high) / 2 ^ (r.shift - 1) = x / d
    else high / 2 ^ r.shift = x / d := by
  have h := wide_spec hd hd' (Nat.le_refl _)
  unfold unsignedMagic
  generalize wideMagic d d.log2 = r at *
  have hlt : d < 2 ^ (d.log2 + 1) := Nat.lt_log2_self
  simp only at h ⊢
  split at h
  · rename_i hadd
    obtain ⟨M, hs, hm, hM, hlo, herr⟩ := h
    simp only [hadd, ite_true]
    have hquot : x * M / 2 ^ (64 + d.log2 + 1) = x / d := by
      apply mul_div_eq hd.pos (Nat.le_of_lt hlo)
      calc x * (M * d - 2 ^ (64 + d.log2 + 1)) ≤ x * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_left _ (by omega)
        _ < 2 ^ 64 * 2 ^ (d.log2 + 1) := Nat.mul_lt_mul_of_pos_right hx (Nat.two_pow_pos _)
        _ = _ := by rw [← Nat.pow_add]; rfl
    -- the lost bit of the multiplier is 2^64
    have hge : 2 ^ 64 ≤ 2 ^ (64 + d.log2 + 1) / d := by
      apply le_multiplier hd.pos
      calc 2 ^ 64 * d ≤ 2 ^ 64 * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_left _ (Nat.le_of_lt hlt)
        _ = _ := by rw [← Nat.pow_add]; rfl
    have hltM : 2 ^ (64 + d.log2 + 1) / d + 1 < 2 ^ 65 :=
      (multiplier_lt (k := 65) hd (by omega) (by omega)).2 (by omega)
    have hM' : M = r.multiplier + 2 ^ 64 := by
      generalize 2 ^ (64 + d.log2 + 1) / d = q at *
      omega
    have hhigh : x * M / 2 ^ 64 = x * r.multiplier / 2 ^ 64 + x := by
      rw [hM', Nat.mul_add, Nat.add_mul_div_right _ _ (by decide)]
    have hm64 : r.multiplier < 2 ^ 64 := by omega
    have hle : x * r.multiplier / 2 ^ 64 ≤ x := by
      apply Nat.div_le_of_le_mul
      rw [Nat.mul_comm (2 ^ 64)]
      exact Nat.mul_le_mul_left _ (Nat.le_of_lt hm64)
    refine ⟨hle, by omega, ?_⟩
    rw [hs, Nat.add_sub_cancel]
    rw [show 64 + d.log2 + 1 = 64 + (d.log2 + 1) by omega, Nat.pow_add, ← Nat.div_div_eq_div_mul, hhigh,
      show 2 ^ (d.log2 + 1) = 2 * 2 ^ d.log2 by rw [Nat.pow_succ, Nat.mul_comm], ← Nat.div_div_eq_div_mul] at hquot
    rw [← hquot]
    congr 1
    generalize x * r.multiplier / 2 ^ 64 = high at *
    omega
  · rename_i hadd
    obtain ⟨M, hs, hm, hM, hlo, herr⟩ := h
    simp only [hadd, Bool.false_eq_true, ite_false]
    have hltM : 2 ^ (64 + d.log2) / d + 1 < 2 ^ 64 := (multiplier_lt (k := 64) hd (by omega) (by omega)).2 hd'
    rw [hm, hM, Nat.mod_eq_of_lt hltM, ← hM, hs, Nat.div_div_eq_div_mul, ← Nat.pow_add]
    apply mul_div_eq hd.pos (Nat.le_of_lt hlo)
    calc x * (M * d - 2 ^ (64 + d.log2)) ≤ x * 2 ^ d.log2 := Nat.mul_le_mul_left _ (Nat.le_of_lt herr)
      _ < 2 ^ 64 * 2 ^ d.log2 := Nat.mul_lt_mul_of_pos_right hx (Nat.two_pow_pos _)
      _ = _ := by rw [← Nat.pow_add]

/-- **Signed 64 bits**. The multiplier is a signed operand of the multiplication: with `add` it is negative, and the
dividend is added back. -/
theorem signed_magic {d : Nat} {x : Int} (hd : NoPower d) (hd' : d ≤ 2 ^ 63) (hx : -2 ^ 63 ≤ x) (hx' : x < 2 ^ 63) :
    let r := signedMagic d
    let m : Int := if r.add then r.multiplier - 2 ^ 64 else r.multiplier
    let high := x * m / 2 ^ 64
    r.multiplier < 2 ^ 64 ∧ (if r.add then 2 ^ 63 ≤ r.multiplier else r.multiplier < 2 ^ 63) ∧ r.shift < 64 ∧
      (high + (if r.add then x else 0)) / 2 ^ r.shift + (if x < 0 then 1 else 0) = x.tdiv d := by
  have h := wide_spec hd (by omega) (Nat.sub_le d.log2 1)
  unfold signedMagic
  generalize wideMagic d (d.log2 - 1) = r at *
  have hlt : d < 2 ^ (d.log2 + 1) := Nat.lt_log2_self
  have hlog : d.log2 < 63 := (Nat.pow_lt_pow_iff_right (by decide)).mp (Nat.lt_of_lt_of_le hd.2 hd')
  have h1 := hd.1
  have hn : x.natAbs ≤ 2 ^ 63 := by omega
  simp only at h ⊢
  split at h
  · rename_i hadd
    obtain ⟨M, hs, hm, hM, hlo, herr⟩ := h
    rw [show 64 + (d.log2 - 1) + 1 = 64 + d.log2 by omega] at *
    simp only [hadd, ite_true]
    have hge : 2 ^ 63 ≤ 2 ^ (64 + d.log2) / d := by
      apply le_multiplier hd.pos
      calc 2 ^ 63 * d ≤ 2 ^ 63 * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_left _ (Nat.le_of_lt hlt)
        _ = _ := by rw [← Nat.pow_add]; congr 1; omega
    have hltM : 2 ^ (64 + d.log2) / d + 1 < 2 ^ 64 := (multiplier_lt (k := 64) hd (by omega) (by omega)).2 (by omega)
    have hM' : r.multiplier = M := by rw [hm, hM]; exact Nat.mod_eq_of_lt hltM
    have hpow : 2 ^ 63 * 2 ^ (d.log2 + 1) = 2 ^ (64 + d.log2) := by rw [← Nat.pow_add]; congr 1; omega
    have hq := signed_mul_div_eq (x := x) hd.pos hlo
      (by
        calc _ ≤ x.natAbs * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_left _ (by omega)
          _ ≤ 2 ^ 63 * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_right _ hn
          _ = _ := hpow)
      (fun h0 => by
        calc _ ≤ x.natAbs * 2 ^ (d.log2 + 1) := Nat.mul_le_mul_left _ (by omega)
          _ < 2 ^ 63 * 2 ^ (d.log2 + 1) := Nat.mul_lt_mul_of_pos_right (by omega) (Nat.two_pow_pos _)
          _ = _ := hpow)
    have hhigh : x * ((r.multiplier : Int) - 2 ^ 64) / 2 ^ 64 + x = x * M / 2 ^ 64 := by
      rw [hM']
      have : x * ((M : Int) - 2 ^ 64) = x * M + (-x) * 2 ^ 64 := by grind
      rw [this, Int.add_mul_ediv_right _ _ (by decide)]; omega
    refine ⟨by omega, by omega, by omega, ?_⟩
    rw [hhigh, hs, show d.log2 - 1 + 1 = d.log2 by omega, ← hq]
    congr 1
    rw [Int.ediv_ediv_of_nonneg (by decide)]
    congr 1
    rw [Nat.pow_add, Int.natCast_mul, Int.natCast_pow, Int.natCast_pow]; rfl
  · rename_i hadd
    obtain ⟨M, hs, hm, hM, hlo, herr⟩ := h
    simp only [hadd, Bool.false_eq_true, ite_false, Int.add_zero]
    have hltM : 2 ^ (64 + (d.log2 - 1)) / d + 1 < 2 ^ 63 := by
      have := multiplier_lt (k := 63) (n := 64 + (d.log2 - 1)) hd hd' (by omega)
      rcases Nat.lt_or_eq_of_le hd' with h | h
      · exact this.2 h
      · have h2 := hd.2
        rw [h, Nat.log2_two_pow] at h2
        exact absurd h2 (Nat.lt_irrefl _)
    have hM' : r.multiplier = M := by rw [hm, hM]; exact Nat.mod_eq_of_lt (by omega)
    have hpow : 2 ^ 63 * 2 ^ d.log2 = 2 ^ (64 + (d.log2 - 1)) := by rw [← Nat.pow_add]; congr 1; omega
    have hq := signed_mul_div_eq (x := x) hd.pos hlo
      (by
        calc _ ≤ x.natAbs * 2 ^ d.log2 := Nat.mul_le_mul_left _ (Nat.le_of_lt herr)
          _ ≤ 2 ^ 63 * 2 ^ d.log2 := Nat.mul_le_mul_right _ hn
          _ = _ := hpow)
      (fun h0 => by
        calc _ ≤ x.natAbs * 2 ^ d.log2 := Nat.mul_le_mul_left _ (Nat.le_of_lt herr)
          _ < 2 ^ 63 * 2 ^ d.log2 := Nat.mul_lt_mul_of_pos_right (by omega) (Nat.two_pow_pos _)
          _ = _ := hpow)
    refine ⟨by omega, by omega, by omega, ?_⟩
    rw [hM', hs, ← hq]
    congr 1
    rw [Int.ediv_ediv_of_nonneg (by decide)]
    congr 1
    rw [Nat.pow_add, Int.natCast_mul, Int.natCast_pow, Int.natCast_pow]; rfl

end Nir.Magic
