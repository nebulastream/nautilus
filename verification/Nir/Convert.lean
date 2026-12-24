import Nir.Division
/-!
# The conversion of straight-line code

`Simplify.lean` and `Division.lean` treat one instruction. This is the loop around them for a block of pure
instructions and divisions, as `FunctionConverter::convertInstruction` runs it: each instruction gets the converted
operands, takes in the constant of an operand (`combineConstants`), is simplified, shared with an equal earlier one
(`findAvailable`), or emitted. `convert_correct` says that the result behaves as the source. It needs no assumption about
SSA: that a result still holds the value of its instruction is part of what the proof carries along.

Not modeled: block arguments and variables, branches, effects other than the throw of a division.
-/
namespace Nir

/-! ## Equal instructions -/

def sameRef (a : Ref v) (b : Ref v') : Bool := if h : v = v' then h ▸ a = b else false

def BinOp.commutative : BinOp → Bool
  | .add | .mul | .band | .bor | .bxor => true
  | _ => false

/-- The comparison of `AvailKey`s: the operands of a commutative operation in either order. -/
def sameInst : Inst w → Inst w → Bool
  | .sext _ a, .sext _ b | .zext _ a, .zext _ b | .trunc _ a, .trunc _ b => sameRef a b
  | .bin op a b, .bin op' a' b' => op = op' && ((a = a' && b = b') || (op.commutative && a = b' && b = a'))
  | .select c a b, .select c' a' b' => c = c' && a = a' && b = b'
  | .cmp _ p u a b, .cmp _ p' u' a' b' => p = p' && u = u' && sameRef a a' && sameRef b b'
  | .not a, .not b => a = b
  | _, _ => false

theorem sameRef_iff {a : Ref v} {b : Ref v'} (h : sameRef a b = true) : ∃ hv : v = v', hv ▸ a = b := by
  unfold sameRef at h
  split at h
  · rename_i hv; exact ⟨hv, by simpa using h⟩
  · simp at h

theorem BinOp.eval_comm {op : BinOp} (h : op.commutative = true) (a b : BitVec w) : op.eval a b = op.eval b a := by
  cases op <;> simp [BinOp.commutative] at h <;> simp only [BinOp.eval, Option.some.injEq]
  · exact BitVec.add_comm a b
  · exact BitVec.mul_comm a b
  · exact BitVec.and_comm a b
  · exact BitVec.or_comm a b
  · exact BitVec.xor_comm a b

theorem sameInst_sound (env : Env) (i j : Inst w) (h : sameInst i j = true) : i.eval env = j.eval env := by
  unfold sameInst at h
  split at h
  · obtain ⟨hv, h⟩ := sameRef_iff h; subst hv; simp only at h; subst h; rfl
  · obtain ⟨hv, h⟩ := sameRef_iff h; subst hv; simp only at h; subst h; rfl
  · obtain ⟨hv, h⟩ := sameRef_iff h; subst hv; simp only at h; subst h; rfl
  · simp only [Bool.and_eq_true, Bool.or_eq_true, decide_eq_true_eq] at h
    obtain ⟨rfl, ⟨rfl, rfl⟩ | ⟨⟨hc, rfl⟩, rfl⟩⟩ := h
    · rfl
    · exact BinOp.eval_comm hc _ _
  · simp only [Bool.and_eq_true, decide_eq_true_eq] at h
    obtain ⟨⟨rfl, rfl⟩, rfl⟩ := h; rfl
  · simp only [Bool.and_eq_true, decide_eq_true_eq] at h
    obtain ⟨⟨⟨rfl, rfl⟩, h1⟩, h2⟩ := h
    obtain ⟨hv, h1⟩ := sameRef_iff h1
    subst hv
    obtain ⟨_, h2⟩ := sameRef_iff h2
    simp only at h1 h2; subst h1 h2; rfl
  · simp only [decide_eq_true_eq] at h; subst h; rfl
  · simp at h

/-! ## Constants of consecutive operations -/

/-- The value and the constant of `value op constant`. The constant is on the left at most of a commutative operation;
`split` in the C++. -/
def splitConst (op : BinOp) : Ref w → Ref w → Option (Nat × BitVec w)
  | .temp id, .const c => some (id, c)
  | .const c, .temp id => if op.commutative then some (id, c) else none
  | _, _ => none

/-- `(x inner c1) outer c2` as one operation with a constant. A sum is an addition of both constants, each negated if it
is subtracted. -/
def mergeConst (inner : BinOp) (c1 : BitVec w) (outer : BinOp) (c2 : BitVec w) : Option (BinOp × BitVec w) :=
  match inner, outer with
  | .add, .add => some (.add, c1 + c2)
  | .add, .sub => some (.add, c1 + (0#w - c2))
  | .sub, .add => some (.add, (0#w - c1) + c2)
  | .sub, .sub => some (.add, (0#w - c1) + (0#w - c2))
  | .mul, .mul => some (.mul, c1 * c2)
  | .band, .band => some (.band, c1 &&& c2)
  | .bor, .bor => some (.bor, c1 ||| c2)
  | .bxor, .bxor => some (.bxor, c1 ^^^ c2)
  | _, _ => none

/-- `combineConstants`, on integers only: `bool` is left alone. Pointers, which the C++ treats too, are not modeled. -/
def combine (defs : Defs) : Inst w → Inst w
  | .bin op a b =>
    let combined : Option (Inst w) := do
      guard (w ≠ 1)
      let (outer, c2) ← splitConst op a b
      let .bin innerOp a' b' ← defs w outer | none
      let (inner, c1) ← splitConst innerOp a' b'
      let (op', c) ← mergeConst innerOp c1 op c2
      return .bin op' (.temp inner) (.const c)
    combined.getD (.bin op a b)
  | i => i

theorem splitConst_spec {op : BinOp} {a b : Ref w} {id : Nat} {c : BitVec w}
    (h : splitConst op a b = some (id, c)) (env : Env) :
    op.eval (a.eval env) (b.eval env) = op.eval (env w id) c ∧ (a = .temp id ∨ b = .temp id) := by
  unfold splitConst at h
  split at h
  · simp only [Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨rfl, .inl rfl⟩
  · split at h
    · rename_i hc
      simp only [Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      exact ⟨BinOp.eval_comm hc _ _, .inr rfl⟩
    · simp at h
  · simp at h

theorem mergeConst_sound {inner outer op : BinOp} {c1 c2 c x y : BitVec w}
    (h : mergeConst inner c1 outer c2 = some (op, c)) (hy : inner.eval x c1 = some y) :
    outer.eval y c2 = op.eval x c := by
  unfold mergeConst at h
  split at h <;> simp only [Option.some.injEq, Prod.mk.injEq, reduceCtorEq] at h
  all_goals
    obtain ⟨rfl, rfl⟩ := h
    simp only [BinOp.eval, Option.some.injEq] at hy ⊢
    subst hy
  · exact BitVec.add_assoc x c1 c2
  · simp only [BitVec.sub_eq_add_neg, BitVec.zero_add, BitVec.add_assoc]
  · simp only [BitVec.sub_eq_add_neg, BitVec.zero_add, BitVec.add_assoc]
  · simp only [BitVec.sub_eq_add_neg, BitVec.zero_add, BitVec.add_assoc]
  · exact BitVec.mul_assoc x c1 c2
  · exact BitVec.and_assoc x c1 c2
  · exact BitVec.or_assoc x c1 c2
  · exact BitVec.xor_assoc x c1 c2

/-- What a combined instruction comes from. -/
theorem combine_cases (defs : Defs) (i : Inst w) : combine defs i = i ∨
    ∃ op a b outer c2 innerOp a' b' inner c1 op' c, i = .bin op a b ∧ splitConst op a b = some (outer, c2) ∧
      defs w outer = some (.bin innerOp a' b') ∧ splitConst innerOp a' b' = some (inner, c1) ∧
      mergeConst innerOp c1 op c2 = some (op', c) ∧ combine defs i = .bin op' (.temp inner) (.const c) := by
  cases i
  case bin op a b =>
    simp only [combine]
    generalize hx : (do
      guard (w ≠ 1)
      let (outer, c2) ← splitConst op a b
      let .bin innerOp a' b' ← defs w outer | none
      let (inner, c1) ← splitConst innerOp a' b'
      let (op', c) ← mergeConst innerOp c1 op c2
      return Inst.bin op' (.temp inner) (.const c) : Option (Inst w)) = combined
    cases combined with
    | none => exact .inl rfl
    | some j =>
      right
      simp only [Option.bind_eq_bind, Option.bind_eq_some_iff] at hx
      obtain ⟨_, _, ⟨outer, c2⟩, h1, d, h2, hx⟩ := hx
      split at hx
      · rename_i innerOp a' b'
        simp only [Option.bind_eq_some_iff] at hx
        obtain ⟨⟨inner, c1⟩, h3, ⟨op', c⟩, h4, h5⟩ := hx
        simp only [Option.pure_def, Option.some.injEq] at h5
        exact ⟨op, a, b, outer, c2, innerOp, a', b', inner, c1, op', c, rfl, h1, h2, h3, h4, h5.symm⟩
      · simp at hx
  all_goals exact .inl rfl

/-- **Combining constants keeps the value.** -/
theorem combine_sound {defs : Defs} {env : Env} (hc : Consistent defs env) (i : Inst w) :
    (combine defs i).eval env = i.eval env := by
  rcases combine_cases defs i with
    h | ⟨op, a, b, outer, c2, innerOp, a', b', inner, c1, op', c, rfl, h1, h2, h3, h4, h5⟩
  · rw [h]
  · rw [h5]
    have hdef := hc w outer _ h2
    simp only [Inst.eval, (splitConst_spec h3 env).1] at hdef
    simp only [Inst.eval]
    rw [(splitConst_spec h1 env).1]
    exact (mergeConst_sound h4 hdef).symm

/-! ## One instruction -/

/-- `simplify` on any instruction but a division. -/
def simplifyInst : Inst w → Option (Ref w)
  | .sext _ a => a.const?.map fun v => .const (v.signExtend w)
  | .zext _ a => a.const?.map fun v => .const (v.zeroExtend w)
  | .trunc _ a => a.const?.map fun v => .const (v.truncate w)
  | .bin op a b => simplifyBin op a b
  | .select c a b => simplifySelect c a b
  | .cmp h p u a b => h ▸ simplifyCmp p u a b
  | .not a => a.const?.map fun v => .const (~~~v)

theorem simplifyInst_sound (env : Env) (i : Inst w) (r : Ref w) (h : simplifyInst i = some r) :
    i.eval env = some (r.eval env) := by
  cases i with
  | sext _ a | zext _ a | trunc _ a | not a =>
    simp only [simplifyInst, Option.map_eq_some_iff] at h
    obtain ⟨v, hv, rfl⟩ := h
    simp only [Inst.eval, Ref.eval_of_const? hv, Ref.eval_const]
  | bin op a b => exact simplifyBin_sound env op a b r h
  | select c a b => exact simplifySelect_sound env c a b r h
  | cmp hw p u a b =>
    subst hw
    simp only [Inst.eval, BitVec.setWidth_eq]
    rw [simplifyCmp_sound env p u a b r h]

/-! ## A block -/

inductive Item where
  | inst (i : Inst w)
  | division (d : Division w)

/-- The converted operand of every source value. -/
abbrev Subst := (w : Nat) → Nat → Ref w

def Ref.subst (s : Subst) : Ref w → Ref w
  | .const v => .const v
  | .temp id => s w id

def Inst.subst (s : Subst) : Inst w → Inst w
  | .sext h a => .sext h (a.subst s)
  | .zext h a => .zext h (a.subst s)
  | .trunc h a => .trunc h (a.subst s)
  | .bin op a b => .bin op (a.subst s) (b.subst s)
  | .select c a b => .select (c.subst s) (a.subst s) (b.subst s)
  | .cmp h p u a b => .cmp h p u (a.subst s) (b.subst s)
  | .not a => .not (a.subst s)

def Division.subst (s : Subst) (d : Division w) : Division w := { d with a := d.a.subst s, b := d.b.subst s }

structure State where
  subst : Subst
  defs : Defs

def State.setRef (st : State) (w n : Nat) (r : Ref w) : State :=
  { st with subst := fun w' id => if h : w = w' ∧ id = n then h.1 ▸ r else st.subst w' id }

def State.setDef (st : State) (w n : Nat) (i : Inst w) : State :=
  { st with defs := fun w' id => if h : w = w' ∧ id = n then some (h.1 ▸ i) else st.defs w' id }

/-- An earlier instruction that computes the same. -/
def State.available (st : State) (n : Nat) (i : Inst w) : Option Nat :=
  (List.range n).find? fun id => (st.defs w id).any (sameInst i ·)

/-- Converts the source instruction that defines value `n`. A result keeps the number of its source; `none` emits
nothing. -/
def convertItem (st : State) (n : Nat) : Item → State × Option Item
  | .inst (w := w) i =>
    let i := combine st.defs (i.subst st.subst)
    match simplifyInst i with
    | some r => (st.setRef w n r, none)
    | none =>
      match st.available n i with
      | some id => (st.setRef w n (.temp id), none)
      | none => ((st.setRef w n (.temp n)).setDef w n i, some (.inst i))
  | .division (w := w) d =>
    match simplifyDivision st.defs (d.subst st.subst) with
    | .value r => (st.setRef w n r, none)
    | .division d => ((st.setRef w n (.temp n)).setDef w n (.bin d.op d.a d.b), some (.division d))

def convertItems : State → Nat → List Item → State × List (Option Item)
  | st, _, [] => (st, [])
  | st, n, item :: rest =>
    let (st, out) := convertItem st n item
    let (st, outs) := convertItems st (n + 1) rest
    (st, out :: outs)

/-! ## Execution -/

def Env.set (env : Env) (w n : Nat) (v : BitVec w) : Env :=
  fun w' id => if h : w = w' ∧ id = n then h.1 ▸ v else env w' id

/-- Runs a block whose first item defines value `n`, and returns `ret` of the final values. An item that defines
nothing leaves the values as they are. -/
def exec (ret : Env → Outcome v) : Nat → Env → List (Option Item) → Outcome v
  | _, env, [] => ret env
  | n, env, none :: rest => exec ret (n + 1) env rest
  | n, env, some (.inst (w := w) i) :: rest =>
    match i.eval env with
    | some x => exec ret (n + 1) (env.set w n x) rest
    | none => .undefined
  | n, env, some (.division (w := w) d) :: rest =>
    match d.run env with
    | .value x => exec ret (n + 1) (env.set w n x) rest
    | .throws => .throws
    | .undefined => .undefined

/-! ## Correctness -/

def Ref.Below (n : Nat) : Ref w → Prop
  | .const _ => True
  | .temp id => id < n

def Inst.Below (n : Nat) : Inst w → Prop
  | .sext _ a | .zext _ a | .trunc _ a | .not a => a.Below n
  | .bin _ a b | .cmp _ _ _ a b => a.Below n ∧ b.Below n
  | .select c a b => c.Below n ∧ a.Below n ∧ b.Below n

/-- The operands are defined before; and a division is an item of its own. -/
def Item.WellFormed (n : Nat) : Item → Prop
  | .inst i => i.Below n ∧ ∀ env, i.eval env ≠ none
  | .division d => d.a.Below n ∧ d.b.Below n

def WellFormed : Nat → List Item → Prop
  | _, [] => True
  | n, item :: rest => item.WellFormed n ∧ WellFormed (n + 1) rest

theorem Env.set_same (env : Env) (w n : Nat) (v : BitVec w) : env.set w n v w n = v := by simp [Env.set]

theorem Ref.Below.mono {r : Ref w} {n m : Nat} (h : r.Below n) (hm : n ≤ m) : r.Below m := by
  cases r <;> simp_all [Ref.Below]; omega

theorem Inst.Below.mono {i : Inst w} {n m : Nat} (h : i.Below n) (hm : n ≤ m) : i.Below m := by
  cases i <;> simp only [Inst.Below] at h ⊢
  case select => exact ⟨h.1.mono hm, h.2.1.mono hm, h.2.2.mono hm⟩
  case bin => exact ⟨h.1.mono hm, h.2.mono hm⟩
  case cmp => exact ⟨h.1.mono hm, h.2.mono hm⟩
  all_goals exact Ref.Below.mono h hm

/-- A new value does not change what earlier references read. -/
theorem Ref.eval_set {r : Ref w} {n : Nat} (h : r.Below n) (env : Env) (w' : Nat) (v : BitVec w') :
    r.eval (env.set w' n v) = r.eval env := by
  cases r with
  | const => rfl
  | temp id =>
    simp only [Ref.Below] at h
    simp only [Ref.eval, Env.set, show ¬ (w' = w ∧ id = n) by omega, dite_false]

theorem Inst.eval_set {i : Inst w} {n : Nat} (h : i.Below n) (env : Env) (w' : Nat) (v : BitVec w') :
    i.eval (env.set w' n v) = i.eval env := by
  cases i <;> simp only [Inst.Below] at h <;> simp only [Inst.eval]
  case select => rw [Ref.eval_set h.1, Ref.eval_set h.2.1, Ref.eval_set h.2.2]
  case bin => rw [Ref.eval_set h.1, Ref.eval_set h.2]
  case cmp => rw [Ref.eval_set h.1, Ref.eval_set h.2]
  all_goals rw [Ref.eval_set h]

/-- What holds between the source values `es` and the target values `et` before value `n` is defined. -/
structure Invariant (st : State) (n : Nat) (es et : Env) : Prop where
  value : ∀ w id, (st.subst w id).eval et = es w id
  below : ∀ w id, id < n → (st.subst w id).Below n
  fresh : ∀ w id, n ≤ id → st.subst w id = .temp id
  consistent : Consistent st.defs et
  defsBelow : ∀ w id i, st.defs w id = some i → id < n ∧ i.Below n

theorem Ref.subst_eval {st : State} (hv : ∀ w id, (st.subst w id).eval et = es w id) (r : Ref w) :
    (r.subst st.subst).eval et = r.eval es := by
  cases r <;> simp [Ref.subst, Ref.eval, ← hv]

theorem Inst.subst_eval {st : State} (hv : ∀ w id, (st.subst w id).eval et = es w id) (i : Inst w) :
    (i.subst st.subst).eval et = i.eval es := by
  cases i <;> simp only [Inst.subst, Inst.eval, Ref.subst_eval hv]

theorem Division.subst_run {st : State} (hv : ∀ w id, (st.subst w id).eval et = es w id) (d : Division w) :
    (d.subst st.subst).run et = d.run es := by
  simp only [Division.run, Division.subst, Division.op, Ref.subst_eval hv]
  rfl

theorem Ref.subst_below {st : State} (hb : ∀ w id, id < n → (st.subst w id).Below n) {r : Ref w} (h : r.Below n) :
    (r.subst st.subst).Below n := by
  cases r with
  | const => trivial
  | temp id => exact hb _ _ h

theorem Inst.subst_below {st : State} (hb : ∀ w id, id < n → (st.subst w id).Below n) {i : Inst w} (h : i.Below n) :
    (i.subst st.subst).Below n := by
  cases i <;> simp only [Inst.Below, Inst.subst] at h ⊢
  case select => exact ⟨Ref.subst_below hb h.1, Ref.subst_below hb h.2.1, Ref.subst_below hb h.2.2⟩
  case bin => exact ⟨Ref.subst_below hb h.1, Ref.subst_below hb h.2⟩
  case cmp => exact ⟨Ref.subst_below hb h.1, Ref.subst_below hb h.2⟩
  all_goals exact Ref.subst_below hb h

/-- A simplified instruction is one of its operands or a constant. -/
theorem simplifyInst_below {i : Inst w} {r : Ref w} (h : simplifyInst i = some r) (hb : i.Below n) : r.Below n := by
  cases i with
  | sext _ a | zext _ a | trunc _ a | not a =>
    simp only [simplifyInst, Option.map_eq_some_iff] at h
    obtain ⟨v, _, rfl⟩ := h; trivial
  | select c a b =>
    simp only [simplifyInst, simplifySelect] at h
    simp only [Inst.Below] at hb
    repeat' split at h
    all_goals simp only [Option.some.injEq, reduceCtorEq] at h
    all_goals subst h
    all_goals first | exact hb.2.1 | exact hb.2.2
  | cmp hw p u a b =>
    subst hw
    simp only [simplifyInst, simplifyCmp] at h
    repeat' split at h
    all_goals simp only [Option.some.injEq, reduceCtorEq] at h
    all_goals subst h; trivial
  | bin op a b =>
    simp only [simplifyInst, simplifyBin] at h
    simp only [Inst.Below] at hb
    split at h
    · simp only [Option.map_eq_some_iff] at h
      obtain ⟨v, _, rfl⟩ := h; trivial
    · cases op <;> simp only at h <;> repeat' split at h
      all_goals simp only [Option.some.injEq, reduceCtorEq] at h
      all_goals subst h
      all_goals first | exact hb.1 | exact hb.2 | trivial

/-- The source value `n` becomes the reference `r`, and nothing is emitted. -/
theorem Invariant.setRef {st : State} {n : Nat} {es et : Env} (inv : Invariant st n es et) {w : Nat} {r : Ref w}
    {x : BitVec w} (hr : r.Below n) (hx : r.eval et = x) :
    Invariant (st.setRef w n r) (n + 1) (es.set w n x) et where
  value w' id := by
    simp only [State.setRef, Env.set]
    split
    · rename_i h; obtain ⟨rfl, rfl⟩ := h; exact hx
    · exact inv.value w' id
  below w' id hid := by
    simp only [State.setRef]
    split
    · rename_i h; obtain ⟨rfl, rfl⟩ := h; exact hr.mono (Nat.le_succ _)
    · rcases Nat.lt_or_eq_of_le (Nat.le_of_lt_succ hid) with h | h
      · exact (inv.below w' id h).mono (Nat.le_succ _)
      · rw [inv.fresh w' id (by omega)]; exact hid
  fresh w' id hid := by
    simp only [State.setRef, show ¬ (w = w' ∧ id = n) by omega, dite_false]
    exact inv.fresh w' id (by omega)
  consistent := inv.consistent
  defsBelow w' id i h := by
    have := inv.defsBelow w' id i h
    exact ⟨by omega, this.2.mono (Nat.le_succ _)⟩

/-- The source value `n` is emitted as the instruction `i`. -/
theorem Invariant.setDef {st : State} {n : Nat} {es et : Env} (inv : Invariant st n es et) {w : Nat} {i : Inst w}
    {x : BitVec w} (hi : i.Below n) (hx : i.eval et = some x) :
    Invariant ((st.setRef w n (.temp n)).setDef w n i) (n + 1) (es.set w n x) (et.set w n x) where
  value w' id := by
    simp only [State.setDef, State.setRef]
    split
    · rename_i h; obtain ⟨rfl, rfl⟩ := h
      simp only [Ref.eval, Env.set_same]
    · rename_i h
      by_cases hid : id < n
      · rw [Ref.eval_set (inv.below w' id hid), inv.value w' id]
        simp only [Env.set, h, dite_false]
      · have hv := inv.value w' id
        rw [inv.fresh w' id (by omega)] at hv ⊢
        simp only [Ref.eval, Env.set, h, dite_false] at hv ⊢
        exact hv
  below w' id hid := by
    simp only [State.setDef, State.setRef]
    split
    · rename_i h; obtain ⟨rfl, rfl⟩ := h; exact Nat.lt_succ_self _
    · rcases Nat.lt_or_eq_of_le (Nat.le_of_lt_succ hid) with h | h
      · exact (inv.below w' id h).mono (Nat.le_succ _)
      · rw [inv.fresh w' id (by omega)]; exact hid
  fresh w' id hid := by
    simp only [State.setDef, State.setRef, show ¬ (w = w' ∧ id = n) by omega, dite_false]
    exact inv.fresh w' id (by omega)
  consistent w' id j h := by
    simp only [State.setDef, State.setRef] at h
    split at h
    · rename_i hc; obtain ⟨rfl, rfl⟩ := hc
      simp only [Option.some.injEq] at h
      subst h
      rw [Inst.eval_set hi, hx, Env.set_same]
    · rename_i hc
      rw [Inst.eval_set (inv.defsBelow w' id j h).2, inv.consistent w' id j h]
      simp only [Env.set, hc, dite_false]
  defsBelow w' id j h := by
    simp only [State.setDef, State.setRef] at h
    split at h
    · rename_i hc; obtain ⟨rfl, rfl⟩ := hc
      simp only [Option.some.injEq] at h
      subst h
      exact ⟨Nat.lt_succ_self _, hi.mono (Nat.le_succ _)⟩
    · have := inv.defsBelow w' id j h
      exact ⟨by omega, this.2.mono (Nat.le_succ _)⟩

def Rewrite.Below (n : Nat) : Rewrite w → Prop
  | .value r => r.Below n
  | .division d => d.a.Below n ∧ d.b.Below n

/-- A combined instruction uses an operand of the instruction it took the constant from. -/
theorem combine_below {defs : Defs} {n : Nat} (hd : ∀ w id i, defs w id = some i → id < n ∧ i.Below n) {i : Inst w}
    (h : i.Below n) : (combine defs i).Below n := by
  rcases combine_cases defs i with h' | ⟨op, a, b, outer, c2, innerOp, a', b', inner, c1, op', c, rfl, _, h2, h3, _, h5⟩
  · rw [h']; exact h
  · rw [h5]
    have hb := (hd w outer _ h2).2
    simp only [Inst.Below] at hb
    refine ⟨?_, trivial⟩
    rcases (splitConst_spec h3 (fun _ _ => 0)).2 with rfl | rfl
    · exact hb.1
    · exact hb.2

/-- `simplifyDivision` uses the operands of the division only. -/
theorem simplifyDivision_below {defs : Defs} {d : Division w} (ha : d.a.Below n) (hb : d.b.Below n) :
    (simplifyDivision defs d).Below n := by
  have hdrop : (dropCheckIfProven defs d).Below n := by
    unfold dropCheckIfProven; split <;> exact ⟨ha, hb⟩
  unfold simplifyDivision
  split
  · split
    · trivial
    · split
      · exact ⟨trivial, trivial⟩
      · exact ⟨ha, hb⟩
  · split
    · split
      · exact ⟨trivial, hb⟩
      · exact ⟨ha, hb⟩
    · split
      · split
        · simp only [Rewrite.Below]
          split
          · trivial
          · exact ha
        · exact ⟨ha, hb⟩
      · exact hdrop
  · exact hdrop

theorem available_spec {st : State} {i : Inst w} {id : Nat} (h : st.available n i = some id) :
    id < n ∧ ∃ j, st.defs w id = some j ∧ sameInst i j = true := by
  unfold State.available at h
  have h1 := List.mem_of_find?_eq_some h
  have h2 := List.find?_some h
  simp only [List.mem_range] at h1
  simp only [Option.any_eq_true] at h2
  exact ⟨h1, h2⟩

theorem convertItems_sound (ret : Ref v) (items : List Item) :
    ∀ (st : State) (n : Nat) (es et : Env), Invariant st n es et → WellFormed n items →
      exec (fun env => .value ((ret.subst (convertItems st n items).1.subst).eval env)) n et
          (convertItems st n items).2
        = exec (fun env => .value (ret.eval env)) n es (items.map some) := by
  induction items with
  | nil =>
    intro st n es et inv _
    simp only [convertItems, exec, List.map_nil, Ref.subst_eval inv.value]
  | cons item rest ih =>
    intro st n es et inv wf
    obtain ⟨wf1, wf2⟩ := wf
    cases item with
    | inst i =>
      rename_i w
      obtain ⟨hb, hsome⟩ := wf1
      obtain ⟨x, hx⟩ := Option.ne_none_iff_exists'.mp (hsome es)
      have hb' := combine_below inv.defsBelow (Inst.subst_below inv.below hb)
      have hx' : (combine st.defs (i.subst st.subst)).eval et = some x := by
        rw [combine_sound inv.consistent, Inst.subst_eval inv.value, hx]
      simp only [convertItems, convertItem, List.map_cons]
      split
      · -- simplified
        rename_i r hr
        have hrv : r.eval et = x := by
          have := simplifyInst_sound et _ r hr
          rw [hx'] at this; exact (Option.some.inj this).symm
        simp only [exec, hx]
        exact ih _ _ _ _ (inv.setRef (simplifyInst_below hr hb') hrv) wf2
      · split
        · -- shared with an earlier instruction
          rename_i id hid
          obtain ⟨hlt, j, hj, hsame⟩ := available_spec hid
          have hrv : (Ref.temp id : Ref w).eval et = x := by
            have h1 := inv.consistent w id j hj
            rw [← sameInst_sound et _ j hsame, hx'] at h1
            exact (Option.some.inj h1).symm
          simp only [exec, hx]
          exact ih _ _ _ _ (inv.setRef (r := .temp id) hlt hrv) wf2
        · -- emitted
          simp only [exec, hx, hx']
          exact ih _ _ _ _ (inv.setDef hb' hx') wf2
    | division d =>
      rename_i w
      have hd := simplifyDivision_sound st.defs et inv.consistent (d.subst st.subst)
      rw [Division.subst_run inv.value] at hd
      have hbelow := simplifyDivision_below (defs := st.defs) (d := d.subst st.subst)
        (Ref.subst_below inv.below wf1.1) (Ref.subst_below inv.below wf1.2)
      simp only [convertItems, convertItem, List.map_cons]
      split
      · -- a value
        rename_i r hr
        rw [hr] at hd hbelow
        simp only [Rewrite.run] at hd
        simp only [exec, ← hd]
        exact ih _ _ _ _ (inv.setRef hbelow rfl) wf2
      · -- a division
        rename_i d' hd'
        rw [hd'] at hd hbelow
        simp only [Rewrite.run] at hd
        simp only [exec, hd]
        split
        · rename_i x hx
          have hval : (Inst.bin d'.op d'.a d'.b).eval et = some x := by
            rw [← hd] at hx
            simp only [Division.run] at hx
            simp only [Inst.eval]
            split at hx
            · rename_i y hy; rw [hy]; simp only [Outcome.value.injEq] at hx; rw [hx]
            · split at hx <;> simp at hx
          exact ih _ _ _ _ (inv.setDef hbelow hval) wf2
        · rfl
        · rfl

/-- The converted block and its result, for a function with `n` parameters. -/
def convert (n : Nat) (items : List Item) (ret : Ref v) : List (Option Item) × Ref v :=
  let (st, out) := convertItems ⟨fun _ id => .temp id, fun _ _ => none⟩ n items
  (out, ret.subst st.subst)

/-- **The conversion of straight-line integer code is correct**: for all arguments, the converted function returns the
same value, or throws exactly when the source does. -/
theorem convert_correct (n : Nat) (items : List Item) (ret : Ref v) (wf : WellFormed n items) (args : Env) :
    exec (fun env => .value ((convert n items ret).2.eval env)) n args (convert n items ret).1
      = exec (fun env => .value (ret.eval env)) n args (items.map some) := by
  apply convertItems_sound ret items _ n args args _ wf
  exact {
    value := fun _ _ => rfl
    below := fun _ _ h => h
    fresh := fun _ _ _ => rfl
    consistent := fun _ _ _ h => by simp at h
    defsBelow := fun _ _ _ h => by simp at h }

end Nir
