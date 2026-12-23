# Persist: notes for agents

Saving, inspecting and loading compiled modules (`ModuleImage.cpp`, public API in `include/nautilus/ModuleImage.hpp`;
design in `docs/plans/nautilus-0.4/07-serialization.md`, user guide in `docs/engine.md`).

- `Persistence.hpp` is what a compiled module keeps: the SSA module and the eligibility scan, which runs on first use.
- **Save** = copy the kept module, bundle the imports (`../passes/Bundle.cpp`, through the exporter graph the registry
  keeps), name the raw entries with the save-time namer, set the token, `canonicalize`, `writeImage`. The image is
  process-local exactly when the canonical form keeps the token. Re-saving a loaded module must give the same bytes
  (`ModuleImageTest.cpp`).
- **Load** = `nir::loadImage` with the pointer-resolution callback, the binding check, then `compileLoaded` of the tiered
  compiler. Every check that can fail does so before a backend sees the module, with an `ImageError` carrying the
  `NIR-L` code.
- **Artifacts** (`ArtifactIO.*`, `../nir/Artifact.*`): the `NART` container holds an image and native payloads.
  `saveArtifact` compiles the payload with `CompilationPipeline::compilePayload`; a load tries
  `CompilationPipeline::loadPayload` first. A payload that does not fit is never an error: the reason goes to
  `cache.payloadRejected` and the image is compiled. The `mlir` side is in `../compiler/backends/mlir/MLIRPayload.cpp`
  (compile, link, resolve imports) and `PayloadObject.cpp` (the checks of the object before anything links it). A new
  symbol that LLVM may emit goes on the allowlist there.
- The tests: `ArtifactTest.cpp` in both suites, `nautilus-nir-tests` (`PersistTest.cpp`: eligibility, bundling, inspect summary), `nautilus-execution-tests`
  (`ModuleImageTest.cpp`), `nautilus-image-roundtrip` (the fresh-process test, ctest `image-roundtrip-fresh-process`), and
  the fuzzer's `NAUTILUS_FUZZ_SAVE_LOAD=1` mode.
- Do not write `catch (const std::exception&)` around code that may throw across a library boundary: use
  `compiler::describeCurrentException()` (a `std::runtime_error` was missed that way on macOS).
