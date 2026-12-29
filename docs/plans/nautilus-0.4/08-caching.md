# Component: Caching

Part of the [Nautilus 0.4 design](README.md) · Milestone M5 · Builds on #528
(persistent cache plugin) and #529 (measurements)

## 1. Purpose

Skip work that was already done: tracing (when the caller can identify the
module), and passes and code generation (when the IR is known). All caches
produce and consume the artifacts of [07-serialization.md](07-serialization.md).

## 2. Levels

| Level | Key | Lookup point | Hit skips | Scope |
|---|---|---|---|---|
| **L0 in-process** | structural hash of the in-memory canonical module ([13 §7.3](13-nir-spec.md)), pointers in whatever mode they resolved to (`ProcessLocal` allowed) + backend + the binding environment (names and addresses) | after conversion | everything after conversion: the executable already in memory is reused | one process, in memory |
| **L1 semantic** | the L1 key (below): the build of the traced code, caller-supplied `engine.cache.key`, options, declared exports and declared imports (with each exporter's structural hash); the rest of the compatibility identity is checked on the stored entry | **before tracing** | tracing and conversion; code generation too when a native payload matches (otherwise recompiled from the NIR image) | one process, in memory; persistent directory |
| **L2 structural** | structural hash of the canonical NIR image ([13 §7.2](13-nir-spec.md); names, not ids; portable pointers; code-affecting options; extension versions) + backend + LLVM target triple, data layout, target CPU and feature string (+ the spliced-bitcode hash for `inlining` payloads) | after conversion | code generation, via a matching native payload; a hit's payload is used only if its compatibility descriptor matches ([07 §2.2](07-serialization.md)), otherwise the entry's NIR image is recompiled | persistent directory |

- **Lookup order.** L1 is looked up before tracing; L0 (by the
  configured backend, §2 "One entry for all tiers") and then L2 after
  conversion; L1 and L2 look for the tier-1 backend's payload first
  ([11 §4.6](11-tiered-compilation.md)).
- **What L1 stores.** An L1 entry holds the canonical NIR image of every
  compiled module, whatever tier and backend compiled it, plus optional
  native payloads per backend; in 0.4 only tier 1 (MLIR) produces payloads,
  so L1 holds no tier-0 payload ([11 §4.6](11-tiered-compilation.md)). On an L1 miss the image (without a
  payload) is stored right after conversion, so a warm L1 hit skips tracing
  even when only tier 0 ever ran (`manual` promotion,
  `engine.backend=asmjit`). A tier-1 payload is added to the entry when
  promotion finishes; the entry is replaced atomically (§3).

### L1: semantic key (#528)

- **The caller's key must cover** the choice between interchangeable bodies,
  captures and specialization choices. Neither function names nor an IR hash
  replace it. It need not cover the bodies themselves: they change with the
  build of the application, which item 0 below identifies.
- **The L1 key** is computed before tracing, so it hashes only what is
  known before a trace exists. It is `XXH3_128bits_withSeed(input, length,
  0)` over:
  0. the build of the code that can be traced: `u32 length`, bytes that
     identify the main executable, the object that contains Nautilus and
     every loaded object whose dynamic symbols name Nautilus, sorted. An
     object is identified by its GNU build ID (`LC_UUID` on macOS), or by a
     hash of its read-only segments if it has no build ID. Without this item a
     rebuilt application with the same keys ran the code of the previous
     build. Where the objects cannot be identified there is no L1;
  1. `engine.cache.key`: `u32 length`, bytes;
  2. the code-affecting options block: every option whose registry entry
     has `affectsCode` (M1.4a), with defaults filled in and `resolve` hooks
     applied (so `gpu.device=auto` is hashed as the device it resolved to at
     engine construction, [17 §4.1](17-gpu.md)), encoded exactly as
     item 2 of the structural hash ([13 §7.2](13-nir-spec.md)), so setting
     an option to its default changes nothing;
  3. application options (keys not in the registry), because Nautilus
     cannot tell whether traced code reads them: `u32` count, then per key,
     sorted by name bytes, `u32 nameLength`, name, `u32 valueLength` and the
     value's string form;
  4. the declared exports, the functions registered on the module, sorted by
     name bytes: `u32 nameLength`, name, and the signature's type words
     ([13 §4.5.1](13-nir-spec.md)) as the tracer derives them from the C++
     signature (`u32` result, `u32` count, parameters);
  5. the declared imports (`importFunction`, [13 §4.4.4](13-nir-spec.md)),
     known before tracing because the exporters are compiled first (the
     import graph is acyclic): `u32` count, then per import, sorted by
     (module name, function name) bytes, `u32` length + module name, `u32`
     length + function name, the import's signature type words (as in item
     4), and the exporter's 16-byte structural hash
     ([13 §7.2](13-nir-spec.md), over its self-contained image; computed
     once per compiled exporter and memoized). A module without imports
     writes count 0. Promoting an exporter does not change its structural
     hash, so it does not invalidate its importers' entries.

  The entry stores the key and `engine.cache.key` (descriptor keys 8 and
  7, [07 §2.2](07-serialization.md)); a hit compares both in full.
- **Checked on the stored entry at hit**, because they are either unknown
  before tracing or affect only payloads:
  - extensions (`name@version`): the image's `extensions` section must load
    against this process's registry ([13 §8.4](13-nir-spec.md), `NIR-L010`
    to `NIR-L012`; an unavailable type instance still loads and uses its
    fallbacks, unless it appears in a signature that needs a C ABI type,
    which fails `NIR-V035`); otherwise the hit is a miss with reason `incompatible`,
    and the module is traced and the entry replaced;
  - the actual core and cache-provider builds (descriptor keys 2 and 3);
  - per payload, the LLVM version, target triple, data layout, target CPU
    and feature string (`engine.mlir.targetCpu`,
    [07 §2](07-serialization.md)), and for code spliced by the `inlining`
    plugin's hooks the hash of the spliced bitcode
    ([07 §2.2](07-serialization.md)).

  Missing or changed identities fail closed. A changed application build,
  option, export, import (including a changed exporter), extension or
  application option is a miss. A changed core or provider
  build, target, CPU, feature string or spliced bitcode makes only the
  entry's native payloads unusable: they are never executed, and the entry's NIR image is
  recompiled, still without tracing (D12, [07 §2.2](07-serialization.md)).
- **The caller provides the binding environment before lookup.** A native
  hit skips the callable, so captured handles and scalar certifications
  cannot be revalidated at hit time (#529).
- **Measured in #529:** 1500/1500 warm requests were native hits, with no
  tracing, IR, bytecode, optimization or code generation. The full
  NebulaStream suite took 87 s warm against 262 s cold-disabled, **−67%**.
- **Options:** `engine.cache.directory`, `engine.cache.key`. The deprecated
  aliases `engine.Blob.CacheDir` and `engine.Blob.CacheKey` are normalized;
  conflicting values are rejected before tracing.

#### L1 in memory

- **In front of the directory,** and without one: the L1 key maps to the
  module (its `Persistence`) and its structural hash. With a hit in L0 behind
  it, a request with a known key costs the hash of the key and two lookups:
  no file is read, nothing is canonicalized, and the cost does not depend on
  the size of the module.
- **Portable modules only** ([07 §5](07-serialization.md)), the same as in
  the directory. The key vouches for the code that is traced, not for the
  addresses in it: the next request with the key may have captured another
  object. Modules with a name or with imports are not kept either; their
  code belongs to one place in the module registry.
- **Checked at a hit:** the runtime bindings, as for an entry of the
  directory.
- **Single flight:** a request with a key that nobody has traced yet makes
  others with the same key wait, bounded by `engine.cache.waitMs`, until the
  module is known; they go on to L0, which has a single flight of its own.
  The flight ends with a trace that fails. That the module of a key is not
  portable is remembered, and nobody waits for such a key.
- **Bounds:** `engine.cache.memoryEntries` and `engine.cache.memoryBytes`,
  LRU, separate from those of L0. An entry whose code is still in L0 shares
  the module with it. A key that is only ever found in memory marks its
  entry in the directory as used every 10 minutes.

### L2: structural key (new)

- **No caller key needed, and safe by construction:** NIR fully determines
  the generated code, and the key includes options, extension versions and
  the backend.
- **Cheap:** hashing a flat image is one linear pass over contiguous memory
  after canonicalization ([02 §3.6](02-nir.md)).
- **Catches what L1 cannot express:** structurally equal queries from
  different call sites or sessions.
- **Only for backends with native payloads** (MLIR/LLVM in 0.4,
  [07 §2](07-serialization.md)). For the other backends, recompiling from
  NIR is about as cheap as loading, so they use L0 in-process and L1 (which
  stores their NIR image) to skip tracing.
- **Payloads that used the `inlining` hooks** join L2 with the spliced
  bitcode's hash in the key ("Shapes" below); payloads that are not
  persistable ([07 §2](07-serialization.md)) are never stored, and their
  modules use L0 only.
- **Collisions:** a 128-bit hash, plus a full image comparison on hit
  (images are small and flat).
- **Shapes.** The L2 key is not that of the module but of its *shape*:
  the module with every `pointers` entry *i* that is a callee, a thunk, a
  destructor or a traced address replaced by a mode-1 entry named
  `nautilus.cache.local.<i>`, whatever mode it had. This is sound because
  a persistable payload imports every `pointers` entry as the symbol
  `__nautilus_ptr_<i>` ([07 §2.1](07-serialization.md)) and no pass folds
  on the value of a `ptr.const`: the code does not depend on the address.
  The payload is compiled from the module as traced, and a hit links it
  with the `pointers` table of the requesting module, so each module runs
  with its own addresses. Entries are numbered in the order of first use,
  so which uses share an address is part of the shape. Modules that
  differ only in addresses (an operator handler, a captured object, the
  functions they call) share one entry, in one process and across
  processes and builds.
  - **Where the code depends on the function itself,** the backend says
    so (`NirBackend::payloadDependence`). A function that the `inlining`
    plugin inlines has the name `nautilus.cache.code.<i>.inline:<hash>`,
    with the hash of its bitcode ([07 §2](07-serialization.md)), so that
    only modules that inline the same code share. A function whose calls
    a handler of the backend expands by its address has no such identity:
    its entry stays as it is, named by build ID or by the application, and
    a raw address there leaves the module without a shape.
  - **Not covered:** a `RawProcessValue` constant (an integer computed
    from an address is in the code), entries of extension payloads, and a
    module that itself uses a `nautilus.cache.` name. A module with raw
    addresses is never stored at L1, where the key would have to vouch
    for them; the statistic `cache.rawAddresses` marks it.
- **In memory** (`engine.cache.relink`). The artifacts of L2 are kept in the
  memory of the engine too, in front of the directory or without one, so
  that modules of one shape share the code within a process. Bounds:
  `engine.cache.memoryEntries` and `engine.cache.memoryBytes`, LRU,
  separate from those of L0 and L1. A hit costs the shape, its image and
  hash, and the link. It is off by default, because every module pays for
  the shape before its first code, and an engine whose modules never differ
  only in addresses would keep code that nobody asks for.
  A module that waited for another thread to generate the code of its shape
  counts as a hit of L2, not as a miss, with a directory too.
  - **One object per shape.** What is kept is the artifact without its
    image, and the image beside it for the comparison. The modules that
    are linked from it share the artifact, as what a save writes again
    ([07 §2](07-serialization.md)); the machine code is linked for each.
  - **L0 keeps such a module from its second request on.** An L0 entry
    keeps the code of its module alive to spare a compile. A module whose
    code was linked from the artifact of its shape, or was just kept as
    that artifact, is made again in 0.2 ms, and one with addresses of its
    own is never asked for again: 1024 entries of them held 120 MB (117 kB
    each, x86-64). The first compile of such a module therefore only
    records its key, with a weak reference: an equal module shares the code
    while something runs it. The second request makes it an entry, whether
    it found the reference or linked the code again. The records have
    bounds of their own, of the size of those of L0, and their eviction is
    not counted. A module that was compiled while there was no code for its
    shape, at tier 0 before the first promotion say, is an entry at once.
  - **Of this build.** An artifact is kept once the checks of the
    descriptor ([07 §2.2](07-serialization.md)) have passed: what this
    engine generated, or what it read from the directory and may run.
    An entry that is found in memory marks its file as used every
    10 minutes, as a key of L1 does.
  - **Names for this process.** A function whose calls a handler expands
    by its address, and that has no name, leaves a module without a shape
    ("Shapes" above). In memory it is named
    `nautilus.cache.address.<address>`: within one process the address is
    the function, and with it the handler. A shape with such a name is
    kept in memory only and is neither read from nor written to the
    directory, where the address would mean another function. Entries of
    extension payloads stay excluded: what lies at such an address is read
    when the code is generated, and may change while the address stays.
  - **An image that stays in the process is not verified** when it is read
    back for the shape: it is the module that the backend compiles in any
    case. With a directory it is verified, as its readers will.
  - **Tiering.** A lookup finds the code that a promotion kept, and the
    module starts at tier 1 ([11 §4.6](11-tiered-compilation.md)). Before
    there is code, each module of the shape starts at tier 0, and the
    single flight of the promotions generates the code once. Linking the
    code of a module of 700 instructions takes less than its tier-0
    compile with `asmjit` (0.5 ms against 0.7 ms with the trace, x86-64);
    for a small module it takes longer (0.3 ms against 0.05 ms).
  - **Other backends.** `asmjit` and `tbc` generate code in about the time
    that the shape and the link take: 0.7 ms and 0.4 ms for tracing and
    compiling a module of 700 instructions, against 0.1 ms for the shape
    and 0.2 ms for the link (x86-64; `mlir` compiles it in 50 ms). A
    relocatable form of their code would save a fraction of a millisecond
    per module at best, and with tiering a module of a known shape skips
    tier 0 in any case. `cpp` takes 20 ms and more, nearly all of it the
    system compiler, and is for debugging.
- **Other builds** (`engine.cache.acrossBuilds`). A payload is bound to
  the build that made it ([07 §2.2](07-serialization.md)) because nothing
  else is known to mean the same in two builds. With shapes, the key of an
  L2 entry no longer names the build: what is left are the lowerings and
  the runtime of Nautilus, and what the application registers by address.
  With the option, the L2 key covers a hash of the source of Nautilus and
  its plugins, taken when the cache plugin is built, in place of the build
  check, and the application promises the rest. An application that is
  built again finds the code of every module whose trace and inlined
  functions did not change.

### L0: in-process (new)

- **Same construction as L2** ([13 §7](13-nir-spec.md)), over the module
  with its pointers in whatever mode they were resolved. L0 and L2 keys
  therefore differ for modules with `ProcessLocal` pointers (L2 has their
  shape, "Shapes" above). Serves
  repeated compiles inside one process (operators recompiled per query)
  with no filesystem involved.
- **The L0 key also hashes the binding environment,** because in-process
  code keeps binding addresses as immediates
  ([07 §2.1](07-serialization.md), [05 §5.2](05-backends.md)): after the
  13 §7.3 hash and the backend name, a `u32` count, then per binding in
  `bindings` order its name bytes (`u32` length + bytes) and its `u64`
  address. Two queries with equal NIR but different operator state
  therefore miss each other.
- **An L0 entry owns** the executable together with its data-object
  placement ([13 §4.10](13-nir-spec.md)), its `funcaddr` stubs
  ([13 §5.7](13-nir-spec.md)), its import slots
  ([13 §4.4.2](13-nir-spec.md)) and its tier state. A module that hits L0
  shares them and holds a reference; promotion
  ([11 §4.6](11-tiered-compilation.md)) happens once per entry and every
  module that shares the entry sees it. The entry's code, data and stubs
  are freed when the last such module is released *and* the entry is
  evicted. Evicting an entry that modules still share only removes it from
  the lookup table. `CompiledModule::promote()` on any sharing module
  promotes the entry for all of them.
- **One entry for all tiers.** The backend in the L0 key is the module's
  configured backend (`engine.backend`, or under tiering the pair
  `engine.tier0.backend`/`engine.tier1.backend`), never the tier currently
  installed. Promotion installs tier 1 into the entry's tier state and
  never creates a second entry, so the data placement, stubs and import
  slots that every tier's code refers to belong to exactly one entry.
- **An L0 entry pins its exporters** like an importer
  ([13 §4.4.2](13-nir-spec.md)), so an import name in its key always
  refers to the module its slots are bound to. Registering a module under
  a name that only L0 entries still pin first evicts those entries.
- **Cost:** enabling L0 adds canonicalization (compaction, reordering,
  interning, itself a full rewrite) and the hash to the compile path. It is
  recorded as `cache.hashMs` ([10 §3](10-observability.md)) and budgeted at
  0.05 µs/op on the corpus (§5).
- **Bounded** by entry count and bytes, with LRU eviction.

### Modules with imports ([13 §4.4](13-nir-spec.md))

- **L0** keys an importer by its in-memory canonical form, where imports
  count only by name, signature and assumed attributes. Promoting an
  exporter does not invalidate it, and the exporter cannot be replaced
  while the entry pins it (§"L0: in-process").
- **L1 and L2** store self-contained artifacts, which bundle every import
  ([13 §8.5](13-nir-spec.md)). The L2 key covers the bundled bodies; the L1
  key covers each exporter's structural hash (item 5 of the L1 key). Either
  way a changed exporter makes its importers miss once and store new
  entries.
- **Inlined imports:** compiled code that inlined an imported function adds
  the exporter's structural hash to its key ([13 §4.4.3](13-nir-spec.md)).

## 3. Storage

Storage keeps #528's model:

- private, effective-user-owned directories and files;
- pinned directory descriptors; no symlink traversal;
- bounded reads;
- atomic publication by `renameat`;
- one cooperative lock per directory to publish (`flock` on Linux and
  macOS, so the same code runs on both 0.4 platforms); reading takes none.

It departs from #528 in two points, which both cost most of the time of a
store or a hit and gained nothing (§3.1): there is no manifest, and nothing
is `fsync`ed. LLVM's ThinLTO cache and ccache do without either as well.

Caches are trusted executable input. There is no authentication and no
protection against hostile same-UID writers. There are no network-filesystem
guarantees.

### 3.1 Bounds, corruption and failures

- **Size bound.** `engine.cache.maxBytes` (default 1 GiB) bounds the
  directory. The time of an entry's last use is the modification time of
  its file, which nothing else needs, as entries are replaced and never
  changed (the access time would not do on `noatime` mounts). A hit sets it
  at most once per minute and takes no lock. When a new entry does not fit,
  the store removes entries, least recently used first, until a tenth of the
  bound is free, so that most stores need not look at the other entries.
- **The bytes in use** are noted in the file `usage` (magic, CRC32C, total,
  time of the last scan; 24 bytes, written in place under the lock). It only
  saves the scan of the directory: a store does the scan if the file is
  missing, damaged or older than an hour, or if the entry would not fit. A
  process that dies between two steps, or a file that somebody deletes,
  makes the total wrong for at most an hour. A store therefore costs the
  same however many entries there are; with the manifest it was
  proportional to their number, and so was a hit.
- **Eviction under concurrency.** A reader that already opened the file
  keeps reading it (POSIX unlink semantics, on Linux and macOS); a reader
  that loses the race finds no file and records a miss with reason
  `absent`.
- **Atomic replace.** A new entry is written to a uniquely named temporary
  file in the same directory and published by `renameat` over the entry's
  name (atomic on Linux and macOS). Without `fsync` a power failure can
  leave an entry empty or torn. Its checksum shows that, and it is made
  again like any corrupt entry: losing a cache entry costs one compile,
  syncing cost about 1 ms per store. Temporary files older than an hour are
  removed by the next scan.
- **Corrupt or incompatible entries** (checksum, descriptor, stale build
  identity, CPU mismatch) are a miss with their reason. The new result
  replaces the entry atomically, so entries left behind by
  an upgrade are replaced on first use and otherwise age out by the size
  bound. For a stale payload with a valid image (D12) the image is still
  used, and only the payload is rebuilt.
- **Store failures** (`ENOSPC`, `EACCES`, a lock timeout) are a miss with
  reason `storeFailed`, never an error. The compiled module is returned
  normally. The compile reports only what it knows at once (an unusable
  directory, an entry beyond the bound, a full queue); the counters have the
  failures of the writer thread (§3.2) too.

### 3.2 Stores in the background

- **A thread per cache** writes the entries. Whoever compiles, or promotes,
  queues the artifact and goes on: neither the file system nor the lock of
  another process holds up a compile.
- **Lookups see the queue,** so within an engine an entry exists from the
  moment it is stored. A second artifact for a name that is still queued
  replaces the first: the image and the payload of a module that is promoted
  quickly are written once.
- **Bounded:** 64 MiB of images and payloads. Beyond that a store is
  refused and counts as failed.
- **At the end** of the engine, after its promotions, the queue is written.
  If a store fails then, the rest is dropped, so that a lock that is held
  elsewhere costs `engine.cache.waitMs` once.
  `nautilus::cache::waitForStores` waits for the queue earlier.

## 4. Integration

- **Opt-in:** `ENABLE_CACHE_PLUGIN` (default off) builds the cache provider
  (`nautilus::nautilus-cache`), selected through the injected `JITCompiler`
  strategy (`nautilus::cache::createCompiler(options)`), as in #528. With no
  cache configured, nothing changes.
- **L0 and L2 are part of the same provider.** L0 can be enabled without a
  directory.
- **Ineligible modules** (provenance, [07 §5](07-serialization.md)) compile
  normally from the already-traced NIR. There is never a second trace.
- **Single flight.** Concurrent misses on the same L0 or L2 key are single
  flight: the second caller waits for the first's code generation, bounded
  by `engine.cache.waitMs`, and then compiles itself. Of two processes that
  store one entry the last one wins.
- **Statistics:** for every lookup, the hit or miss level and a reason
  (keyless, ineligible, incompatible, cpuMismatch, corrupt, storeFailed,
  fallback). Failed requests stay in the denominator.

## 5. Exit criteria (M5)

- **Warm wall time ≤ 40% of cold wall time** on the NebulaStream suite
  (§5.1). This is what "60% faster" means: time −60%, not a 1.6x speedup.
  #529 measured −67% against `cold-disabled`.
- An L2 hit for a structurally equal module compiled under a different key.
- An L1 hit with `manual` promotion and no tier 1 skips tracing.
- An importer misses L1 after its exporter changed and was re-registered
  in a new process (L1 key item 5).
- At L0, two modules with equal NIR and binding names but different
  binding addresses miss each other; two modules that share an L0 entry
  keep running after either one is released, and the entry's code, data
  and stubs are freed only after both are released and the entry is
  evicted (ASan clean).
- All of #528's storage, compatibility and concurrency tests ported and
  green, plus tests for §3.1 and single flight: a truncated and a
  bit-flipped entry are a miss and are replaced; the size bound evicts the
  oldest entry; a read-only and a full directory (a small `tmpfs`) give
  `storeFailed` and a working module; an entry from another build or CPU is
  not executed; two threads missing on one key compile once.
- With L0 enabled, canonicalization plus hashing costs at most 0.05 µs/op
  on the `straight` and `loopBody` corpus cases (reference machine; CI
  tracks the instruction count, [10 §2](10-observability.md)).

### 5.1 Warm NebulaStream measurement

- **Cold:** the suite with the cache plugin enabled
  (`ENABLE_CACHE_PLUGIN=ON`) and an empty cache directory, so cold pays
  the store cost.
- **Warm:** a second run of the suite in fresh processes on the same
  directory.
- **Reported alongside:** `cold-disabled` (no cache plugin), #529's
  baseline.
- Both runs on the reference machine, ASLR on, fresh processes per query
  as in #529, with the same builds of Nautilus and NebulaStream (otherwise
  every payload is stale), default options (tiered, `engine.mlir.targetCpu
  = host`), and the OS page cache not dropped between the runs (as in #529).
- **Metric:** the suite's wall time, median of three cold/warm pairs, each
  pair on a fresh empty directory. The warm run's L1 hit rate and payload
  rejections (`cache.level`, `cache.payloadRejected`) are reported with
  it; a warm run with misses other than `keyless` does not count.
- **Harness:** a `nebulastream-cache` workflow (manual or nightly) that
  runs the suite cold and then warm, and the NebulaStream patch that sets
  `engine.cache.key` per query (the port of #529's NebulaStream branch).
  Both are part of M5.7; the existing `nebulastream.yml` runs the suite
  once, with no cache options.

## 6. Risks

- **The build identity is coarse.** Every change to an object with traced
  functions misses L1 once for all modules, also for those it did not
  change; L2 still has their native code. Loading an object with traced
  functions late (`dlopen`) changes the identity too.
- **An incomplete caller key** causes wrong reuse at L1. It is the caller's
  contract, documented with examples; debug mode can re-trace and compare
  on hit.
- **A cache directory shared across users** is unsupported; it is detected
  and rejected.
