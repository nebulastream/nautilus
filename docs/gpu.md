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
| `cpu` | the host, one GPU thread after the other | for development; no barriers, shared memory or warp operations |
| `emulator` | the host, with everything a GPU block has | for tests; slow |

## Setup

Build with `-DENABLE_GPU_PLUGIN=ON` and link `nautilus::nautilus-gpu`. Building
needs no CUDA toolkit and no Xcode project; the libraries are looked up when the
first kernel is compiled:

- **CUDA** needs the NVIDIA driver (`libcuda.so.1`) and NVRTC
  (`libnvrtc.so`, from the CUDA toolkit or the `nvidia-cuda-nvrtc-cu12` package)
  on the library path.
- **Metal** needs nothing beyond macOS.

## A first kernel

```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/gpu/gpu.hpp>
#include <nautilus/gpu/memory.hpp>
using namespace nautilus;

// runs once per GPU thread
static auto vecAdd = gpu::NautilusKernelFunction {"vecAdd",
    [](val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
        auto i = gpu::globalIdx_x();
        if (i < n) {
            c[i] = a[i] + b[i];
        }
    }};

// runs on the host
void addAll(val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
    gpu::launch(vecAdd, gpu::GridDim {(n + 255u) / 256u}, gpu::BlockDim {256u}, a, b, c, n);
}

int main() {
    std::vector<float> x(1000000, 1.0f), y(1000000, 2.0f), z(1000000);
    gpu::DeviceBuffer<float> a(x), b(y), c(z.size());

    engine::Options options; // gpu.device=auto: the GPU of the machine
    engine::NautilusEngine engine(options);
    auto f = engine.registerFunction(addAll);
    f(a.get(), b.get(), c.get(), 1000000);
    c.copyTo(z);
}
```

`example/src/DemoGPU.cpp` is this program with a choice of device.

## Selecting the device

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
| `gpu::DeviceBuffer<T>` | memory of the device; `copyFrom` and `copyTo` move data. The default choice |
| `gpu::ManagedBuffer<T>` | memory both sides access through the same pointer. No copies on Apple hardware; on CUDA the driver moves pages |
| `gpu::hostBuffer(pointer, bytes)` | wraps an ordinary host array as an argument of one launch, which copies it to the device and back |

A pointer into the middle of a buffer is a valid argument. Any other pointer is
rejected with an exception that names the kernel and the argument.
Buffers must outlive the launches that use them.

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

`values[i]` is a reference into memory, not a value. To copy one element to
another place, name the type: `out[i] = val<uint32_t>(in[i]);`.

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
| `NAUT-G006` | shared memory has a constant size; on `cpu`, no barriers, shared memory or warp operations |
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

- Launch blocks of 128 to 256 threads, and enough of them: a launch has a fixed
  cost, so small arrays are faster on the host.
- Keep data in `DeviceBuffer`s between launches. `hostBuffer` copies twice.
- Use `launchAsync` for a sequence of kernels and synchronize once.
- Combine values in `sharedArray` or with warp operations and update device
  memory once per block rather than with one atomic per thread.
- The first compile of a kernel costs what the vendor's compiler takes. The
  process keeps the compiled code while a module uses it, so the tiers of a
  function, and engines that compile the same kernel, share it.
- `gpu::statistics()` counts launches, their time, device compiles and reuses.

## Saved modules

`saveModule` stores the kernels of a module as NIR, so `loadModule` compiles them
for the device of the engine that loads them. For an image that another process
can load, set `engine.pointers.buildId=true` or install a `SymbolNamer`, as for
every module that calls host functions.

## Testing and debugging

- Test kernels with `gpu.device=emulator` on any machine. It runs barriers,
  shared memory and warps faithfully and reports a barrier that not all threads
  of a block reach, which hangs or corrupts data on a GPU.
- `dump.after_gpu_generation=true` writes the generated CUDA or Metal code, and
  `dump.after_gpu_partition=true` the module it was made from.
- `gpu.codegenOnly=true` generates the code for a device that the machine does not
  have. A launch then throws.
- On macOS, `MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1` turns on Metal's checks.

## Coming from 0.3

- Kernels and launches need no changes. The host function is no longer compiled
  by `nvcc` or `xcrun`, and neither tool is needed.
- 0.3 on Metal copied host arrays of a fixed size. Use a buffer or `hostBuffer`;
  the option `gpu.metal.bufferSize` still declares one size for all pointers of
  a launch and is deprecated.
- `setGrid` and `setBlock` do nothing: a launch takes its dimensions.
- The header `nautilus/gpu/backends.hpp` (`lowerToCUDA`, `lowerToMetal`) is gone;
  use `gpu.codegenOnly` with `dump.after_gpu_generation`.
- Launches need the default pipeline; `tracing.nirTracer=false` does not support
  them.
