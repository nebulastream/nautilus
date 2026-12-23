# GPU kernels

The GPU plugin runs functions written with `val<T>` as GPU kernels. A kernel is
traced like any other Nautilus function; the plugin generates CUDA or Metal code
for it, compiles it in the process, and replaces the launch in the host function
with a call of its runtime. The host function itself is compiled by the normal
backends, with tiering and exceptions as everywhere else.

| Device (`gpu.device`) | What it is | Status |
|---|---|---|
| `metal` | an Apple GPU, macOS 13 or later | the CI runs the tests on Apple hardware |
| `cuda` | an NVIDIA GPU | **experimental:** the generated code is compiled with NVIDIA's compiler and its results are checked on the host, but it has not run on NVIDIA hardware |
| `cpu` | the host: one GPU thread after the other, or fibers for a kernel whose threads wait for each other | for machines without a GPU; slower than host code |
| `emulator` | as `cpu`, and fills memory that a GPU leaves undefined with garbage | for tests |

## Setup

Build with `-DENABLE_GPU_PLUGIN=ON` and link `nautilus::nautilus-gpu`. Building
needs no CUDA toolkit and no Xcode project; the libraries are looked up when the
first kernel is compiled:

- **CUDA** needs the NVIDIA driver (`libcuda.so.1`) and NVRTC
  (`libnvrtc.so`, from the CUDA toolkit or the `nvidia-cuda-nvrtc-cu12` package)
  on the library path.
- **Metal** needs nothing beyond macOS.

## Parallel loops

Most device code is a loop over an array or a reduction of one. Write the body;
the grid, the block and the bounds check are chosen for you.

```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/gpu/memory.hpp>
#include <nautilus/gpu/parallel.hpp>
using namespace nautilus;

// runs on the host; the lambdas run on the device
val<float> addAll(val<const float*> a, val<const float*> b, val<float*> c, val<uint32_t> n) {
    gpu::parallelFor("add", n,
        [](val<uint32_t> i, val<const float*> a, val<const float*> b, val<float*> c) { c[i] = a[i] + b[i]; },
        a, b, c);
    return gpu::parallelReduce("largest", n, gpu::Max {}, [](val<uint32_t> i, val<float*> c) { return c[i]; }, c);
}

int main() {
    std::vector<float> x(1000000, 1.0f), y(1000000, 2.0f);
    gpu::DeviceBuffer a(x), b(y);
    gpu::DeviceBuffer<float> c(x.size());

    engine::Options options; // gpu.device=auto: the GPU of the machine
    engine::NautilusEngine engine(options);
    auto f = engine.registerFunction(addAll);
    float largest = f(a.get(), b.get(), c.get(), 1000000);
    std::vector<float> z = c.toVector();
}
```

`example/src/DemoGPU.cpp` is this program with a choice of device.

| | |
|---|---|
| `parallelFor(name, n, body, args...)` | `body(i, args...)` for every `i` below `n` |
| `parallelFor(name, gpu::Extent {width, height}, body, args...)` | `body(x, y, args...)` in two dimensions |
| `parallelForAsync(...)` | returns when the loop is enqueued; see [Launches](#launches) |
| `parallelReduce(name, n, op, body, args...)` | combines what `body(i, args...)` returns with `op` and returns the result to the host |

- **The body captures nothing.** It is compiled for the device, where the
  variables of the host function do not exist. Pass what it needs after it; it
  arrives as the parameters of the body, which may be `auto`. A lambda with
  captures does not compile, and the error says so.
- **The index has the type of `n`.** Use `val<uint64_t>` for more than 2³²
  elements. A negative `n` is an empty loop.
- **The iterations run in any order and at the same time.** Two that write the
  same element are a race; use a reduction or an [atomic
  operation](#what-a-kernel-can-use).
- **The name** appears in errors, dumps and profilers. Loops may share one, but
  not with a kernel or a `NautilusFunction`: those are told apart by their names.
- **`op`** is `gpu::Sum`, `Product`, `Min` or `Max`, or a type of your own with
  the same two members (`nautilus/gpu/parallel.hpp`). It must be associative and
  commutative.
- **The result has the type the body returns.** Widen what could overflow there:
  `return static_cast<val<uint64_t>>(in[i]);`. To count, return
  `select(condition, val<uint64_t>(1), val<uint64_t>(0))`.
- A floating-point sum depends on the order of the additions, which depends on
  `n` alone: it is the same in every run, but not that of a loop on the host.

## Kernels

A kernel gives control over the grid, and access to what the threads of a block
do together: barriers, shared memory, warps.

```cpp
// runs once per GPU thread
static auto blockSums = gpu::NautilusKernelFunction {"blockSums",
    [](val<const float*> in, val<float*> sums) {
        auto shared = gpu::sharedArray<float, 1>();
        if (gpu::threadIdx_x() == 0u) { shared[0] = 0.0f; }
        gpu::syncThreads();
        gpu::atomicAdd(shared, val<float>(in[gpu::globalIdx_x()]));
        gpu::syncThreads();
        if (gpu::threadIdx_x() == 0u) { sums[gpu::blockIdx_x()] = shared[0]; }
    }};

void sumBlocks(val<const float*> in, val<float*> sums, val<uint32_t> blocks) {
    gpu::launch(blockSums, gpu::GridDim {blocks}, gpu::BlockDim {256u}, in, sums);
}
```

A kernel is a `static` or global object with a name of its own.

## Selecting the device

<!-- example: given engine::Options& options -->

```cpp
options.setOption("gpu.device", std::string("emulator"));
```

- `auto`, the default, takes a CUDA device, else a Metal device. Without either
  it is an error when a function that launches is compiled: a program never runs
  on the CPU without having asked for it.
- `NAUTILUS_OPTIONS="gpu.device=cpu"` selects a device without changing the
  program.
- `gpu::isAvailable(kind)`, `gpu::deviceInfo(kind)` and `gpu::deviceOf(options)`
  answer the same questions in host code.
- `engine.backend` names the backend of the *host* function. The values `cuda`
  and `metal` of 0.3 still work and set `gpu.device`; they are deprecated.

Buffers are created on `gpu::defaultDevice()` unless a device is passed. If the
engine's options name a device, create the buffers there:
`gpu::DeviceBuffer<float> a(x, gpu::deviceOf(options))`.

## Launches

- `gpu::launch(kernel, grid, block, args...)` runs `grid` blocks of `block`
  threads and returns when all have finished. Both are up to three-dimensional
  and are traced values, so they can depend on the data.
- Arguments convert to the types of the kernel's parameters: pointers, integers,
  floating-point numbers and `bool`.
- `gpu::launchAsync` returns once the kernel is enqueued. The launches of one
  thread run in order; `gpu::synchronize()`, in the traced or the host code,
  waits for them. Copies of a `DeviceBuffer` wait too. Before the host reads a
  `ManagedBuffer` after an asynchronous launch, call `synchronize()`.
- Kernels can call other Nautilus functions; those become device functions.

## Memory

| Memory | Use |
|---|---|
| `gpu::DeviceBuffer<T>` | memory of the device; `copyFrom`, `copyTo` and `toVector` move data. The default choice |
| `gpu::ManagedBuffer<T>` | memory both sides access through the same pointer. No copies on Apple hardware; on CUDA the driver moves pages |
| `gpu::copyIn(pointer, count)` | an ordinary host array of `count` elements as an argument of one launch or loop: copied to the device before it |
| `gpu::copyOut(pointer, count)` | copied back after it. The kernel must write **every** element: the old values do not reach the device |
| `gpu::copyInOut(pointer, count)` | copied both ways, for a kernel that reads what it writes, or writes only some elements |

A pointer into the middle of a buffer is a valid argument. Any other pointer is
rejected with an exception that names the kernel and the argument.
Buffers must outlive the launches that use them.
`gpu::hostBuffer(pointer, bytes)` is `copyInOut` with a size in bytes.

`gpu::sharedArray<T, Count>()` in a kernel is memory that the threads of a block
share. It is much faster than device memory, and it is uninitialized. Every call
*in the source* is one array: a call inside a loop is the same array in every
iteration.

## What a kernel can use

| Operations | Notes |
|---|---|
| `threadIdx_*`, `blockIdx_*`, `blockDim_*`, `gridDim_*`, `globalIdx_x` | positions |
| arithmetic, comparisons, casts, loops, branches, `select` | as on the host |
| `atomicAdd`, `atomicSub`, `atomicMin`, `atomicMax`, `atomicAnd`, `atomicOr`, `atomicXor`, `atomicExchange`, `atomicCompareExchange` | relaxed; on device and shared memory; 32- and 64-bit integers, `atomicAdd` also on `float` |
| `syncThreads` | a barrier of the block; every thread must reach it |
| `laneIdx`, `warpSize`, `warpShuffle`, `warpShuffleXor`, `warpAny`, `warpAll`, `warpBallot` | within groups of 32 threads |
| the functions of `nautilus/std/cmath.h` | mapped to those of the device |

`values[i]` is a reference into memory, not a value: `out[i] = in[i]` copies an
element, while `auto x = in[i]` reads memory each time `x` is used. Write
`val<float> x = in[i]` to read it once.

### Rules

A kernel that breaks a rule is a `gpu::GPUCompileError` when the function that
launches it is compiled; the message names the function and, if it was recorded,
the source line.

| Code | Rule |
|---|---|
| `NAUT-G001` | no calls of host functions (`invoke`) |
| `NAUT-G002` | a launch names its kernel directly, and a kernel returns nothing |
| `NAUT-G003` | no function pointers, runtime bindings or operations of other plugins |
| `NAUT-G004` | no recursion |
| `NAUT-G005` | no launches and no `synchronize` in a kernel |
| `NAUT-G006` | shared memory has a constant size, and the device has enough of it |
| `NAUT-G007` | on Metal, no `double`, no 64-bit atomics, at most 30 pointer parameters, and only the mathematical functions Metal has |
| `NAUT-G008` | on Metal, a pointer variable points to device memory or to shared memory, not to one or the other |
| `NAUT-G009` | on Metal, no host addresses inside a kernel; pass them as arguments |

### Differences from host code

- An integer division cannot throw on a GPU: `x / 0` is `0`, `x % 0` is `x`, and
  the overflowing `MIN / -1` is `MIN` with remainder `0`. The `cpu` and
  `emulator` devices do the same. In interpreted mode (`engine.compilation=false`)
  a division by zero is what C++ makes of it.
- Everything else has the results of the host: shifts are masked, conversions
  from floating point saturate, and no floating-point operation is reordered or
  contracted. `gpu.fastMath=true` lets the device compiler do so, which is faster
  and changes results. The mathematical functions are as accurate as the device
  makes them.

## Errors

- `gpu::GPUCompileError`: a broken rule, or device code the vendor's compiler
  rejected. `source()` and `log()` then return the code and the compiler's
  message; please report it.
- `gpu::GPUException`, its base: a launch with an empty or too large block, a
  pointer the device cannot access, exhausted memory, a fault in the kernel. An
  error of an asynchronous launch arrives with the next launch or
  `synchronize()` of the thread.

An illegal access of a kernel usually leaves the CUDA context unusable: all later
launches of the process fail.

## Performance

- `parallelFor` generates the kernel one would write by hand, and
  `parallelReduce` combines each block in shared memory: start with them.
- Launch blocks of 128 to 256 threads, and enough of them: a launch has a fixed
  cost, so small arrays are faster on the host.
- Keep data in `DeviceBuffer`s between launches. Where a host array must be
  copied, `copyIn` and `copyOut` cost half of `copyInOut`.
- Use `launchAsync` for a sequence of kernels and synchronize once.
- Combine values in `sharedArray` or with warp operations and update device
  memory once per block rather than with one atomic per thread.
- The first compile of a kernel costs what the vendor's compiler takes. The
  process keeps the compiled code while a module uses it, so the tiers of a
  function, and engines that compile the same kernel, share it.
- `gpu::statistics()` counts launches, their time, device compiles and reuses.
- `gpu.kernelTiming=true` also measures how long the device spends in the kernels:
  `kernelMs` of the statistics, summed over `timedLaunches`. `launchMs` minus
  `kernelMs` is what launching and copying cost. An asynchronous launch counts
  once its thread has waited for it.
- `module.explain()` lists the kernels of a compiled module with their device and
  what they need of it: shared memory and the largest block, on CUDA also
  registers and stack (`localBytes`), on Metal the size of a warp.

## Saved modules

`saveModule` stores the kernels of a module as NIR, so `loadModule` compiles them
for the device of the engine that loads them. For an image that another process
can load, set `engine.pointers.buildId=true` or install a `SymbolNamer`, as for
every module that calls host functions.

## Testing and debugging

- Test kernels with `gpu.device=emulator` on any machine. It reports a barrier
  that not all threads of a block reach, which hangs or corrupts data on a GPU,
  and fills shared memory and `copyOut` arrays with garbage, so that a kernel
  that relies on their old values fails the test.
- `dump.after_gpu_generation=true` writes the generated CUDA or Metal code, and
  `dump.after_gpu_partition=true` the module it was made from.
- `gpu.codegenOnly=true` generates the code for a device that the machine does not
  have. A launch then throws.
- On macOS, `MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1` turns on Metal's checks.

### How the plugin itself is validated

- One suite of kernels with every device operation runs on the emulator, on the
  `cpu` device, on the generated CUDA and Metal code compiled for the host, and
  on Apple hardware in the CI.
- A fuzzer runs generated kernels on the same devices and compares the results
  with those of C++; NVIDIA's compiler reads every CUDA source.
- `tools/gpu-validate/gpu-validate.py` runs all of this and benchmarks against
  hand-written kernels on a machine with a GPU. Its reports are in
  `plugins/gpu/validation/`. **No report has been recorded yet**, so there are no
  published performance numbers for either device.

## Coming from 0.3

- Kernels and launches need no changes. The host function is no longer compiled
  by `nvcc` or `xcrun`, and neither tool is needed.
- 0.3 on Metal copied host arrays of a fixed size. Use a buffer or `copyInOut`;
  the option `gpu.metal.bufferSize` still declares one size for all pointers of
  a launch and is deprecated.
- **A launch without a GPU runs the whole grid.** 0.3 fell back to a single call of the kernel on the CPU, with all
  indices 0. Now `gpu.device=cpu` and `emulator` run every thread of every block, so a kernel needs memory for all of
  them, and `gpu.device=auto` throws if there is no device instead of falling back.
- `setGrid` and `setBlock` do nothing: a launch takes its dimensions.
- The header `nautilus/gpu/backends.hpp` (`lowerToCUDA`, `lowerToMetal`) is gone;
  use `gpu.codegenOnly` with `dump.after_gpu_generation`.
- Launches need the default pipeline; `tracing.nirTracer=false` does not support
  them.
