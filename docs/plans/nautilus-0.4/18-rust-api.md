# Component: Rust API

Part of the [Nautilus 0.4 design](README.md) · Implemented · Guide: [`docs/rust-api.md`](../../rust-api.md) · Builds on the [C API](09-c-api.md) (M5.8)

Sections 1 to 12 are the design. [§13](#13-as-built) says where the code differs from it, and wins.

## 1. Purpose

A Rust crate in which a user writes functions with `Val<T>`, as in C++ with `val<T>`, and compiles them with the
engine.

- **It is a plugin.** Everything is in `plugins/rust/`, behind `ENABLE_RUST_PLUGIN` (off by default). No source file
  of the core refers to it.
- **It uses the C API only** (`nautilus/c/*.h`, linked as `libnautilus-c`). No C++ header, no `cxx`, and no symbol
  besides `nautilus_*`. What the C API lacks is added to the C API, where other bindings
  profit as well (§9).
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
needs §9.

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
throw, and stays on the tier it was made from. The difference matters: 27 ns against 1.9 ns per call (§10).

**R9. Errors.** One `Error` enum (`Compile`, `Link`, `Exception`, `InvalidImage`, …) implements `std::error::Error`.
Builder errors carry the place in the *user's* source, from `#[track_caller]` and the first call that the C API
rejected.

**R10. Native-looking code is an option: an attribute macro.** Both notations give the same NIR, and functions of either
kind can call each other:

```rust
#[nautilus::function]
fn clamped_sum(n: i64, limit: i64) -> i64 {
    let mut sum = 0;
    for i in 0..n {
        if i % 3 == 0 { continue; }
        sum += i;
        if sum > limit { break; }
    }
    sum
}
let f = module.function("clamped_sum", clamped_sum)?;
```

It rewrites `if`, `while`, `for i in a..b`, `break`, `continue`, `return`, comparisons, `&&`, `||`, `let mut` and
assignments to the calls above, and types in the signature to `Val`. It only changes syntax. A `for` over any other
iterator stays a host loop and unrolls. It is in a crate of its own (`nautilus-jit-macros`) behind the feature `macros`, so
that who does not want it does not compile `syn`. A literal as an argument of another staged function needs `.into()`,
because the macro cannot see what it calls.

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
    src/plugins/          # one file per plugin, each behind a feature (§7)
    tests/  tests/ui/  examples/
  nautilus-jit-macros/    # R10
```

- **Bindings are committed,** so users need no libclang. A ctest generates them again and compares. The version of the
  C API is checked once, when the first engine or module is made.
- **Finding the library,** in this order: `NAUTILUS_C_LIBRARY_DIR` (what CMake sets), an installed package, the
  `bundled` feature, which builds `libnautilus-c` with the `cmake` crate. MLIR is off in `bundled` unless the feature
  `mlir` is on.
- **`ENABLE_RUST_PLUGIN`** requires `ENABLE_C_API_SHARED_LIBRARY` and `cargo`, and says so at configure time.
- **No signal handlers.** `bundled` builds with `ENABLE_STACKTRACE=OFF`. With it, as today by default, loading the library
  replaces the handlers of 10 signals, among them `SIGSEGV` and `SIGABRT`: a stack overflow in Rust then prints a C++ trace
  instead of "thread 'main' has overflowed its stack". Nothing in Nautilus needs the handlers (§9).
- `nautilus/test/c-api-tests/rust` stays: it tests that the *headers* can be bound mechanically, without this crate.

## 7. Plugins

Every plugin gets a module and a feature of the crate. A feature that the loaded library does not have is an
`Error::Unavailable` that names it, never a crash.

**How they get in.** `libnautilus-c` takes a CMake list, `NAUTILUS_C_API_PLUGINS`, and links these plugins whole, so that
their registrations run. Their functions are then available by name through `nautilus_build_call_intrinsic`, with the
lowerings of each backend. This needs no change in the plugins. It was tried with `std`, `simd`, `builtin`,
`specialization` and `gpu`: the library grows from 5.1 to 8.7 MB (without MLIR) and exports the same symbols.
What a plugin offers to *host* code (buffers, counters) is C++ and gets a small C header in the plugin itself,
such as `plugins/gpu/include/nautilus/c/gpu.h`, so the core stays free of plugins.

| Plugin | In Rust | Needs besides linking |
|---|---|---|
| `std` | `x.sqrt()`, `x.mul_add(a, b)`, `x.count_ones()`, `Atomic<T>`, with the names of Rust's `f64` and `i64` | – |
| `builtin` | `prefetch(p)`, `Val<i128>`, `a.overflowing_mul(b)` giving `(Val<T>, Val<bool>)` | a rule for values in rings, see below |
| `specialization`, hints | `unsafe { assume(c) }`, `assume_range`, `assume_nonzero`, … | – |
| `simd` | `Simd<T>` with operators, `load`, `store`, `blend`, `reduce_add`, …; `Simd::<T>::lanes()` | the same rule; a C function for the vector width |
| `gpu` | `gpu::parallel_for("add", n, body, args)`, `parallel_reduce`, `Kernel`, `DeviceBuffer<T>` | the address of a function in `builder.h`; `c/gpu.h` for devices, buffers and errors |
| `specialization`, speculation | `profile.speculate(x, body)`, `SpecializedFunction` | `c/specialization.h` for profiles and the life cycle |
| `profiling` | `CounterSet` with a guard for the window, `Sampler`, reports | `c/profiling.h`; Linux only, as the plugin |
| `inlining` | `invoke` of a marked Rust function is inlined on `mlir` | open, see below |

- **Not bound:** the wrappers of C++ types in `std` (`std::string`, `std::vector`, streams). Rust code uses `Slice` and
  `invoke` with its own types.
- **Values in rings.** Without a lowering, a vector is a pointer to one of 32 thread-local slots (64 for 128-bit integers),
  and is overwritten after that many further values. C++ documents this; safe Rust must not have it. The simplest rule is
  that the crate copies such a value into a stack slot when it is made. What that costs on `asmjit` and `mlir` has to be
  measured first; the alternative is to lift the limit in the plugins.
- **Hints are `unsafe`,** because a wrong one is undefined behavior. A hint does not make a function eligible for `direct()`:
  whether it may throw is decided while it is recorded, before the pass of the plugin removes the check.
- **Speculation works differently.** In C++, a failed guard makes the tracer record the rest of the function a second time.
  Rust has no tracer, but bodies are `Fn` (R2) and can run twice: `profile.speculate(x, |x| rest)` records `rest` once with
  the constant behind the guard and once without. The recompilation in the background stays that of `SpecializedModule`,
  which gets a callback that builds the module.
- **GPU bodies are `unsafe`** as long as they write through pointers, because threads race. A safe `parallel_for` that
  writes only element `i` of a `SliceMut` can come on top.
- **Inlining may not be possible.** The C++ plugin is a pass of Clang that stores the bitcode of a function next to it. rustc
  1.97 and the MLIR of Nautilus both use LLVM 22, so the bitcode would fit, but it has to match with every release, and
  stable rustc has no way to store it per function. This starts with an experiment. Staged Rust helpers are not
  affected: they are recorded into their caller anyway.

## 8. Milestones

Each is one pull request, and usable by itself.

| | Content | Done when | Size |
|---|---|---|---|
| **R-1** | plugin skeleton, `-sys` crate, `Engine`, `Module`, `Function`, `Val`, `Var`, operators, control flow, errors with source places, `docs/rust-api.md`, a CI leg | the programs of `CApiPrograms.c` run in Rust on every backend | M |
| **R-2** | `invoke`, `Ptr`, `Slice`, `field!`, stack slots, constant data, `DirectFunction`, `find` with signature check | the safety table of §5 is covered by tests; ASan is clean | M |
| **R-3** | the attribute macro as an option (R10) | the examples of `docs/control-flow.md` in both notations give the same NIR | M |
| **R-4** | `NAUTILUS_C_API_PLUGINS`; `std`, `builtin`, the hints of `specialization` | each function of the three plugins has a test on every backend | M |
| **R-5** | the additions to the C API of §9 and what they enable: call handles, tiers, probabilities, declared effects | a call through a handle does no name lookup; a `DirectFunction` can be renewed after a promotion | M |
| **R-6** | images, bindings, resolver and namer, imports between modules | an image that Rust saves loads in another process, in Rust and in C++ | S |
| **R-7** | `simd` | a vector that lives across more than 32 others is right on every backend | M |
| **R-8** | `gpu` | the kernels of `deviceBehaviorTest` that Rust can express, on `cpu` and `emulator`, and on Metal in CI | L |
| **R-9** | `profiling`, speculation | the examples of `docs/profiling.md` and `docs/specialization.md` | L |
| **R-10** | experiment: inlining of Rust functions on `mlir` | a decision: build it, or document that it is C++ only | S |

R-1 to R-3 need no change outside of `plugins/rust`, except for the option and the CI leg. After R-2 the order is free,
except that R-7 to R-9 need R-4. The builder for SSA-level NIR (`ir.h`) is left out until someone needs it; `-sys` has its
functions already.

## 9. What the C API lacks

All of it is additive (minor version), and useful to every binding. In the order of value:

| Addition | Why |
|---|---|
| a handle for a function of an executable, and a call through it | `nautilus_executable_call` looks the name up in every call |
| tier, promotion status, wait for promotion | a raw pointer stays on tier 0; nobody can tell when to ask again |
| plugins in `libnautilus-c` and their C headers (§7) | it contains the core only, so nothing of a plugin can be used |
| the address of a function of the module in `builder.h` | a kernel launch takes it; `ir.h` has it |
| declared effects of native callees (`pure`, `readonly`, …) | C++ has them ([06](06-semantics.md)); needed to hoist or merge calls |
| probability of a condition | `beginIf` and `loopWhile` of `ModuleRecorder` take one already |
| the signature of a function of an executable | the crate tracks it itself for modules it built |

**Signal handlers become an option of their own, off by default.** `Stacktrace.cpp` installs them with a static object in every
program that links Nautilus, C++ too, unless `ENABLE_STACKTRACE` is off, which also turns off the traces in messages and
the source lines of dumps. The handlers only print a trace when the process crashes, which a debugger, a core dump
or the handler of the application does as well. So: a CMake option `ENABLE_SIGNAL_HANDLERS`, off by default, and always
off in `libnautilus-c`. This is a small change of the core, independent of the Rust work.

## 10. What was tried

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
- `Slice` in signatures and `field!` were checked with rustc only, without Nautilus. `invoke_no_throw`, `mlir` and tiered
  engines were not tried.
- The attribute macro (about 60 lines with `syn`): `clamped_sum` of R10 gives the same NIR text as by hand; `continue`,
  `break`, early return, `while`, `else if`, `&&` and `||`, unrolling and calls between functions are right on all three.
- Plugins through the C API, on all three backends: `std.sqrt_f64`, a sum of products with `simd.*_i64x4`, 128-bit
  multiplication and overflow detection of `builtin`, a division behind `specialization.assume_range`, and a kernel
  launch on `gpu.device=cpu`, built with `ir.h`. Not tried: `profiling`, `inlining`, speculation, real GPUs.
- **Found on the way, a bug of the `cpp` backend:** an exported function with the name of a libc function calls that
  one. `div(a, b)` returns 4294967338 for 85 / 2 with status `NAUTILUS_OK`, from plain C too. It breaks the rule of
  §5, so it has to be fixed before R-1 is done.

## 11. Tests

- **Behavior:** the programs of the C API tests on every backend of the build, through one test function with the list
  of backends, plus one case per row of §3.
- **Compile errors:** `trybuild` for the list in §10, pinned to one toolchain because the messages change.
- **Unsafe code:** Miri cannot run foreign code, so ASan and LSan on the plugin with `libnautilus-c` built the same
  way.
- **Documentation:** every example of the crate is a doctest.
- **CI:** the plugin joins the existing leg for `ENABLE_C_API_SHARED_LIBRARY`, with `cargo fmt --check` and `clippy`.
  `tools/agent/affected-tests` gets a rule for `plugins/rust/`.

## 12. Decisions of the owner

1. **Native-looking code** should be possible as an option: R10, milestone R-3.
2. **Signal handlers:** optional, if needed at all. They are not needed; §9 proposes to make them opt-in.
3. **crates.io:** not for now. The crate is used as a git or path dependency.
4. **All plugins** are to be supported: §7. Open there are the cost of the copy for `simd` and `builtin` (R-4, R-7) and
   whether `inlining` is possible at all (R-10).

## 13. As built

All milestones are done. R-10 ended with the decision not to build it.

**In the core.** Independent of Rust, and each a commit of its own:

- `ENABLE_SIGNAL_HANDLERS` is an option, off by default, and off in `libnautilus-c`.
- The `cpp` backend gives every exported function a prefix, so that one named `div` no longer calls libc. The `mlir` backend had
  a similar problem, since LLVM knows what `labs` computes, and marks calls of such functions `nobuiltin`.
- Everything in the table of §9 is in the C API: `NautilusCallableRef` for calls by handle, tiers and promotion, plugins, the
  address of a function, guarantees of native callees, probabilities, and signatures. The plugins have `nautilus/c/simd.h`,
  `specialization.h`, `gpu.h`, `profiling.h` and `cache.h`.
- `builder.h` takes values of the types of plugins, which only `ir.h` did.
- The cache plugin reuses modules of the C API, which it passed by, and follows `NAUTILUS_OPTIONS`.
- Atomic loads and stores and relaxed fences of `std` did not compile on `mlir`. The tests of the plugin had never linked its
  lowerings.

**In the crate.**

| Design | Built |
|---|---|
| A plugin that the library lacks is `Error::Unavailable` | A build error with the place in the source for intrinsics. For the five plugins with C functions, the build script looks for the plugin in the library, because the linker would only name a symbol |
| `Simd<T>`, `Atomic<T>`, `CounterSet`, `Kernel` | `Vector<T>` with `Mask<T>` and `VectorVar<T>`; atomics as methods of `Ptr`, because a type of its own would suggest that it is safe; `Counters`; a kernel is an ordinary function with `launch` |
| `Val<i128>` | `Int128` and `Int128Var`: the type belongs to the plugin `builtin`, and a `Val` has a type of the core |
| GPU bodies are `unsafe` | A body is safe to pass and contains `unsafe` where it uses a pointer. It has no slices, whose checks call native code. `parallel_for` waits for the device; the versions that do not are `unsafe` |
| `SpecializedFunction` | also `SpecializedModule`. A new version has to have the functions and signatures of the first. Modules and executables keep the profiles alive that their code points to |
| `region()` has no counterpart | unchanged; probabilities have one now |
| Caches and lints were not plugins yet | `cache` is supported with its two levels that do not need tracing; `lint` checks C++ code |
| No MSRV | Rust 1.85 |

**Vectors are values.** The plugins first returned pointers into rings of slots, and the crate copied every result to a stack
slot, as §7 says. Since `simd.vec<T,N>` and `builtin.i128` are extension types, the crate uses their values directly. A sum of
products over 4096 `f32` with 16 lanes, in a cloud session:

| Backend | With slots and copies | As values | Scalar loop |
|---|---|---|---|
| `mlir` | 267 ns | 281 ns | 2.1 µs |
| `asmjit` | 11.7 µs | 7.4 µs | 2.1 µs |
| `cpp` | 11.7 µs | 7.5 µs | 8.5 µs |
| `tbc` | 45 µs | 23 µs | 34 µs |

LLVM had removed the copies already. `asmjit`, `cpp` and `tbc` call a function for each operation on vectors of this width.

**Calls** through a handle take 20 ns (27 ns by name), direct ones 1 ns.

**R-10: Rust functions are not inlined.** Tried with rustc 1.97 and a patch, not in the repository, that hands bitcode from
`rustc --emit=llvm-bc` to the registry of the plugin:

- The inliner reads the bitcode, but rejects it because of what it refers to. Even a function of a few integer
  operations names `rust_eh_personality`, also with `-C panic=abort -C force-unwind-tables=no`, and one that indexes an
  array names `panic_bounds_check` with a mangled name.
  The C++ pass registers the addresses of such symbols while it compiles. Stable Rust has no pass, and safe code cannot
  name these symbols.
- No function was inlined in the experiment, so its gain was not measured. The call that would go away costs about
  1.5 ns, together with the body of the test function.
- What remains needs a second run of rustc for a separate file, in step with the LLVM of Nautilus at every release.

Helpers written with `Val` are inlined on every backend already, and `invoke_with(Guarantees::PURE, …)` lets the optimizer merge
and move calls.

**Not covered by tests:** real GPUs from Rust (the kernels run on `cpu` and `emulator`), and counters and samples with
values: machines without access to a PMU, such as cloud sessions, test only that the crate says so.
