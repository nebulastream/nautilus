# Compatibility fixtures

Images and artifacts written by released versions of 0.4, one directory per version. Every later 0.4 build must load and
run them on every backend (D12, `docs/plans/nautilus-0.4/README.md` §5). `CompatTest.cpp` in
`nautilus/test/execution-tests` does this for every file it finds here.

| File | Content |
|---|---|
| `calls.nimg` | loops, a named native callee, one that throws, checked division, a constant table, a binding |
| `types.nimg` | integers and floats of every width, casts, shifts, comparisons, `select` |
| `calls.nart` | the module of `calls.nimg` with a native payload for `generic` x86-64 |

The payload belongs to the build that wrote it, so every other build must reject it (`cache.payloadRejected=buildId`) and
compile the image.

The files hold operations of the core only: `nautilus-execution-tests` does not link the plugins with extension types.

**Files of a released version never change.** If a test fails, the change that made it fail breaks compatibility; the fix
belongs in the reader. The files of a version that is not released yet are rewritten when the format changes. The release
writes a directory for its version (Linux x86-64, a build with MLIR):

```bash
NAUTILUS_COMPAT_OUT=nautilus/test/nir-tests/compat/0.4.0 \
  build/full/nautilus/test/execution-tests/nautilus-execution-tests "[compat-write]"
```

The build that wrote the artifact may use its payload, so the test of the rejection fails in it until the next link.
