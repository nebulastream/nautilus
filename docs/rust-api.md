# Rust API

`nautilus-jit` is a Rust crate for writing functions with `Val<T>`, as in C++ with [`val<T>`](val-type.md), and compiling
them while the program runs. It is a plugin in `plugins/rust/` that uses the [C API](c-api.md) and nothing else of
Nautilus.

```rust
use nautilus_jit::prelude::*;

fn main() -> nautilus_jit::Result<()> {
    let engine = Engine::new()?;
    let sum_above = engine.compile_fn(|values: Slice<i64>, limit: Val<i64>| {
        let sum = Var::new(0);
        values.for_each(|value| if_(value.gt(limit), || sum.set(sum + value)));
        sum.get()
    })?;
    assert_eq!(sum_above.call(&[1, 5, 9], 4)?, 14);
    Ok(())
}
```

The closure runs once, when it is compiled. It computes nothing: every operation on a `Val` adds an instruction to the
function that is being built. What is not staged, such as a Rust `for`, a `match` or a `Vec`, happens at that time and is
not in the compiled function.

The examples of this page are tests of the crate. `plugins/rust/nautilus-jit/examples/` has longer ones, and `cargo doc`
describes every function.

## Setup

The crate is not on crates.io. As a git dependency, it can build the library that it needs:

```toml
[dependencies]
nautilus-jit = { git = "https://github.com/nebulastream/nautilus", features = ["bundled"] }
```

| Feature | |
|---|---|
| `bundled` | builds `libnautilus-c`, with CMake, Ninja, and Clang or GCC as in the [README](../README.md). The first build takes minutes |
| `mlir` | with `bundled`: includes the MLIR backend, which downloads MLIR |
| `macros` | the [attribute macro](#native-looking-functions) |
| `std`, `builtin`, `simd`, `specialization`, `gpu`, `profiling`, `cache`, `plugins` | the [plugins](#plugins), one by one or all |

Without `bundled`, set `NAUTILUS_C_LIBRARY_DIR` to a directory with a `libnautilus-c` of the same version, as built by

```bash
cmake -S . -B build/rust -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DENABLE_C_API_SHARED_LIBRARY=ON -DNAUTILUS_C_API_PLUGINS=all -DENABLE_GPU_PLUGIN=ON
cmake --build build/rust --target nautilus-c    # build/rust/plugins/c-api/shared
```

The program has to find the library when it starts, too: `cargo run` and `cargo test` take care of it, elsewhere it is up to
`LD_LIBRARY_PATH` or an rpath. The crate needs Rust 1.85.

## Values

| C++ | Rust |
|---|---|
| `val<T>` that keeps its value | `Val<T>`, which is `Copy` |
| `val<T>` that is assigned to | `Var<T>`: `new`, `get`, `set` |
| `a + b`, `a & b`, `-a`, `~a`, `!c` | the same operators, with constants on either side; `!a` is both |
| `a == b`, `a < b` | `a.eq(b)`, `a.lt(b)`, … |
| `a && b` | `a.and(\|\| b)`, or `a & b` if `b` can always be computed |
| `static_cast<val<T>>(a)` | `a.cast::<T>()` |
| `select(c, a, b)` | `select(c, a, b)` |

`==` is not available because Rust fixes its result to `bool`. It does not compile for `Val`, and neither does assigning to
one in a loop: both would run once, while the function is built.

Overflow wraps, shifts take the count modulo the width, and casts from floats saturate. A division by zero is an
[error](#errors), and so is `MIN / -1`, with which Rust panics as well.

## Control flow

```rust
use nautilus_jit::prelude::*;

/// The first multiple of 7 whose digits add up to `sum`.
fn search(sum: Val<i64>) -> Val<i64> {
    for_(0i64, 1_000_000, |i| {
        if_(i.lt(1) | (i % 7).ne(0), continue_);
        let (rest, digits) = (Var::new(i), Var::new(0));
        while_(|| rest.gt(0), || {
            digits.set(digits + rest % 10);
            rest.set(rest / 10);
        });
        if_(digits.eq(sum), || return_(i));
    });
    Val::from(-1)
}
```

- `if_`, `if_else`, `while_`, `loop_`, `for_`, `for_step`, `break_`, `continue_` and `return_` are the
  [explicit control flow](control-flow.md#explicit-control-flow) of C++. `if_else` returns what its branches return, also
  a tuple of values.
- After `break_`, `continue_` or `return_`, nothing is recorded until the branch ends.
- A condition can say how probable it is: `if_(x.eq(0).unlikely(), …)`, `.with_probability(0.1)`.
- A Rust `for` or `if` over values of the host works as in [`static_val`](static-val.md): it is unrolled, or decides what
  is compiled.
- A value that was made in a branch or a loop cannot be used outside of it. Use a `Var` from outside, or the result of
  `if_else`. The error names the line.

## Memory

`Slice<T>` and `SliceMut<T>` stand for `&[T]` and `&mut [T]`. `get` and `set` check the index, `for_each` needs no check,
and `get_unchecked` is `unsafe`.

`Ptr<T>` and `ConstPtr<T>` are raw pointers. As in Rust, using one is `unsafe`:

```rust
use nautilus_jit::prelude::*;

#[repr(C)]
struct Row {
    key: i32,
    price: f64,
}

/// # Safety
/// `rows` points to `count` rows.
unsafe fn revenue(rows: ConstPtr<Row>, count: Val<isize>, key: Val<i32>) -> Val<f64> {
    let sum = Var::new(0.0);
    for_(0, count, |i| {
        let row = rows.at(i);
        // SAFETY: `i` is less than `count`
        unsafe { if_(field!(row, Row.key).load().eq(key), || sum.set(sum + field!(row, Row.price).load())) };
    });
    sum.get()
}
```

`stack_slot` and `stack_array` give memory of the function, and `constant_slice` puts an array into the code. A
`Binding<T>` stands for an object of the program whose address the engine learns when it compiles, so that the code can be
[saved](#saving-code).

## Calling Rust

`invoke` calls a Rust function. It can be any function or closure that captures nothing, and needs no `extern "C"`:

```rust
use nautilus_jit::prelude::*;

#[derive(Debug)]
struct NoPrice(i64);
impl std::fmt::Display for NoPrice {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(f, "{} has no price", self.0)
    }
}
impl std::error::Error for NoPrice {}

fn price(key: i64) -> Result<f64, NoPrice> {
    (key > 0).then_some(key as f64 * 0.5).ok_or(NoPrice(key))
}

fn main() -> nautilus_jit::Result<()> {
    let total = Engine::new()?.compile_fn(|keys: Slice<i64>| {
        let sum = Var::new(0.0);
        keys.for_each(|key| sum.set(sum + invoke(price, (key,))));
        sum.get()
    })?;
    assert_eq!(total.call(&[1, 2, 3])?, 3.0);
    let error = total.call(&[1, -2]).unwrap_err();
    assert_eq!(error.to_string(), "-2 has no price");
    let nautilus_jit::Error::Exception(cause) = error else { panic!() };
    assert_eq!(cause.downcast_ref::<NoPrice>().unwrap().0, -2);
    Ok(())
}
```

- An `Err` ends the compiled function, and `call` returns it. So does a panic, which can be resumed with
  `Exception::into_panic`.
- `invoke_no_throw` leaves out the check behind the call; a panic then aborts the program.
- `unsafe invoke_with` also promises what the function does not do (`Guarantees::PURE`, …), so that calls can be merged or
  moved out of loops, as with the [attributes](functions.md) of C++.
- A Rust function is not inlined. A helper that is written with `Val` is: calling it from another staged function
  records its instructions there.

## Modules

`engine.compile_fn` makes a function of its own. A `Module` has several, which can call each other:

```rust
use nautilus_jit::prelude::*;

fn main() -> nautilus_jit::Result<()> {
    let mut module = Module::new();
    let gcd = module.declare::<fn(u64, u64) -> u64>("gcd")?; // it calls itself
    module.define(gcd, move |a: Val<u64>, b: Val<u64>| if_else(b.eq(0), || a, || gcd.call(b, a % b)))?;
    let lcm = module.function("lcm", move |a: Val<u64>, b: Val<u64>| a / gcd.call(a, b) * b)?;

    let executable = Engine::new()?.compile(&module)?;
    assert_eq!(executable.function(&lcm).call(4, 6)?, 12);
    assert_eq!(executable.find::<fn(u64, u64) -> u64>("gcd")?.call(9, 6)?, 3);
    Ok(())
}
```

- Handles are typed, so that a wrong argument does not compile. `find` takes a name and compares the signature.
- A `Function` keeps the code alive. The engine, the module and the executable can be dropped.
- `internal_function` is for functions that are only called in the module.
- `Module::named` and `unsafe import` link modules that are compiled one by one, and `unsafe native` calls an address.

## Calls and tiers

`Function::call` takes about 20 ns and always runs the best code there is. `Function::direct` gives a `DirectFunction`,
which is called through its address, in a nanosecond or two, and returns the result itself instead of a `Result`. It does not exist
for functions that may throw, and stays on the tier that it was made on: `Executable::promotion` and `wait_for_promotion`
tell when to make a new one. [Engine configuration](engine.md) describes tiers and options; `Engine::builder()` sets
them:

```rust
use nautilus_jit::Engine;

let engine = Engine::builder().backend("tbc").option("dump.all", false).build().unwrap();
assert_eq!(engine.backend_name(), "tbc");
```

`Engine`, `Executable` and `Function` can be used by any number of threads.

## Errors

Every function returns `nautilus_jit::Error`. `Error::Build` is a mistake in a staged function and has the place in the Rust
source where it was made, `Error::Exception` is what a compiled function raised. The other variants say that something
does not compile, does not link, or is not part of the library.

## What `unsafe` means here

A program without `unsafe` has no undefined behavior, neither in the function that builds code nor in the compiled code.
`unsafe` is needed for raw pointers, for calling a compiled function that has them as parameters (`call_unchecked`), for
calling something by address or name, for promises to the optimizer, and for loading an image. Compiled code that needs
more stack than the thread has, because of a large `stack_array` or unbounded recursion, ends the process at the guard page
below the stack, like Rust itself.

## Native-looking functions

With the feature `macros`, an attribute rewrites the syntax of Rust into the calls above. Functions of both kinds can call
each other, and the compiled code is the same:

```rust
use nautilus_jit::prelude::*;

#[nautilus_jit::function]
fn clamped_sum(values: &[i64], limit: i64) -> i64 {
    let mut sum = 0;
    for value in values {
        if value % 3 == 0 {
            continue;
        }
        sum += value;
        if sum > limit {
            break;
        }
    }
    sum
}

fn main() -> nautilus_jit::Result<()> {
    let compiled = Engine::new()?.compile_fn(clamped_sum)?;
    assert_eq!(compiled.call(&[1, 2, 3, 4, 5], 6)?, 7);
    Ok(())
}
```

- The types of the signature become staged ones; `if`, `else`, `while`, `loop`, `for` over a range or a slice, `break`,
  `continue`, `return`, comparisons, `&&`, `||`, `let mut` and assignments work on staged values.
- `#[host]` in front of a statement or expression leaves it as it is: `#[host] for i in 0..4 { … }` unrolls the loop.
- It changes syntax and knows no types. A number that is passed to another staged function needs `.into()`.
- Labels, patterns and other statements that have no staged form are compile errors that say so.

## Saving code

```rust
use nautilus_jit::prelude::*;
use nautilus_jit::{Image, Options};

fn main() -> nautilus_jit::Result<()> {
    let engine = Engine::builder().backend("asmjit").build()?;
    let mut module = Module::new();
    module.function("next", |x: Val<i64>| x + 1)?;
    let bytes = engine.compile(&module)?.save(None)?.as_bytes().to_vec();

    // in another process, with the same version of the library
    // SAFETY: the bytes are those that `save` returned
    let loaded = unsafe { engine.load(&Image::from_bytes(bytes), &Options::new()) }?;
    assert_eq!(loaded.find::<fn(i64) -> i64>("next")?.call(1)?, 2);
    Ok(())
}
```

Code that calls Rust functions refers to them by name in an image. `Symbols` lists them, for saving and for loading. The
signature is part of the name: a function that takes or returns something else is not found, which is an error of the load.
Data of the program needs a `Binding`. [Engine configuration](engine.md) says which backends can save code.

`Executable::emit_object` compiles a module into an object for a linker and a C header, for a program without Rust and
without the library ([compiling ahead of time](aot.md)). A module that calls Rust functions with `invoke` cannot be compiled
this way, because a linker does not know their names. With `AotOptions::cpp` the result is C++ source instead of an object.

## Plugins

Each plugin is a module behind a feature of its name. The library has to contain it, too: a missing one is an error that
names it.

| Feature | In Rust |
|---|---|
| `std` ([docs](std-plugin.md)) | the mathematical functions, `count_ones`, `leading_zeros`, `rotate_left`, … as methods of `Val`; `Ptr::atomic_load`, `atomic_fetch_add`, `fence`, … |
| `builtin` ([docs](builtin.md)) | `overflowing_add` and others, `Int128`, `prefetch_read` |
| `simd` ([docs](simd.md)) | `Vector<T>`, `Mask<T>`, `VectorVar<T>`, `lanes::<T>()`, `Slice::for_each_vector` |
| `specialization` ([docs](specialization.md)) | `unsafe assume`, `Val::assume_range`, …; profiles, and `Specialization` for functions that are compiled again |
| `gpu` ([docs](gpu.md)) | `parallel_for`, `parallel_reduce`, `FunctionRef::launch`, `DeviceBuffer` |
| `profiling` ([docs](profiling.md)) | `Counters`, `Sampler` |
| `cache` ([docs](cache-plugin.md)) | `EngineBuilder::cached` and `cache_directory`: engines that compile equal modules once |

`has_intrinsic` tells whether the library has a function of a plugin, and `unsafe intrinsic` calls one that has no wrapper.
The types of the C++ standard library that `std` wraps have no counterpart, and the plugins
`inlining` and `lint` are for C++ code only.

### Vectors

```rust
use nautilus_jit::prelude::*;
use nautilus_jit::simd::{Vector, VectorVar};

fn sum_of_squares(values: Slice<f32>) -> Val<f32> {
    let (sums, sum) = (VectorVar::new(Vector::splat(0.0)), Var::new(0.0));
    values.for_each_vector(
        |_, vector| sums.set(vector.mul_add(vector, sums)),
        |_, value| sum.set(sum + value * value), // what is left at the end
    );
    sums.get().reduce_sum() + sum
}
```

The number of lanes is that of the machine. The backends `mlir` and `asmjit` use its vector instructions. The others compute
lane by lane ([details](simd.md#how-it-works)), so a loop with vectors can be slower there than one without.

### Specialization

In C++, a failed guard lets the tracer record the rest of the function again. Here, the rest is a closure:

```rust
use nautilus_jit::prelude::*;
use nautilus_jit::specialization::{Specialization, ValueProfile};

fn main() -> nautilus_jit::Result<()> {
    let stride = ValueProfile::<usize>::new();
    let sum = Specialization::new().warmup_calls(1000).compile_fn(
        &Engine::new()?,
        move |values: Slice<i64>, step: Val<usize>| {
            // built once for the usual step, which is a constant then, and once for any other
            stride.speculate(step, |step| {
                let sum = Var::new(0);
                for_step(0, values.len(), step, |i| sum.set(sum + values.get(i)));
                sum.get()
            })
        },
    )?;
    for _ in 0..2000 {
        assert_eq!(sum.call(&[1, 2, 3, 4], 2)?, 4);
    }
    assert_eq!(sum.call(&[1, 2, 3, 4], 3)?, 5);
    println!("{}", sum.module().explain()?);
    Ok(())
}
```

`RangeProfile`, `ConditionProfile`, `BranchProfile` and `Assumption` follow the same pattern.

### GPU

The body of a kernel gets its arguments explicitly, because it is a function of the device:

```rust
use nautilus_jit::gpu;
use nautilus_jit::prelude::*;

fn main() -> nautilus_jit::Result<()> {
    let engine = Engine::builder().option("gpu.device", "cpu").build()?;
    let scale = engine.compile_fn(|values: SliceMut<f32>, factor: Val<f32>| {
        let body = |i: Val<usize>, factor: Val<f32>, values: Ptr<f32>| {
            let value = values.at(i.cast::<isize>());
            // SAFETY: `i` is less than the length, and each thread has its own
            unsafe { value.store(value.load() * factor) }
        };
        gpu::parallel_for("scale", values.len(), body, (factor, gpu::copy_in_out(values)));
    })?;
    let mut values = [1.0, 2.0, 3.0];
    scale.call(&mut values, 2.0)?;
    assert_eq!(values, [2.0, 4.0, 6.0]);
    Ok(())
}
```

## Working on the crate

`-DENABLE_RUST_PLUGIN=ON` adds the tests of the crate to `ctest`. Without CMake:

```bash
cd plugins/rust
export NAUTILUS_C_LIBRARY_DIR=$PWD/../../build/rust/plugins/c-api/shared
cargo test --workspace --features macros,plugins
cargo clippy --workspace --all-targets --features macros,plugins
cargo fmt --check
bindgen/generate.sh          # after a change of the C API: writes nautilus-jit-sys/src/bindings.rs, needs libclang
```

`NAUTILUS_UI_TESTS=1 cargo test --features macros --test ui` compares the messages for code that must not compile. They
depend on the version of Rust; CI uses the one in `.github/workflows/pr.yml`.
