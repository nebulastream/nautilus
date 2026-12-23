#!/usr/bin/env python3
"""Validates the GPU plugin on a machine with a GPU and writes a report (17-gpu.md §4.8, §5.3).

    cmake --preset dev -DENABLE_GPU_PLUGIN=ON && cmake --build --preset dev
    python3 tools/gpu-validate/gpu-validate.py --device metal|cuda [--build-dir build/dev]

Runs the tests of the plugin, the GPU mode of the fuzzer, on CUDA the tests under compute-sanitizer, and the benchmarks
against hand-written kernels, and writes plugins/gpu/validation/<date>-<device>.md and .json. Everything in a report was
measured by the run that wrote it; what did not run is listed as "not run" and keeps the verdict from being PASS.

--dry-run does the same on the host, small, to check this tool: no GPU, no times, no verdict, and never a file in
plugins/gpu/validation/.
"""

import argparse
import datetime
import json
import os
import pathlib
import platform
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
VALIDATION = ROOT / "plugins" / "gpu" / "validation"
STEPS = ["tests", "fuzzer", "fuzzer-edge", "memcheck", "racecheck", "synccheck", "benchmark"]
SANITIZERS = {
    "memcheck": ["--tool", "memcheck", "--leak-check", "no"],
    "racecheck": ["--tool", "racecheck", "--racecheck-report", "all"],
    "synccheck": ["--tool", "synccheck"],
}
MIN_THROUGHPUT = 0.90  # of the hand-written kernel
MAX_LAUNCH = 1.10  # times a direct dispatch
GPU_TEST = "Device behavior on the GPU"


def output_of(*command, any_exit_code=False):
    """What a command prints, or None if it cannot run or fails."""
    try:
        done = subprocess.run(command, capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return done.stdout.strip() if any_exit_code or done.returncode == 0 else None


def cache_value(build, name):
    try:
        text = (build / "CMakeCache.txt").read_text()
    except OSError:
        return None
    found = re.search(rf"^{re.escape(name)}:[^=]*=(.*)$", text, re.M)
    return found.group(1) if found else None


def machine(build):
    """Machine, OS and toolchain. No host or user names: reports are committed."""
    compiler = cache_value(build, "CMAKE_CXX_COMPILER")
    version = output_of(compiler, "--version") if compiler else None
    info = {
        "architecture": platform.machine(),
        "os": platform.platform(),
        "compiler": version.splitlines()[0] if version else None,
        "buildType": cache_value(build, "CMAKE_BUILD_TYPE"),
        "commit": output_of("git", "-C", str(ROOT), "rev-parse", "HEAD"),
        "cleanTree": output_of("git", "-C", str(ROOT), "status", "--porcelain", "--untracked-files=no") == "",
    }
    if sys.platform == "darwin":
        info["model"] = output_of("sysctl", "-n", "hw.model")
        info["cpu"] = output_of("sysctl", "-n", "machdep.cpu.brand_string")
        info["os"] = f"macOS {output_of('sw_vers', '-productVersion')} ({output_of('sw_vers', '-buildVersion')})"
        info["virtualized"] = output_of("sysctl", "-n", "kern.hv_vmm_present") != "0"
    else:
        try:
            cpu = re.search(r"^model name\s*:\s*(.*)$", pathlib.Path("/proc/cpuinfo").read_text(), re.M)
            info["cpu"] = cpu.group(1) if cpu else None
        except OSError:
            info["cpu"] = None
        virtual = output_of("systemd-detect-virt", any_exit_code=True)  # it fails when it prints "none"
        info["virtualized"] = virtual != "none" if virtual else None
        info["nvidiaSmi"] = output_of("nvidia-smi", "--query-gpu=name,driver_version,vbios_version", "--format=csv,noheader")
        sanitizer = output_of("compute-sanitizer", "--version")
        info["computeSanitizer"] = sanitizer.splitlines()[-1] if sanitizer else None
    return info


def binary(build, *parts):
    path = build.joinpath(*parts)
    return path if path.exists() else None


def run_step(name, command, env, log_dir, check=None):
    """Runs a command with its output in a log file; the result for the report."""
    print(f"-- {name}: {' '.join(map(str, command))}", flush=True)
    done = subprocess.run([str(c) for c in command], env={**os.environ, **env}, capture_output=True, text=True)
    (log_dir / f"{name}.log").write_text(done.stdout + done.stderr)
    problem = None
    if done.returncode != 0:
        problem = f"exit code {done.returncode}"
    elif check:
        problem = check(done.stdout + done.stderr)
    if problem:
        print("\n".join((done.stdout + done.stderr).splitlines()[-40:]), file=sys.stderr)
    return {"status": "failed" if problem else "passed", "detail": problem or "", "stdout": done.stdout}


def not_run(why):
    return {"status": "not run", "detail": why, "stdout": ""}


def run_steps(args, build, log_dir):
    device, results = args.device, {}
    require = {} if args.dry_run else {"NAUTILUS_GPU_REQUIRE_DEVICE": device}
    if device == "metal" and not args.dry_run:
        # the checks of Metal, for the tests; they would distort the benchmarks
        require.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="1")
    if device == "cuda" and not args.dry_run:
        require["NAUTILUS_GPU_REQUIRE_NVRTC"] = "1"
    tests = build / "plugins" / "gpu" / "test"
    benchmark = binary(tests, "gpu-validate", "nautilus-gpu-benchmark")

    def on_device(text):
        if args.dry_run or f"{device} (device)" in text:
            return None
        return f"the fuzzer did not run on the {device} device"

    for step in STEPS:
        if args.only and step not in args.only:
            results[step] = not_run("left out with --only")
        elif step == "tests":
            results[step] = run_step(step, ["ctest", "--test-dir", tests, "--output-on-failure", "--timeout", "1200",
                                            "--label-exclude", "fuzz"], require, log_dir)
        elif step.startswith("fuzzer"):
            program = binary(tests, "nautilus-gpu-fuzz-replay")
            if program is None:
                results[step] = not_run("nautilus-gpu-fuzz-replay is not built")
                continue
            env = {**require, "NAUTILUS_FUZZ_ITERATIONS": "20" if args.dry_run else str(args.fuzz)}
            if step == "fuzzer-edge":
                env["NAUTILUS_FUZZ_EDGE_ARITH"] = "1"
            results[step] = run_step(step, [program], env, log_dir, on_device)
        elif step in SANITIZERS:
            if device != "cuda":
                results[step] = not_run("CUDA only")
            elif args.dry_run:
                results[step] = not_run("needs an NVIDIA GPU")
            elif shutil.which("compute-sanitizer") is None:
                results[step] = not_run("compute-sanitizer is not on PATH")
            else:
                results[step] = run_step(step, ["compute-sanitizer", *SANITIZERS[step], "--error-exitcode", "9",
                                                tests / "nautilus-gpu-execution-tests", GPU_TEST], require, log_dir)
        elif benchmark is None:
            results[step] = not_run("nautilus-gpu-benchmark is not built")
        else:
            command = [benchmark, "--device", device] + (["--dry-run"] if args.dry_run else [])
            results[step] = run_step(step, command, {}, log_dir)
    return results


def evaluate(benchmark):
    """The §4.8 targets for the output of a measuring nautilus-gpu-benchmark: rows, and whether all are met."""
    rows, met = [], True
    for b in benchmark["benchmarks"]:
        generated, hand = b["generatedMs"]["median"], b["handWrittenMs"]["median"]
        ratio = hand / generated if generated > 0 else 0.0
        ok = b["generatedCorrect"] and b["handWrittenCorrect"] and ratio >= MIN_THROUGHPUT
        met = met and ok
        rows.append({"name": b["name"], "generatedMs": generated, "handWrittenMs": hand, "throughput": ratio,
                     "gigabytesPerSecond": b["bytes"] / generated / 1e6 if generated > 0 else 0.0,
                     "compileMs": b["compileMs"], "met": ok})
    launch = benchmark["launch"]
    ratio = launch["nautilusUs"]["median"] / launch["directUs"]["median"]
    overhead = {"nautilusUs": launch["nautilusUs"]["median"], "directUs": launch["directUs"]["median"], "ratio": ratio,
                "met": ratio <= MAX_LAUNCH}
    return rows, overhead, met and overhead["met"]


def verdict(report):
    """What keeps the run from being a validation (§5.3); nothing if it is one."""
    problems = []
    needed = [s for s in STEPS if report["device"] == "cuda" or s not in SANITIZERS]
    for step in needed:
        result = report["steps"][step]
        if result["status"] != "passed":
            problems.append(f"{step}: {result['status']}" + (f" ({result['detail']})" if result["detail"] else ""))
    if report["steps"]["benchmark"]["status"] == "passed" and not report["targetsMet"]:
        problems.append("a target of the benchmarks is not met")
    if report["machine"]["virtualized"] is not False:
        problems.append("the machine is virtualized, or it is unknown whether it is: its times are reported only")
    if not report["machine"]["cleanTree"] or not report["machine"]["commit"]:
        problems.append("the source tree has changes that are not committed")
    if report["machine"]["buildType"] != "Release":
        problems.append(f"the build type is {report['machine']['buildType']}, not Release")
    return problems


def markdown(report):
    out = [f"# GPU validation: {report['device']}, {report['date']}", ""]
    if report["dryRun"]:
        out += ["**DRY RUN on the host. No GPU was used, nothing was measured. This is not a validation.**", ""]
    elif report["problems"]:
        out += ["**Verdict: NOT PASSED**", ""] + [f"- {p}" for p in report["problems"]] + [""]
    else:
        out += ["**Verdict: PASSED**", ""]
    benchmark = report.get("benchmark")
    out += ["| | |", "|---|---|"]
    if benchmark:
        out += [f"| Device | {benchmark['device']['name']} |", f"| Toolchain | {benchmark['device']['toolchain']} |"]
    out += [f"| {key} | {'unknown' if value is None else value} |" for key, value in report["machine"].items()]
    out += ["", "| Step | Result |", "|---|---|"]
    for step, result in report["steps"].items():
        out.append(f"| {step} | {result['status']}{': ' + result['detail'] if result['detail'] else ''} |")
    if benchmark and report["dryRun"]:
        out += ["", "| Kernel | Generated: results | Hand-written: results |", "|---|---|---|"]
        words = {True: "correct", False: "WRONG", None: "not run"}
        for b in benchmark["benchmarks"]:
            out.append(f"| {b['name']} | {words[b['generatedCorrect']]} | {words[b['handWrittenCorrect']]} |")
    elif benchmark:
        out += ["", f"{benchmark['elements']} elements, medians of {benchmark['rounds']} rounds, device time.", "",
                "| Kernel | Generated (ms) | Hand-written (ms) | Throughput | GB/s | Device compile (ms) | "
                f"At least {MIN_THROUGHPUT:.0%} |", "|---|---|---|---|---|---|---|"]
        for r in report["results"]:
            out.append(f"| {r['name']} | {r['generatedMs']:.3f} | {r['handWrittenMs']:.3f} | {r['throughput']:.1%} | "
                       f"{r['gigabytesPerSecond']:.1f} | {r['compileMs']:.1f} | {'yes' if r['met'] else 'NO'} |")
        launch = report["launch"]
        out += ["", f"A launch takes {launch['nautilusUs']:.2f} us, a direct dispatch of the same pipeline "
                f"{launch['directUs']:.2f} us: {launch['ratio']:.1%} (target: at most {MAX_LAUNCH:.0%}, "
                f"{'met' if launch['met'] else 'NOT met'})."]
        out += ["", "| Kernel | Resources |", "|---|---|"]
        for b in benchmark["benchmarks"]:
            for k in b["kernels"]:
                out.append(f"| {k['name']} | {', '.join(f'{key} {v}' for key, v in k.items() if key != 'name')} |")
    return "\n".join(out) + "\n"


def make_report(args, steps, machine_info, date):
    report = {"device": args.device, "date": date, "dryRun": args.dry_run, "machine": machine_info,
              "steps": {name: {k: r[k] for k in ("status", "detail")} for name, r in steps.items()}}
    text = steps["benchmark"]["stdout"]
    if text.strip().startswith("{"):
        report["benchmark"] = json.loads(text)
        if report["benchmark"]["dryRun"] != args.dry_run:
            raise SystemExit("the benchmark ran in another mode than this script")
        if not args.dry_run:
            report["results"], report["launch"], report["targetsMet"] = evaluate(report["benchmark"])
    if not args.dry_run:
        report["problems"] = verdict(report)
    return report


def output_directory(args):
    """Where the report goes. A dry run has no report in the repository's validation directory."""
    output = (args.output or VALIDATION).resolve()
    if args.dry_run:
        if args.output is None:
            raise SystemExit("--dry-run needs --output, a directory for its report")
        if output == VALIDATION.resolve() or VALIDATION.resolve() in output.parents:
            raise SystemExit(f"a dry run is not a validation: it writes nothing to {VALIDATION}")
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--device", required=True, choices=["metal", "cuda", "cpu", "emulator"])
    parser.add_argument("--build-dir", type=pathlib.Path, default=ROOT / "build" / "dev")
    parser.add_argument("--output", type=pathlib.Path, help=f"directory of the report (default: {VALIDATION})")
    parser.add_argument("--dry-run", action="store_true", help="check the tool on the host; not a validation")
    parser.add_argument("--only", action="append", choices=STEPS, help="run only this step; the verdict cannot be PASSED")
    parser.add_argument("--fuzz", type=int, default=2000, help="programs of each run of the fuzzer")
    args = parser.parse_args()
    if args.device in ("cpu", "emulator") and not args.dry_run:
        parser.error("only a dry run can use a device on the host")
    output = output_directory(args)
    build = args.build_dir.resolve()
    if not (build / "CMakeCache.txt").exists():
        parser.error(f"{build} is not a build directory")

    date = datetime.date.today().isoformat()
    logs = build / "gpu-validate-logs" / f"{args.device}{'-dry-run' if args.dry_run else ''}"
    logs.mkdir(parents=True, exist_ok=True)
    report = make_report(args, run_steps(args, build, logs), machine(build), date)

    output.mkdir(parents=True, exist_ok=True)
    base = output / f"{'DRY-RUN-' if args.dry_run else ''}{date}-{args.device}"
    base.with_suffix(".json").write_text(json.dumps(report, indent=1) + "\n")
    base.with_suffix(".md").write_text(markdown(report))
    print(markdown(report))
    print(f"report: {base}.md, logs: {logs}")
    if any(r["status"] == "failed" for r in report["steps"].values()):
        return 1
    return 0 if args.dry_run or not report["problems"] else 1


if __name__ == "__main__":
    sys.exit(main())
