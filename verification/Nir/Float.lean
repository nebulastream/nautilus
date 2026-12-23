/-!
# IEEE 754 arithmetic on bit patterns

`f32` and `f64` as §5 of the spec uses them: rounding to nearest, ties to even. A finite float is the exact number
`± m * 2^e`; an operation computes the exact rational result and rounds once. This is a definition to compare the
backends with, independent of the host's floating-point unit. NaN payloads are not specified; every NaN result is the
quiet NaN with an empty payload.
-/
namespace Nir

/-- A binary format: the bits of the significand with the hidden one, and the exponent of the smallest subnormal. -/
structure Format where
  width : Nat
  precision : Nat
  minExp : Int
deriving DecidableEq

def f32 : Format := ⟨32, 24, -149⟩
def f64 : Format := ⟨64, 53, -1074⟩

namespace Format

inductive Number where
  | nan
  | inf (neg : Bool)
  /-- `± m * 2^e` -/
  | finite (neg : Bool) (m : Nat) (e : Int)

variable (f : Format)

def fractionBits : Nat := f.precision - 1
def maxBiased : Nat := 2 ^ (f.width - f.precision) - 1

def decode (x : BitVec f.width) : Number :=
  let neg := x.msb
  let fraction := x.toNat % 2 ^ f.fractionBits
  let biased := x.toNat / 2 ^ f.fractionBits % 2 ^ (f.width - f.precision)
  if biased = f.maxBiased then (if fraction = 0 then .inf neg else .nan)
  else if biased = 0 then .finite neg fraction f.minExp
  else .finite neg (fraction + 2 ^ f.fractionBits) (f.minExp + (biased - 1 : Nat))

def pack (neg : Bool) (magnitude : Nat) : BitVec f.width :=
  BitVec.ofNat _ (magnitude + if neg then 2 ^ (f.width - 1) else 0)

def infinity (neg : Bool) : BitVec f.width := f.pack neg (f.maxBiased * 2 ^ f.fractionBits)
def nan : BitVec f.width := f.pack false (f.maxBiased * 2 ^ f.fractionBits + 2 ^ (f.fractionBits - 1))

/-- The float nearest to `num / den`, for `den ≠ 0`. -/
def round (neg : Bool) (num den : Nat) : BitVec f.width :=
  if num = 0 then f.pack neg 0 else
  -- the exponent of the last place: such that the quotient has `precision` bits, or that of the subnormals
  let scaled (e : Int) : Nat × Nat := (num * 2 ^ (-e).toNat, den * 2 ^ e.toNat)
  let guess : Int := (num.log2 : Int) - den.log2 - f.precision
  let e :=
    let (n, d) := scaled guess
    -- num / den lies in (2^(log num - log den - 1), 2^(log num - log den + 1)): one or two more bits than wanted
    if n / d < 2 ^ f.precision then guess else guess + 1
  let e := max e f.minExp
  let (n, d) := scaled e
  let q := n / d
  let twice := 2 * (n % d)
  let q := if twice > d || (twice = d && q % 2 = 1) then q + 1 else q
  -- the hidden bit adds one to the exponent field, and so does a carry out of the significand
  let magnitude := (e - f.minExp).toNat * 2 ^ f.fractionBits + q
  if magnitude ≥ f.maxBiased * 2 ^ f.fractionBits then f.infinity neg else f.pack neg magnitude

/-- `± m * 2^e`, rounded. -/
def encode (neg : Bool) (m : Nat) (e : Int) : BitVec f.width := f.round neg (m * 2 ^ e.toNat) (2 ^ (-e).toNat)

def isNan (x : BitVec f.width) : Bool := match f.decode x with | .nan => true | _ => false

def neg (x : BitVec f.width) : BitVec f.width := x ^^^ BitVec.intMin f.width

/-- The numbers as integers at their common exponent. -/
def align (n1 : Bool) (m1 : Nat) (e1 : Int) (n2 : Bool) (m2 : Nat) (e2 : Int) : Int × Int × Int :=
  let e := min e1 e2
  let int (n : Bool) (m : Nat) (e' : Int) : Int := (if n then -1 else 1) * (m * 2 ^ (e' - e).toNat : Nat)
  (int n1 m1 e1, int n2 m2 e2, e)

def add (x y : BitVec f.width) : BitVec f.width :=
  match f.decode x, f.decode y with
  | .nan, _ | _, .nan => f.nan
  | .inf a, .inf b => if a = b then f.infinity a else f.nan
  | .inf a, _ | _, .inf a => f.infinity a
  | .finite n1 m1 e1, .finite n2 m2 e2 =>
    let (a, b, e) := align n1 m1 e1 n2 m2 e2
    if a + b = 0 then f.pack (n1 && n2) 0 else f.encode (a + b < 0) (a + b).natAbs e

def sub (x y : BitVec f.width) : BitVec f.width := if f.isNan y then f.nan else f.add x (f.neg y)

def mul (x y : BitVec f.width) : BitVec f.width :=
  match f.decode x, f.decode y with
  | .nan, _ | _, .nan => f.nan
  | .inf a, .inf b => f.infinity (a != b)
  | .inf a, .finite b m _ | .finite b m _, .inf a => if m = 0 then f.nan else f.infinity (a != b)
  | .finite n1 m1 e1, .finite n2 m2 e2 => f.encode (n1 != n2) (m1 * m2) (e1 + e2)

def div (x y : BitVec f.width) : BitVec f.width :=
  match f.decode x, f.decode y with
  | .nan, _ | _, .nan | .inf _, .inf _ => f.nan
  | .inf a, .finite b _ _ => f.infinity (a != b)
  | .finite a _ _, .inf b => f.pack (a != b) 0
  | .finite n1 m1 e1, .finite n2 m2 e2 =>
    if m2 = 0 then (if m1 = 0 then f.nan else f.infinity (n1 != n2))
    else f.round (n1 != n2) (m1 * 2 ^ (e1 - e2).toNat) (m2 * 2 ^ (e2 - e1).toNat)

/-- `std::fmod`: exact, with the sign of the dividend. -/
def rem (x y : BitVec f.width) : BitVec f.width :=
  match f.decode x, f.decode y with
  | .nan, _ | _, .nan | .inf _, _ => f.nan
  | .finite .., .inf _ => x
  | .finite n1 m1 e1, .finite n2 m2 e2 =>
    if m2 = 0 then f.nan else
    let (a, b, e) := align n1 m1 e1 n2 m2 e2
    f.encode n1 (a.natAbs % b.natAbs) e

/-- `none` if one is NaN. -/
def compare (x y : BitVec f.width) : Option Ordering :=
  match f.decode x, f.decode y with
  | .nan, _ | _, .nan => none
  | .inf a, .inf b => some (if a = b then .eq else if a then .lt else .gt)
  | .inf a, _ => some (if a then .lt else .gt)
  | _, .inf a => some (if a then .gt else .lt)
  | .finite n1 m1 e1, .finite n2 m2 e2 => let (a, b, _) := align n1 m1 e1 n2 m2 e2; some (Ord.compare a b)

def ofInt (z : Int) : BitVec f.width := f.encode (z < 0) z.natAbs 0

/-- Toward zero, and saturating at the ends of the integer type (D11). -/
def toInteger (x : BitVec f.width) (unsigned : Bool) (w : Nat) : BitVec w :=
  let lo : Int := if unsigned then 0 else -2 ^ (w - 1)
  let hi : Int := if unsigned then 2 ^ w - 1 else 2 ^ (w - 1) - 1
  match f.decode x with
  | .nan => 0#w
  | .inf neg => BitVec.ofInt w (if neg then lo else hi)
  | .finite neg m e =>
    let magnitude : Nat := m * 2 ^ e.toNat / 2 ^ (-e).toNat
    BitVec.ofInt w (max lo (min hi (if neg then -magnitude else magnitude)))

/-- `fpext` and `fptrunc`. -/
def convert (to : Format) (x : BitVec f.width) : BitVec to.width :=
  match f.decode x with
  | .nan => to.nan
  | .inf neg => to.infinity neg
  | .finite neg m e => to.encode neg m e

/-- A decimal literal, `inf` or `nan`, optionally negative. -/
def parse (s : String) : Option (BitVec f.width) := do
  let neg := s.startsWith "-"
  let s := if neg then (s.drop 1).toString else s
  if s = "inf" then return f.infinity neg
  if s = "nan" then return f.nan
  let (mantissa, exponent) ← match s.splitOn "e" with
    | [m] => some (m, 0)
    | [m, e] => (if e.startsWith "+" then (e.drop 1).toString else e).toInt?.map (m, ·)
    | _ => none
  let (digits, places) ← match mantissa.splitOn "." with
    | [a] => some (a, 0)
    | [a, b] => some (a ++ b, b.length)
    | _ => none
  let n ← digits.toNat?
  let e : Int := exponent - places
  return f.round neg (n * 10 ^ e.toNat) (10 ^ (-e).toNat)

end Format

end Nir
