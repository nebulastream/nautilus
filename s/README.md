# Scripts Directory

Utility scripts for regenerating test reference files in Nautilus.

## Scripts

### `regenerate-test-references.sh` (Wrapper)

Regenerates all test reference files (trace + LLVM IR).

```bash
./s/regenerate-test-references.sh              # All references
./s/regenerate-test-references.sh --trace-only # Trace only
./s/regenerate-test-references.sh --ir-only    # LLVM IR only
```

Calls the individual scripts below.

---

### `regenerate-trace-data.sh`

Regenerates the trace references, the pre-SSA NIR of every traced test function.

```bash
./s/regenerate-trace-data.sh                # builds and uses build/dev
./s/regenerate-trace-data.sh <build dir>
```

Runs `nautilus-tracing-tests` once to find the references that differ, deletes those, runs it again to write them, and a third time to verify. References that still match are not touched. In a build with `ENABLE_SHORT_CIRCUIT_BOOL` it updates the `.shortcircuit.nir` files.

---

### `regenerate-llvm-ir-data.sh`

Regenerates LLVM IR test references.

```bash
./s/regenerate-llvm-ir-data.sh
```

Deletes all `.ll` files from `nautilus/test/llvm-ir-test/reference-ir/` and reruns tests to regenerate them.

**Verify:** `cd build && ctest --test-dir nautilus -R "LLVM IR Test" --output-on-failure`

---

## When to Use

Use these scripts when:
- Intentionally changing code generation or compiler output
- Updating optimization phases
- Upgrading LLVM/MLIR versions
- Fixing bugs that affect generated code

**⚠️ Warning:** These scripts delete reference files. Always review changes before committing.

## Test Reference Structure

**Trace tests:** `nautilus/test/data/{category}/nir/*.nir`
- One category per group of test functions: bool-tests, cast-tests, control-flow-tests, loop-tests, …
- The pre-SSA NIR of the function; `nautilus-nir-opt` reads it

**LLVM IR tests:** `nautilus/test/llvm-ir-test/reference-ir/*.ll`
- Normalized LLVM IR files (machine-specific attributes removed)
