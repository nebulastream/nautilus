import Nir.Interp
import Nir.Vectors
/-!
`nircheck FILE...`: runs the directives of NIR corpus files (`tools/nir-run/main.cpp` defines them) with the semantics
of this library: `; run @name(args) = result`, `; run @name(args) throws KIND` and `; log values`.

Functions that the interpreter does not support are reported as skipped, with the reason. The exit status is 1 if a
directive fails or if none ran. Without arguments it runs `../nautilus/test/data/nir-run` and checks that the vectors of
`Nir/Vectors.lean` in `../nautilus/test/data` are current; `nircheck --write` writes them.
-/
open Nir.Interp

def dataDir : System.FilePath := "../nautilus/test/data"

inductive Verdict where
  | pass
  | skip (why : String)
  | fail (why : String)

def argument (text : String) (t : Ty) : Exec Value :=
  if text = "buf" && t = .ptr then return .pointer (← allocate 256 16 fun _ => some 0) else lift (parseLit text t)

/-- Runs one directive. The memory of the module, its bindings above all, carries over to the next. -/
def checkDirective (m : Module) (line : String) (log : Option String) : StateM State Verdict := do
  match tokens line with
  | ";" :: "run" :: name :: "(" :: rest =>
    if let some why := unsupported? m name then return .skip why
    let some (.ok f) := m.funcs[name]? | return .fail s!"no function {name}"
    let argText := (rest.takeWhile (· ≠ ")")).filter (· ≠ ",")
    let expected := (rest.dropWhile (· ≠ ")")).drop 1
    let types := (f.blocks[0]?.map (·.params.map (·.2))).getD []
    if types.length ≠ argText.length then return .fail "wrong number of arguments"
    modify fun s => { s with log := #[], budget := ({} : State).budget }
    let result ← (do invoke m name (← (argText.zip types).mapM fun (a, t) => argument a t) : Exec _).run
    let verdict : Verdict := match result, expected with
      | .error (.error why), _ => .fail why
      | .error (.throws e), ["throws", kind] =>
        let actual := match e with | .arithmetic => "ArithmeticException" | .runtimeError => "runtime_error"
        if kind = "any" || kind = actual then .pass else .fail "it throws another exception"
      | .error (.throws _), _ => .fail "it throws"
      | .ok (some v), ["=", e] =>
        match parseLit e v.type with
        | .ok x => if x.same v then .pass else .fail s!"got {v.show}"
        | .error why => .fail why
      | .ok none, ["=", "0"] => .pass
      | .ok v, _ => .fail s!"got {(v.map Value.show).getD "nothing"}"
    let actual := (← get).log.toList
    match verdict, log with
    | .pass, some log =>
      let wanted := (tokens log).drop 2 |>.filter (· ≠ ",")
      return if wanted.mapM String.toInt? = some actual then .pass else .fail s!"logged {actual}, expected {wanted}"
    | v, _ => return v
  | _ => return .fail "malformed directive"

structure Totals where
  passed : Nat := 0
  failed : Nat := 0
  skipped : Std.HashMap String Nat := {}

def checkFile (file : String) (totals : Totals) : IO Totals := do
  let mut t := totals
  match parseModule (← IO.FS.readFile file) with
  | .error why =>
    IO.eprintln s!"{file}: {why}"
    return { t with failed := t.failed + 1 }
  | .ok m =>
    let (_, start) := (load m).run {} |>.run
    let mut state := start
    for ((n, line), i) in m.directives.toList.zipIdx do
      if line.startsWith "; log" then continue
      let log := match m.directives[i + 1]? with
        | some (_, l) => if l.startsWith "; log" then some l else none
        | none => none
      let (verdict, after) := (checkDirective m line log).run state |>.run
      state := after
      match verdict with
      | .pass => t := { t with passed := t.passed + 1 }
      | .skip why => t := { t with skipped := t.skipped.insert why (t.skipped.getD why 0 + 1) }
      | .fail why =>
        t := { t with failed := t.failed + 1 }
        IO.eprintln s!"{file}:{n}: {why}\n  {line}"
    return t

def corpus : IO (List String) := do
  let entries ← (dataDir / "nir-run").readDir
  let files := entries.toList.filter (·.path.extension = some "nir") |>.map (·.path.toString)
  return files.mergeSort

def writeVectors : IO UInt32 := do
  for (path, content) in Nir.Vectors.files do
    IO.FS.writeFile (dataDir / path) content
    IO.println s!"wrote {dataDir / path}"
  return 0

def staleVectors : IO Nat := do
  let mut stale := 0
  for (path, content) in Nir.Vectors.files do
    let file := dataDir / path
    let current := (← file.pathExists) && (← IO.FS.readFile file) = content
    if !current then
      IO.eprintln s!"{file} is not what Nir/Vectors.lean computes: run `lake exe nircheck --write`"
      stale := stale + 1
  return stale

def main (args : List String) : IO UInt32 := do
  if args = ["--write"] then return ← writeVectors
  let stale ← if args.isEmpty then staleVectors else pure 0
  let mut t : Totals := {}
  for file in ← (if args.isEmpty then corpus else pure args) do
    t ← checkFile file t
  let skipped := t.skipped.toList.foldl (· + ·.2) 0
  for (why, n) in t.skipped.toList.mergeSort (fun a b => a.2 ≥ b.2) do
    IO.println s!"skipped {n}: {why}"
  IO.println s!"{t.passed} passed, {t.failed} failed, {skipped} skipped"
  return if t.failed > 0 || stale > 0 || t.passed = 0 then 1 else 0
