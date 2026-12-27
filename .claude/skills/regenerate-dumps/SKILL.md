---
name: regenerate-dumps
description: Update the reference files of the tests (the traces of the test functions as pre-SSA NIR, LLVM IR, NIR images, GPU sources) when a change intentionally alters them. Use when nautilus-program-tests or another test fails with a difference from a file in a data/ directory, or after changing the tracer, the NIR printer or the LLVM lowering.
---

# Regenerate reference files

Tests compare with files in `nautilus/test/data/` and `plugins/*/test/data/`, all through
`nautilus/test/common/Golden.hpp`. A trace is `<category>/nir/<name>.nir`, compared by the section `nir` of the
`PROGRAM_TEST` of that name (built with Clang only); the LLVM IR is `<category>/llvm-ir/<name>.ll`, compared by the
section `llvm-ir` (`-DENABLE_LLVM_IR_TEST=ON`). A test never writes a reference file unless `NAUTILUS_UPDATE_GOLDEN` is
set. `nautilus/test/README.md` has the details.

## Rules

- **An update is its own commit,** never mixed with the behavior change
  that caused it. Reviewers diff the files separately.
- **Every changed file must be explained** by the change: read the diff of
  each. An unexpected change is a bug, not a dump to update.
- Short-circuit builds (`-DENABLE_SHORT_CIRCUIT_BOOL=ON`) use sibling files
  named `<name>.shortcircuit.nir`; update them with that configuration.
- Use an optimized build without coverage or sanitizers: inlining decides which
  copies are recorded, so another configuration can give another trace.

## Steps

1. `s/update-test-references.sh [build directory]` builds the tests that have reference files, rewrites the files that
   differ, and runs the tests again.
2. For one file:
   ```bash
   NAUTILUS_UPDATE_GOLDEN=1 ./build/dev/nautilus/test/program-tests/nautilus-program-tests "loop-tests/sumLoop" -c nir
   ```
   (`=new` also creates a file that does not exist yet; name the program, or every program gets one.)
3. `git diff --stat` and read every changed file.
4. Commit only the `data/` directories with a message naming the cause, for
   example "Regenerate trace dumps for folded branch probabilities".
