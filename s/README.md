# Scripts

`update-test-references.sh [build directory]` updates the reference files that tests compare with: the traces
(`nautilus/test/data/<category>/nir`), the LLVM IR (`.../llvm-ir`), the NIR images and the device code of the GPU plugin.
How the tests use them is in [`nautilus/test/README.md`](../nautilus/test/README.md).

Run it after an intentional change of the tracer, of the generated code or of the LLVM version, read `git diff`, and
commit the files on their own.
