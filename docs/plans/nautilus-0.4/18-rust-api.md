# Component: Rust API

Part of the [Nautilus 0.4 design](README.md) · Proposed, not started · Builds on the [C API](09-c-api.md) (M5.8)

## 1. Purpose

A Rust crate in which a user writes functions with `Val<T>`, as in C++ with `val<T>`, and compiles them with the
engine.

- **It is a plugin.** Everything is in `plugins/rust/`, behind `ENABLE_RUST_PLUGIN` (off by default). No source file
  of the core refers to it.
- **It uses the C API only** (`nautilus/c/*.h`, linked as `libnautilus-c`). No C++ header, no `cxx`, and no symbol
  besides `nautilus_*`. What the C API lacks is added to the C API, where other bindings profit as well (§8).
- **It is safe Rust.** A program without `unsafe` cannot cause undefined behavior, neither when it builds a function
  nor when it calls it (§5).
- **It reads like the C++ API,** except where Rust has a better idiom or cannot express the C++ one (§3, §4).

Not a goal: tracing Rust code. Rust cannot overload `if`, `==` or `=`, so there is nothing that could intercept them.
The crate has the [explicit control flow](../../control-flow.md#explicit-control-flow) of C++, which the C API records
in one pass without replays.

## 2. What it looks like

```rust
use nautilus_jit::prelude::*;

let engine = Engine::builder().option("engine.backend", "asmjit").build()?;

// one function: NautilusEngine::registerFunction
let sum_to = engine.compile_fn(|n: Val<i64>| {
    let sum = Var::new(0);
    for_(0, n, |i| sum.set(sum + i));
    sum.get()
})?;                                    // Function<fn(i64) -> i64>
assert_eq!(sum_to.call(10)?, 45);

// a module with several functions, slices, native Rust and errors
fn price(key: i64) -> Result<i64, PriceError> { /* ordinary Rust */ }

let mut module = Module::new();
let total = module.function("total", |keys: Slice<i64>, limit: Val<i64>| {
    let sum = Var::new(0);
    keys.for_each(|key| {
        if_(key.lt(0), continue_);
        sum.set(sum + invoke(price, (key,)));
        if_(sum.gt(limit), break_);
    });
    if_else(sum.gt(limit), || limit, || sum.get())
})?;
let executable = engine.compile(&module)?;
let total = executable.function(&total);   // typed by the handle: no name, no signature to get wrong
match total.call(&[1, 2, 3], 100) {
    Ok(sum) => println!("{sum}"),
    Err(e) => eprintln!("{e}"),            // a PriceError, a panic in `price`, a division by zero
}
```

## 3. From C++ to Rust

| C++ | Rust | C API |
|---|---|---|
| `val<T>` that is not reassigned | `Val<T>`: `Copy`, immutable | `NautilusValue` |
| `val<T>` that is reassigned | `Var<T>`: `new`, `get`, `set`, `+=` | `build_variable`, `build_assign` |
| `a + b`, `a & b`, `-a`, `~a`, `!c` | the same operators, with literals on either side | `build_binary`, `build_neg`, `build_not` |
| `a == b`, `a < b` | `a.eq(b)`, `a.lt(b)`, … | `build_compare` |
| `a && b`, `a \|\| b` | `a & b`, or `a.and(\|\| b)` to evaluate `b` only if needed | `build_binary`, `begin_if` |
| `static_cast<val<T>>(x)` | `x.cast::<T>()` | `build_cast` |
| `select(c, a, b)` | `select(c, a, b)` | `build_select` |
| `If(c, then).Else(other)`, value form | `if_(c, then)`, `if_else(c, then, other)` | `begin_if` … `end_if` |
| `While`, `For(begin, end, step, body)` | `while_(cond, body)`, `for_`, `for_step` | `begin_loop`, `begin_for` |
| `Break()`, `Continue()`, `Return(v)` | `break_()`, `continue_()`, `return_(v)` | `build_break`, … |
| `val<T*>`, `ptr[i]`, `*ptr = v` | `Ptr<T>`, `unsafe { p.at(i).load() }`, `.store(v)` | `build_offset`, `build_load`, `build_store` |
| `ptr.get(&S::field)` | `field!(p, S.field)` for `#[repr(C)]` structs | `build_offset` |
| – | `Slice<T>`, `SliceMut<T>`: bounds-checked, safe | two parameters |
| `invoke(fn, a, b)` | `invoke(fn, (a, b))` | `build_call_native`, `build_check_raised` |
| `invoke<no_throw>(fn, a)` | `invoke_no_throw(fn, (a,))` | `build_call_native` |
| `NautilusFunction` | `module.function(…)` returns a handle; `f.call(x)` in another function | `build_call` |
| recursion | `module.declare::<fn(i64) -> i64>("f")`, then `define` | `add_function` |
| `static_val`, host loops | nothing special: a Rust `for` unrolls | – |
| `engine.registerFunction(f)` | `engine.compile_fn(f)` | `engine_compile` |
| `module.getFunction<Sig>("f")` | `executable.function(&handle)`, or `find::<Sig>("f")` | `executable_call` |
| runtime bindings, named modules, images | `Binding<T>`, `module.set_name`, `Image` | `build_binding`, `call_imported`, `image.h` |

`region()` and `val<bool>` probabilities have no counterpart yet: the first is not needed without replays, the second
needs §8.

## 4. Decisions

**R1. `Val` is immutable and `Var` is a cell.** Rust cannot intercept `x = x + 1`; it would rebind a host variable and
leave the compiled variable alone. So a value that changes is a `Var`, which works like `std::cell::Cell`.

**R2. Bodies are `Fn`, not `FnMut`.** This turns the mistake behind R1 into a compile error: in `for_(0, n, |i| s = s
+ i)`, rustc reports "cannot assign to `s`, as it is a captured variable in a `Fn` closure". The price is that `sum +=
i` is not possible inside a closure, because it borrows `sum` mutably; there it is `sum.set(sum + i)`. The attribute
macro (R10) brings `+=` back.

**R3. The builder is ambient.** The function that is being built is in a thread-local stack, so operators and helper
functions need no context argument: `fn clamp(x: Val<i64>, lo: i64, hi: i64) -> Val<i64>`. The alternative,
`Val<'f, T>` with a borrowed builder, finds a value of another function at compile time, but puts a lifetime into every helper.
The C API finds the same mistake when the function is finished (`STALE_HANDLE`), so the lifetime would buy an earlier
error, not safety. `Val` is neither `Send` nor `Sync`.

**R4. Comparisons are methods.** `PartialEq::eq` must return `bool`. `Val` implements neither `PartialEq` nor
`PartialOrd`, so `x == y` and `if x.lt(y)` do not compile, instead of comparing handles.

**R5. `break_()` does not unwind.** In C++ it leaves the lambda with an exception. The C API records nothing after it,
so in Rust it is an ordinary call. The host code behind it still runs while building.

**R6. A signature is a function pointer type,** as in `Function<fn(Slice<i64>, i64) -> i64>`. A trait `Param` maps
each parameter to what the caller passes (`Slice<T>` to `&[T]`) and to its C types. Up to 12 parameters, by macro.

**R7. `invoke` takes ordinary Rust functions** and closures that capture nothing: no `extern "C"`, no registration. A
generic `extern "C"` shim per function calls it, turns `Err(e)` and a panic into `nautilus_raise`, and the call is
followed by `nautilus_build_check_raised`. A closure with captures is a compile error; state goes through a pointer
argument. `invoke_no_throw` leaves the check out, so its caller can still be a `DirectFunction` (R8); a panic aborts.

**R8. Two ways to call.** `Function::call` returns `Result` and always runs the best tier. `Function::direct()` gives
a `DirectFunction`, whose `call` returns the plain result through the raw pointer. It fails for a function that may
throw, and stays on the tier it was made from. The difference matters: 27 ns against 1.9 ns per call (§9).

**R9. Errors.** One `Error` enum (`Compile`, `Link`, `Exception`, `InvalidImage`, …) implements `std::error::Error`.
Builder errors carry the place in the *user's* source, from `#[track_caller]` and the first call that the C API
rejected.

**R10. An attribute macro comes last and is optional.** `#[nautilus::function]` rewrites `if`, `while`,
`for i in a..b`, `break`, `return`, `==`, `&&`, `let mut` and `+=` to the calls above, which makes the code look like C++ with
native control flow. It is syntax only: everything it produces can be written by hand. It is a crate of its own
(`syn`), behind a feature.

**R11. Names.** The crates are `nautilus-jit` and `nautilus-jit-sys`, imported as `nautilus_jit`: `nautilus` is taken
on crates.io.

## 5. Safety

The rule: `unsafe` is needed exactly where the author must promise something that Nautilus does not check.

| | |
|---|---|
| Safe | arithmetic (division by zero throws, shifts are masked, float casts saturate), control flow, `Var`, `Slice` with bounds checks, `invoke`, calls whose parameters are scalars and slices |
| `unsafe` | `Ptr::load` and `store`, `Slice::get_unchecked`, `Function::call_unchecked`, bindings by address, `call_symbol` by name, loading an image |

- `Function::call` exists only if every parameter is a `SafeParam`. A function with a raw pointer parameter has
  `unsafe call_unchecked` instead, like an `unsafe fn` in Rust.
- `Slice::get` checks the index and raises an error, so the function may throw. `for_each` needs no check.
- **Lifetimes.** An executable outlives its module and engine, and a function handle keeps its executable alive
  (`Arc`). Namer, resolver and owned bindings (`Arc<T>`) are kept by the executable too, and are dropped after it.
- **Threads.** `Engine`, `Executable` and `Function` are `Send + Sync`, `Module` is `Send`, as `common.h` guarantees.
- **Unwinding.** No panic enters C++ or compiled code: R7 catches it. A panic while building continues in Rust and
  leaves the function unfinished, so its module cannot be compiled. With `panic = "abort"` a panic in an `invoke`
  target aborts; an `Err` still works.
- Not covered: stack overflow through unbounded recursion of compiled code, as in the C++ API.

## 6. Layout and build

```
plugins/rust/
  CMakeLists.txt          # target nautilus-rust, the ctest entries
  Cargo.toml              # workspace
  nautilus-jit-sys/       # the C API, nothing else
    src/bindings.rs       # generated and committed
    build.rs              # finds or builds libnautilus-c
  nautilus-jit/           # the API of this document
    src/{engine,module,executable,image,error}.rs
    src/{val,var,ptr,slice,ops,control_flow,invoke}.rs
    tests/  tests/ui/  examples/
  nautilus-jit-macros/    # R10
```

- **Bindings are committed,** so users need no libclang. A ctest generates them again and compares. The version of the
  C API is checked once, when the first engine or module is made.
- **Finding the library,** in this order: `NAUTILUS_C_LIBRARY_DIR` (what CMake sets), an installed package, the
  `bundled` feature, which builds `libnautilus-c` with the `cmake` crate. MLIR is off in `bundled` unless the feature
  `mlir` is on.
- **`ENABLE_RUST_PLUGIN`** requires `ENABLE_C_API_SHARED_LIBRARY` and `cargo`, and says so at configure time.
- **`ENABLE_STACKTRACE=OFF`** in `bundled`: otherwise loading the library installs signal handlers in the Rust
  process, and messages of exceptions contain a C++ stack trace. Whether `libnautilus-c` should ever do that is
  question 2 of §11.
- `nautilus/test/c-api-tests/rust` stays: it tests that the *headers* can be bound mechanically, without this crate.

## 7. Milestones

Each is one pull request, and usable by itself.

| | Content | Done when | Size |
|---|---|---|---|
| **R-1** | plugin skeleton, `-sys` crate, `Engine`, `Module`, `Function`, `Val`, `Var`, operators, control flow, errors with source places, `docs/rust-api.md`, a CI leg | the programs of `CApiPrograms.c` run in Rust on every backend | M |
| **R-2** | `invoke`, `Ptr`, `Slice`, `field!`, stack slots, constant data, `DirectFunction`, `find` with signature check | the safety table of §5 is covered by tests; ASan is clean | M |
| **R-3** | the additions to the C API of §8 and what they enable: call handles, tiers, probabilities, declared effects | a call through a handle does no name lookup; a `DirectFunction` can be renewed after a promotion | M |
| **R-4** | images, bindings, resolver and namer, imports between modules | an image that Rust saves loads in another process, in Rust and in C++ | S |
| **R-5** | plugins from Rust: `math` and `bits`; then the attribute macro | the examples of `docs/control-flow.md` in both notations give the same NIR | L |

R-1 and R-2 need no change outside of `plugins/rust`, except for the option and the CI leg. The builder for SSA-level
NIR (`ir.h`), SIMD, GPU and specialization are left out until someone needs them; `-sys` has the functions of `ir.h`
already.

## 8. What the C API lacks

All of it is additive (minor version), and useful to every binding. In the order of value:

| Addition | Why |
|---|---|
| a handle for a function of an executable, and a call through it | `nautilus_executable_call` looks the name up in every call |
| tier, promotion status, wait for promotion | a raw pointer stays on tier 0; nobody can tell when to ask again |
| plugins in `libnautilus-c` (a CMake list, linked whole) | it contains the core only, so no plugin intrinsic or operation can be used |
| declared effects of native callees (`pure`, `readonly`, …) | C++ has them ([06](06-semantics.md)); needed to hoist or merge calls |
| probability of a condition | `beginIf` and `loopWhile` of `ModuleRecorder` take one already |
| the signature of a function of an executable | the crate tracks it itself for modules it built |

Until plugins are linked in, `math` calls the functions of Rust's standard library with `invoke_no_throw`. This is
right on every backend and only slower where `mlir` has an intrinsic: the `std` plugin registers its lowerings for
`mlir` only.

## 9. What was tried

A throwaway prototype (not in the repository) of the core of R1–R9 against `libnautilus-c` without MLIR, in a cloud
session with rustc 1.97:

- Loops, `break` and `continue`, early return, value form with a tuple, recursion, unrolling, raw pointers, `invoke`
  with `Err` and with a panic, and division by zero: right results on `asmjit`, `tbc` and `cpp`. The engine and the
  module were dropped before the calls.
- Literals need no suffix in `x * 2.0`, `2 + x`, `Var::new(0)`.
- These do not compile, as intended: assigning a captured `Val`, `x == y`, `if x.eq(1)`, `i64 + i32`, sending a `Val`
  to a thread, `invoke` with a capturing closure, a safe call with a raw pointer.
- A value that escapes its `if_` gives `STALE_HANDLE` with the file and line of the use in Rust.
- `asmjit`, one trivial call: 27 ns by name, 1.9 ns through the raw pointer.
- `Slice` in signatures and `field!` were checked with rustc only, without Nautilus. The attribute macro,
  `invoke_no_throw`, `mlir` and tiered engines were not tried.
- **Found on the way, a bug of the `cpp` backend:** an exported function with the name of a libc function calls that
  one. `div(a, b)` returns 4294967338 for 85 / 2 with status `NAUTILUS_OK`, from plain C too. It breaks the rule of
  §5, so it has to be fixed before R-1 is done.

## 10. Tests

- **Behavior:** the programs of the C API tests on every backend of the build, through one test function with the list
  of backends, plus one case per row of §3.
- **Compile errors:** `trybuild` for the list in §9, pinned to one toolchain because the messages change.
- **Unsafe code:** Miri cannot run foreign code, so ASan and LSan on the plugin with `libnautilus-c` built the same
  way.
- **Documentation:** every example of the crate is a doctest.
- **CI:** the plugin joins the existing leg for `ENABLE_C_API_SHARED_LIBRARY`, with `cargo fmt --check` and `clippy`.
  `tools/agent/affected-tests` gets a rule for `plugins/rust/`.

## 11. Open questions

1. **Publish on crates.io?** Not needed for R-1 to R-4: a git dependency with `bundled` works. Publishing needs the
   C++ sources in the `-sys` package and an owner for the name.
2. **Signal handlers.** Should `libnautilus-c` always leave them out, and stack traces out of messages? Proposed: yes,
   for every binding; a library should not install them in a foreign process.
3. **How important is the attribute macro?** It decides how much the code looks like C++. If it is the main reason for
   the crate, it should come before R-3.
