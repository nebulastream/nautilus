import Nir.ConstEval
import Nir.ConstantDivision
import Nir.Convert
import Nir.Float
import Std.Data.HashMap
import Std.Data.HashSet
/-!
# Test vectors for the C++

The models are transcriptions, and a proof about a model says nothing about C++ that has moved on. These vectors are
the link: Lean computes them with the definitions that the proofs are about, they are committed under
`nautilus/test/data`, and the C++ tests compare them with the real code (`nautilus/test/nir-tests/LeanVectorTest.cpp`,
and the `nir-run` tests of every backend). CI thus notices a change of the C++ without Lean. `lake test` fails if the
committed files are not what this module computes.
-/
namespace Nir.Vectors

/-! ## Pseudo-random numbers (splitmix64) -/

abbrev Gen := StateM UInt64

instance : Inhabited BinOp := ⟨.add⟩
instance : Inhabited Pred := ⟨.eq⟩
instance : Inhabited ((w : Nat) × Inst w) := ⟨⟨1, .not (.const 0#1)⟩⟩

def next : Gen Nat := do
  let s := (← get) + 0x9E3779B97F4A7C15
  set s
  let z := (s ^^^ (s >>> 30)) * 0xBF58476D1CE4E5B9
  let z := (z ^^^ (z >>> 27)) * 0x94D049BB133111EB
  return (z ^^^ (z >>> 31)).toNat

def below (n : Nat) : Gen Nat := return (← next) % n
def pick [Inhabited α] (xs : Array α) : Gen α := return xs[← below xs.size]!
def chance (percent : Nat) : Gen Bool := return (← below 100) < percent

/-- Mostly values at which something changes. -/
def genValue (w : Nat) : Gen (BitVec w) := do
  match ← below 10 with
  | 0 | 1 => return 0#w
  | 2 => return 1#w
  | 3 => return BitVec.allOnes w
  | 4 => return BitVec.intMin w
  | 5 => return BitVec.intMax w
  | 6 => return BitVec.ofNat w (2 ^ (← below w) - 1)
  | 7 => return BitVec.ofNat w (← below 16)
  | _ => return BitVec.ofNat w (← next)

/-! ## Text -/

def typeName (w : Nat) : String := if w = 1 then "bool" else s!"i{w}"
def abiType (w : Nat) : String := match w with | 1 => "bool zext" | 8 => "i8 sext" | 16 => "i16 sext" | w => s!"i{w}"

def literal (v : BitVec w) : String :=
  if w = 1 then (if v = 1#w then "true" else "false") else toString v.toInt

abbrev Names := Std.HashMap Nat Nat

def refText (names : Names) : Ref w → String
  | .const v => s!"{literal v}:{typeName w}"
  | .temp id => s!"%{names.getD id id}"

def suffix (unsigned : Bool) : String := if unsigned then ".u" else ".s"

def opName (w : Nat) : BinOp → String
  | .add => "add" | .sub => "sub" | .mul => "mul" | .bxor => "bxor" | .shl => "shl"
  | .band => if w = 1 then "and" else "band"
  | .bor => if w = 1 then "or" else "bor"
  | .shr u => "shr" ++ suffix u
  | .div u => "div" ++ suffix u
  | .rem u => "rem" ++ suffix u

def predName : Pred → String
  | .eq => "eq" | .ne => "ne" | .lt => "lt" | .le => "le" | .gt => "gt" | .ge => "ge"

def cmpName (p : Pred) (u : Bool) : String :=
  "cmp." ++ predName p ++ (if p = .eq || p = .ne then "" else suffix u)

def instText (n : Names) : Inst w → String
  | .sext _ a => s!"cast.sext {refText n a} : {typeName w}"
  | .zext _ a => s!"cast.zext {refText n a} : {typeName w}"
  | .trunc _ a => s!"cast.trunc {refText n a} : {typeName w}"
  | .bin op a b => s!"{opName w op} {refText n a}, {refText n b}"
  | .select c a b => s!"select {refText n c}, {refText n a}, {refText n b}"
  | .cmp _ p u a b => s!"{cmpName p u} {refText n a}, {refText n b}"
  | .not a => s!"{if w = 1 then "not" else "bnot"} {refText n a}"

def itemText (n : Names) (unwind : String) : Item → String
  | .inst i => instText n i
  | .division (w := w) d =>
    s!"{opName w d.op}{if d.checked then ".checked" else ""} {refText n d.a}, {refText n d.b}"
      ++ (if d.checked then " " ++ unwind else "")

/-! ## Random functions -/

structure Function where
  params : List Nat
  items : List Item
  width : Nat
  ret : Ref width

def intWidths : Array Nat := #[8, 16, 32, 64]

def genOp : Gen BinOp := do
  pick #[.add, .add, .sub, .mul, .mul, .band, .band, .bor, .bor, .bxor, .shl, .shl, .shr true, .shr true, .shr false]

/-- An operand of width `w`: an earlier value, the recent ones more often, or a constant. -/
def genRef (values : Array Nat) (w : Nat) (constants : Nat := 25) : Gen (Ref w) := do
  let ids := (Array.range values.size).filter fun i => values[i]! = w
  if ids.isEmpty || (← chance constants) then return .const (← genValue w)
  let k := min (← below ids.size) (← below ids.size)
  return .temp (ids[ids.size - 1 - k]!)

/-- A width that some value has. -/
def genWidth (values : Array Nat) : Gen Nat := do
  if ← chance 85 then
    let ws := values.filter (· ≠ 1)
    if !ws.isEmpty then return ← pick ws
  pick intWidths

def genItem (values : Array Nat) (earlier : Array ((w : Nat) × Inst w)) : Gen ((_ : Nat) × Item) := do
  let w ← genWidth values
  let kind ← below 100
  if kind < 30 then
    let unsigned ← chance 40
    return ⟨w, .division
      { rem := ← chance 40, unsigned, checked := true, a := ← genRef values w, b := ← genRef values w 35 }⟩
  if kind < 65 then return ⟨w, .inst (.bin (← genOp) (← genRef values w) (← genRef values w 40))⟩
  if kind < 77 then
    let v ← genWidth values
    let a ← genRef values v 10
    if h : v < w then return ⟨w, .inst (if ← chance 50 then .sext h a else .zext h a)⟩
    if h : w < v then return ⟨w, .inst (.trunc h a)⟩
    if h : 1 < w then return ⟨w, .inst (.zext h (← genRef values 1 10))⟩
  if kind < 83 then
    let p ← pick #[Pred.eq, .ne, .lt, .le, .gt, .ge]
    return ⟨1, .inst (.cmp rfl p (← chance 50) (← genRef values w 10) (← genRef values w 40))⟩
  if kind < 87 then
    return ⟨w, .inst (.select (← genRef values 1 15) (← genRef values w) (← genRef values w))⟩
  if kind < 90 then return ⟨w, .inst (.not (← genRef values w 10))⟩
  if kind < 92 then
    if ← chance 30 then return ⟨1, .inst (.not (← genRef values 1 20))⟩
    return ⟨1, .inst (.bin (← pick #[.band, .bor]) (← genRef values 1) (← genRef values 1))⟩
  -- an earlier instruction again, its operands perhaps in the other order
  if earlier.isEmpty then return ⟨w, .inst (.bin .add (← genRef values w) (← genRef values w))⟩
  match earlier[← below earlier.size]! with
  | ⟨w, .bin op a b⟩ => return ⟨w, .inst (if ← chance 50 then .bin op a b else .bin op b a)⟩
  | ⟨w, i⟩ => return ⟨w, .inst i⟩

/-- Anything after anything; much of it is dead, so what the conversion does to it stays unseen. -/
def genFunction : Gen Function := do
  let mut values : Array Nat := #[]
  let main ← pick intWidths
  for _ in [0 : 1 + (← below 3)] do
    values := values.push (← pick #[main, main, 8, 16, 32, 64, 1])
  let params := values.toList
  let mut items : Array Item := #[]
  let mut earlier : Array ((w : Nat) × Inst w) := #[]
  for _ in [0 : 3 + (← below 8)] do
    let ⟨w, item⟩ ← genItem values earlier
    match item with
    | .inst i => earlier := earlier.push ⟨_, i⟩
    | .division _ => pure ()
    items := items.push item
    values := values.push w
  return ⟨params, items.toList, values.back!, .temp (values.size - 1)⟩

/-! ## Directed functions

Here every instruction contributes to the result. -/

def allOps : List BinOp := [.add, .sub, .mul, .band, .bor, .bxor, .shl, .shr true, .shr false, .div true, .div false,
  .rem true, .rem false]

def binItem (op : BinOp) (a b : Ref w) : Item := match op with
  | .div unsigned => .division ⟨false, unsigned, true, a, b⟩
  | .rem unsigned => .division ⟨true, unsigned, true, a, b⟩
  | op => .inst (.bin op a b)

/-- Every operation with a constant that may be special to it, on either side. -/
def identities : List Function :=
  let constants (w : Nat) : List (BitVec w) := [0#w, 1#w, BitVec.allOnes w, BitVec.intMin w]
  let x (w : Nat) : Ref w := .temp 0
  let binary := [8, 64].flatMap fun w => allOps.flatMap fun op => (constants w).flatMap fun c =>
    [⟨[w], [binItem op (x w) (.const c)], w, .temp 1⟩, ⟨[w], [binItem op (.const c) (x w)], w, .temp 1⟩]
  let logical := [BinOp.band, .bor].flatMap fun op => [0#1, 1#1].flatMap fun c =>
    [⟨[1], [binItem op (x 1) (.const c)], 1, .temp 1⟩, ⟨[1], [binItem op (.const c) (x 1)], 1, .temp 1⟩]
  let compares : List Function := [Pred.eq, .ne, .lt, .le, .gt, .ge].flatMap fun p => [false, true].flatMap fun u =>
    [⟨[32], [.inst (.cmp rfl p u (x 32) (x 32))], 1, .temp 1⟩,
      ⟨[32], [.inst (.cmp rfl p u (.const 5#32) (.const 0xFFFFFFFB#32))], 1, .temp 1⟩]
  let select (c : Ref 1) (a b : Ref 32) : Function := ⟨[1, 32, 32], [.inst (.select c a b)], 32, .temp 3⟩
  binary ++ logical ++ compares ++ [select (.temp 0) (.temp 1) (.temp 1), select (.temp 0) (.temp 1) (.temp 2),
    select (.const 0#1) (.temp 1) (.temp 2), select (.const 1#1) (.temp 1) (.temp 2)]

/-- `x op y` and `y op x`: one instruction if the operation is commutative and shared, else two. And the same one
twice. -/
def sharing : List Function :=
  allOps.flatMap fun op => [false, true].map fun swapped =>
    let x : Ref 16 := .temp 0
    let y : Ref 16 := .temp 1
    ⟨[16, 16], [binItem op x y, if swapped then binItem op y x else binItem op x y,
        .inst (.bin .shl (.temp 2 : Ref 16) (.temp 3))],
      16, .temp 4⟩

/-- Items for an expression of width `w` that the range analysis can say something about, and its value. The values
before are the parameters, one of each width. -/
def genBounded (items : Array Item) (w : Nat) : Nat → Gen (Array Item × Ref w)
  | 0 => do
    if ← chance 15 then return (items, .const (← genValue w))
    return (items, .temp ((intWidths.toList.idxOf? w).getD 0))
  | depth + 1 => do
    let emit (items : Array Item) (i : Inst w) : Array Item × Ref w :=
      (items.push (.inst i), .temp (intWidths.size + items.size))
    let small : Gen (BitVec w) := do
      match ← below 4 with
      | 0 => return 1#w
      | 1 => return BitVec.ofNat w (2 ^ (← below w) - 1)
      | 2 => return BitVec.ofNat w (← below 32)
      | _ => return BitVec.intMax w
    match ← below 13 with
    | 0 | 1 => let (items, a) ← genBounded items w depth; return emit items (.bin .band a (.const (← small)))
    | 2 => let (items, a) ← genBounded items w depth; return emit items (.bin .bor a (.const (← small)))
    | 3 | 4 => let (items, a) ← genBounded items w depth; return emit items (.bin .add a (.const (← small)))
    | 5 => let (items, a) ← genBounded items w depth; return emit items (.bin .mul a (.const (← small)))
    | 6 =>
      let (items, a) ← genBounded items w depth
      return emit items (.bin (.shr true) a (.const (BitVec.ofNat w (← below w))))
    | 7 =>
      let (items, a) ← genBounded items w depth
      return emit items (.bin .shl a (.const (BitVec.ofNat w (← below (w / 2)))))
    | 8 | 9 =>
      let v ← pick intWidths
      if h : v < w then
        let (items, a) ← genBounded items v depth
        return emit items (if ← chance 50 then .sext h a else .zext h a)
      if h : w < v then
        let (items, a) ← genBounded items v depth
        return emit items (.trunc h a)
      genBounded items w depth
    | 10 =>
      let (items, a) ← genBounded items w depth
      let (items, b) ← genBounded items w (depth - 1)
      let items := items.push (.inst (.cmp rfl .eq false (.temp 0 : Ref 8) (.const 3#8)))
      return emit items (.select (.temp (intWidths.size + items.size - 1)) a b)
    | 11 =>
      let (items, a) ← genBounded items w depth
      let c := BitVec.ofNat w (1 + (← below 100))
      let d : Division w := ⟨← chance 70, true, true, a, .const c⟩
      return (items.push (.division d), .temp (intWidths.size + items.size))
    | _ =>
      let (items, a) ← genBounded items w depth
      let (items, b) ← genBounded items w (depth - 1)
      return emit items (.bin (← pick #[.band, .bor, .add, .mul]) a b)

/-- A division that keeps its check or not, by what the analysis knows of its operands. -/
def genDivision : Gen Function := do
  let w ← pick intWidths
  let (items, b) ← genBounded #[] w (1 + (← below 5))
  -- most divisors must not be 0 for the rest to matter
  let (items, b) ← match ← below 4 with
    | 0 => pure (items, b)
    | 1 => pure (items.push (.inst (.bin .bor b (.const 1#w))), Ref.temp (intWidths.size + items.size))
    | _ => pure (items.push (.inst (.bin .add b (.const 1#w))), Ref.temp (intWidths.size + items.size))
  let (items, a) ← if ← chance 40 then genBounded items w (1 + (← below 3)) else genBounded items w 0
  let d : Division w := ⟨← chance 30, ← chance 20, true, a, b⟩
  return ⟨intWidths.toList, (items.push (.division d)).toList, w, .temp (intWidths.size + items.size)⟩

/-- Signed division of a dividend at the edge of the minimum by a divisor that may be -1. -/
def dividends : List Function :=
  let w := 8
  let divisor : Inst w := .bin .bor (.temp 0) (.const 1#w)
  let y : Ref w := .temp 1
  let cases : List Item := [
    binItem .band y (.const 127#w), binItem .band y (.const 128#w), binItem .bor y (.const 128#w),
    binItem .bor y (.const 129#w), binItem (.shr true) y (.const 1#w), binItem .bor y (.const 127#w),
    binItem (.rem true) y (.const 128#w), binItem (.rem true) y (.const 129#w), binItem (.div true) y (.const 2#w)]
  cases.map fun dividend =>
    ⟨[w, w], [.inst divisor, dividend, .division ⟨false, false, true, .temp 3, (.temp 2 : Ref w)⟩], w, .temp 4⟩

/-- `x op c + 1` as a divisor, for a division whose result the analysis bounds if it is unsigned. -/
def quotients : List Function :=
  [BinOp.div true, .div false, .rem true, .rem false].map fun op =>
    ⟨[32], [binItem .band (.temp 0 : Ref 32) (.const 1000#32), binItem op (.temp 1 : Ref 32) (.const 3#32),
      binItem .add (.temp 2 : Ref 32) (.const 1#32), binItem (.div false) (.temp 0 : Ref 32) (.temp 3)], 32, .temp 4⟩

/-- `(x inner c1) outer c2` with the constants on either side, for every two operations: one instruction where the
constants combine. Also where the sum of the constants is 0, along a chain, with the inner result used twice, and on
`bool`. -/
def combining : List Function :=
  let ops : List BinOp := [.add, .sub, .mul, .band, .bor, .bxor, .shl, .shr true, .shr false]
  let apply {w : Nat} (op : BinOp) (swapped : Bool) (x : Ref w) (c : BitVec w) : Item :=
    if swapped then binItem op (.const c) x else binItem op x (.const c)
  let pairs := ops.flatMap fun inner => ops.flatMap fun outer =>
    [(false, false), (true, false), (false, true)].flatMap fun (s1, s2) =>
      [⟨[8], [apply inner s1 (.temp 0) 0x6D#8, apply outer s2 (.temp 1) 0xD3#8], 8, .temp 2⟩]
  let wide := ops.map fun op =>
    ⟨[64], [apply op false (.temp 0) 0xFEDCBA9876543217#64, apply op false (.temp 1) 0x8123456789ABCDEF#64], 64,
      .temp 2⟩
  let cancels := [(BinOp.add, BinOp.sub), (.sub, .add), (.bxor, .bxor)].map fun (inner, outer) =>
    ⟨[32], [apply inner false (.temp 0) 77#32, apply outer false (.temp 1) 77#32], 32, .temp 2⟩
  let chain := ⟨[16], [apply .add false (.temp 0) 5#16, apply .sub false (.temp 1) 9#16, apply .add true (.temp 2) 1#16,
    apply .sub false (.temp 3) 0x7FFF#16], 16, .temp 4⟩
  let twice := ⟨[32], [apply .add false (.temp 0) 5#32, apply .add false (.temp 1) 6#32,
    binItem .mul (.temp 1 : Ref 32) (.temp 2)], 32, .temp 3⟩
  -- the combined instruction is the one that was there first
  let shared := ⟨[32], [apply .add false (.temp 0) 11#32, apply .add false (.temp 0) 5#32,
    apply .add false (.temp 2) 6#32, binItem .mul (.temp 1 : Ref 32) (.temp 3)], 32, .temp 4⟩
  let bools := [BinOp.band, .bor].map fun op =>
    ⟨[1], [apply op false (.temp 0) 1#1, apply op false (.temp 1) 0#1], 1, .temp 2⟩
  pairs ++ wide ++ cancels ++ [chain, twice, shared] ++ bools

/-! ## Functions as text -/

def header (f : Function) (name level : String) : List String :=
  let types := ", ".intercalate (f.params.map abiType)
  let params := ", ".intercalate ((f.params.zipIdx).map fun (w, i) => s!"%{i}: {typeName w}")
  [s!"func export {level}@{name} : ({types}) -> {abiType f.width} \{", s!"^b0({params}):"]

/-- The source, as the tracer records it. -/
def sourceText (f : Function) (name : String) : List String :=
  let n := f.params.length
  header f name "pressa "
    ++ f.items.zipIdx.map (fun (item, i) => s!"  %{n + i} = {itemText {} "cleanup []" item}")
    ++ [s!"  [{n + f.items.length}] ret {refText {} f.ret}", "}"]

def Ref.id? : Ref w → List Nat
  | .const _ => []
  | .temp id => [id]

def operands : Item → List Nat
  | .inst (.sext _ a) | .inst (.zext _ a) | .inst (.trunc _ a) | .inst (.not a) => Ref.id? a
  | .inst (.bin _ a b) | .inst (.cmp _ _ _ a b) => Ref.id? a ++ Ref.id? b
  | .inst (.select c a b) => Ref.id? c ++ Ref.id? a ++ Ref.id? b
  | .division d => Ref.id? d.a ++ Ref.id? d.b

/-- The result of `Nir.convert`. The sweep of dead values and the renumbering that follow in the C++ are done here,
outside the proofs. -/
def convertedText (f : Function) (name : String) : List String := Id.run do
  let n := f.params.length
  let (out, ret) := convert n f.items f.ret
  let emitted := out.zipIdx.filterMap fun (item, i) => item.map (n + i, ·)
  let mut live : Std.HashSet Nat := .ofList (Ref.id? ret)
  let mut kept : List (Nat × Item) := []
  for (id, item) in emitted.reverse do
    let root := match item with | .division d => d.checked | .inst _ => false
    if root || live.contains id then
      kept := (id, item) :: kept
      live := live.insertMany (operands item)
  let mut names : Names := {}
  for ((id, _), i) in kept.zipIdx do names := names.insert id (n + i)
  let names' := names
  return header f name ""
    ++ kept.map (fun (id, item) => s!"  %{names'.getD id 0} = {itemText names' "unwind caller" item}")
    ++ [s!"  ret {refText names' ret}", "}"]

def functions : List Function :=
  let random : Gen (List Function) := do
    let any ← (List.range 200).mapM fun _ => genFunction
    let divisions ← (List.range 400).mapM fun _ => genDivision
    return any ++ divisions
  let (random, _) := Id.run (random.run 1)
  identities ++ sharing ++ dividends ++ quotients ++ random ++ combining

def note : String := "Written by `lake exe nircheck --write` in verification/ (Nir/Vectors.lean); do not edit."

def moduleText (about : String) (functions : List (List String)) : String :=
  "\n".intercalate ([s!"; {note}", s!"; {about}", "nir 1.0"] ++ functions.flatMap ("" :: ·)) ++ "\n"

def conversionSource : String :=
  moduleText "Straight-line functions; conversion.ssa.nir has what the conversion must make of each."
    (functions.zipIdx.map fun (f, i) => sourceText f s!"f{i}")

def conversionExpected : String :=
  moduleText "The result of the conversion model for each function of conversion.pressa.nir."
    (functions.zipIdx.map fun (f, i) => convertedText f s!"f{i}")

/-! ## Arithmetic -/

def hexDigits (n : Nat) : String := "0x" ++ String.ofList (Nat.toDigits 16 n)

/-- Bits of a float: special values, numbers near each other so that sums are not trivial, halfway cases of narrowing,
and anything. -/
def genFloat (f : Format) : Gen (BitVec f.width) := do
  let sign := if ← chance 50 then BitVec.intMin f.width else 0
  let random := BitVec.ofNat f.width (← next)
  let one := f.ofInt 1
  match ← below 13 with
  | 0 => return sign
  | 1 => return f.infinity (sign != 0)
  | 2 => return f.nan
  | 3 => return sign ||| one
  | 4 => return sign ||| BitVec.ofNat _ (← below 16) -- the smallest subnormals
  | 5 => return sign ||| (f.infinity false - 1#_) -- the largest finite number
  | 6 => return f.ofInt (← below 100 : Nat)
  | 7 => return f.ofInt (-(2 ^ (← below 66) : Nat) + (← below 3 : Nat))
  | 12 => return sign ||| f.ofInt (2 ^ (← pick #[7, 8, 15, 16, 31, 32, 63, 64]) : Nat)
  | 8 | 9 => return sign ||| one ||| (random >>> (f.width - f.fractionBits))
  | 10 => return sign ||| one ||| (random <<< (f.fractionBits / 2 - 1) &&& BitVec.ofNat _ (2 ^ f.fractionBits - 1))
  | _ => return random

/-- `op.f32` and `op.f64`, and the casts from and to floats, by `Float.lean`. A NaN is written `nan`. -/
def floatLines (line : String → Nat → List Nat → String → String) : Gen (List String) := do
  let mut lines : Array String := #[]
  let float (f : Format) (x : BitVec f.width) : String := if f.isNan x then "nan" else hexDigits x.toNat
  for (f, name) in [(f32, "f32"), (f64, "f64")] do
    for (op, compute) in [("add", f.add), ("sub", f.sub), ("mul", f.mul), ("div", f.div), ("rem", f.rem)] do
      for _ in [0 : 40] do
        let a ← genFloat f; let b ← genFloat f
        lines := lines.push (line s!"{op}.{name}" f.width [a.toNat, b.toNat] (float f (compute a b)))
    for (p, holds) in ([(.eq, (· = some .eq)), (.ne, (· ≠ some .eq)), (.lt, (· = some .lt)),
        (.le, fun o => o = some .lt || o = some .eq), (.gt, (· = some .gt)),
        (.ge, fun o => o = some .gt || o = some .eq)] : List (Pred × (Option Ordering → Bool))) do
      for _ in [0 : 15] do
        let a ← genFloat f; let b ← (if ← chance 25 then pure a else genFloat f)
        lines := lines.push (line s!"cmp.{predName p}.{name}" f.width [a.toNat, b.toNat]
          (hexDigits (holds (f.compare a b)).toNat))
    for w in intWidths do
      for _ in [0 : 15] do
        let a ← genFloat f; let i ← genValue w
        for (cast, unsigned) in [("fptosi", false), ("fptoui", true)] do
          lines := lines.push (line s!"cast.{cast}.{w}.{name}" f.width [a.toNat]
            (hexDigits (f.toInteger a unsigned w).toNat))
        lines := lines.push (line s!"cast.sitofp.{f.width}.{name}" w [i.toNat] (float f (f.ofInt i.toInt)))
        lines := lines.push (line s!"cast.uitofp.{f.width}.{name}" w [i.toNat] (float f (f.ofInt i.toNat)))
  -- the ends of the integer types, where the conversion to them starts to saturate
  for w in intWidths do
    for limit in [2 ^ w, 2 ^ (w - 1), 2 ^ (w - 1) + 1, 2 ^ w - 1] do
      for z in [(limit : Int), -limit] do
        let a := f64.ofInt z
        lines := lines.push (line s!"cast.fptosi.{w}.f64" 64 [a.toNat] (hexDigits (f64.toInteger a false w).toNat))
        lines := lines.push (line s!"cast.fptoui.{w}.f64" 64 [a.toNat] (hexDigits (f64.toInteger a true w).toNat))
  -- integers just off the middle between two `f32`: a detour through `f64` would round them twice
  for i in [0 : 12] do
    let middle := (2 ^ 23 + (← below (2 ^ 23))) * 2 + 1
    let v := BitVec.ofNat 64 (middle * 2 ^ 38 + if i % 2 = 0 then 1 else 2 ^ 64 - 1)
    let v := if i % 3 = 0 then -v else v
    lines := lines.push (line "cast.sitofp.32.f32" 64 [v.toNat] (float f32 (f32.ofInt v.toInt)))
    lines := lines.push (line "cast.uitofp.32.f32" 64 [v.toNat] (float f32 (f32.ofInt v.toNat)))
  for _ in [0 : 40] do
    let a ← genFloat f32; let b ← genFloat f64
    lines := lines.push (line "cast.fpext.64.f32" 32 [a.toNat] (float f64 (f32.convert f64 a)))
    lines := lines.push (line "cast.fptrunc.32.f64" 64 [b.toNat] (float f32 (f64.convert f32 b)))
  return lines.toList

/-- `op width a b = result`, all as zero-extended bits; the values are those of `Semantics.lean`. -/
def arithmetic : String :=
  let line (op : String) (w : Nat) (operands : List Nat) (result : String) :=
    " ".intercalate (op :: toString w :: operands.map hexDigits) ++ " = " ++ result
  let ops : List BinOp := [.add, .sub, .mul, .band, .bor, .bxor, .shl, .shr true, .shr false, .div true, .div false,
    .rem true, .rem false]
  let preds : List (Pred × Bool) := [(.eq, false), (.ne, false), (.lt, false), (.le, false), (.gt, false),
    (.ge, false), (.lt, true), (.le, true), (.gt, true), (.ge, true)]
  let gen : Gen (List String) := do
    let mut lines : Array String := #[]
    for w in intWidths do
      for op in ops do
        for _ in [0 : 20] do
          let a ← genValue w; let b ← genValue w
          lines := lines.push (line (opName w op) w [a.toNat, b.toNat]
            ((op.eval a b).elim "throws" fun r => hexDigits r.toNat))
      for (p, u) in preds do
        for _ in [0 : 10] do
          let a ← genValue w; let b ← (if ← chance 25 then pure a else genValue w)
          lines := lines.push (line (cmpName p u) w [a.toNat, b.toNat] (hexDigits (p.eval u a b).toNat))
      for _ in [0 : 6] do
        let a ← genValue w
        lines := lines.push (line "bnot" w [a.toNat] (hexDigits (~~~a).toNat))
      for v in 1 :: intWidths.toList do
        for _ in [0 : 5] do
          let a ← genValue v
          if v < w then
            lines := lines.push (line s!"cast.sext.{w}" v [a.toNat] (hexDigits (a.signExtend w).toNat))
            lines := lines.push (line s!"cast.zext.{w}" v [a.toNat] (hexDigits (a.zeroExtend w).toNat))
          if w < v then lines := lines.push (line s!"cast.trunc.{w}" v [a.toNat] (hexDigits (a.truncate w).toNat))
    for a in [0#1, 1#1] do
      lines := lines.push (line "not" 1 [a.toNat] (hexDigits (~~~a).toNat))
      for b in [0#1, 1#1] do
        for op in [BinOp.band, .bor] do
          lines := lines.push (line (opName 1 op) 1 [a.toNat, b.toNat]
            ((op.eval a b).elim "throws" fun r => hexDigits r.toNat))
    return lines.toList ++ (← floatLines line)
  "\n".intercalate (s!"# {note}" :: "# operation, width, operands = result: zero-extended bits" :: gen.run' 2) ++ "\n"

/-! ## Division by constants -/

def isPower (d : Nat) : Bool := d = 2 ^ d.log2

def divisors : List Nat :=
  let near := (List.range 64).flatMap fun k => [2 ^ k - 1, 2 ^ k + 1]
  let some' := [5, 6, 10, 11, 12, 13, 14, 19, 25, 28, 60, 100, 125, 365, 625, 641, 1000, 3600, 10000, 86400, 1000000,
    1000000007, 1000000000000, 6700417, 0xAAAAAAAB, 0xCCCCCCCCCCCCCCCD, 0xFFFFFFFFFFFFFFFE]
  (near ++ some').filter (fun d => 3 ≤ d && d < 2 ^ 64 && !isPower d) |>.mergeSort.eraseReps

/-- The multipliers of `ConstantDivision.hpp`. -/
def multipliers : String :=
  let flag (b : Bool) := if b then "1" else "0"
  let narrow := divisors.flatMap fun d => [8, 16, 32].flatMap fun bits => [false, true].filterMap fun signed =>
    let magnitude := if signed then bits - 1 else bits
    -- a signed divisor may be the minimum, a power of two; the others are below it
    if d < 2 ^ magnitude then
      let m := Magic.narrowMagic d magnitude signed
      some s!"narrow {hexDigits d} {magnitude} {flag signed} = {hexDigits m.multiplier} {m.shift} {flag m.fits}"
    else none
  let wide := divisors.flatMap fun d =>
    let m := Magic.unsignedMagic d
    s!"unsigned {hexDigits d} = {hexDigits m.multiplier} {m.shift} {flag m.add}" ::
      if d < 2 ^ 63 then
        let m := Magic.signedMagic d
        [s!"signed {hexDigits d} = {hexDigits m.multiplier} {m.shift} {flag m.add}"]
      else []
  "\n".intercalate (s!"# {note}" :: "# narrow divisor magnitude signed = multiplier shift fits" ::
    "# (un)signed divisor = multiplier shift add" :: narrow ++ wide) ++ "\n"

/-- Functions that divide by a constant, with `; run` directives: the lowering of every backend, against the
semantics. -/
def constantDivision : String :=
  let function (w : Nat) (op : BinOp) (c : BitVec w) (index : Nat) : List String :=
    let name := s!"{(opName w op).replace "." "_"}_{w}_{index}"
    let d := c.toInt.natAbs
    -- values around multiples of the divisor, and the ends of the range
    let args : List (BitVec w) := [0#w, c, c - 1#w, BitVec.ofNat w (d * 3) - 1#w, BitVec.ofNat w (d * 3), -c,
      BitVec.allOnes w, BitVec.intMin w, BitVec.intMax w, BitVec.ofNat w (0x123456789ABCDEF * (index + 1))]
    let args := args.foldl (fun acc a => if acc.contains a then acc else acc ++ [a]) []
    [s!"func export @{name} : ({abiType w}) -> {abiType w} \{", s!"^b0(%0: {typeName w}):",
      s!"  %1 = {opName w op} %0, {literal c}:{typeName w}", "  ret %1", "}"]
      ++ args.filterMap fun a => (op.eval a c).map fun r => s!"; run @{name}({literal a}) = {literal r}"
  let constants (w : Nat) (unsigned : Bool) : List (BitVec w) :=
    let wanted : List Int := [1, 2, 3, 5, 7, 10, 64, 100, 641, 1000000007, 2 ^ (w - 2), 2 ^ (w - 1) - 1, 2 ^ (w - 1)]
      ++ if unsigned then [2 ^ (w - 1) + 1, 2 ^ w - 1] else [-2, -3, -7, -10, -64, -(2 ^ (w - 1)) + 1]
    let fits := wanted.filter fun c => c < 2 ^ w && (unsigned || c ≤ 2 ^ (w - 1))
    fits.map (BitVec.ofInt w) |>.foldl (fun acc a => if acc.contains a then acc else acc ++ [a]) []
  moduleText "Division by constants: the results are those of the semantics in verification/Nir/Semantics.lean." <|
    intWidths.toList.flatMap fun w => [false, true].flatMap fun unsigned =>
      [BinOp.div unsigned, .rem unsigned].flatMap fun op =>
        (constants w unsigned).zipIdx.map fun (c, i) => function w op c i

/-- Path below `nautilus/test/data`, and content. -/
def files : List (String × String) := [
  ("lean-vectors/conversion.pressa.nir", conversionSource),
  ("lean-vectors/conversion.ssa.nir", conversionExpected),
  ("lean-vectors/arithmetic.txt", arithmetic),
  ("lean-vectors/multipliers.txt", multipliers),
  ("nir-run/lean-division.nir", constantDivision)]

end Nir.Vectors
