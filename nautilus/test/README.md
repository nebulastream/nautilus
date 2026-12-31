# The tests of Nautilus

Most of what Nautilus does can be said as "this function, traced and compiled, computes that". Such a test is a
**`PROGRAM_TEST`**: you write the function and what it computes, once, and the harness runs it everywhere.

```cpp
#include "ProgramTest.hpp"

val<int32_t> addFive(val<int32_t> x) {
	return x + 5;
}

PROGRAM_TEST("expression-tests/addFive", addFive) {
	REQUIRE(f(1) == 6);
	REQUIRE(f(-5) == 0);
}
```

`f` is the function, callable with plain C++ values. The body runs once per stage, and each stage is a section:

| Section | What is checked |
|---|---|
| `interpreter` | the body, with the function as plain C++ |
| `nir` | the trace and its SSA form pass the verifier; the trace is `data/<category>/nir/<name>.nir`, if there is such a file (Clang only) |
| `evaluator` | the body, on the reference evaluator of NIR (`common/NirEval.hpp`) |
| `mlir`, `cpp`, `tbc`, `tbc-jit`, `asmjit` | the body, on each backend of the build, with every dump written and the IR verified after every pass |
| `image` | the body, on the module that `loadModule` makes of what `saveModule` wrote, on another engine; saving it again gives the same bytes |
| `artifact` | where the build has native payloads (`mlir` on Linux): the body, on what `loadModule` makes of what `saveArtifact` wrote; a payload has to be linked, not compiled again |
| `aot` | on the same builds: the body, on the object that `aot::emit` makes, linked into a shared library by the system's linker. A program that cannot be compiled ahead of time must be refused with `NAUT-A003` (with `mlir.enableIntrinsics=false` also `NAUT-A005`), and runs from its module |
| `llvm-ir` | with `-DENABLE_LLVM_IR_TEST=ON`: the LLVM IR is `data/<category>/llvm-ir/<name>.ll`, if there is such a file; `<name>.no-intrinsics.ll` is the one with `mlir.enableIntrinsics=false` |

A bug that is in one backend fails one section, and a bug in the tracer fails all but `interpreter`: the first failing
stage of the pipeline says where to look.

`image` and `artifact` compile on the first backend that the program runs on (`asmjit` where it is built) and trace with
`engine.pointers.buildId=true`, so the native functions that a program calls have a name in the image. A program that
keeps another address of the test process, such as that of a local variable, has a process-local image and an artifact
without a payload, and runs from those.

```bash
B=build/dev/nautilus/test/program-tests/nautilus-program-tests
$B "expression-tests/addFive"             # one program, everywhere
$B "loop-tests/*" -c asmjit               # one category on one backend
$B -c nir                                 # every reference trace
```

## Which test to write

| You want to check | Write |
|---|---|
| what a traced function computes | `PROGRAM_TEST` in `program-tests/`, or in `plugins/<name>/test/` for a plugin |
| the trace or the LLVM IR of a function | the same `PROGRAM_TEST`, and create its reference file |
| that a function computes on every backend what it computes as C++ | `PROGRAM_TEST` with `f.matchesInterpreter({0, 1, -7, 100})` |
| a family of functions from a template, each a program with a name | `checkProgram(name, function, body)` in a `TEST_CASE` |
| several functions that share their checks, such as one for every type | `testing::forEachStage` in a `TEST_CASE` in `program-tests/` (below) |
| that an engine option does not change results | `checkProgramsWith("loop-tests", tweak)`: every program of a category again, with the option |
| something of the engine: modules, tiers, statistics, dumps, threads | a `TEST_CASE` with `testing::forEachBackend` or `testing::makeEngine` (`common/ExecutionTest.hpp`) in `execution-tests/` |
| the tracer | a `TEST_CASE` on `testing::traceToNir` and `traceToSsa` (`common/NirTestUtil.hpp`) in `tracing-tests/` |
| a pass, the verifier, the text form, an image | `nir-tests/`, `pass-tests/` |
| a `val<T>` as a C++ type, without an engine | `val-tests/` |

`PROGRAM_TEST_WITH(name, ({.evaluator = false}), function)` deviates from the defaults: `interpreter`, `evaluator`,
`image`, `notOn` (backends), `referenceDump`, `tweak` (engine options) and `dataFolder` (`ProgramOptions` in `common/ProgramTest.hpp`). Say in a
comment why. Inside the body, `f.stage()` is the name of the section, for the rare expectation that depends on it.

`forEachStage` runs a body on the same stages, but for `nir` and `llvm-ir`, and takes the same options. The body registers
as many functions as it needs, and each is an `f` as above:

```cpp
TEST_CASE("Integer operators at the limits of a type") {
	testing::forEachStage([](testing::Stage& stage) {
		checkIntegers<int8_t>(stage); // auto f = stage.registerFunction(kernel<int8_t>); ...
		checkIntegers<uint8_t>(stage);
	});
}
```

Every test process has a temporary directory of its own (`TMPDIR`), so tests can run at the same time. The dumps and
generated sources in it are removed after a test case that passes; after a failure, the test says where they are.

A new test binary is one call in CMake, in the core and in the plugins alike:

```cmake
nautilus_add_test(nautilus-example-tests SOURCES ExampleTest.cpp LIBRARIES nautilus-example)
```

## Reference files

Every comparison with a file goes through `common/Golden.hpp`. A test never writes a reference file by itself; it fails
and shows both texts. To update them:

```bash
s/update-test-references.sh                                       # rewrites what differs, in all of build/dev
NAUTILUS_UPDATE_GOLDEN=1 $B "expression-tests/addFive"            # the same for one program
NAUTILUS_UPDATE_GOLDEN=new $B "expression-tests/addFive" -c nir   # creates the reference trace of one program
```

Read the diff of each file, and commit the files on their own, not with the change that caused them. Files are matched by
name: `RegisteredProgramsTest.cpp` fails if a trace or an LLVM IR file belongs to no program. A build with
`ENABLE_SHORT_CIRCUIT_BOOL` (the built-in `&&` and `||`) reads `<name>.shortcircuit.nir` where there is one.

A program needs no reference file, and most have none: create one where the shape of the trace or of the LLVM IR is what
the test is about (`-c nir`, `-c llvm-ir`). LLVM IR is compared by `llvm-diff`, which ignores the names of values.
A function whose IR contains an address, such as that of a global, cannot have one: the address changes in every run.

## Directories

| Directory | Content |
|---|---|
| `common/` | the harness, and the functions that several tests and the benchmarks trace |
| `program-tests/` | the programs of the core, a file per category |
| `execution-tests/` | the engine, options, threads, tiers, and what single backends do |
| `aot-tests/` | compiling ahead of time, with a program that links the result without `nautilus` |
| `tracing-tests/`, `nir-tests/`, `pass-tests/`, `extension-tests/`, `val-tests/` | one part of the library each |
| `api-compat/` | 0.3's tests, frozen: they show that programs written for 0.3 still work, and are not edited |
| `data/` | reference files |
| `fuzz/`, `benchmark/`, `baselines/` | the differential fuzzer, benchmarks, recorded numbers |
