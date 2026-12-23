import Nir.Semantics
import Std.Data.HashMap
/-!
# An interpreter for integer NIR text

Parses the subset of the text form (`13-nir-spec.md` §9) that this library gives a meaning to, and runs it with the
definitions of `Semantics.lean`. Anything else (floats, pointers, memory, calls, extension operations) makes the
function *unsupported*, with the reason; it is never guessed at.
-/
namespace Nir.Interp

structure Value where
  width : Nat
  bits : BitVec width

def Value.show (v : Value) : String := s!"{v.bits.toInt}:i{v.width}"

inductive Arg where
  | temp (id : Nat)
  | const (v : Value)

inductive CastKind where
  | sext | zext | trunc

structure Target where
  block : Nat
  args : List Arg

inductive Op where
  | bin (op : BinOp) (checked : Bool) (a b : Arg)
  | bnot (a : Arg)
  | cmp (p : Pred) (unsigned : Bool) (a b : Arg)
  | select (c a b : Arg)
  | cast (k : CastKind) (a : Arg) (width : Nat)
  | br (t : Target)
  | condbr (c : Arg) (t f : Target)
  | ret (a : Option Arg)

structure Block where
  params : List (Nat × Nat) := []
  insts : Array (Option Nat × Op) := #[]

abbrev Func := Array Block

/-! ## Parsing -/

def widthOfType : String → Except String Nat
  | "bool" => .ok 1
  | "i8" => .ok 8
  | "i16" => .ok 16
  | "i32" => .ok 32
  | "i64" => .ok 64
  | t => .error s!"type {t}"

def parseNat (s : String) : Option Nat :=
  if s.startsWith "0x" then
    let ds := (s.drop 2).toString.toList
    if ds.isEmpty then none else
    ds.foldlM (init := 0) fun acc c =>
      if c.isDigit then some (acc * 16 + (c.toNat - '0'.toNat))
      else if 'a' ≤ c ∧ c ≤ 'f' then some (acc * 16 + (c.toNat - 'a'.toNat + 10))
      else if 'A' ≤ c ∧ c ≤ 'F' then some (acc * 16 + (c.toNat - 'A'.toNat + 10))
      else none
  else s.toNat?

/-- An integer literal at a width: [-2^(n-1), 2^n - 1] (§9.4). -/
def parseLit (s : String) (w : Nat) : Except String Value := do
  if w = 1 && s = "true" then return ⟨1, 1#1⟩
  if w = 1 && s = "false" then return ⟨1, 0#1⟩
  let neg := s.startsWith "-"
  let some n := parseNat (if neg then (s.drop 1).toString else s) | throw s!"literal {s}"
  if (if neg then n > 2 ^ (w - 1) else n ≥ 2 ^ w) then throw s!"literal {s} out of range for width {w}"
  return ⟨w, BitVec.ofInt w (if neg then -(n : Int) else n)⟩

/-- Tokens: words, and `( ) ,` on their own. A `:` or `=` between spaces is a word, `5:i64` is one word. -/
def tokens (line : String) : List String :=
  let step := fun (acc : List String × String) (c : Char) =>
    let flush := if acc.2.isEmpty then acc.1 else acc.2 :: acc.1
    if c.isWhitespace then (flush, "")
    else if c = '(' ∨ c = ')' ∨ c = ',' then (c.toString :: flush, "")
    else (acc.1, acc.2.push c)
  let (ts, last) := line.toList.foldl step ([], "")
  (if last.isEmpty then ts else last :: ts).reverse

def parseId (pre s : String) : Except String Nat :=
  if s.startsWith pre then
    match (s.drop pre.length).toString.toNat? with
    | some n => .ok n
    | none => .error s!"reference {s}"
  else .error s!"reference {s}"

def parseArg (s : String) : Except String Arg :=
  if s.startsWith "%" then .temp <$> parseId "%" s
  else match s.splitOn ":" with
    | [lit, ty] => do return .const (← parseLit lit (← widthOfType ty))
    | _ => .error s!"operand {s}"

/-- `^bN` or `^bN(args)`; returns the rest. -/
def parseTarget : List String → Except String (Target × List String)
  | b :: "(" :: rest => do
    let id ← parseId "^b" b
    let args := rest.takeWhile (· ≠ ")")
    return (⟨id, ← (args.filter (· ≠ ",")).mapM parseArg⟩, (rest.dropWhile (· ≠ ")")).drop 1)
  | b :: rest => do return (⟨← parseId "^b" b, []⟩, rest)
  | [] => .error "missing target"

def parseBinOp : String → Option (BinOp × Bool)
  | "add" => some (.add, false)
  | "sub" => some (.sub, false)
  | "mul" => some (.mul, false)
  | "band" | "and" => some (.band, false)
  | "bor" | "or" => some (.bor, false)
  | "bxor" => some (.bxor, false)
  | "shl" => some (.shl, false)
  | "shr.s" => some (.shr false, false)
  | "shr.u" => some (.shr true, false)
  | "div.s" => some (.div false, false)
  | "div.u" => some (.div true, false)
  | "rem.s" => some (.rem false, false)
  | "rem.u" => some (.rem true, false)
  | "div.s.checked" => some (.div false, true)
  | "div.u.checked" => some (.div true, true)
  | "rem.s.checked" => some (.rem false, true)
  | "rem.u.checked" => some (.rem true, true)
  | _ => none

def parseCmp : String → Option (Pred × Bool)
  | "cmp.eq" => some (.eq, false)
  | "cmp.ne" => some (.ne, false)
  | "cmp.lt.s" => some (.lt, false)
  | "cmp.le.s" => some (.le, false)
  | "cmp.gt.s" => some (.gt, false)
  | "cmp.ge.s" => some (.ge, false)
  | "cmp.lt.u" => some (.lt, true)
  | "cmp.le.u" => some (.le, true)
  | "cmp.gt.u" => some (.gt, true)
  | "cmp.ge.u" => some (.ge, true)
  | _ => none

def parseCast : String → Option CastKind
  | "cast.sext" => some .sext
  | "cast.zext" => some .zext
  | "cast.trunc" => some .trunc
  | _ => none

def parseOp : List String → Except String Op
  | ["ret"] => .ok (.ret none)
  | ["ret", a] => do return .ret (some (← parseArg a))
  | "br" :: ts => do
    let (t, rest) ← parseTarget ts
    if rest.isEmpty then return .br t else throw "br"
  | "condbr" :: c :: "," :: ts => do
    let (t, rest) ← parseTarget ts
    let "," :: rest := rest | throw "condbr"
    let (f, rest) ← parseTarget rest
    unless rest.isEmpty || rest.head? = some "prob" do throw "condbr"
    return .condbr (← parseArg c) t f
  | ["not", a] | ["bnot", a] => do return .bnot (← parseArg a)
  | ["select", c, ",", a, ",", b] => do return .select (← parseArg c) (← parseArg a) (← parseArg b)
  | mnemonic :: rest =>
    match parseBinOp mnemonic, parseCmp mnemonic, parseCast mnemonic, rest with
    | some (op, checked), _, _, a :: "," :: b :: unwind => do
      -- without calls there is nothing to clean up: a throw leaves the function
      unless unwind = (if checked then ["unwind", "caller"] else []) do throw s!"{mnemonic} with a landing pad"
      return .bin op checked (← parseArg a) (← parseArg b)
    | _, some (p, u), _, [a, ",", b] => do return .cmp p u (← parseArg a) (← parseArg b)
    | _, _, some k, [a, ":", t] => do return .cast k (← parseArg a) (← widthOfType t)
    | _, _, _, _ => .error s!"operation {mnemonic}"
  | [] => .error "empty instruction"

/-- `^bN(%0: i64, …):` -/
def parseParams (ts : List String) : Except String (List (Nat × Nat)) :=
  match (ts.filter fun t => t ≠ "," ∧ t ≠ "(" ∧ t ≠ ")" ∧ t ≠ ":") with
  | ws => go ws
where
  go : List String → Except String (List (Nat × Nat))
    | id :: ty :: rest => do
      let n ← parseId "%" (id.dropEndWhile (· = ':')).toString
      return (n, ← widthOfType ty) :: (← go rest)
    | [] => .ok []
    | _ => .error "block header"

def parseBody (lines : List String) : Except String Func := do
  let mut blocks : Func := #[]
  for line in lines do
    match tokens line with
    | [] => pure ()
    | t :: ts =>
      if t.startsWith "^b" then
        if ts.contains "pad:" then throw "landing pad"
        unless parseId "^b" (t.dropEndWhile (· = ':')).toString |>.toOption |>.any (· = blocks.size) do
          throw s!"block label {t}"
        blocks := blocks.push { params := ← parseParams ts }
      else
        let some b := blocks.back? | throw s!"operation {t}"
        let (id, op) ← match ts with
          | "=" :: rest => do pure (some (← parseId "%" t), ← parseOp rest)
          | _ => do pure (none, ← parseOp (t :: ts))
        blocks := blocks.pop.push { b with insts := b.insts.push (id, op) }
  return blocks

/-! ## Execution -/

inductive Result where
  | value (v : Option Value)
  | throws
  /-- An unchecked division with an unsafe divisor (§5.10). -/
  | undefined

abbrev Vals := Std.HashMap Nat Value

def Arg.get (env : Vals) : Arg → Except String Value
  | .const v => .ok v
  | .temp id => match env[id]? with
    | some v => .ok v
    | none => .error s!"%{id} has no value"

/-- Both operands, at their common width. -/
def get2 (env : Vals) (a b : Arg) : Except String ((w : Nat) × BitVec w × BitVec w) := do
  let x ← a.get env
  let y ← b.get env
  if h : y.width = x.width then return ⟨x.width, x.bits, h ▸ y.bits⟩
  else throw s!"operands of widths {x.width} and {y.width}"

def cond (env : Vals) (c : Arg) : Except String Bool := do
  let v ← c.get env
  if v.width = 1 then return v.bits.toNat = 1 else throw "a condition that is not bool"

def castValue (k : CastKind) (v : Value) (w : Nat) : Except String Value :=
  match k with
  | .sext => if v.width < w then .ok ⟨w, v.bits.signExtend w⟩ else .error "sext to a width that is not larger"
  | .zext => if v.width < w then .ok ⟨w, v.bits.zeroExtend w⟩ else .error "zext to a width that is not larger"
  | .trunc => if w < v.width then .ok ⟨w, v.bits.truncate w⟩ else .error "trunc to a width that is not smaller"

inductive Step where
  | next (v : Value)
  | jump (t : Target)
  | done (r : Result)

def step (env : Vals) : Op → Except String Step
  | .bin op checked a b => do
    let ⟨w, x, y⟩ ← get2 env a b
    match op.eval x y with
    | some r => return .next ⟨w, r⟩
    | none => return .done (if checked then .throws else .undefined)
  | .bnot a => do let v ← a.get env; return .next ⟨v.width, ~~~v.bits⟩
  | .cmp p u a b => do let ⟨_, x, y⟩ ← get2 env a b; return .next ⟨1, .ofBool (p.eval u x y)⟩
  | .select c a b => do
    let ⟨w, x, y⟩ ← get2 env a b
    return .next ⟨w, if ← cond env c then x else y⟩
  | .cast k a w => do return .next (← castValue k (← a.get env) w)
  | .br t => return .jump t
  | .condbr c t f => do return .jump (if ← cond env c then t else f)
  | .ret none => return .done (.value none)
  | .ret (some a) => do return .done (.value (some (← a.get env)))

/-- Binds block parameters; all arguments are read before (parallel assignment). -/
def bind (env : Vals) (b : Block) (args : List Value) : Except String Vals := do
  unless b.params.length = args.length do throw "wrong number of arguments"
  (b.params.zip args).foldlM (init := env) fun env ((id, w), v) =>
    if v.width = w then .ok (env.insert id v) else .error s!"argument %{id} of width {v.width}, expected {w}"

def run (f : Func) (args : List Value) (fuel : Nat := 10_000_000) : Except String Result := do
  let some entry := f[0]? | throw "no entry block"
  go fuel entry 0 (← bind {} entry args)
where
  go : Nat → Block → Nat → Vals → Except String Result
    | 0, _, _, _ => .error "out of instruction budget"
    | fuel + 1, b, pc, env => do
      let some (id, op) := b.insts[pc]? | throw "a block without terminator"
      match ← step env op with
      | .done r => return r
      | .next v => match id with
        | some id => go fuel b (pc + 1) (env.insert id v)
        | none => throw "a value without id"
      | .jump t =>
        let some target := f[t.block]? | throw s!"no block ^b{t.block}"
        go fuel target 0 (← bind env target (← t.args.mapM (Arg.get env)))

end Nir.Interp
