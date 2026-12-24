# Nautilus Playground

A Godbolt-style web UI for exploring the Nautilus compilation pipeline. Users
write a Nautilus module (real `val<T>` C++ code with multiple functions), hit
**Compile**, and inspect every stage:

- the **execution trace** captured while the traced functions run once,
- the trace **after SSA construction**,
- the **IR** right after trace-to-IR conversion,
- the IR **after each optimization pass** (constant folding, algebraic
  simplification, branch folding, empty-block elimination, block merging,
  DCE, block-argument pruning, plus the opt-in LICM/CSE/strength-reduction),
  and after the two terminal passes — no-throw inference and exception-region
  preparation,
- an interactive **control-flow graph** for any IR-bearing stage, landing pads
  included,
- and the **final backend code**: MLIR + LLVM IR, generated C, bytecode,
  tiered bytecode, or AsmJit assembly.

Everything the pipeline prints today is rendered as such: the module's
`declare` region and the function attributes `FunctionAttributeInferencePass`
derives, `alloca[N]` / `func_addr` / indirect calls, the trace's
`CALL_WITH_EXCEPTION_HANDLING` with its `unwind[...]` destructor list, and the
`-> pad_N` links into a function's `exception_region:` section. See
`docs/exception_handling.md` for what the exception-handling dialect means; the
"Exception handling & landing pads" example is the shortest way to see it.

The "Passes & debug" menu also has an opt-in **DWARF debug info** toggle
(MLIR backend only, maps to the engine's `debug` option) so the
MLIR/LLVM IR stages show the `!dbg`/`llvm.dbg.value` annotations the backend
emits when debug info is on.

Nautilus itself needs **zero changes** — everything is driven through the
engine's existing options (`dump.all`, `ir.dumpAfterEachPass`,
`engine.backend`, …).

## Architecture

```
browser ──> Caddy ──> API server (Node/Fastify)        tools/playground/server
                          │  queue, rate limit, cache
                          ▼
                 ephemeral runner container            tools/playground/runner
                 (one per compile job)
                   1. clang++ user_module.cpp   (PCH-accelerated)
                   2. link with prebuilt driver + libplayground_core.so
                   3. run driver: trace → SSA → IR → passes → backend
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
  boilerplate. All registered functions share one trace, one IR graph, and
  one optimization run.
- **Runner image** (`runner/Dockerfile.runner`) bakes in the expensive work
  once: the full nautilus build with all five backends (the MLIR toolchain
  tarball downloads at image-build time), pre-linked into
  `libplayground_core.so`, plus a precompiled header for the public API.
  A request only compiles the user TU (~1–3 s with the PCH), links one
  object, and runs the driver once.
- **Stage capture**: the driver enables `dump.all` + `ir.dumpAfterEachPass`,
  compiles, then scans `$TMPDIR/dump/*/` (one compile produces two dump
  directories — frontend and backend — each with its own compilation-unit
  id) and writes a single `manifest.json`. Per-pass dumps are only written
  when a pass changed the IR and show the state after the last fixed-point
  iteration in which it fired; the UI labels them accordingly.
- **Graph view**: the React app reuses the IR parser and Mermaid CFG builder
  from `tools/vscode-nautilus-ir` (via a ~50-line `vscode` shim aliased in
  Vite), so a CFG can be rendered for *every* IR stage client-side — more
  than the engine's own `dump.graph` provides. Landing pads are drawn as
  detached nodes joined by dotted `unwind` edges, since they are off the
  normal control-flow path.
- **Keeping up with the dialect**: the IR and trace formats are defined by
  `IRGraph.cpp` and `ExecutionTrace.cpp`. When they change, the parser
  (`tools/vscode-nautilus-ir/src/parser.ts`), its TextMate grammar, and the
  playground's mirrored Monarch grammars in `web/src/monaco/languages.ts` all
  need the same update; the stage table in `runner/manifest.hpp` needs a row
  per new pass that can dump.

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
| `POST /api/compile` | `{source, backend: mlir\|cpp\|tbc\|asmjit, options?}` → `202 {jobId}` or `200 {cached, result}` |
| `GET /api/jobs/:id` | `{status, queuePosition?, result?, error?}` |
| `GET /api/jobs/:id/events` | Server-sent events for status transitions |
| `GET /api/examples` | Curated example gallery |
| `GET /api/meta` | Backends, pass options, limits |

The result payload contains ordered `stages` (`{key, title, phase, lang,
order, text, truncated}`), `diagnostics` (failure phase + captured
stdout/stderr; clang errors map onto editor squiggles), and `timings`.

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

Unlike the web UI, which still shows the 0.3 pipeline, the tools run the NIR
pipeline, the default of the engine.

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
`npm run test:e2e` runs every tool against the real runner; it needs docker,
the runner image and, in `FUZZ_REPLAY`, the path of `nautilus-fuzz-replay`
(`-DENABLE_FUZZER_REPLAY=ON`). `E2E_BACKENDS` lists the backends of the image
to use (`asmjit,tbc,cpp`). An image can be made from a runner that was built
outside of docker, which is what CI does:

```sh
cmake -S tools/playground/runner -B build/runner/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang-21 -DCMAKE_CXX_COMPILER=clang++-21 -DENABLE_MLIR_BACKEND=OFF
cmake --build build/runner/build --target playground-dist
docker build -f tools/playground/runner/Dockerfile.runner \
  --build-context build=build/runner -t nautilus-playground-runner .
```

(on Ubuntu 24.04, the system of the image).

## Plugins

The runner image ships the `nautilus-std`, `nautilus-simd`, and
`nautilus-specialization` plugins (whole-archive-linked into
`libplayground_core.so` so their registration initializers run), and their
headers are staged into the user include path — playground code can use
`#include <nautilus/std/vector.h>`, `<nautilus/std/cmath.h>`,
`<nautilus/vector.hpp>` (SIMD), and `<nautilus/specialization/...>`. The
inlining plugin is excluded: it requires a Clang pass plugin attached to the
user TU at compile time, which does not fit the prebuilt-core model.

## Permalinks

The Share button compresses the full editor state (source, backend, pass
options) into the URL fragment as `#code=<lz-string>` and copies the link.
Fragments never reach the server; opening a shared link restores the state
and compiles it automatically.

## Not in v1 (planned)

- Dark mode
- Execution panel (run compiled functions with user-provided arguments; the
  MCP server's `run` does)
