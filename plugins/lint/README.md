# Nautilus lint plugin

clang-tidy checks that find C++ code that Nautilus traces wrongly or inefficiently. Each check comes from a bug or a trace
explosion found in NebulaStream. In each case the compiled code was wrong or much larger, while the interpreter was correct.

Nautilus identifies a traced operation by its *snapshot*: the return addresses on the stack, the `static_val` values and the set
of live traced values. When a second path reaches an operation with a snapshot that tracing has already seen, it merges the
paths and assumes they continue the same way. Each check finds a pattern that breaks this assumption.

## Checks

| Check | Finds | Effect | Fix |
| --- | --- | --- | --- |
| `nautilus-jump-over-traced-destructor` | `break`, `return` or `goto` that leaves a scope with a local whose destructor traces an operation (a `val` of a class type, a class that holds one, or a destructor that calls `invoke`), decided by a traced condition | wrong results: clang emits one destructor call for the jump and the normal end of the scope; tracing merges both paths there and loses one continuation (e.g. the loop back edge) | put the exit into the loop condition, or end the scope before the jump |
| `nautilus-loop-without-static-iteration` | a loop with a plain C++ condition (unrolled while tracing) whose body traces operations, without `static_iterable` or a `static_val` counter | "Invalid trace" errors, or a silently wrong merge, when two iterations end up with the same snapshot | iterate with `static_iterable` or a `static_val` counter |
| `nautilus-traced-branch-returns` | a function that returns different traced values from paths chosen by a traced condition | trace explosion: the paths keep different values alive, never merge again, and everything after the call is traced once per path (2^N for N calls) | assign one variable on every path and return it once |
| `nautilus-traced-branch-tail-collision` | two paths of a traced condition end in the same traced operation (after inlining) with different arguments that exist before the branch, also any two paths of an `if` / `else if` / `else` chain ([#487](https://github.com/nebulastream/nautilus/issues/487)) | wrong results at host `-O1` and higher: the compiler merges the two calls into one call site, and tracing runs one path's arguments on both | compile with [`nautilus_keep_call_sites`](../callsites/README.md), or choose the arguments first and call once, pass by value, or call separate functions |
| `nautilus-noreturn-in-traced-branch` | a call of a `[[noreturn]]` function (`abort`, `exit`, `std::terminate`, the failure handler of `assert`) or a `throw` on one path of a traced condition, also inside a standard library function called with `val`s (e.g. the `!(hi < lo)` assertion of `std::clamp` with `_GLIBCXX_ASSERTIONS`) | the program aborts or throws while the function is traced, whatever the data: tracing follows both paths of the condition, also one that cannot happen at run time | call or throw inside `nautilus::invoke`, which runs when the compiled code runs; call a standard library function on plain values inside `nautilus::invoke` |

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

## How the checks were validated

- **Trace-time aborts:** every case of `test/real-headers/noreturn-in-traced-branch.cpp` ran directly and compiled with the
  mlir backend, with valid data. Every reported case aborted, threw or exited while it was traced; direct execution was
  correct. Every case without a finding was correct in both modes. The tracer of this version gives no `NAUT-`
  diagnostic for them.
- **Standalone programs** against Nautilus `bee5f272` with clang 22, at host `-O0` and `-O2`, with the `mlir` and `asmjit`
  backends. Every pattern the checks report gave wrong compiled results or an exploding trace there. Every variant they accept
  was correct. `test/real-headers/` keeps these cases, with a comment on how each one behaved.
- **Real bugs in NebulaStream:** the NLJ probe that led to #487, the B-tree comparator with the same shape, and a `break` with an
  owned buffer in the hash join null-fill. The checks report all three.
- **Trace size in NebulaStream:** `ABS` with six calls in one projection traced 3594 blocks; with one returned value it traced 219.
  Six more functions behaved the same.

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
- clangd does not load compiler plugins.
