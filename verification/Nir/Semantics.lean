/-!
# The value semantics of NIR's integer operations

This follows `docs/plans/nautilus-0.4/13-nir-spec.md` §5.1-§5.5 and §5.10, not the C++ of `nir/Semantics.hpp`: an integer
of width `w` is a `BitVec w`, and `bool` is width 1. The theorems of this library and the corpus runner (`Interp.lean`)
use these definitions, so what the runner tests is what the proofs are about.

Not covered: floats, pointers, memory, calls, extension operations.
-/
namespace Nir

/-- The binary operations. `and`/`or` on `bool` are `band`/`bor` at width 1; the flag is bit 0 of the instruction
(unsigned). -/
inductive BinOp where
  | add | sub | mul | band | bor | bxor | shl
  | shr (unsigned : Bool)
  | div (unsigned : Bool)
  | rem (unsigned : Bool)
  deriving DecidableEq, Repr

inductive Pred where
  | eq | ne | lt | le | gt | ge
  deriving DecidableEq, Repr

/-- §5.10: a division throws if the divisor is 0, or, signed, for the minimum divided by -1. -/
def divThrows (unsigned : Bool) (a b : BitVec w) : Prop :=
  b = 0#w ∨ (unsigned = false ∧ a = BitVec.intMin w ∧ b = BitVec.allOnes w)

instance (unsigned : Bool) (a b : BitVec w) : Decidable (divThrows unsigned a b) :=
  inferInstanceAs (Decidable (_ ∨ _))

/-- The result of a binary operation; `none` for a division that has no value. -/
def BinOp.eval (op : BinOp) (a b : BitVec w) : Option (BitVec w) :=
  match op with
  | .add => some (a + b)
  | .sub => some (a - b)
  | .mul => some (a * b)
  | .band => some (a &&& b)
  | .bor => some (a ||| b)
  | .bxor => some (a ^^^ b)
  | .shl => some (a <<< (b.toNat % w))
  | .shr true => some (a >>> (b.toNat % w))
  | .shr false => some (a.sshiftRight (b.toNat % w))
  | .div u => if divThrows u a b then none else some (if u then a.udiv b else a.sdiv b)
  | .rem u => if divThrows u a b then none else some (if u then a.umod b else a.srem b)

/-- §5.4. The flag is bit 3 of the instruction (unsigned). -/
def Pred.eval (p : Pred) (unsigned : Bool) (a b : BitVec w) : Bool :=
  let lt := if unsigned then a.ult b else a.slt b
  match p with
  | .eq => a == b
  | .ne => a != b
  | .lt => lt
  | .le => lt || a == b
  | .gt => !lt && a != b
  | .ge => !lt

/-- A value reference (§3.2): an interned constant or the result of an instruction. -/
inductive Ref (w : Nat) where
  | const (value : BitVec w)
  | temp (id : Nat)
  deriving DecidableEq, Repr

/-- The values of the results at one point of an execution. -/
abbrev Env := (w : Nat) → Nat → BitVec w

def Ref.eval (env : Env) : Ref w → BitVec w
  | .const v => v
  | .temp id => env w id

/-- The instructions that cannot throw, and the value part of `div` and `rem`. The width conditions are the
verifier's. -/
inductive Inst : Nat → Type where
  | sext (h : v < w) (a : Ref v) : Inst w
  | zext (h : v < w) (a : Ref v) : Inst w
  | trunc (h : w < v) (a : Ref v) : Inst w
  | bin (op : BinOp) (a b : Ref w) : Inst w
  | select (c : Ref 1) (a b : Ref w) : Inst w
  | cmp (h : w = 1) (p : Pred) (unsigned : Bool) (a b : Ref v) : Inst w
  | not (a : Ref w) : Inst w

def Inst.eval (env : Env) : Inst w → Option (BitVec w)
  | .sext _ a => some ((a.eval env).signExtend w)
  | .zext _ a => some ((a.eval env).zeroExtend w)
  | .trunc _ a => some ((a.eval env).truncate w)
  | .bin op a b => op.eval (a.eval env) (b.eval env)
  | .select c a b => some (if c.eval env = 1#1 then a.eval env else b.eval env)
  | .cmp _ p u a b => some ((BitVec.ofBool (p.eval u (a.eval env) (b.eval env))).setWidth w)
  | .not a => some (~~~a.eval env)

/-- The instruction that defines a result, if the analysis knows one (block arguments, loads and calls have none). -/
abbrev Defs := (w : Nat) → Nat → Option (Inst w)

/-- Every known result holds the value of its defining instruction. `Convert.lean` proves it for straight-line code; for
a control-flow graph, SSA gives it for the results whose definitions dominate the program point (see the README). -/
def Consistent (defs : Defs) (env : Env) : Prop :=
  ∀ w id i, defs w id = some i → i.eval env = some (env w id)

end Nir
