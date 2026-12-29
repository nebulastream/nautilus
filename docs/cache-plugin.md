# Cache Plugin

The cache plugin reuses compiled modules: within a process, and between processes through a directory. It is off by
default; build it with `-DENABLE_CACHE_PLUGIN=ON` and link `nautilus::nautilus-cache`.

<!-- example: given std::string planFingerprint, val<int64_t> (*query)(val<int64_t>) -->
```cpp
#include <nautilus/cache/plugin.hpp>

engine::Options options;
options.setOption("engine.cache.directory", std::string("/var/lib/my-app/nautilus"));
options.setOption("engine.pointers.buildId", true);   // makes modules that call native functions storable
engine::NautilusEngine engine {cache::createCompiler(options), options};

auto module = engine.createModule();
module.setOption("engine.cache.key", planFingerprint); // optional: also skips tracing
module.registerFunction("query", query);
auto compiled = module.compile();
```

The engine tiers as without the plugin (see [engine.md](engine.md#tiered-compilation-and-promotion)).

The [C API](c-api.md) has `nautilus_engine_create_cached` in `nautilus/c/cache.h`, and the [Rust API](rust-api.md)
`Engine::builder().cached()`. Their modules are built before the engine sees them, so L1 below does not apply to them.

## The three levels

| Level | Where | Finds a module by | Saves |
|---|---|---|---|
| L0 | memory of the engine | its structure, its native addresses and its bindings | everything after tracing |
| L1 | memory of the engine, `engine.cache.directory` | `engine.cache.key` and what surrounds it | tracing as well |
| L2 | `engine.cache.directory`, memory of the engine with `engine.cache.relink` | its structure and the CPU it is compiled for | the tier-1 compile |

**L0** needs no option. Modules that are equal share one piece of code, and one promotion. A module with a name or with
imported functions does not take part, because its code belongs to its place in the module registry. If the promotion of
the shared code was skipped or failed, the next equal module queues it again (up to three failures).

**L1** is used when `engine.cache.key` is set. The key is a promise: *in one build of the application, equal keys mean
equal traced code*. It must change with captured values, with the choice between functions, and with anything else that
steers the trace. The cache cannot check this. It adds to the key by itself:

- the build of the application, so that a rebuilt application does not run the code of the previous one: the build IDs
  of the executable and of every loaded shared library that uses Nautilus. An executable or library without a build ID
  is read and hashed once per process; link with `-Wl,--build-id` to avoid that (about 40 ms per 100 MB);
- every option that affects the code, and every option that Nautilus does not know (options of the application);
- the names and types of the registered functions, and the name of the module;
- for each imported function its signature and the code of the module that exports it.

An engine keeps the modules of its keys in memory too, with or without a directory: compiling with a key that it knows
takes a few microseconds, whatever the size of the module. Threads that compile with one key at the same time trace it
once; the others wait, at most `engine.cache.waitMs`. The key vouches for the code, not for the addresses in it, so this
holds for modules that [can be stored](#which-modules-are-stored) only. The others are traced each time.

**L2** needs no key. It holds the native code of the `mlir` backend. With tiered compilation the promotion of the module fills it, and
a later compile of an equal module starts at tier 1 without a tier-0 compile. The promotion of a module is that of the
policy `eager`, of `promote()`, and with the default policy `hot` that of a module with one function, when it is hot;
the code of single functions of a larger module is not stored
([engine.md](engine.md#policy)). Modules that differ only in addresses
(a captured object, an operator state on the heap, the native functions they call) are equal for L2: the stored code
imports every address, and each module is linked with its own. Two functions are told apart where the code depends on
more than the address: the `inlining` plugin inlines a function, so the hash of its bitcode is part of the key.

Both persistent levels store an artifact: the module image, and the native code once there is any. The code is used only
by the build that made it, on a CPU that has the features it was compiled for. Otherwise the image is compiled again,
which still saves tracing. Native code is stored on Linux only (x86-64 and AArch64); elsewhere the levels hold images.

### Code in memory

L0 finds a module only if its addresses are the same. An application that builds its objects again for every module, a
query engine that starts a query twice say, misses it each time. With `engine.cache.relink=true` the engine keeps the
code of L2 in memory: the second module is traced, and the code of the first one is linked with its addresses. That
takes less than a millisecond, where a compile takes tens of them. It needs no directory, and with one it saves reading
the file again.

- **What may differ.** Everything that L2 takes for equal: captured objects, the native functions that are called,
  and the addresses of [runtime bindings](engine.md), which the code of L0 has in it. Modules with a name and modules
  that import functions take part, which L0 leaves alone.
- **What is shared.** The modules of one shape share the object that they are linked from. Each has machine code of its
  own, with its addresses in it.
- **What L0 keeps.** L0 keeps the code of a module alive, so that an equal module has nothing to compile. A module
  that can be linked again does not need that, and one with addresses of its own is never asked for again. So L0
  finds such a module while something runs it, and keeps it from the second request on, which links it once more if
  nothing runs it any longer. Modules that are asked for once leave no code behind: 20,000 of them, each with an
  address of its own, take less than 1 MB, where L0 held the last 1024 of them with 120 MB.
- **Functions that the backend expands,** such as `memcpy` or the bit operations of the `std` plugin, need a name in the
  directory ([below](#which-modules-are-stored)). In memory the address of such a function is its name, so no option
  is needed. That code is never written to the directory.
- **Tiering.** A promotion keeps its code. A later module of the shape starts at tier 1: it has no tier-0 compile and
  no promotion. Linking takes about 0.25 ms, which is more than the tier-0 compile of a small module and less than
  that of a large one. Modules of one shape that come before there is code start at tier 0; one promotion generates
  the code, and the others link it.
- **Cost.** Every module is hashed on the thread that calls `compile()`, before its first code: 0.02 ms for a module
  of 30 instructions and 0.1 ms for one of 700 (x86-64). With `asmjit` as tier 0 that is about a fifth of what
  `compile()` takes without the option, which is why it is off by default.
- **Bounds.** `engine.cache.memoryEntries` and `engine.cache.memoryBytes`, counted apart from the modules of L0.
  `cache::clearMemory` drops the code; the modules that were linked from it keep running.

The option does nothing for the other backends or outside of Linux on x86-64 and AArch64: only the `mlir` backend
makes code that can be linked again. `asmjit` and `tbc` have little to gain from it. They trace and compile a module of
700 instructions in 0.7 ms and 0.4 ms; tracing it, finding the stored code and linking it takes 0.5 ms, where `mlir`
compiles for 50 ms. An address that the application passes as an argument is not in the code: L0 finds such a module,
and nothing has to be linked.

### Code for other builds

With `engine.cache.acrossBuilds=true`, L2 also uses code that another build of the application stored: an application
that is built again, in CI say, finds the code of every module whose trace and whose inlined functions did not change.
The key then covers the source of Nautilus and its plugins as it was when the cache plugin was built, so another
Nautilus has other entries. What Nautilus cannot see is the application's part: handlers of the MLIR backend and
lowerings of extensions that it registers must mean the same in every build that shares the directory. (A function with
a handler registered by its address keeps the build in its name, so modules that call one are still per build.)
Set `engine.pointers.buildId=true` as well, or name the functions: a raw address is no obstacle for L2, but L1 and
`saveModule` need names. A cache directory holds executable code. Share it only between builds you would run.

## Which modules are stored

A module is stored if it can be loaded in another process. An address without a name prevents that at L1, where the
module would be loaded without tracing it; L2 stores native code for such a module all the same (above), unless an
integer was computed from the address or the backend expands calls of the function at the address. Give native
functions names with `NautilusEngine::setSymbolNamer`, or, on Linux, set `engine.pointers.buildId=true` and link
with `-Wl,--build-id`; pass objects as arguments or as [runtime bindings](engine.md) instead of capturing their addresses. A
module that cannot be stored compiles as usual, and the statistics say why (`cache.payloadIneligible`).
Build ids exist in ELF objects only. The levels on disk are supported on Linux: on macOS, 0.4 does not test them, and a
module that calls a native function is stored there only if a `SymbolNamer` names it.
A module with GPU launches is found by its key without tracing it, but its host code and its kernels are compiled in every
process.

## Options

All of them are described in [options.md](options.md): `engine.cache.directory`, `engine.cache.key`,
`engine.cache.maxBytes`, `engine.cache.memoryEntries`, `engine.cache.memoryBytes`, `engine.cache.waitMs`,
`engine.cache.acrossBuilds`, `engine.cache.relink`. The former names
`engine.Blob.CacheDir` and `engine.Blob.CacheKey` still work. A contradiction between an option and its former name, or a
value of the wrong type, throws `std::invalid_argument` before anything is traced.

## Statistics

`CompiledModule::getStatistics()` has these entries, and `cache::counters(engine.getCompiler())` has totals:

| Name | Meaning |
|---|---|
| `cache.level` | `L0`, `L1`, `L2` or `miss` |
| `cache.l0`, `cache.l1`, `cache.l2` | what each level answered, see below |
| `artifact.payload` | 1 if the code of the module was linked from stored code, from the directory or the memory |
| `cache.hashMs` | time spent on the keys and images |
| `cache.payloadRejected` | why stored native code was not used (`buildId`, `cpu: …`, …) |
| `cache.payloadIneligible` | why the module's native code was not stored |
| `cache.rawAddresses` | 1 if the module has raw addresses: L2 has its code, L1 does not have the module |
| `cache.storeFailed` | 1 if the compile already knows that an entry cannot be written; the counter `storeFailures` has all |

The answers are `hit`, `absent`, `corrupt`, `incompatible` (it needs something this process lacks, or belongs
to another key), `stale` (native code of another build), `ineligible`, `keyless`, `linked`, `disabled`, `unneeded`,
`storeFailed` and `fallback`.

## The directory

**The entries contain code that the process runs.** Use a directory that only the user can write. The plugin creates it
with mode 0700, and does not use a directory that is open to others, that lies in one others can write, or whose path
contains a symbolic link. Checksums find damage, not manipulation: do not share a directory between users or load one
from an untrusted source.

A thread of the engine writes the entries, so a compile waits neither for the file system nor for another process.
The engine finds what it has stored at once, others when it is written: at the latest when the engine is destroyed, or
after `cache::waitForStores(engine.getCompiler())`. A process that ends without destroying the engine loses what is
still queued.

Several processes may use one directory. Entries are written to a temporary file and renamed. They are not synced: after
a power failure some may be damaged, which their checksums reveal, and they are made again. If the directory grows beyond
`engine.cache.maxBytes`, the entries that were not used for the longest time are removed, a tenth of the bound more than
necessary so that this stays rare. The modification time of a file is the time of its last use, to a minute. The files
can be deleted at any time. A directory that is full, read-only or unusable never fails a compile; the module is compiled as without a
cache. Use a local file system: the locks are `flock` locks.
