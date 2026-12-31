# Compiling ahead of time

Nautilus can write the code of a module to an object file, with a C header for its functions. A program that links the
object calls them like any C function. It needs neither an engine nor LLVM, only `nautilus-rt`, a small static library.

Use it where a program must not generate code (a platform that forbids it, a sandbox), where it must start fast or be
small, or to write a function once with `val<T>` and generate variants of it during the build. Code that depends on what is
only known at run time is still the task of an [engine](engine.md).

Objects are made for the platform that Nautilus runs on: ELF on Linux with x86-64 or AArch64, Mach-O on macOS with
Apple silicon. Nautilus needs the MLIR backend to make them. It can also write [C++ source](#c-source), which needs
neither that backend nor the platform.

## With CMake

A *generator* is a program that traces the functions and writes the object. It runs during the build:

```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>

using namespace nautilus;

val<int64_t> sum(val<int64_t*> values, val<int64_t> count) {
	val<int64_t> result = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		result = result + values[i];
	}
	return result;
}

int main(int argc, char** argv) {
	engine::NautilusEngine engine;
	engine.setSymbolNamer(aot::linkSymbolNamer()); // both before the first compile
	engine.setSymbolResolver(dlSymbolResolver());
	auto module = engine.createModule("kernels");
	module.registerFunction("sum", sum);
	aot::emit(module.compile()).writeTo(argv[1]);
}
```

```cmake
find_package(nautilus REQUIRED)
nautilus_add_aot_library(kernels GENERATOR generator.cpp)

add_executable(application main.c)
target_link_libraries(application PRIVATE kernels)
```

The library brings its header and `nautilus-rt` along:

```text
#include "kernels.h"

int64_t total = kernels_sum(values, count);
```

| Argument | Meaning |
|---|---|
| `GENERATOR <source>...` | the sources of the generator |
| `IMAGE <file>` | instead of a generator: a [saved module](engine.md), or its text form (`.nir`) |
| `SOURCE` | the functions are written as [C++ source](#c-source), which the project compiles |
| `OUTPUTS <name>...` | the modules that the generator writes, if there is more than the one with the name of the library; it gets the path of each as an argument |
| `LIBRARIES <target>...` | what the generator links besides Nautilus, such as `nautilus::nautilus-std` |
| `RUNTIMES <plugin>...` | plugins whose runtime libraries the functions need, such as `std`; the header names them |
| `CPU <cpu>`, `PREFIX <prefix>` | with `IMAGE`, the options below |

If the exported function `f` is in the module `m`, its symbol is `m_f`.

## Options

`aot::emit(module, options)` takes `aot::EmitOptions`:

| Option | Meaning |
|---|---|
| `prefix` | what the symbols start with instead of `m_` |
| `targetCpu` | `generic` (the default) runs on every CPU of the architecture. `host` is the CPU of the build machine. Any other name is one that LLVM knows, such as `x86-64-v3` |
| `bindings` | where [runtime bindings](engine.md) come from, see below |
| `output` | `Object`, or `Source` for [C++ source](#c-source) |

To support several CPUs in one program, emit the module once per CPU, each with its own prefix, and choose at run time.

## What a function may refer to

The generator and the application are different processes, so nothing in the code may be an address of the generator. What
the function calls with `invoke` has to be a function that the linker finds in the application:

- It has external linkage. A `static` function and a lambda do not have a name.
- The generator exports it (`-rdynamic`; `nautilus_add_aot_library` does that), so that `aot::linkSymbolNamer()` finds its
  name. It has to be linked into the generator, too.
- C++ functions are found by their mangled names.

The comment at the top of the header lists what the application has to define, and `Emitted::requiredSymbols` has the
same for a program. Everything that cannot be compiled ahead of time is reported by `aot::EmitError`, all of it at once,
with a [code `NAUT-A…`](diagnostics.md).

An exception that a called function throws passes through the emitted function to its caller. An integer division by zero
throws `nautilus::ArithmeticException`, whose header can be used with `nautilus-rt` alone.

## Runtime bindings

A binding is an address that an engine gets when it loads a module. Ahead of time there are two ways to give it. By
default every function of a module with bindings has a first parameter more, a pointer to a struct that the header
declares:

```text
kernels_bindings bindings = {.counters = my_counters};
kernels_count(&bindings, keys, n);
```

Calls with different structs are independent. With `EmitOptions::Bindings::Symbols` a binding is a symbol that the
application defines, once per program, and the functions keep their parameters.

## Plugins

What the backend has code for needs nothing: vectors, most functions of `std`, 128-bit integers. The functions that stay calls
are in a library of the plugin, which depends on `nautilus-rt` only: `nautilus-std-rt`, `nautilus-builtin-rt`,
`nautilus-simd-rt`. Not available are `val<std::string>`, the containers and the streams of `std`, the profiling of the
specialization plugin, the inlining plugin and GPU code.

## C++ source

With `EmitOptions::Output::Source` the result is a C++ file (C++14 or later) instead of an object, and the compiler of
the application compiles it. This needs the `cpp` backend instead of `mlir`. Header, symbols, bindings and exceptions
are the same.

Use it to compile for another target than the machine that generates. The functions are traced with the sizes, alignments
and member offsets of the generator, so types that differ on the target (`long double`, `wchar_t`) must not be used in
them. The target needs 64-bit pointers.

- The compiler is GCC or Clang. Clang has to get `-fno-finite-loops`, since a loop of a traced function may run
  forever; GCC reads this from the source. `nautilus_add_aot_library(... SOURCE)` passes the flag.
- `-ffast-math` is an error, because it changes results. `targetCpu` has no meaning; use `-march`.
- Every intrinsic is a call of its function, which must have a link name. Vectors and other operations for which only the
  backends have code are not available.

## Without CMake

`nautilus-aot` compiles a module that `saveModule` wrote:

```bash
nautilus-aot kernels.nautilus -o kernels.o --header kernels.h --prefix=kernels_ --cpu=x86-64-v3 --requirements
```

`--requirements` prints the symbols that a program with the object needs, each with the library that has it.
`--bindings=symbols` is the other mode for bindings, and an output `-o kernels.cpp` is C++ source. The [C API](c-api.md) has `nautilus_executable_emit_object` and the
[Rust API](rust-api.md) `Executable::emit_object`.
