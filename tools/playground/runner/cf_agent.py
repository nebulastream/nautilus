#!/usr/bin/env python3
"""HTTP front-end for the playground runner inside a Cloudflare Container.

The docker deployment starts one throw-away runner container per job and
lets `docker run` provide the sandbox (see server/src/sandbox/dockerRunner.ts).
A Cloudflare Container instance is itself a micro-VM that the Worker talks to
over HTTP, so this agent plays the role of `docker run`: it takes a job,
runs the unchanged entrypoint.sh as the unprivileged `runner` user and
returns the artifacts as a single JSON document.

  GET  /health   -> 200 once the agent is listening
  POST /compile  -> {"source": str, "backend": str, "options": {...}}
  POST /tool     -> {"files": {"request": str, "user_module.cpp" | "module": str}},
                    a job of the runner's tool mode (tool.cpp)

Both answer with {"exitCode", "timedOut", "manifest", "document",
"compileStderr", "linkStderr", "runStderr", "runStdout", "sandboxMs"}, where
`manifest` is what a compile left and `document` what the tool mode did.

Jobs run strictly one at a time per instance. Between jobs the agent kills
every process owned by the runner user and wipes /in, /work and /out, so
nothing user code leaves behind can influence the next job.
"""

import json
import os
import pwd
import re
import shutil
import signal
import stat
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Optional

PORT = int(os.environ.get("PORT", "8080"))
ENTRYPOINT = os.environ.get("PG_ENTRYPOINT", "/opt/playground/entrypoint.sh")
JOB_TIMEOUT_S = int(os.environ.get("CONTAINER_TIMEOUT_S", "120"))
# The source as JSON, which can take two bytes per character, and the arguments of a run.
MAX_BODY = 2 * int(os.environ.get("SOURCE_MAX_BYTES", "131072")) + 512 * 1024
RUNNER_USER = "runner"
DIRS = ("/in", "/work", "/out")
BACKENDS = {"mlir", "cpp", "tbc", "asmjit", "cuda", "metal"}
TOOL_FILES = {"request", "user_module.cpp", "module"}
READ_LIMIT = 128 * 1024  # same cap assemble.ts applies to diagnostics
MANIFEST_LIMIT = 64 * 1024 * 1024  # and to the manifest or result
# Pass pipelines (MLIR `--pass-pipeline` / LLVM `-passes=` syntax). No `/`, quotes
# or `$`, so a pass option cannot name a path outside the job's working directory.
PIPELINE_RE = re.compile(r"[A-Za-z0-9_.,<>(){}=:; -]{0,2000}")

# Mirrors the docker flags: --ulimit fsize/core/nofile. `ulimit -f` counts
# 512-byte blocks in dash. exec keeps the entrypoint the direct child so the
# process-group kill below reaches everything it spawned.
LAUNCH = "ulimit -f 524288; ulimit -c 0; ulimit -n 256; exec " + ENTRYPOINT

_job_lock = threading.Lock()
_runner = pwd.getpwnam(RUNNER_USER)


def _reset_dirs() -> None:
    for d in DIRS:
        if os.path.isdir(d):
            for name in os.listdir(d):
                path = os.path.join(d, name)
                if os.path.isdir(path) and not os.path.islink(path):
                    shutil.rmtree(path, ignore_errors=True)
                else:
                    try:
                        os.unlink(path)
                    except OSError:
                        pass
        else:
            os.makedirs(d)
        os.chown(d, _runner.pw_uid, _runner.pw_gid)
        os.chmod(d, 0o755 if d == "/in" else 0o700)


def _kill_runner_processes() -> None:
    # Reap anything the job daemonised out of its process group.
    subprocess.run(["pkill", "-KILL", "-u", str(_runner.pw_uid)], check=False)


def _read_regular(name: str, limit: int) -> Optional[bytes]:
    """At most `limit` bytes of a regular file in /out, None if there is none.

    The user's code wrote the directory and this process is root: a symbolic link would show a file the code could not
    read, a FIFO would block, and the size of a file is up to the code.
    """
    try:
        fd = os.open(os.path.join("/out", name), os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC)
    except OSError:
        return None
    try:
        if not stat.S_ISREG(os.fstat(fd).st_mode):
            return None
        with os.fdopen(fd, "rb", closefd=False) as f:
            return f.read(limit)
    except OSError:
        return None
    finally:
        os.close(fd)


def _read(name: str) -> str:
    data = _read_regular(name, READ_LIMIT + 1)
    if data is None:
        return ""
    text = data[:READ_LIMIT].decode("utf-8", errors="replace")
    return text if len(data) <= READ_LIMIT else text + "\n… (truncated)"


def _read_json(name: str):
    data = _read_regular(name, MANIFEST_LIMIT)
    try:
        return json.loads(data) if data is not None else None
    except ValueError:
        return None


def compile_env(backend: str, options: dict) -> dict:
    """The environment of a compile: the options of the driver, see entrypoint.sh."""
    env = {"PG_BACKEND": backend}
    if options.get("enableInlining"):
        env["PG_ENABLE_INLINING"] = "1"
    if options.get("enableLICM"):
        env["PG_ENABLE_LICM"] = "1"
    if options.get("enableStrengthReduction"):
        env["PG_ENABLE_STRENGTH_REDUCTION"] = "1"
    if options.get("enableVectorization"):
        env["PG_ENABLE_VECTORIZATION"] = "1"
    if options.get("enableDwarf"):
        env["PG_ENABLE_DWARF"] = "1"
    for key, var in (("mlirPassPipeline", "PG_MLIR_PASSES"), ("llvmPassPipeline", "PG_LLVM_PASSES")):
        pipeline = options.get(key)
        if isinstance(pipeline, str) and pipeline:
            if not PIPELINE_RE.fullmatch(pipeline):
                raise ValueError(f"invalid {key}")
            env[var] = pipeline
    iterations = options.get("maxPipelineIterations")
    if isinstance(iterations, int) and 1 <= iterations <= 8:
        env["PG_MAX_ITERATIONS"] = str(iterations)
    return env


def run_job(files: dict, job_env: dict) -> dict:
    _reset_dirs()
    for name, text in files.items():
        path = os.path.join("/in", name)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        os.chown(path, _runner.pw_uid, _runner.pw_gid)

    env = {
        "PATH": "/usr/local/bin:/usr/bin:/bin",
        "HOME": "/work",
        "PG_HOME": "/opt/playground",
        "PG_OPT_LEVEL": "-O0",
        **job_env,
    }

    started = time.monotonic()
    timed_out = False
    proc = subprocess.Popen(
        ["/bin/sh", "-c", LAUNCH],
        cwd="/work",
        env=env,
        user=_runner.pw_uid,
        group=_runner.pw_gid,
        extra_groups=[],
        start_new_session=True,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        exit_code = proc.wait(timeout=JOB_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        timed_out = True
        exit_code = None
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait()
    finally:
        _kill_runner_processes()
    elapsed_ms = round((time.monotonic() - started) * 1000)

    result = {
        # A signal death is reported as the shell would: 128 + signal.
        "exitCode": None if exit_code is None else (128 - exit_code if exit_code < 0 else exit_code),
        "timedOut": timed_out,
        "manifest": _read_json("manifest.json"),
        "document": _read_json("result.json"),
        "compileStderr": _read("compile_stderr.txt"),
        "linkStderr": _read("link_stderr.txt"),
        "runStderr": _read("run_stderr.txt"),
        "runStdout": _read("run_stdout.txt"),
        "sandboxMs": elapsed_ms,
    }
    _reset_dirs()
    return result


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):  # keep container logs quiet
        pass

    def _send(self, status: int, payload) -> None:
        body = payload if isinstance(payload, bytes) else json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/health":
            self._send(200, {"ok": True})
        else:
            self._send(404, {"error": "not found"})

    def do_POST(self):
        if self.path not in ("/compile", "/tool"):
            self._send(404, {"error": "not found"})
            return
        length = int(self.headers.get("Content-Length", "0"))
        if length <= 0 or length > MAX_BODY:
            self._send(413, {"error": "bad body size"})
            return
        try:
            req = json.loads(self.rfile.read(length))
            if self.path == "/compile":
                source, backend, options = req["source"], req["backend"], req.get("options") or {}
                if not isinstance(source, str) or backend not in BACKENDS or not isinstance(options, dict):
                    raise ValueError
                files, env = {"user_module.cpp": source}, compile_env(backend, options)
            else:
                files, env = req["files"], {}
                if not isinstance(files, dict) or "request" not in files or not TOOL_FILES.issuperset(files) or not all(
                    isinstance(text, str) for text in files.values()
                ):
                    raise ValueError
        except (ValueError, KeyError, TypeError):
            self._send(400, {"error": "invalid request"})
            return
        with _job_lock:
            try:
                result = run_job(files, env)
            except Exception as exc:  # report, never crash the agent
                self._send(500, {"error": f"agent failure: {exc}"})
                return
        self._send(200, result)


if __name__ == "__main__":
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
