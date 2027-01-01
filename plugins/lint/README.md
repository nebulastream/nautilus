# Nautilus lint plugin

clang-tidy checks that find C++ code that Nautilus traces wrongly or inefficiently. Each check comes from a bug or a trace
explosion found in code that uses Nautilus. In each case the compiled code was wrong or much larger, while the interpreter was correct.

Nautilus identifies a traced operation by its *snapshot*: the return addresses on the stack, the `static_val` values and the set
of live traced values. When a second path reaches an operation with a snapshot that tracing has already seen, it merges the
paths and assumes they continue the same way. Each check finds a pattern that breaks this assumption.

## Checks

| Check | Finds | Effect | Fix |
| --- | --- | --- | --- |
| `nautilus-jump-over-traced-destructor` | `break`, `return` or `goto` that leaves a scope with a local whose destructor traces an operation (a `val` of a class type, a class that holds one, or a destructor that calls `invoke`), decided by a traced condition | wrong results: clang emits one destructor call for the jump and the normal end of the scope; tracing merges both paths there and loses one continuation (e.g. the loop back edge) | put the exit into the loop condition, or end the scope before the jump |
| `nautilus-loop-without-static-iteration` | a loop with a plain C++ condition (unrolled while tracing) whose body traces operations, without `static_iterable` or a `static_val` counter | "Invalid trace" errors, or a silently wrong merge, when two iterations end up with the same snapshot | iterate with `static_iterable` or a `static_val` counter |
| `nautilus-traced-branch-returns` | a function that returns different traced values from paths chosen by a traced condition | trace explosion: the paths keep different values alive, never merge again, and everything after the call is traced once per path (2^N for N calls) | assign one variable on every path and return it once |
| `nautilus-traced-branch-tail-collision` | two paths of a traced condition end in the same traced operation (after inlining) with different arguments that exist before the branch, also any two paths of an `if` / `else if` / `else` chain ([#487](https://github.com/nebulastream/nautilus/issues/487)) | wrong results at host `-O1` and higher: the compiler merges the two calls into one call site, and tracing runs one path's arguments on both | choose the arguments first and call once, pass by value, or call separate functions |
| `nautilus-noreturn-in-traced-branch` | a call of a `[[noreturn]]` function (`abort`, `exit`, `std::terminate`, the failure handler of `assert`) or a `throw` on one path of a traced condition, also inside a standard library function called with `val`s (e.g. the `!(hi < lo)` assertion of `std::clamp` with `_GLIBCXX_ASSERTIONS`) | the program aborts or throws while the function is traced, whatever the data: tracing follows both paths of the condition, also one that cannot happen at run time | call or throw inside `nautilus::invoke`, which runs when the compiled code runs; call a standard library function on plain values inside `nautilus::invoke` |
| `nautilus-untraced-state-in-traced-branch` | plain C++ state (a `bool`, number, `enum`, pointer or reference, container, `std::function`, or a class that holds one next to `val`s, e.g. a value with a plain null flag) that depends on a traced condition and is read after a traced operation, or outlives the function (a member, a reference parameter, a captured variable); also plain state or a `static_val` that an arm or body of `If`, `While`, `For` or `ForEach` changes and that is read behind it | wrong results at every host optimization level: the paths reach the next traced operation with the same snapshot, tracing merges them there and uses the state of the path traced first | read the state before the next traced operation (e.g. `flag = true; break;` and test it right after the loop), or keep it in a `val` or a `static_val`; with an explicit construct, only a `val` is right |

A condition is *traced* when its value is a `val` or holds one, or when it comes from a Nautilus function that converts a traced
value to `bool` (e.g. `*ptr == x` on a `val<T&>`). A plain C++ condition is decided while tracing, so each trace contains only one
of its paths: the checks ignore it.

`nautilus-traced-branch-tail-collision` reports a pair only when the differing traced arguments exist before the branch. A value
computed in the branch, or a variable declared in it, is a new value on each path, so tracing does not merge the paths. A
differing plain argument counts unless it is a constant (a number or a literal becomes a new traced constant on each path);
function pointers, closures and `std::function` objects count.

`nautilus-noreturn-in-traced-branch` reports a call or throw only when the traced condition is the innermost branch around
it: inside a branch on a plain C++ condition, plain data decides, also when the function runs directly. A call that a
macro expands to (`assert`) is reported where the macro is used. Which assertions exist depends on the build (`NDEBUG`,
`_GLIBCXX_ASSERTIONS`), and the check sees what the build compiles.

`nautilus-untraced-state-in-traced-branch` finds where plain state starts to depend on a traced condition:

- a write inside a part of a traced branch (then, else, loop body, arm of `?:`) to state declared outside it: an
  assignment, an increment, a modifier of a standard library class (`push_back`, `insert`, `reset`), a member function
  that writes a plain member, a call of a lambda that writes a variable it captures by reference;
- a conversion of a traced condition into plain C++: `bool c(x > y)`, `static_cast<bool>(x > y)`,
  `int k = x > y ? 1 : 2`, a helper that returns such state, a reference chosen by a traced condition
  (`const val<T>& m = std::min(a, b)`);
- a copy of such state (`bool copy = flag;`, a lambda that captures it).

From there it follows every path of the control flow graph. Traced operations inside the part of the branch that wrote
the state cannot meet the other path and do not count, nor do constants and copies of vals. The state is reported when
it is read after a traced operation, also when it is passed to a call that traces an operation first (the overloaded
`operator&&` evaluates its right operand before it reads a `bool` operand). One finding per variable. A plain operand of
the operation that the paths merge at is fine (`x + k`, `p[k]`, `*out = k`, `invoke(f, x, k)`): a literal is a part of the
operation, and each path keeps its own.

The explicit constructs have a rule of their own, because tracing runs each arm and body once and records the code behind
it once:

```cpp
bool large = false;
If(x > 5, [&] { large = true; });  // reported
return large ? a : b;              // compiled: always a
```

- State that an arm of `If` or a body of `While`, `For` or `ForEach` writes is reported when it is read behind the
  construct, by a later arm, or by the next iteration. No traced operation has to come first, and a `static_val` is
  reported like plain state.
- State that is written before it is read in the same arm or iteration is fine.
- A `region()` is different: every path runs its body. Only a write in a traced branch inside it is reported, for a
  `static_val`, too. `StaticFor` and `StaticForEach` are like plain C++ loops.
- A write is reported once, in the function or lambda that contains the innermost construct around it.

## How the checks were validated

- **Trace-time aborts:** every case of `test/real-headers/noreturn-in-traced-branch.cpp` ran directly and compiled with the
  mlir backend, with valid data. Every reported case aborted, threw or exited while it was traced; direct execution was
  correct. Every case without a finding was correct in both modes. The tracer of this version gives no `NAUT-`
  diagnostic for them.
- **Standalone programs** against Nautilus `bee5f272` with clang 22, at host `-O0` and `-O2`, with the `mlir` and `asmjit`
  backends. Every pattern the checks report gave wrong compiled results or an exploding trace there. Every variant they accept
  was correct. `test/real-headers/` keeps these cases, with a comment on how each one behaved.
- **Differential tests** (branch `claude/bool-semantics-difftest`, `tools/bool-difftest`, `lint-eval.py`): 207 cases,
  each run as plain C++, directly with `val` and compiled by every backend at host `-O0` and `-O2`.
  `untraced-state-in-traced-branch` reports 97 of the 101 cases with wrong compiled results. Not reported: a write
  through a pointer, and three cases that only fail with `ENABLE_SHORT_CIRCUIT_BOOL`. In a build with that option the
  check reports two of the three; it misses a temporary bool inside one expression (`(x || y) == z`). Of the 106 correct
  cases it reports 34: 24 are correct only because one path keeps a different live `val`, 6 write the same plain state
  on both paths, 4 are imprecisions of the analysis. On this version, `NAUT-T006` (`tracing.checkOperands`) stops 47
  of the wrong cases while tracing, when the merged path uses other operands; 58 hand-written cases still compile
  wrongly without a diagnostic, because the stale state changes which operations follow. The check reports 57 of them.
- **Explicit constructs:** the cases at the end of `test/real-headers/untraced-state-in-traced-branch.cpp`, compiled with
  the `asmjit` backend. The six that the check reports give wrong results without a diagnostic by default, and
  `tracing.checkPaths=true` rejects all of them. The three without a finding are correct.
- **Real bugs in a project that uses Nautilus:** the join probe that led to #487, a comparator with the same shape, and a
  `break` out of a scope with an owned buffer. The checks report all three.
- **Trace size in a project that uses Nautilus:** an absolute-value function with six calls in one expression traced 3594
  blocks. With one returned value it traced 219. Six more functions behaved the same.

## Building and using

Configure with `-DENABLE_LINT_PLUGIN=ON`. The plugin needs clang and its clang-tidy development files for the same version
(`libclang-<version>-dev`). It looks for them under `NAUTILUS_CLANG_DEV_PREFIX`, which defaults to the LLVM installation of the
compiler. It builds two libraries:

- `libNautilusClangPlugin.so`, loaded by clang while compiling. `nautilus_lint(<target>)` (in `cmake/NautilusLint.cmake`, installed
  with Nautilus) adds it to a target. The findings appear as compiler warnings, and the compile time grows by about 0.5 %. The
  plugin only loads into the clang it was built against.
- `libNautilusTidy.so`, loaded by clang-tidy:
  `clang-tidy --load=<build>/lib/libNautilusTidy.so --checks='-*,nautilus-*' -p <build> <file>`

## Tests

`nautilus-lint-tests` (Catch2, `test/LintTest.cpp`) runs two groups of case files. Each case file is named after its check and
marks every line that must produce a warning with `// WARN`:

- `test/cases/`: self-contained cases with small stand-ins for the Nautilus types.
- `test/real-headers/`: the measured cases against the real Nautilus headers. They are compiled as the object library
  `nautilus-lint-real-header-cases`, and the test takes their compile commands from the compilation database.

Every file runs through the clang-tidy library in the test process and through clang with the compiler plugin. Both must report
exactly the marked lines, and a case file that does not compile fails the test.

## Limits

- The checks decide from types and syntax. They cannot see runtime state. For example, an object that may own or borrow a
  resource is reported as if it owned it.
- `traced-branch-returns` cannot see how callers use the result. A result consumed right after the call merges again; the fix
  is harmless there.
- `traced-branch-tail-collision` cannot know what the compiler inlines. It assumes that a function with a visible body and without
  `noinline` can be inlined. Assignments at the end of both paths are not reported, because none of the measured cases went wrong.
- `loop-without-static-iteration` cannot know whether a function is ever traced. Helpers that run directly are reported too.
- `untraced-state-in-traced-branch` cannot see the live traced values. A path that also keeps a different `val` alive
  (e.g. engaging a `std::optional<val>`) has a different snapshot and is correct, but is reported: a `reset()` or the end
  of a scope before the traced operation brings the error back. It cannot see that both paths write the same plain
  state either (e.g. a plain flag that every path sets to the same value).
- `untraced-state-in-traced-branch` does not see that an arm undoes what it did (`push_back` and `pop_back` in one arm),
  nor that a write behind `Break()`, `Continue()` or `Return()` is never run. Both are reported.
- `untraced-state-in-traced-branch` does not follow writes through pointers. A member function defined in another
  translation unit is assumed not to change plain members, because such functions mostly change traced memory. A setter
  of a plain member that is defined in another translation unit is therefore not seen.
- clangd does not load compiler plugins.
