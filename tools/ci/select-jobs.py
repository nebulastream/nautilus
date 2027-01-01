#!/usr/bin/env python3
"""select-jobs: which jobs of .github/workflows/pr.yml run for a change, and what the legs of its matrix build.

  select-jobs.py --event EVENT [--base BRANCH] [--labels JSON] [FILE ...]
  select-jobs.py --self-test

Without file arguments a pull request's files are those that its merge commit (HEAD) changes against its base (HEAD^1),
so a checkout of depth 2 is enough. Prints `jobs=` and `legs=`, JSON for $GITHUB_OUTPUT, and explains the choice in
$GITHUB_STEP_SUMMARY.

There are three tiers:

  stacked  a pull request against a branch other than main and nautilus-0.4, without the label `0.4`: what needs no
           matrix
  pr       every other pull request: the legs that have found errors which no other leg found
  full     a push to main or nautilus-0.4, a pull request against main, one with the label `full-ci`, and one that
           changes the CI itself: also the legs that fail only together with one of `pr`

In the tiers `stacked` and `pr`, RULES leave out what the changed files cannot affect. A push always runs everything:
when pushes follow each other quickly only the last one is tested, and its files alone do not say what changed.
"""
import argparse
import json
import os
import re
import subprocess
import sys

MAIN_BRANCHES = ("main", "nautilus-0.4")

# The jobs besides the matrix (`build-test`), and the tier from which on they run.
JOBS = {
    "components": "stacked",
    "wasm": "stacked",
    "callgrind-gate": "pr",
    "fuzz-replay-smoke": "pr",
    "fuzz-libfuzzer-smoke": "full",
}
TIERS = ("stacked", "pr", "full")

# The legs of the matrix. `flags` also names the ccache: a leg with other flags starts with an empty one.
# What can be tested in one build is in one leg. `wasm` adds the WebAssembly plugin.
UBUNTU, ARM, MACOS = "ubuntu-24.04", "ubuntu-24.04-arm", "macos-26"
LEGS = [
    # Everything that can be enabled: the comparison of the LLVM IR, the GPU plugin, and libnautilus-c with every plugin,
    # which makes everything position independent and which the Rust API is tested on. The next leg has the defaults.
    dict(name="Clang 21, every plugin, LLVM IR, Rust", os=UBUNTU, cc="clang-21", tier="pr",
         flags="-DENABLE_LLVM_IR_TEST=ON -DENABLE_C_API_SHARED_LIBRARY=ON -DENABLE_C_API_RUST_TEST=ON "
               "-DNAUTILUS_C_API_PLUGINS=all -DENABLE_GPU_PLUGIN=ON -DENABLE_CACHE_PLUGIN=ON -DENABLE_RUST_PLUGIN=ON"),
    dict(name="GCC 14", os=UBUNTU, cc="gcc-14", flags="", tier="pr"),
    # Interpreted only: every component of the compiler is replaced by its stub. The stubs are built nowhere else in
    # the tier `pr`, and one that drifts from its declaration goes unnoticed without this leg.
    dict(name="GCC 14, ENABLE_COMPILER=OFF", os=UBUNTU, cc="gcc-14", flags="-DENABLE_COMPILER=OFF", tier="pr"),
    dict(name="macOS", os=MACOS, cc="clang", flags="-DENABLE_GPU_PLUGIN=ON -DENABLE_CACHE_PLUGIN=ON", wasm=True,
         tier="pr"),
    dict(name="ARM, Clang 21", os=ARM, cc="clang-21", flags="-DENABLE_GPU_PLUGIN=ON -DENABLE_CACHE_PLUGIN=ON", wasm=True,
         tier="pr"),
    dict(name="ASan and UBSan, Clang 21", os=UBUNTU, cc="clang-21", wasm=True, tier="pr",
         flags="-DENABLE_ADDRESS_SANITIZER=ON -DENABLE_UB_SANITIZER=ON -DENABLE_CACHE_PLUGIN=ON"),
    # Concurrent compilation and execution, the promotion threads and the sampler of the profiling plugin share state
    # across threads; only TSan catches the data races there. Also the leg with the newest clang, which the lint plugin
    # needs (it is built without the sanitizer).
    dict(name="TSan, Clang 22, lint plugin", os=UBUNTU, cc="clang-22", tier="pr", packages="libclang-22-dev",
         flags="-DENABLE_THREAD_SANITIZER=ON -DENABLE_CACHE_PLUGIN=ON -DENABLE_LINT_PLUGIN=ON"),

    # Of the 173 runs with a failure up to January 2027, those below were the only ones to fail in 4.

    dict(name="GCC 14, ENABLE_TRACING=OFF", os=UBUNTU, cc="gcc-14", flags="-DENABLE_TRACING=OFF -DENABLE_LOGGING=OFF",
         tier="full"),
    # The only leg at -O0 and with assertions: tags are derived from a walk over the frame pointers, so tracing can
    # behave differently there (#450). Neither needs MLIR, and no other leg tests everything without it. -g1 has the
    # lines that ASan prints; the rest of the debug information makes the objects several times larger.
    dict(name="GCC 14, Debug, ASan, no MLIR", os=UBUNTU, cc="gcc-14", wasm=True, tier="full",
         flags="-DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS_DEBUG=-g1 -DENABLE_ADDRESS_SANITIZER=ON "
               "-DENABLE_MLIR_BACKEND=OFF"),
    # Two configurations in one leg: the oldest clang that is tested, and the closures that are safe on iOS (tbc hands
    # out native function pointers by libffi's static trampolines instead of dyncall's callbacks, so that no
    # executable memory is allocated). The other legs have dyncall with a newer clang.
    dict(name="Clang 19, FFI closures", os=UBUNTU, cc="clang-19", flags="-DENABLE_FFI_CLOSURES=ON", tier="full"),
]

# What a changed file can affect; the first rule that matches counts, and a file without one affects everything. The
# values are names of jobs, `test:<directory>` (that directory of nautilus/test, in every leg), `rust` (libnautilus-c
# and the Rust API) and `lint` (the lint plugin), each in the leg that has it.
EVERYTHING = {"everything"}
CI_ITSELF = re.compile(r"^\.github/(workflows/pr\.yml$|actions/)|^tools/ci/")
RULES = [
    # text that nothing compiles (the job `checks` always runs)
    (r"^docs/plans/|^\.claude/|^tools/claude-plugin/|(^|/)(AGENTS|CLAUDE|README)\.md$|^LICENSE|^\.gitignore$", set()),
    (r"^docs/rust-api\.md$", {"components", "rust"}),
    # its code examples are compiled, and the tests of NIR compare options.md with the registry
    (r"^docs/[^/]+\.md$|^tools/(doc-check|agent)/", {"components"}),
    (r"\.md$", set()),
    # these have workflows of their own, or none
    (r"^\.github/workflows/|^\.github/nebulastream/", set()),
    (r"^tools/(playground|vscode-nautilus-ir|benchmark-ui|tpch|gpu-validate|baselines)/", set()),
    (r"^\.github/docker/|^tools/latency/", {"callgrind-gate", "components"}),
    (r"^tools/(stencils|asm-diff)/|^\.clang-tidy$", {"components"}),
    (r"^example/", {"components"}),
    # tests. A source that another test includes, and the harness, are in no rule (--self-test looks for them).
    (r"^nautilus/test/program-tests/(?!MemoryIntrinsicTest)", {"test:program-tests", "components"}),
    (r"^nautilus/test/(execution|tracing|val|extension|pass)-tests/", {"test:\\1-tests", "components"}),
    (r"^nautilus/test/data/(?!nir-run/|nir-conformance/)",
     {"test:program-tests", "test:tracing-tests", "components"}),
    (r"^nautilus/test/fuzz/", {"fuzz-replay-smoke", "fuzz-libfuzzer-smoke", "components"}),
    (r"^nautilus/test/(benchmark|baselines)/", {"callgrind-gate", "components"}),
    # the parts of the repository that nothing else uses
    (r"^plugins/lint/", {"lint", "components"}),
    (r"^plugins/rust/", {"rust"}),
    (r"^plugins/wasm/engine/", {"wasm"}),
]


def effects(path):
    for pattern, names in RULES:
        match = re.search(pattern, path)
        if match:
            return {match.expand(name) for name in names}
    return EVERYTHING


def tier_of(event, base, labels, files):
    if event != "pull_request" or base == "main" or "full-ci" in labels or any(map(CI_ITSELF.search, files)):
        return "full"
    return "pr" if base in MAIN_BRANCHES or "0.4" in labels else "stacked"


def tests_of(leg):
    """The directories whose tests a leg runs that builds everything."""
    has_compiler = not re.search(r"ENABLE_(COMPILER|TRACING)=OFF", leg["flags"])
    plugins = ["std/test", "simd/test", "builtin/test", "profiling/test", "specialization/test"]
    if has_compiler:
        plugins.append("c-api/test")
    if leg["cc"] in ("clang-19", "clang-20", "clang-21"):  # the clangs that the inlining pass supports
        plugins.append("inlining/test")
    if "ENABLE_CACHE_PLUGIN=ON" in leg["flags"]:
        plugins.append("cache/test")
    if leg.get("wasm"):
        plugins.append("wasm")
    return ["nautilus"] + ["plugins/" + plugin for plugin in plugins]


def leg_entry(leg, tier, affected):
    """The matrix entry of a leg, or None when it does not run."""
    if TIERS.index(leg["tier"]) > TIERS.index(tier):
        return None
    everything = tier == "full" or "everything" in affected
    rust = "ENABLE_RUST_PLUGIN=ON" in leg["flags"] and (everything or "rust" in affected)
    lint = "ENABLE_LINT_PLUGIN=ON" in leg["flags"] and (everything or "lint" in affected)
    if everything:
        targets, tests = ["all"], tests_of(leg)
    else:
        directories = sorted(a[len("test:"):] for a in affected if a.startswith("test:"))
        if "ENABLE_COMPILER=OFF" in leg["flags"]:
            directories = [d for d in directories if d != "tracing-tests"]
        tests = ["nautilus/test/" + d for d in directories]
        targets = [t + "/all" for t in tests]
        if rust:
            targets += ["nautilus-c", "plugins/c-api/all", "dynload_s"]
            tests.append("plugins/c-api/test")
        if lint:
            targets.append("plugins/lint/all")
        if not targets:
            return None
    clang = re.match(r"clang-(\d+)$", leg["cc"])
    return {
        "name": leg["name"],
        "os": leg["os"],
        "cc": leg["cc"],
        "cxx": leg["cc"].replace("gcc", "g++").replace("clang", "clang++"),
        "flags": leg["flags"],
        "wasm": leg.get("wasm", False),
        "llvm": clang.group(1) if clang else "",
        "packages": leg.get("packages", ""),
        "rust": rust,
        "lint": lint,
        "mlir": not re.search(r"ENABLE_(COMPILER|TRACING|MLIR_BACKEND)=OFF", leg["flags"]),
        "ccache-size": leg.get("ccache_size", "500MB"),
        "targets": " ".join(targets),
        "tests": " ".join("build/" + t for t in tests),
        # whether this is all that the leg ever builds: only then are the other entries of its ccache of no use
        "complete": everything,
    }


def select(event, base, labels, files):
    """(tier, jobs, legs). `files` is None when they are not known."""
    tier = tier_of(event, base, labels, files or [])
    affected = set(EVERYTHING) if files is None else set().union(*map(effects, files))
    if tier == "full":
        affected = set(EVERYTHING)
    jobs = []
    for job, first in JOBS.items():
        in_tier = TIERS.index(first) <= TIERS.index(tier)
        # a job that changed itself runs in any tier but `stacked`
        if (in_tier and ("everything" in affected or job in affected)) or (tier == "pr" and job in affected):
            jobs.append(job)
    legs = [entry for entry in (leg_entry(leg, tier, affected) for leg in LEGS) if entry]
    return tier, jobs, legs


def summary(tier, jobs, legs, files):
    lines = [f"### Tier `{tier}`", ""]
    if files is not None:
        lines.append(f"{len(files)} changed files. Jobs: {', '.join(jobs) or 'none'}.")
        broad = [f for f in files if effects(f) == EVERYTHING]
        if broad and tier != "full":
            lines.append(f"Everything can be affected by `{broad[0]}`" +
                         (f" and {len(broad) - 1} more." if len(broad) > 1 else "."))
    lines += ["", "| Leg | Builds |", "|---|---|"] if legs else ["", "No leg of the matrix."]
    lines += [f"| {leg['name']} | {leg['targets']} |" for leg in legs]
    return "\n".join(lines) + "\n"


def changed_files():
    """The files of the pull request, or None if HEAD is not its merge commit."""
    parents = subprocess.run(["git", "rev-parse", "HEAD^1", "HEAD^2"], capture_output=True)
    if parents.returncode:
        return None
    # without renames: the old name of a file counts too
    out = subprocess.check_output(["git", "diff", "--name-only", "--no-renames", "-z", "HEAD^1", "HEAD"], text=True)
    return [f for f in out.split("\0") if f]


def self_test():
    problems = []

    def check(what, actual, expected):
        if actual != expected:
            problems.append(f"{what}: got {actual}, expected {expected}")

    pr_legs = [leg for leg in LEGS if leg["tier"] == "pr"]
    every_job = list(JOBS)
    pr_jobs = [j for j in JOBS if JOBS[j] != "full"]

    for event, base, labels, files in [("push", "", [], None), ("pull_request", "main", [], ["docs/options.md"]),
                                       ("pull_request", "nautilus-0.4", ["full-ci"], ["LICENSE"]),
                                       ("pull_request", "x", [], [".github/workflows/pr.yml"])]:
        tier, jobs, legs = select(event, base, labels, files)
        check(f"{event} {base} {labels}", (tier, jobs, len(legs)), ("full", every_job, len(LEGS)))
        check("legs of `full` are complete", [leg for leg in legs if not leg["complete"]], [])
    for files in (["nautilus/src/nautilus/nir/Parser.cpp"], ["plugins/std/src/string.cpp"], ["brand/new/file"], None,
                  ["nautilus/test/common/Golden.cpp"], ["docs/options.md", "CMakeLists.txt"]):
        tier, jobs, legs = select("pull_request", "nautilus-0.4", [], files)
        check(f"{files}", (tier, jobs, len(legs)), ("pr", pr_jobs, len(pr_legs)))
    samples = [
        (["docs/plans/nautilus-0.4/00-overview.md", "AGENTS.md"], [], []),
        (["docs/options.md"], ["components"], []),
        (["example/src/Demo.cpp"], ["components"], []),
        (["plugins/lint/src/LintModule.cpp"], ["components"], ["clang-22"]),
        (["plugins/rust/nautilus-jit/src/val.rs"], [], ["clang-21"]),
        (["plugins/wasm/engine/src/WasmBackend.cpp"], ["wasm"], []),
        (["nautilus/test/fuzz/Oracle.hpp"], ["components", "fuzz-replay-smoke", "fuzz-libfuzzer-smoke"], []),
        ([".github/workflows/benchmark.yml"], [], []),
    ]
    for files, expected_jobs, expected_legs in samples:
        _, jobs, legs = select("pull_request", "nautilus-0.4", [], files)
        check(f"{files}", (jobs, [leg["cc"] for leg in legs]), (expected_jobs, expected_legs))
    _, jobs, legs = select("pull_request", "nautilus-0.4", [], ["nautilus/test/program-tests/LoopTest.cpp"])
    check("a program test", (jobs, {leg["targets"] for leg in legs}, {leg["tests"] for leg in legs}, len(legs)),
          (["components"], {"nautilus/test/program-tests/all"}, {"build/nautilus/test/program-tests"}, len(pr_legs)))
    check("no Rust for a program test", [leg["name"] for leg in legs if leg["rust"]], [])
    _, _, legs = select("pull_request", "nautilus-0.4", [], ["plugins/rust/README.rs", "nautilus/test/val-tests/A.cpp"])
    check("Rust and the tests of val", [leg["targets"] for leg in legs if leg["rust"]],
          ["nautilus/test/val-tests/all nautilus-c plugins/c-api/all dynload_s"])
    _, _, legs = select("pull_request", "nautilus-0.4", [], ["nautilus/test/tracing-tests/TagTest.cpp"])
    check("no tracing tests without the tracer", [leg for leg in legs if "ENABLE_COMPILER=OFF" in leg["flags"]], [])
    check("a stacked pull request", select("pull_request", "a-branch", [], ["CMakeLists.txt"]),
          ("stacked", ["components", "wasm"], []))
    check("a stacked pull request with the label", select("pull_request", "a-branch", ["0.4"], ["CMakeLists.txt"])[0], "pr")
    check("names of the legs are unique", len({leg["name"] for leg in LEGS}), len(LEGS))

    # the workflow has the jobs of this file, and the directories of the rules exist
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    with open(os.path.join(root, ".github", "workflows", "pr.yml"), encoding="utf-8") as f:
        workflow = f.read()
    for job in JOBS:
        if not re.search(rf"^  {job}:$", workflow, re.M) or f"'\"{job}\"'" not in workflow:
            problems.append(f"pr.yml has no job `{job}` that asks whether it is selected")
    # a source of a test that is built alone must not be part of another one: then the other would not be run
    files = subprocess.check_output(["git", "ls-files", "-z", "--", "nautilus", "plugins", "tools"], cwd=root, text=True)
    for path in files.split("\0"):
        if not path.endswith((".cpp", ".hpp", ".h", "CMakeLists.txt")):
            continue
        with open(os.path.join(root, path), encoding="utf-8", errors="replace") as f:
            text = f.read()
        for used in re.findall(r'(?:#include "|\s)((?:\.\./)+[\w./-]*-tests/[\w.-]+\.[ch]pp)', text):
            used = os.path.normpath(os.path.join(os.path.dirname(path), used))
            directory = "/".join(used.split("/")[:3])
            if not path.startswith(directory + "/") and effects(used) != EVERYTHING:
                problems.append(f"{path} uses {used}: a change of that must select everything")
    for problem in problems:
        print("self-test:", problem)
    print("self-test ok" if not problems else f"self-test: {len(problems)} problems")
    return 1 if problems else 0


def main():
    parser = argparse.ArgumentParser(description="select the CI jobs for a change")
    parser.add_argument("files", nargs="*", help="changed files (default: those of the merge commit HEAD)")
    parser.add_argument("--event", help="the event of GitHub, e.g. push or pull_request")
    parser.add_argument("--base", default="", help="the branch that the pull request is against")
    parser.add_argument("--labels", default="[]", help="the labels of the pull request, a JSON list")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not args.event:
        parser.error("--event is required")
    files = args.files or (changed_files() if args.event == "pull_request" else None)
    tier, jobs, legs = select(args.event, args.base, json.loads(args.labels) or [], files)
    print("jobs=" + json.dumps(jobs))
    print("legs=" + json.dumps(legs))
    text = summary(tier, jobs, legs, files)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as f:
            f.write(text)
    else:
        print(text, file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
