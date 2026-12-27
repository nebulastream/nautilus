# Nautilus Playground

A Godbolt-style web UI for exploring the Nautilus compilation pipeline. Users
write a Nautilus module (real `val<T>` C++ code with multiple functions), hit
**Compile**, and inspect every stage:

- the **traced NIR** (pre-SSA), recorded while the functions run once,
- the **NIR after the conversion to SSA**, which already folds constants and
  branches and removes duplicates and dead code,
- the NIR **after each optimization pass** that changed the module. Inlining,
  loop-invariant code motion, strength reduction and the loop vectorizer of
  the SIMD plugin are opt-in; the plugins run passes of their own on modules
  that use them,
- the NIR **after legalization**, if the module has extension operations the
  backend lowers,
- an interactive **control-flow graph** for any NIR stage, landing pads
  included,
- and the **final backend code**: MLIR + LLVM IR, generated C, tiered
  bytecode, or AsmJit assembly.

Around the stages it can

- **link the output to the source**: lines of NIR, MLIR, C, bytecode and
  assembly have the color of the C++ line they come from; hovering one
  highlights its counterparts, and a click jumps to them,
- **run a function** with arguments you enter, on one or more CPU backends,
  and show the result, the buffers after the call and any exception,
- **compare two compiles**: pin a result, then compile for another backend or
  with other passes; the stages, the statistics and the report are shown side
  by side,
- **open NIR**: paste or load a `.nir` dump (`dump.after_nir_conversion=true`
  writes one), see its control-flow graph at once, without a server, and
  compile or run it like C++,
- show the engine's **`explain()` report**: what was decided for the module
  and each function, and why.

The NIR text form is specified in `docs/plans/nautilus-0.4/13-nir-spec.md` §9.
See `docs/exception_handling.md` for how calls that throw run destructors; the
"Exception handling & landing pads" example is the shortest way to see it.

The "Passes & debug" menu also has an opt-in **DWARF debug info** toggle
(MLIR backend only, maps to the engine's `debug` option) so the
MLIR/LLVM IR stages show the `!dbg`/`llvm.dbg.value` annotations the backend
emits when debug info is on.

Everything is driven through options of the engine that any program can set
(`dump.all`, `engine.backend`, `tracing.sourceLocations`, …); see
`docs/options.md`.

## Architecture

```
browser ──> Caddy ──> API server (Node/Fastify)        tools/playground/server
                          │  queue, rate limit, cache
                          ▼
                 ephemeral runner container            tools/playground/runner
                 (one per compile job)
                   1. clang++ user_module.cpp   (PCH-accelerated)
                   2. link with prebuilt driver + libplayground_core.so
                   3. run driver: trace → SSA → passes → backend
                      with every dump enabled → /out/manifest.json
                          │
                          ▼
                 stage artifacts returned as JSON, rendered by the
                 React app (Monaco + Mermaid)          tools/playground/web
```

Key design points:

- **User-code contract**: the user writes one translation unit defining
  `void playground_register(nautilus::engine::NautilusModule&)` — the exact
  module API from `example/src/DemoModules.cpp`, minus the engine
  boilerplate. All registered functions are one NIR module and share one
  optimization run.
- **Runner image** (`runner/Dockerfile.runner`) bakes in the expensive work
  once: the full nautilus build with every backend (the MLIR toolchain
  tarball downloads at image-build time), pre-linked into
  `libplayground_core.so`, plus a precompiled header for the public API.
  A request only compiles the user TU (~1–3 s with the PCH), links one
  object, and runs the driver once.
- **Stage capture**: the driver enables `dump.all`, compiles, then scans
  `$TMPDIR/dump/*/` and writes a single `manifest.json`. A pass has one dump
  per round in which it changed the module, numbered in their order; the UI
  shows each as a diff against the stage before it.
- **Source lines**: `tracing.sourceLocations` makes every dump name the line of
  the user's code in a comment (`; user_module.cpp:12`), which needs line tables
  in the object of the user (`-gline-tables-only -gdwarf-aranges`) and libdw in
  the runner. The web app takes the comments out of the text again
  (`web/src/lib/sourceLines.ts`). The option does not change the code.
- **NIR and calls**: `/api/run`, and `/api/compile` with `input: "nir"`, use the
  tools of the runner that also serve the MCP server (`runner/tool.cpp`), with
  the same rules for what NIR may refer to (see "What a module may refer to").
- **Graph view**: the React app reuses the NIR parser and Mermaid CFG builder
  from `tools/vscode-nautilus-ir` (via a ~50-line `vscode` shim aliased in
  Vite), so a CFG can be rendered for *every* NIR stage client-side — more
  than the engine's own `dump.graph` provides. Landing pads are
  joined by dotted `unwind` edges, since they are off the normal control-flow
  path.
- **Keeping up with the text form**: when `nautilus/src/nautilus/nir/Printer.cpp`
  or `Opcodes.def` changes, the parser (`tools/vscode-nautilus-ir/src/parser.ts`,
  tested by `npm test` there), its TextMate grammar, and the playground's Monarch
  grammar in `web/src/monaco/languages.ts` need the same update; the stage table
  in `runner/manifest.hpp` needs a row per new `dump.*` stage. The dumps of new
  passes need none.

## Threat model & sandboxing

This is designed to run as a **hosted public service**: both the clang
compile of user source (`#include` tricks, template bombs) and the tracing
run (arbitrary C++ executes once) are treated as adversarial. Every job runs
in its own ephemeral container with:

- `--network=none`, `--read-only` rootfs, tmpfs `/work` (512 MB)
- `--memory=2g --cpus=2 --pids-limit=128`
- `--cap-drop=ALL --security-opt=no-new-privileges`, default seccomp profile
- `--ulimit fsize/core/nofile` caps, non-root user
- in-container `timeout`s per phase (compile 60 s / link 15 s / run 20 s)
  and a hard 120 s wall-clock kill from the orchestrator

Server-side controls: 128 KB source cap, per-IP rate limit (10/min), bounded
in-process queue (concurrency ≈ 2, depth 20), and an LRU result cache keyed
by `sha256(source + backend + options)`.

Residual risks and hardening options:

- The API container mounts the Docker socket to spawn runners; compromise of
  the API process means control of the daemon. For hardened deployments set
  `SANDBOX_CMD` to rootless **podman**, or register **gVisor** (`runsc`) as
  the runtime for the runner containers.
- Kernel attack surface remains (syscalls from user code). gVisor or a
  dedicated VM per host mitigates.
- Runner exit codes map failures to phases: 10 compile, 11 link, 12 trace
  timeout/crash, 13 nautilus pipeline error (partial stages still returned).
  NIR that does not parse or verify is the phase `input`.

## Local development

```sh
# 1. Runner image (slow the first time: full nautilus + MLIR build)
docker build -f tools/playground/runner/Dockerfile.runner -t nautilus-playground-runner .

# 2. API server (spawns runner containers via the local docker daemon)
cd tools/playground/server
npm install
npm run dev          # listens on :8080

# 3. Web app (dev server proxies /api to :8080)
cd ../web
npm install
npm run dev          # open http://localhost:5173
```

Smoke-test the runner without the server:

```sh
tools/playground/runner/smoke/run_smoke.sh
```

It compiles the fixtures and every example of the gallery on every backend.
`SMOKE_BACKENDS="cpp tbc asmjit"` leaves out what the image was built without,
and `SMOKE_JOBS` sets how many containers run at a time. CI runs it for each
pull request that changes the runner or the server
(`.github/workflows/playground-mcp.yml`), without MLIR.

## Deployment

```sh
docker build -f tools/playground/runner/Dockerfile.runner -t nautilus-playground-runner .
docker build -f tools/playground/server/Dockerfile -t nautilus-playground-api .
cd tools/playground
# edit Caddyfile (domain) and docker-compose.yml, then:
docker compose up -d
```

## API

| Endpoint | Description |
| --- | --- |
| `POST /api/compile` | `{source, input?: cpp\|nir, backend: mlir\|cpp\|tbc\|asmjit\|cuda\|metal, options?}` → `202 {jobId}` or `200 {cached, result}` |
| `POST /api/run` | `{source, input?, backends: [mlir\|cpp\|tbc\|asmjit], options?, calls: [{function, args}]}` → `202 {jobId}`; results are not cached |
| `GET /api/jobs/:id` | `{status, queuePosition?, result?, error?}` |
| `GET /api/jobs/:id/events` | Server-sent events for status transitions |
| `GET /api/examples` | Curated example gallery |
| `GET /api/meta` | Backends, pass options, limits |

The result of a compile contains ordered `stages` (`{key, title, phase, lang,
order, text, truncated}`), `statistics`, `functions` (`{name, signature,
exported}`), `explanation` (the text of `explain()`), `diagnostics` (failure
phase + captured stdout/stderr; the errors of clang and of the NIR parser map
onto editor squiggles), and `timings`.

The arguments of a call are what the MCP server takes (see "Input" below). The
result of a run contains `results`, one per backend: `{backend, calls: [{function,
result?: {type, value, bits?}, exception?: {type, message}, buffers?}]}`, or
`{backend, error}` if the backend did not get as far as the calls.

## MCP server for agents

`tools/playground/server/src/mcp` serves the playground to coding agents over
the [Model Context Protocol](https://modelcontextprotocol.io). It is a process
that its client starts and talks to over stdin and stdout; it opens no port,
and the hosted API server has no route to it. Every call runs in a container
of its own with the limits of the hosted service (see "Threat model &
sandboxing"); there is no mode without the container.

| Tool | Returns |
|---|---|
| `compile` | the functions with their signatures and the compile statistics, or the diagnostics of clang, the NIR parser, the verifier or the pipeline |
| `stages` | the output of every stage: traced NIR, NIR after conversion and after each pass that changed it, backend output (`stages` selects some of them) |
| `run` | the result, the buffers after the call and any exception of the functions that `calls` names; with `expect`, also whether that is what was expected |
| `benchmark` | compile time and statistics, and the execution time of `calls`, per backend |
| `explain` | the `explain()` report, as JSON and as text |

### Setup

Build the runner image once (see "Local development") and the server:

```sh
cd tools/playground/server && npm ci && npm run build
```

Then register it with the client, with the absolute path of the checkout. For
Claude Code that is
`claude mcp add nautilus-playground -- node /path/to/nautilus/tools/playground/server/dist/mcp/index.js`;
most other clients read a file like this:

```json
{
  "mcpServers": {
    "nautilus-playground": {
      "command": "node",
      "args": ["/path/to/nautilus/tools/playground/server/dist/mcp/index.js"]
    }
  }
}
```

`RUNNER_IMAGE`, `SANDBOX_CMD`, `CONTAINER_TIMEOUT_MS`, `JOB_ROOT`,
`MAX_CONCURRENCY` and `SOURCE_MAX_BYTES` can be set in the `env` of that entry
and mean what they mean for the API server. The image is never pulled.

### Input

A call names its module once:

- `cpp`: a translation unit with `playground_register`, as in the web UI;
- `nir`: NIR text;
- `imagePath` or `imageBase64`: a NIR image, SSA (`saveModule`) or pre-SSA;
- `reproducer`: the JSON file that the fuzzer writes for a finding.

`backends` lists where to compile (`asmjit` if it is left out), `options` sets
engine options by their names in `docs/options.md`, and `timeoutSeconds` lowers
the time limit. For example, to compare two backends:

```json
{
  "nir": "nir 1.0\n\nfunc export @f : (i32) -> i32 {\n^b0(%0: i32):\n  %1 = add %0, 1:i32\n  ret %1\n}\n",
  "backends": ["asmjit", "tbc"],
  "calls": [{"function": "f", "args": [41], "expect": {"result": 42}}]
}
```

Arguments are JSON numbers and booleans, or strings for what JSON cannot say
exactly (`"9223372036854775807"`, `"0x1.8p+1"`, `"nan"`, `"null"`); a pointer
parameter takes `{"buffer": "i32", "values": [1, 2, 3]}`.

Every backend is served by a process of its own inside the container: one that
crashes or does not end is reported as such, and the others still answer. An
answer is a tool error (`isError`) if anything failed that was not expected: a
compile, a call that threw, a crash, a timeout, wrong arguments. A result that
does not match `expect` is not an error but the answer (`"matches": false`).

### What a module may refer to

An image or NIR text comes from another process, so the runner applies the
rules of `loadModule` to both, and rejects the module if any fails: the checks
of the loader and the verifier, no raw address or value of the process that
wrote it (`NIR-L014`), and only native functions the runner knows by name.
Those are the callees of the fuzzer (`nautilus/test/fuzz/Symbols.hpp`); a
module that calls others has to be given as C++.

The container is the boundary, not these checks: C++ runs arbitrary code in
it, including in the process that writes the answer.

### Reproducing a fuzzer finding

```sh
NAUTILUS_FUZZ_REPRODUCER=/tmp/finding nautilus-fuzz-replay crash-1234
```

leaves `/tmp/finding.json` and the pre-SSA image `/tmp/finding.nirimg`
(`nautilus/test/fuzz/README.md`). `run` with
`{"reproducer": "/tmp/finding.json"}` repeats the call on the backend that
disagreed; add `backends` to see whether the others agree, and use `stages` to
find where.

### Tests

`npm test` covers the protocol and the arguments and needs nothing else.
`npm run test:e2e` runs every tool, and the API of the web UI, against the real
runner; it needs docker, the runner image and, in `FUZZ_REPLAY`, the path of `nautilus-fuzz-replay`
(`-DENABLE_FUZZER_REPLAY=ON`). `E2E_BACKENDS` lists the backends of the image
to use (`asmjit,tbc,cpp`). An image can be made from a runner that was built
outside of docker, which is what CI does:

```sh
sudo apt-get install libdw-dev   # source lines in the dumps
cmake -S tools/playground/runner -B build/runner/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang-21 -DCMAKE_CXX_COMPILER=clang++-21 -DENABLE_MLIR_BACKEND=OFF
cmake --build build/runner/build --target playground-dist
docker build -f tools/playground/runner/Dockerfile.runner \
  --build-context build=build/runner -t nautilus-playground-runner .
```

(on Ubuntu 24.04, the system of the image).

## Plugins

The runner image ships the `nautilus-std`, `nautilus-simd`,
`nautilus-specialization` and `nautilus-gpu` plugins (whole-archive-linked into
`libplayground_core.so` so their registration initializers run), and their
headers are staged into the user include path — playground code can use
`#include <nautilus/std/vector.h>`, `<nautilus/std/cmath.h>`,
`<nautilus/vector.hpp>` (SIMD), `<nautilus/specialization/...>` and
`<nautilus/gpu/gpu.hpp>`. The image has no GPU: the `cuda` and `metal` backends
stop after generating the device code, and with the others the kernels are
compiled for the host (`gpu.device=cpu`). The
inlining plugin is excluded: it requires a Clang pass plugin attached to the
user TU at compile time, which does not fit the prebuilt-core model.

## Permalinks

The Share button compresses the full editor state (source, whether it is C++ or
NIR, backend, pass options) into the URL fragment as `#code=<lz-string>` and copies the link.
Fragments never reach the server; opening a shared link restores the state
but does not compile until **Compile** is pressed. Links from the 0.3
playground keep working: its `bc` backend opens as `tbc`, and options 0.4 does
not have are ignored.

## Not in v1 (planned)

- Dark mode
