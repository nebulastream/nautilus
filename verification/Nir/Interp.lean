import Nir.Semantics
import Nir.Float
import Std.Data.HashMap
/-!
# An interpreter for NIR text

Parses the text form (`13-nir-spec.md` §9) of SSA-level modules and runs it: integers with the definitions of
`Semantics.lean`, floats with those of `Float.lean`, and memory, calls and exceptions with the ones below. What it does
not know (extension operations and types, imports) makes the function *unsupported*, with the reason; it is never
guessed at. What the spec leaves undefined is an error: an unchecked division that would throw, an access outside of an
object or below its alignment, a read of bytes that were never written, a throw from a call that promised none.
-/
namespace Nir.Interp

inductive Ty where
  | int (w : Nat)
  | f32 | f64 | ptr
deriving DecidableEq

def Ty.width : Ty → Nat
  | .int w => w
  | .f32 => 32
  | .f64 | .ptr => 64

def Ty.format? : Ty → Option Format
  | .f32 => some Nir.f32
  | .f64 => some Nir.f64
  | _ => none

/-- Bytes in memory; also the natural alignment. -/
def Ty.size (t : Ty) : Nat := (t.width + 7) / 8

def Ty.name : Ty → String
  | .int 1 => "bool"
  | .int w => s!"i{w}"
  | .f32 => "f32" | .f64 => "f64" | .ptr => "ptr"

structure Value where
  type : Ty
  bits : BitVec type.width

def Value.int (v : BitVec w) : Value := ⟨.int w, v⟩
def Value.pointer (address : Nat) : Value := ⟨.ptr, BitVec.ofNat 64 address⟩

def Value.show (v : Value) : String := match v.type with
  | .int w => s!"{v.bits.toInt}:i{w}"
  | t => s!"0x{String.ofList (Nat.toDigits 16 v.bits.toNat)}:{t.name}"

/-- Equal bits, or two NaNs. -/
def Value.same (a b : Value) : Bool :=
  a.type = b.type && (a.bits.toNat = b.bits.toNat || (isNan a && isNan b))
where
  isNan (v : Value) : Bool := match v with
    | ⟨.f32, x⟩ => Nir.f32.isNan x
    | ⟨.f64, x⟩ => Nir.f64.isNan x
    | _ => false

inductive Arg where
  | temp (id : Nat)
  | const (v : Value)

inductive CastKind where
  | sext | zext | trunc | intToFloat (unsigned : Bool) | floatToInt (unsigned : Bool) | resize | bitcast | pointer

structure Target where
  block : Nat
  args : List Arg

inductive Unwind where
  | none
  | caller
  | pad (block : Nat)

inductive Op where
  | bin (op : BinOp) (checked : Bool) (a b : Arg) (unwind : Unwind)
  | not (a : Arg)
  | fneg (a : Arg)
  | cmp (p : Pred) (unsigned : Bool) (a b : Arg)
  | select (c a b : Arg)
  | cast (k : CastKind) (a : Arg) (to : Ty)
  | load (address : Arg) (type : Ty) (align : Nat)
  | store (address value : Arg) (align : Option Nat)
  | alloca (slot : Nat)
  | dataAddr (index : Nat)
  | bindAddr (index : Nat)
  | null
  | funcaddr (callee : Nat)
  | call (callee : Nat) (args : List Arg) (unwind : Unwind)
  | callIndirect (address : Arg) (args : List Arg) (unwind : Unwind)
  | br (t : Target)
  | condbr (c : Arg) (t f : Target)
  | ret (a : Option Arg)
  | resume

structure Block where
  params : List (Nat × Ty) := []
  insts : Array (Option Nat × Op) := #[]

structure Func where
  /-- Size and alignment of the stack slots. -/
  slots : Array (Nat × Nat) := #[]
  blocks : Array Block := #[]

inductive Callee where
  | internal (name : String)
  | external (symbol : String) (noUnwind : Bool)
  | intrinsic (name : String)

/-! ## Parsing -/

def parseType : String → Except String Ty
  | "bool" => .ok (.int 1)
  | "i8" => .ok (.int 8)
  | "i16" => .ok (.int 16)
  | "i32" => .ok (.int 32)
  | "i64" => .ok (.int 64)
  | "f32" => .ok .f32
  | "f64" => .ok .f64
  | "ptr" => .ok .ptr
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

/-- A literal of a type; integers are in [-2^(n-1), 2^n - 1] (§9.4). -/
def parseLit (s : String) (t : Ty) : Except String Value := do
  let integer (w : Nat) : Except String (BitVec w) := do
    let neg := s.startsWith "-"
    let some n := parseNat (if neg then (s.drop 1).toString else s) | throw s!"literal {s}"
    if (if neg then n > 2 ^ (w - 1) else n ≥ 2 ^ w) then throw s!"literal {s} out of range for {t.name}"
    return BitVec.ofInt w (if neg then -(n : Int) else n)
  match t with
  | .int w =>
    if w = 1 && s = "true" then return .int 1#1
    if w = 1 && s = "false" then return .int 0#1
    return .int (← integer w)
  | .f32 => match Nir.f32.parse s with
    | some v => return ⟨.f32, v⟩
    | none => throw s!"literal {s}"
  | .f64 => match Nir.f64.parse s with
    | some v => return ⟨.f64, v⟩
    | none => throw s!"literal {s}"
  | .ptr => if s = "null" then return .pointer 0 else return ⟨.ptr, ← integer 64⟩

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

def parseNumber (s : String) : Except String Nat :=
  match s.toNat? with
  | some n => .ok n
  | none => .error s!"number {s}"

def parseArg (s : String) : Except String Arg :=
  if s.startsWith "%" then .temp <$> parseId "%" s
  else match s.splitOn ":" with
    | [lit, ty] => do return .const (← parseLit lit (← parseType ty))
    | _ => .error s!"operand {s}"

/-- `(a, b)`, if there is one; returns the rest. -/
def parseArgs : List String → Except String (List Arg × List String)
  | "(" :: rest => do
    let args := rest.takeWhile (· ≠ ")")
    return (← (args.filter (· ≠ ",")).mapM parseArg, (rest.dropWhile (· ≠ ")")).drop 1)
  | rest => .ok ([], rest)

/-- `^bN` or `^bN(args)`; returns the rest. -/
def parseTarget : List String → Except String (Target × List String)
  | b :: rest => do
    let (args, rest) ← parseArgs rest
    return (⟨← parseId "^b" b, args⟩, rest)
  | [] => .error "missing target"

/-- `unwind caller`, `unwind ^bN` or nothing, and a capture thunk, which has no meaning of its own. -/
def parseUnwind : List String → Except String Unwind
  | "unwind" :: "caller" :: rest => do thunk rest; return .caller
  | "unwind" :: b :: rest => do thunk rest; return .pad (← parseId "^b" b)
  | rest => do thunk rest; return .none
where
  thunk : List String → Except String Unit
    | [] | ["thunk", _] => .ok ()
    | t :: _ => .error s!"trailing {t}"

def parseAlign : List String → Except String (Option Nat)
  | [] => .ok none
  | ["align", n] => some <$> parseNumber n
  | t :: _ => .error s!"trailing {t}"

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
  | "div" | "div.s" => some (.div false, false) -- without a suffix: on floats
  | "div.u" => some (.div true, false)
  | "rem" | "rem.s" => some (.rem false, false)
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
  -- on floats and pointers
  | "cmp.lt" => some (.lt, true)
  | "cmp.le" => some (.le, true)
  | "cmp.gt" => some (.gt, true)
  | "cmp.ge" => some (.ge, true)
  | _ => none

def parseCast : String → Option CastKind
  | "cast.sext" => some .sext
  | "cast.zext" => some .zext
  | "cast.trunc" => some .trunc
  | "cast.sitofp" => some (.intToFloat false)
  | "cast.uitofp" => some (.intToFloat true)
  | "cast.fptosi" => some (.floatToInt false)
  | "cast.fptoui" => some (.floatToInt true)
  | "cast.fpext" | "cast.fptrunc" => some .resize
  | "cast.bitcast" => some .bitcast
  | "cast.ptrtoint" | "cast.inttoptr" => some .pointer
  | _ => none

def parseOp : List String → Except String Op
  | ["ret"] => .ok (.ret none)
  | ["ret", a] => do return .ret (some (← parseArg a))
  | ["resume"] => .ok .resume
  | "br" :: ts => do
    let (t, rest) ← parseTarget ts
    if rest.isEmpty then return .br t else throw "br"
  | "condbr" :: c :: "," :: ts => do
    let (t, rest) ← parseTarget ts
    let "," :: rest := rest | throw "condbr"
    let (f, rest) ← parseTarget rest
    unless rest.isEmpty || rest.head? = some "prob" do throw "condbr"
    return .condbr (← parseArg c) t f
  | ["not", a] | ["bnot", a] => do return .not (← parseArg a)
  | ["fneg", a] => do return .fneg (← parseArg a)
  | ["select", c, ",", a, ",", b] => do return .select (← parseArg c) (← parseArg a) (← parseArg b)
  | "load" :: a :: ":" :: t :: align => do
    let t ← parseType t
    return .load (← parseArg a) t ((← parseAlign align).getD t.size)
  | "store" :: a :: "," :: v :: align => do return .store (← parseArg a) (← parseArg v) (← parseAlign align)
  | ["alloca", n] => .alloca <$> parseNumber n
  | ["data.addr", d] => .dataAddr <$> parseId "#d" d
  | ["bind.addr", b] => .bindAddr <$> parseId "#b" b
  | ["ptr.const", "null"] => .ok .null
  | ["funcaddr", c] => .funcaddr <$> parseId "#c" c
  | "call" :: c :: rest => do
    let (args, rest) ← parseArgs rest
    return .call (← parseId "#c" c) args (← parseUnwind rest)
  | "call.indirect" :: a :: rest => do
    let (args, rest) ← parseArgs rest
    -- the signature says how to pass the arguments; here they carry their types
    let ":" :: "(" :: rest := rest | throw "call.indirect without a signature"
    let "->" :: _ :: rest := (rest.dropWhile (· ≠ ")")).drop 1 | throw "call.indirect without a result type"
    let rest := if rest.head? = some "sext" || rest.head? = some "zext" then rest.drop 1 else rest
    if rest.head? = some "attrs" then throw "call.indirect with attributes"
    return .callIndirect (← parseArg a) args (← parseUnwind rest)
  | mnemonic :: rest =>
    match parseBinOp mnemonic, parseCmp mnemonic, parseCast mnemonic, rest with
    | some (op, checked), _, _, a :: "," :: b :: rest => do
      let unwind ← parseUnwind rest
      unless checked = (match unwind with | .none => false | _ => true) do throw s!"{mnemonic}: unwind entry"
      return .bin op checked (← parseArg a) (← parseArg b) unwind
    | _, some (p, u), _, [a, ",", b] => do return .cmp p u (← parseArg a) (← parseArg b)
    | _, _, some k, [a, ":", t] => do return .cast k (← parseArg a) (← parseType t)
    | _, _, _, _ => .error s!"operation {mnemonic}"
  | [] => .error "empty instruction"

/-- `^bN(%0: i64, …):` -/
def parseParams (ts : List String) : Except String (List (Nat × Ty)) :=
  go (ts.filter fun t => t ≠ "," ∧ t ≠ "(" ∧ t ≠ ")" ∧ t ≠ ":")
where
  go : List String → Except String (List (Nat × Ty))
    | id :: ty :: rest => do
      let n ← parseId "%" (id.dropEndWhile (· = ':')).toString
      return (n, ← parseType ty) :: (← go rest)
    | [] => .ok []
    | _ => .error "block header"

def parseBody (lines : List String) : Except String Func := do
  let mut f : Func := {}
  for line in lines do
    match tokens line with
    | [] => pure ()
    | t :: ts =>
      if t.startsWith "^b" then
        unless parseId "^b" (t.dropEndWhile (· = ':')).toString |>.toOption |>.any (· = f.blocks.size) do
          throw s!"block label {t}"
        f := { f with blocks := f.blocks.push { params := ← parseParams (ts.filter (· ≠ "pad:")) } }
      else match f.blocks.back?, t :: ts with
        | none, ["alloca", size, "align", align] =>
          f := { f with slots := f.slots.push (← parseNumber size, ← parseNumber align) }
        | none, _ => throw s!"operation {t}"
        | some b, _ =>
          let (id, op) ← match ts with
            | "=" :: rest => do pure (some (← parseId "%" t), ← parseOp rest)
            | _ => do pure (none, ← parseOp (t :: ts))
          f := { f with blocks := f.blocks.pop.push { b with insts := b.insts.push (id, op) } }
  return f

/-! ### Modules -/

structure Module where
  funcs : Std.HashMap String (Except String Func) := {}
  symbols : Std.HashMap Nat String := {}
  callees : Array (Except String Callee) := #[]
  /-- Alignment and contents. -/
  data : Array (Nat × Array UInt8) := #[]
  /-- Size and alignment. -/
  bindings : Array (Nat × Nat) := #[]
  /-- `; run` and `; log` comments, with their lines. -/
  directives : Array (Nat × String) := #[]

def unquote (s : String) : String := (s.replace "\"" "")

def parseBytes (s : String) : Option (Array UInt8) := do
  let digits := (unquote s).drop 1 |>.toString.toList
  let rec go : List Char → Option (List UInt8)
    | a :: b :: rest => do return UInt8.ofNat (← parseNat ("0x" ++ String.ofList [a, b])) :: (← go rest)
    | [] => some []
    | _ => none
  return (← go digits).toArray

/-- The value that follows a word. -/
def after (word : String) (ts : List String) : Except String Nat :=
  match (ts.dropWhile (· ≠ word)).drop 1 with
  | n :: _ => parseNumber n
  | [] => .error s!"missing {word}"

def parseCallee (symbols : Std.HashMap Nat String) : List String → Except String Callee
  | "internal" :: name :: _ => .ok (.internal name)
  | "external" :: p :: rest => do
    let some symbol := symbols[← parseId "#p" p]? | throw s!"pointer {p}"
    return .external symbol (rest.contains "noUnwind")
  | "intrinsic" :: name :: _ => .ok (.intrinsic name)
  | kind :: _ => .error s!"callee {kind}"
  | [] => .error "callee"

def withoutComment (l : String) : String := (l.takeWhile (· ≠ ';')).toString

def parseModule (text : String) : Except String Module := do
  let mut m : Module := {}
  let mut current : Option (String × List String) := none
  let mut n := 0
  for line in text.splitOn "\n" do
    n := n + 1
    if let some (name, body) := current then
      if line.startsWith "}" then
        m := { m with funcs := m.funcs.insert name (parseBody body.reverse) }
        current := none
      else current := some (name, withoutComment line :: body)
    else if line.startsWith "; run " || line.startsWith "; log" then
      m := { m with directives := m.directives.push (n, line) }
    else match tokens (withoutComment line) with
      | "func" :: rest => match rest.find? (·.startsWith "@") with
        | some name => current := some (name, [])
        | none => throw s!"line {n}: function without a name"
      | "pointer" :: id :: "=" :: rest =>
        if let [_, "symbol", s] := rest then
          m := { m with symbols := m.symbols.insert (← parseId "#p" id) (unquote s) }
      | "callee" :: _ :: "=" :: rest => m := { m with callees := m.callees.push (parseCallee m.symbols rest) }
      | "data" :: _ :: rest =>
        let some bytes := rest.getLast?.bind parseBytes | throw s!"line {n}: data"
        m := { m with data := m.data.push (← after "align" rest, bytes) }
      | "binding" :: _ :: rest =>
        m := { m with bindings := m.bindings.push (← after "size" rest, ← after "align" rest) }
      | ["nir", "1.0"] | [] => pure ()
      | t :: _ => throw s!"line {n}: {t}"
  return m

/-! ## Execution -/

/-- The kinds of exception that the corpus tells apart. -/
inductive Exception where
  | arithmetic
  | runtimeError

/-- What does not return: an exception of the program, or an error, which ends the run. -/
inductive Exit where
  | throws (e : Exception)
  | error (why : String)

structure State where
  /-- The bytes of the live objects; `none` is a byte that was never written. -/
  memory : Std.HashMap Nat (Option UInt8) := {}
  next : Nat := 0x100000
  /-- Below lie the data objects, which cannot be written. -/
  dataEnd : Nat := 0
  data : Array Nat := #[]
  bindings : Array Nat := #[]
  log : Array Int := #[]
  budget : Nat := 10000000

abbrev Exec := ExceptT Exit (StateM State)

def fail (why : String) : Exec α := throw (.error why)

def lift : Except String α → Exec α
  | .ok a => pure a
  | .error why => fail why

/-- A new object, away from the others so that an access past its end hits nothing. -/
def allocate (size align : Nat) (bytes : Nat → Option UInt8) : Exec Nat := do
  let s ← get
  let base := (s.next + 64 + align - 1) / align * align
  let memory := (List.range size).foldl (fun m i => m.insert (base + i) (bytes i)) s.memory
  set { s with memory, next := base + size }
  return base

def release (base size : Nat) : Exec Unit :=
  modify fun s => { s with memory := (List.range size).foldl (fun m i => m.erase (base + i)) s.memory }

def readByte (address : Nat) : Exec UInt8 := do
  match (← get).memory[address]? with
  | some (some b) => return b
  | some none => fail "undefined: a read of memory that was never written"
  | none => fail "undefined: a read outside of an object"

def writeByte (address : Nat) (b : UInt8) : Exec Unit := do
  let s ← get
  unless s.memory.contains address do fail "undefined: a write outside of an object"
  if address < s.dataEnd then fail "undefined: a write to a data object"
  set { s with memory := s.memory.insert address (some b) }

/-- Little-endian. -/
def readBytes (address size : Nat) : Exec Nat :=
  (List.range size).foldlM (init := 0) fun acc i => return acc + (← readByte (address + i)).toNat * 256 ^ i

def writeBytes (address size : Nat) (v : Nat) : Exec Unit :=
  (List.range size).forM fun i => writeByte (address + i) (UInt8.ofNat (v / 256 ^ i % 256))

/-- What the harness allocates for a module: data objects, and zeroed buffers for the bindings. -/
def load (m : Module) : Exec Unit := do
  for (align, bytes) in m.data do
    let base ← allocate bytes.size align (bytes[·]?)
    modify fun s => { s with data := s.data.push base }
  modify fun s => { s with dataEnd := s.next }
  for (size, align) in m.bindings do
    let base ← allocate size align fun _ => some 0
    modify fun s => { s with bindings := s.bindings.push base }

abbrev Vals := Std.HashMap Nat Value

def Arg.get (env : Vals) : Arg → Exec Value
  | .const v => pure v
  | .temp id => match env[id]? with
    | some v => pure v
    | none => fail s!"%{id} has no value"

def getInt (env : Vals) (a : Arg) (w : Nat) : Exec (BitVec w) := do
  match ← a.get env with
  | ⟨.int v, x⟩ => if h : v = w then return h ▸ x else fail s!"an operand of type i{v}, expected i{w}"
  | v => fail s!"an operand of type {v.type.name}, expected i{w}"

def getAddress (env : Vals) (a : Arg) : Exec Nat := do
  match ← a.get env with
  | ⟨.ptr, x⟩ => return x.toNat
  | v => fail s!"an address of type {v.type.name}"

def cond (env : Vals) (c : Arg) : Exec Bool := return (← getInt env c 1) = 1#1

def floatOp (f : Format) (x y : BitVec f.width) : BinOp → Option (BitVec f.width)
  | .add => some (f.add x y)
  | .sub => some (f.sub x y)
  | .mul => some (f.mul x y)
  | .div _ => some (f.div x y)
  | .rem _ => some (f.rem x y)
  | _ => none

/-- `none`: the division throws, or would. -/
def binary (op : BinOp) : Value → Value → Exec (Option Value)
  | ⟨.int w, x⟩, ⟨.int v, y⟩ =>
    if h : v = w then return (op.eval x (h ▸ y)).map .int else fail s!"operands of types i{w} and i{v}"
  | ⟨.ptr, x⟩, ⟨.int 64, y⟩ => match op with
    | .add => return some ⟨.ptr, BitVec.add x y⟩
    | _ => fail "pointer arithmetic other than add"
  | ⟨.f32, x⟩, ⟨.f32, y⟩ => match floatOp f32 x y op with
    | some r => return some ⟨.f32, r⟩
    | none => fail "operation on floats"
  | ⟨.f64, x⟩, ⟨.f64, y⟩ => match floatOp f64 x y op with
    | some r => return some ⟨.f64, r⟩
    | none => fail "operation on floats"
  | a, b => fail s!"operands of types {a.type.name} and {b.type.name}"

/-- With a NaN, only `ne` holds. -/
def Pred.ofOrdering (p : Pred) : Option Ordering → Bool
  | none => p = .ne
  | some o => match p with
    | .eq => o = .eq | .ne => o ≠ .eq
    | .lt => o = .lt | .le => o ≠ .gt
    | .gt => o = .gt | .ge => o ≠ .lt

def compare (p : Pred) (unsigned : Bool) : Value → Value → Exec Bool
  | ⟨.int w, x⟩, ⟨.int v, y⟩ =>
    if h : v = w then return p.eval unsigned x (h ▸ y) else fail s!"operands of types i{w} and i{v}"
  | ⟨.ptr, x⟩, ⟨.ptr, y⟩ => return p.eval true x y
  | ⟨.f32, x⟩, ⟨.f32, y⟩ => return Pred.ofOrdering p (Nir.f32.compare x y)
  | ⟨.f64, x⟩, ⟨.f64, y⟩ => return Pred.ofOrdering p (Nir.f64.compare x y)
  | a, b => fail s!"operands of types {a.type.name} and {b.type.name}"

def castValue (k : CastKind) (v : Value) (to : Ty) : Exec Value :=
  match k, v, to with
  | .sext, ⟨.int v, x⟩, .int w => if v < w then return .int (x.signExtend w) else fail "sext"
  | .zext, ⟨.int v, x⟩, .int w => if v < w then return .int (x.zeroExtend w) else fail "zext"
  | .trunc, ⟨.int v, x⟩, .int w => if w < v then return .int (x.truncate w) else fail "trunc"
  | .intToFloat u, ⟨.int _, x⟩, .f32 => return ⟨.f32, Nir.f32.ofInt (if u then x.toNat else x.toInt)⟩
  | .intToFloat u, ⟨.int _, x⟩, .f64 => return ⟨.f64, Nir.f64.ofInt (if u then x.toNat else x.toInt)⟩
  | .floatToInt u, ⟨.f32, x⟩, .int w => return .int (Nir.f32.toInteger x u w)
  | .floatToInt u, ⟨.f64, x⟩, .int w => return .int (Nir.f64.toInteger x u w)
  | .resize, ⟨.f32, x⟩, .f64 => return ⟨.f64, Nir.f32.convert Nir.f64 x⟩
  | .resize, ⟨.f64, x⟩, .f32 => return ⟨.f32, Nir.f64.convert Nir.f32 x⟩
  | .bitcast, ⟨a, x⟩, b =>
    if h : a.width = b.width then return ⟨b, h ▸ x⟩ else fail "bitcast between types of different sizes"
  | .pointer, ⟨.ptr, x⟩, .int 64 => return .int (w := 64) x
  | .pointer, ⟨.int 64, x⟩, .ptr => return ⟨.ptr, x⟩
  | _, v, to => fail s!"cast from {v.type.name} to {to.name}"

/-- Code addresses, for `funcaddr`: one per callee entry. They are no objects. -/
def codeAddress (callee : Nat) : Nat := 0x1000 + 16 * callee

def checkAligned (address align : Nat) : Exec Unit :=
  unless address % align = 0 do fail "undefined: an access below the stated alignment"

/-- Binds block parameters; all arguments are read before (parallel assignment). -/
def bind (env : Vals) (b : Block) (args : List Value) : Exec Vals := do
  unless b.params.length = args.length do fail "wrong number of arguments"
  (b.params.zip args).foldlM (init := env) fun env ((id, t), v) =>
    if v.type = t then pure (env.insert id v)
    else fail s!"argument %{id} of type {v.type.name}, expected {t.name}"

inductive Step where
  | next (v : Option Value)
  | jump (t : Target)
  | unwind (e : Exception) (to : Unwind)
  | done (v : Option Value)
deriving Nonempty

mutual

/-- Calls a function of the module. Its stack slots live until it returns or unwinds. -/
partial def invoke (m : Module) (name : String) (args : List Value) : Exec (Option Value) := do
  let some f := m.funcs[name]? | fail s!"no function {name}"
  let f ← lift f
  let some entry := f.blocks[0]? | fail "no entry block"
  let slots ← f.slots.mapM fun (size, align) => allocate size align fun _ => none
  let result ← (some <$> runBlock m f slots none entry 0 (← bind {} entry args) |> observe)
  for ((size, _), base) in f.slots.zip slots do release base size
  match result with
  | .ok (some v) => return v
  | .ok none => fail "no result"
  | .error e => throw (.throws e)
where
  /-- The exceptions of the program as values; errors pass. -/
  observe {α : Type} (x : Exec α) : Exec (Except Exception α) :=
    tryCatch (.ok <$> x) fun
      | .throws e => return .error e
      | e => throw e

/-- `current`: the exception that a landing pad handles. -/
partial def runBlock (m : Module) (f : Func) (slots : Array Nat) (current : Option Exception) (b : Block) (pc : Nat)
    (env : Vals) : Exec (Option Value) := do
  let s ← get
  if s.budget = 0 then fail "out of instruction budget"
  set { s with budget := s.budget - 1 }
  let some (id, op) := b.insts[pc]? | fail "a block without terminator"
  match ← step m slots current env op with
  | .done v => return v
  | .next v => match id, v with
    | some id, some v => runBlock m f slots current b (pc + 1) (env.insert id v)
    | none, none => runBlock m f slots current b (pc + 1) env
    | _, _ => fail "a result without a name, or a name without a result"
  | .jump t => enter t.block (← t.args.mapM (Arg.get env)) current
  | .unwind e .caller => throw (.throws e)
  | .unwind e (.pad p) => enter p [] (some e)
  | .unwind _ .none => fail "undefined: an instruction throws that promised not to"
where
  enter (block : Nat) (args : List Value) (current : Option Exception) : Exec (Option Value) := do
    let some target := f.blocks[block]? | fail s!"no block ^b{block}"
    runBlock m f slots current target 0 (← bind env target args)

partial def step (m : Module) (slots : Array Nat) (current : Option Exception) (env : Vals) : Op → Exec Step
  | .bin op checked a b unwind => do
    match ← binary op (← a.get env) (← b.get env) with
    | some r => return .next r
    | none => if checked then return .unwind .arithmetic unwind else fail "undefined: an unchecked division that throws"
  | .not a => do match ← a.get env with
    | ⟨.int _, x⟩ => return .next (some (.int (~~~x)))
    | v => fail s!"not on {v.type.name}"
  | .fneg a => do match ← a.get env with
    | ⟨.f32, x⟩ => return .next (some ⟨.f32, Nir.f32.neg x⟩)
    | ⟨.f64, x⟩ => return .next (some ⟨.f64, Nir.f64.neg x⟩)
    | v => fail s!"fneg on {v.type.name}"
  | .cmp p u a b => do return .next (some (.int (BitVec.ofBool (← compare p u (← a.get env) (← b.get env)))))
  | .select c a b => do
    let x ← a.get env
    let y ← b.get env
    unless x.type = y.type do fail "select of different types"
    return .next (if ← cond env c then x else y)
  | .cast k a to => do return .next (← castValue k (← a.get env) to)
  | .load a t align => do
    let address ← getAddress env a
    checkAligned address align
    let v ← readBytes address t.size
    if t = .int 1 && v > 1 then fail "undefined: a bool that is neither 0 nor 1"
    return .next (some ⟨t, BitVec.ofNat _ v⟩)
  | .store a v align => do
    let address ← getAddress env a
    let v ← v.get env
    checkAligned address (align.getD v.type.size)
    writeBytes address v.type.size v.bits.toNat
    return .next none
  | .alloca n => address slots n
  | .dataAddr n => do address (← get).data n
  | .bindAddr n => do address (← get).bindings n
  | .null => return .next (some (.pointer 0))
  | .funcaddr c => return .next (some (.pointer (codeAddress c)))
  | .call c args unwind => do
    let args ← args.mapM (Arg.get env)
    result unwind (callee m c args)
  | .callIndirect a args unwind => do
    let address ← getAddress env a
    let args ← args.mapM (Arg.get env)
    result unwind (callAddress m address args)
  | .br t => return .jump t
  | .condbr c t f => do return .jump (if ← cond env c then t else f)
  | .ret none => return .done none
  | .ret (some a) => do return .done (some (← a.get env))
  | .resume => match current with
    | some e => return .unwind e .caller
    | none => fail "resume outside of a landing pad"
where
  address (objects : Array Nat) (n : Nat) : Exec Step := match objects[n]? with
    | some base => return .next (some (.pointer base))
    | none => fail s!"no object {n}"
  result (unwind : Unwind) (call : Exec (Option Value)) : Exec Step :=
    tryCatch (.next <$> call) fun
      | .throws e => return .unwind e unwind
      | e => throw e

partial def callAddress (m : Module) (address : Nat) (args : List Value) : Exec (Option Value) := do
  unless 0x1000 ≤ address ∧ address % 16 = 0 do fail "a call of an address that is no function"
  callee m ((address - 0x1000) / 16) args

partial def callee (m : Module) (index : Nat) (args : List Value) : Exec (Option Value) := do
  let some c := m.callees[index]? | fail s!"no callee #c{index}"
  match ← lift c with
  | .internal name => invoke m name args
  | .external symbol noUnwind =>
    tryCatch (host m symbol args) fun
      | .throws e =>
        if noUnwind then fail s!"undefined: {symbol} throws, but is declared noUnwind" else throw (.throws e)
      | e => throw e
  | .intrinsic name => intrinsic name args

/-- The host functions of `tools/nir-run/main.cpp`. -/
partial def host (m : Module) (symbol : String) (args : List Value) : Exec (Option Value) :=
  match symbol, args with
  | "rt_add", [⟨.int 64, a⟩, ⟨.int 64, b⟩] => return some (.int (w := 64) (BitVec.add a b))
  | "rt_add32", [⟨.int 32, a⟩, ⟨.int 32, b⟩] => return some (.int (w := 32) (BitVec.add a b))
  | "rt_mulf", [⟨.f64, a⟩, ⟨.f64, b⟩] => return some ⟨.f64, Nir.f64.mul a b⟩
  | "rt_double", [⟨.int 64, a⟩] => return some (.int (w := 64) (BitVec.add a a))
  | "rt_narrow", [⟨.int 8, a⟩] => return some (.int (w := 8) (BitVec.add a 1#8))
  | "rt_log", [⟨.int 64, a⟩] => do log a.toInt; return none
  | "rt_throw", [⟨.int 64, a⟩] => do
    if a.toInt = 0 then return none
    log (-a.toInt)
    throw (.throws .runtimeError)
  | "rt_destroy", [⟨.ptr, a⟩] => do log (BitVec.ofNat 64 (← readBytes a.toNat 8)).toInt; return none
  | "rt_callback", [⟨.ptr, f⟩, v] => callAddress m f.toNat [v]
  | _, _ => fail s!"host function {symbol}"
where
  log (v : Int) : Exec Unit := modify fun s => { s with log := s.log.push v }

partial def intrinsic (name : String) (args : List Value) : Exec (Option Value) :=
  match name, args with
  | "core.memmove", [⟨.ptr, to⟩, ⟨.ptr, from'⟩, ⟨.int 64, n⟩] => do
    let bytes ← (List.range n.toNat).mapM fun i => readByte (from'.toNat + i)
    (bytes.zipIdx).forM fun (b, i) => writeByte (to.toNat + i) b
    return some ⟨.ptr, to⟩
  | "core.memset", [⟨.ptr, to⟩, ⟨.int 32, v⟩, ⟨.int 64, n⟩] => do
    (List.range n.toNat).forM fun i => writeByte (to.toNat + i) (UInt8.ofNat (v.toNat % 256))
    return some ⟨.ptr, to⟩
  | _, _ => fail s!"intrinsic {name}"

end

/-! ## Support -/

/-- Why a function cannot be run: something in it, or in what it calls, is unsupported. -/
partial def unsupported? (m : Module) (name : String) : Option String := (go name).run' {}
where
  go (name : String) : StateM (Std.HashMap String Unit) (Option String) := do
    if (← get).contains name then return none
    modify (·.insert name ())
    match m.funcs[name]? with
    | none => return some s!"no function {name}"
    | some (.error why) => return some why
    | some (.ok f) =>
      for b in f.blocks do
        for (_, op) in b.insts do
          let c? := match op with | .call c .. | .funcaddr c => some c | _ => none
          if let some c := c? then
            match m.callees[c]? with
            | some (.ok (.internal n)) => if let some why ← go n then return some why
            | some (.error why) => return some why
            | _ => pure ()
      return none

end Nir.Interp
