# C API

## Overview

The C API builds, compiles and calls functions without C++: from C, or from any language that can call C. A function is
written with one call per operation, and its control flow with constructs that open and close: the C form of the
[explicit control flow](control-flow.md#explicit-control-flow) of the C++ API. Nothing is executed or
traced, so building a function costs one pass over its operations, whatever branches it has.

| Header | Content |
|---|---|
| `nautilus/c/common.h` | versioning, errors, strings, options, types |
| `nautilus/c/builder.h` | modules, functions, operations, structured control flow |
| `nautilus/c/engine.h` | engines, compilation, calls |

The headers are strict C11 and also document every function. The version is 0.x: the API may still change.

## A first function

```c
#include <nautilus/c/engine.h>
#include <stdio.h>

int main(void) {
	NautilusModuleRef module = nautilus_module_create();

	/* int64_t sum_to(int64_t n) { int64_t sum = 0; for (int64_t i = 0; i < n; i++) sum += i; return sum; } */
	NautilusType params[] = {NAUTILUS_TYPE_I64};
	NautilusFunctionRef f = nautilus_module_add_function(module, nautilus_string_ref("sum_to"), NAUTILUS_TYPE_I64,
	                                                     params, 1, NAUTILUS_LINKAGE_EXPORTED);
	NautilusValue zero = nautilus_build_int(f, NAUTILUS_TYPE_I64, 0);
	NautilusValue one = nautilus_build_int(f, NAUTILUS_TYPE_I64, 1);
	NautilusValue sum = nautilus_build_variable(f, zero);
	NautilusValue i = nautilus_begin_for(f, zero, nautilus_build_param(f, 0), one);
	nautilus_build_assign(f, sum, nautilus_build_binary(f, NAUTILUS_OP_ADD, sum, i));
	nautilus_end_for(f);
	nautilus_build_return(f, sum);
	if (nautilus_function_finish(f) != NAUTILUS_OK) {
		fprintf(stderr, "%s\n", nautilus_last_error_message().data);
		return 1;
	}

	NautilusEngineRef engine = nautilus_engine_create(NULL);
	NautilusExecutableRef executable = nautilus_engine_compile(engine, module, NULL);
	NautilusScalar n = nautilus_scalar_i64(10), result;
	if (nautilus_executable_call(executable, nautilus_string_ref("sum_to"), &n, 1, &result) == NAUTILUS_OK) {
		printf("%lld\n", (long long) result.as.i64); /* 45 */
	}
	nautilus_executable_dispose(executable);
	nautilus_engine_dispose(engine);
	nautilus_module_dispose(module);
	return 0;
}
```

## Values and variables

A `NautilusValue` names the result of an operation. It does not change, except for the values of
`nautilus_build_variable` and the index of a `for`: they are variables, `nautilus_build_assign` writes them, and an
operation that uses one reads what it holds at that point. State that changes in a branch or a loop goes into a
variable that was made outside of it; there are no blocks and no phis.

A value belongs to the construct it was made in and to those nested in it. Using it after its construct was closed, or
in another function, is `NAUTILUS_ERROR_STALE_HANDLE`.

Every value has a type, and signedness is part of it. Operands are never converted implicitly: use
`nautilus_build_cast`.

## Control flow

| C++ | C |
|---|---|
| `If(c, then).Else(otherwise)` | `nautilus_begin_if(f, c)` … `nautilus_begin_else(f)` … `nautilus_end_if(f)` |
| `While(condition, body)` | `nautilus_begin_loop(f)`, the condition, `nautilus_loop_while(f, c)`, the body, `nautilus_end_loop(f)` |
| `For(begin, end, body)` | `nautilus_begin_for(f, begin, end, step)` … `nautilus_end_for(f)` |
| `Break()`, `Continue()`, `Return(v)` | `nautilus_build_break(f)`, `nautilus_build_continue(f)`, `nautilus_build_return(f, v)` |

The condition of a loop is recorded between `nautilus_begin_loop` and `nautilus_loop_while` and runs before every
iteration. A loop can have a step part, opened with `nautilus_loop_step`, which also runs on a `continue`.
What follows a `break`, `continue` or `return` in the same arm is unreachable: it is checked but not recorded.

## Errors

- A function that creates an object returns `NULL` on failure; other functions that can fail return a `NautilusStatus`.
  `nautilus_last_error_code` and `nautilus_last_error_message` describe the last failure of the calling thread. No C++
  exception crosses the API.
- Builder errors are sticky: the first one marks the function as failed, later calls on it do nothing, and
  `nautilus_function_finish` returns it. A sequence of builder calls therefore needs one check, at the end.

## Compiling and calling

`nautilus_engine_compile` runs the pipeline of the C++ engine, with the same backends, tiers and
[options](options.md). A module can be compiled several times and by several engines, but not be extended after the
first compile. An executable stays valid after its module and its engine are disposed.

- `nautilus_executable_call` checks the arguments against the signature and returns
  `NAUTILUS_ERROR_EXCEPTION` if the function throws, as a division by zero does.
- `nautilus_executable_function_pointer` returns the entry point, to be cast to its C signature. This is the fast way to
  call a function. It fails with `NAUTILUS_ERROR_MAY_THROW` for a function that may throw, because an exception cannot
  unwind through C frames.

A raw pointer keeps the tier the function had when it was asked for; calls by name move to the optimized tier once it is
ready. Native functions called with `nautilus_build_call_native` must return normally: an exception, a panic or a
`longjmp` out of them is undefined behavior.

## Linking

The API is part of the `nautilus` library, unless that is built with `-DENABLE_COMPILER=OFF` or `-DENABLE_TRACING=OFF`.
For a binding, `-DENABLE_C_API_SHARED_LIBRARY=ON` also builds `libnautilus-c`,
one shared library with everything linked in that exports only the `nautilus_*` functions:

```bash
cmake -S . -B build/c-api -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_C_API_SHARED_LIBRARY=ON
cmake --build build/c-api --target nautilus-c
```

## Not there yet

Building SSA-level NIR directly, saving and loading modules, naming of native functions for portable images, runtime
bindings, and native callees that throw. The plan is in
[`plans/nautilus-0.4/09-c-api.md`](plans/nautilus-0.4/09-c-api.md).
