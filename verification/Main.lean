import Nir.Interp
/-!
`nircheck FILE...`: runs the `; run @name(args) = result` and `; run @name(args) throws ArithmeticException` directives
of NIR corpus files (`tools/nir-run/main.cpp` defines them) with the semantics of this library.

Functions outside the integer subset are reported as skipped, with the reason. The exit status is 1 if a directive fails
or if none ran. Without files it runs `../nautilus/test/data/nir-run`.
-/
open Nir.Interp

structure Module where
  funcs : Std.HashMap String (Except String Func) := {}
  directives : Array (Nat × String) := #[]

def withoutComment (l : String) : String := (l.takeWhile (· ≠ ';')).toString

def readModule (text : String) : Module := Id.run do
  let mut m : Module := {}
  let mut current : Option (String × List String) := none
  let mut n := 0
  for line in text.splitOn "\n" do
    n := n + 1
    match current with
    | some (name, body) =>
      if line.startsWith "}" then
        m := { m with funcs := m.funcs.insert name (parseBody body.reverse) }
        current := none
      else current := some (name, withoutComment line :: body)
    | none =>
      if line.startsWith "func " then
        match (tokens line).find? (·.startsWith "@") with
        | some name => current := some (name, [])
        | none => pure ()
      else if line.startsWith "; run " then m := { m with directives := m.directives.push (n, line) }
  return m

inductive Verdict where
  | pass
  | skip (why : String)
  | fail (why : String)

def checkDirective (m : Module) (line : String) : Verdict :=
  match tokens line with
  | ";" :: "run" :: name :: "(" :: rest =>
    match m.funcs[name]? with
    | none => .fail s!"no function {name}"
    | some (.error why) => .skip why
    | some (.ok f) =>
      let argText := (rest.takeWhile (· ≠ ")")).filter (· ≠ ",")
      let expected := (rest.dropWhile (· ≠ ")")).drop 1
      let result : Except String Result := do
        let widths := (f[0]?.map (·.params.map (·.2))).getD []
        unless widths.length = argText.length do throw "wrong number of arguments"
        run f (← (argText.zip widths).mapM fun (a, w) => parseLit a w)
      match result, expected with
      | .error e, _ => .fail e
      | .ok .throws, ["throws", "ArithmeticException"] => .pass
      | .ok (.value (some v)), ["=", e] =>
        match parseLit e v.width with
        | .ok x => if x.bits.toNat = v.bits.toNat then .pass else .fail s!"got {v.show}"
        | .error why => .fail why
      | .ok (.value none), ["=", "0"] => .pass
      | .ok .throws, _ => .fail "it throws"
      | .ok .undefined, _ => .fail "undefined: an unchecked division with an unsafe divisor"
      | .ok (.value v), _ => .fail s!"got {(v.map Value.show).getD "nothing"}"
  | _ => .fail "malformed directive"

def corpus : IO (List String) := do
  let entries ← System.FilePath.readDir "../nautilus/test/data/nir-run"
  let files := entries.toList.filter (·.path.extension = some "nir") |>.map (·.path.toString)
  return files.mergeSort

def main (args : List String) : IO UInt32 := do
  let files ← if args.isEmpty then corpus else pure args
  let mut passed := 0
  let mut failed := 0
  let mut skipped := 0
  let mut reasons : Std.HashMap String Nat := {}
  for file in files do
    let m := readModule (← IO.FS.readFile file)
    for (n, line) in m.directives do
      match checkDirective m line with
      | .pass => passed := passed + 1
      | .skip why =>
        skipped := skipped + 1
        reasons := reasons.insert why (reasons.getD why 0 + 1)
      | .fail why =>
        failed := failed + 1
        IO.eprintln s!"{file}:{n}: {why}\n  {line}"
  for (why, n) in reasons.toList.mergeSort (fun a b => a.2 ≥ b.2) do
    IO.println s!"skipped {n}: {why}"
  IO.println s!"{passed} passed, {failed} failed, {skipped} skipped"
  return if failed > 0 || passed = 0 then 1 else 0
