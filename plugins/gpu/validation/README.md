# Validation reports of the GPU plugin

`tools/gpu-validate/gpu-validate.py` writes its reports here: one Markdown and one JSON file per run on a machine with a
GPU, named by date and device. Every number in a report was measured by the run that wrote it.

**There is no report yet.** Neither the Metal targets nor any run on NVIDIA hardware have been recorded
(`docs/plans/nautilus-0.4/17-gpu.md` §4.8, §5.3). CUDA stays experimental until a report here passes.

On an Apple-silicon Mac (not a virtual machine), or on a machine with an NVIDIA GPU, NVRTC and `compute-sanitizer`:

```bash
cmake --preset dev -DENABLE_GPU_PLUGIN=ON
cmake --build --preset dev
python3 tools/gpu-validate/gpu-validate.py --device metal   # or cuda
```

The run needs a committed tree and a Release build; the report says `NOT PASSED`, with the reasons, if one of its
steps did not run or a target is not met. Commit both files either way.

`--dry-run --output <directory>` checks the tool on a machine without a GPU. It measures nothing and refuses to write
here.
