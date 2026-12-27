# API-compatibility suite

Test cases of 0.3's execution and value tests that use the public API only (M1.10 of
`docs/plans/nautilus-0.4/16-implementation-plan.md`). They were copied unchanged from 0.3's `nautilus/test/execution-tests/` and
`nautilus/test/val-tests/` and are **not edited afterwards**: if one fails, the public API changed. The suite builds and runs
on the 0.3 pipeline and has to keep passing on 0.4 on every enabled backend.

The value tests here are the only copy: `nautilus/test/val-tests/` holds what 0.4 added. The function headers in `common/` are
also the source of those that the other tests trace (`nautilus/test/common/`), which add functions to them. A new test
goes into `nautilus/test/program-tests/`, not here.

## The two exceptions

#626 made `val<bool>::operator bool` explicit, on purpose: `bool c = x > y;` was traced as a branch whose result the trace
does not know, which gave wrong code. Two kinds of lines have a `static_cast<bool>` since then:

- eight that store a `val<bool>` in a `bool`: four in `FloatValTypeTest.cpp`, one each in `ExecutionTest.cpp` and
  `IntegerValTypeTest.cpp`, two in `common/BoolOperations.hpp`;
- 120 of the form `REQUIRE(a == b)` in the value and function tests. Only GCC rejects them: Catch2 casts the expression to
  `const bool&`, for which GCC does not consider an explicit conversion. Clang compiles them as they were.

#663 gave unary minus the type of C++, on purpose: `-x` of an 8- or 16-bit value is a `val<int>`. One expectation in
`IntegerValTypeTest.cpp` ("unary minus on const value") required the narrow type, so that `-val<uint8_t>(42)` was 214. It
now compares with the C++ expression, -42.

## Selection rule

A file is copied if

- it includes public headers only (`nautilus/include/`) and the function headers of `test/common/` that it needs,
- it names no backend (`"mlir"`, `"tbc"`, ...), reads no dump and parses no IR text,
- it needs no plugin library.

Left out, among others: `CompilationStatisticsTest.cpp`, `DebugInfoExecutionTest.cpp`, `PerfJitDumpExecutionTest.cpp`, the
dump checks of `ABIExtensionAttributeTest.cpp`, and every file that branches on a backend name. The largest suite,
`ExecutionTest.cpp`, mixes both kinds of cases and is not copied as a whole; splitting it case by case is the next step
of M1.10.

The harness is that of the other tests (`nautilus/test/common/ExecutionTest.hpp`): it runs a body on the interpreter and
on every enabled backend. The ctest names carry the prefix `api-compat: `.

## ExecutionTest.cpp and the examples

`ExecutionTest.cpp`, the largest suite, is copied with three cuts that the rule requires and nothing else: the "Ref"
check no longer names the backend that removes the duplicate calls (it accepts both counts), and the two compiled cases
set neither a dump option nor a backend-specific option. The examples are in `examples/`, copied unchanged; the CMake file
records which backend each one pins (`DemoJit` and `DemoRegions` pin `cpp`, the SIMD, specialization and profiling
demos pin `mlir`) and builds it only when that backend is enabled. `DemoBackends` (compares every backend)
and `DemoInliningPlugin` (needs the Clang pass plugin) are not copied.

## The GPU plugin

`gpu/GPUExecutionTest.cpp`, `gpu/common/GPUFunctions.hpp` and `examples/DemoGPU.cpp` are 0.3's (commit `a18ea4e0`), built
with `-DENABLE_GPU_PLUGIN=ON`. One cut: the two sections "kernel launch via gpu::launch" and "kernel launch with dynamic
grid size" of `gpuExecutionTest` are left out. They launch 256 threads over arrays of three elements and passed only
because 0.3 ran a launch without a device as one call; a launch now runs its whole grid
(`docs/plans/nautilus-0.4/17-gpu.md` §5.2).

The sources pin `engine.backend=metal`. On a Mac they run as they are. Elsewhere the CMake file sets `NAUTILUS_OPTIONS`
to a host backend and to `gpu.device=cpu` and `gpu.device=emulator`: the options of the environment win over those of
the program. The demo passes host arrays without their size, which 0.4 rejects on a GPU, so its run on Metal also sets
the deprecated `gpu.metal.bufferSize`.
