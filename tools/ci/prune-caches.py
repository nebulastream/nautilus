#!/usr/bin/env python3
"""prune-caches: delete the ccaches of a ref that nothing restores any more.

  prune-caches.py REF          keep the newest cache of each configuration
  prune-caches.py REF --all    delete all of them: REF is the merge branch of a pull request that was closed
  prune-caches.py --self-test

Every job saves its ccache under a new key, as GitHub's caches cannot be changed, and restores the newest. The older
ones only fill the 10 GB of the repository, and what GitHub then evicts are the caches that were used least recently:
those of other branches, whose next run starts from nothing. Needs `gh` with the permission `actions: write`, and
$GITHUB_REPOSITORY.
"""
import json
import os
import re
import subprocess
import sys

# ccache-action appends the time, the callgrind gate the commit
SUFFIX = re.compile(r"-(\d{4}-\d\d-\d\dT[\d:.]+Z|[0-9a-f]{40})$")


def superseded(caches, everything=False):
    """Those of `caches` (objects of GitHub's API) to delete."""
    newest = {}
    ours = [c for c in caches if c["key"].startswith("ccache-") and SUFFIX.search(c["key"])]
    if everything:
        return ours
    for cache in ours:
        # the version stands for the paths and the compression: only caches that agree in it replace each other
        name = (SUFFIX.sub("", cache["key"]), cache["version"])
        if name not in newest or cache["created_at"] > newest[name]["created_at"]:
            newest[name] = cache
    return [c for c in ours if c not in newest.values()]


def self_test():
    def cache(number, key, created, version="v"):
        return {"id": number, "key": key, "created_at": created, "version": version}

    caches = [
        cache(1, "ccache-build-test-gcc-14--end-2027-01-01T11:40:55.449Z", "2027-01-01T11:41:00Z"),
        cache(2, "ccache-build-test-gcc-14--end-2027-01-01T12:40:55.449Z", "2027-01-01T12:41:00Z"),
        cache(3, "ccache-build-test-gcc-14-FLAG-end-2027-01-01T10:40:55.449Z", "2027-01-01T10:41:00Z"),
        cache(4, "ccache-callgrind-gate-" + "a" * 40, "2027-01-02T00:00:00Z"),
        cache(5, "ccache-callgrind-gate-" + "b" * 40, "2027-01-01T00:00:00Z"),
        cache(6, "mlir-22.1.8-Linux-X64", "2026-01-01T00:00:00Z"),
        cache(7, "ccache-build-test-gcc-14--end-2027-01-01T09:40:55.449Z", "2027-01-01T09:41:00Z", "w"),
    ]
    ok = [c["id"] for c in superseded(caches)] == [1, 5] and \
        [c["id"] for c in superseded(caches, True)] == [1, 2, 3, 4, 5, 7] and superseded([]) == []
    print("self-test ok" if ok else "self-test: the wrong caches are deleted")
    return 0 if ok else 1


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    if len(sys.argv) < 2 or sys.argv[2:] not in ([], ["--all"]):
        print(__doc__, file=sys.stderr)
        return 2
    path = f"repos/{os.environ['GITHUB_REPOSITORY']}/actions/caches"
    caches = []
    while True:
        page = subprocess.check_output(["gh", "api", "-X", "GET", path, "-f", f"ref={sys.argv[1]}", "-f", "per_page=100",
                                        "-f", f"page={len(caches) // 100 + 1}"])
        found = json.loads(page)["actions_caches"]
        caches += found
        if len(found) < 100:
            break
    freed = 0
    for cache in superseded(caches, "--all" in sys.argv):
        # another run may have deleted it in the meantime
        if subprocess.run(["gh", "api", "-X", "DELETE", f"{path}/{cache['id']}", "--silent"]).returncode == 0:
            freed += cache["size_in_bytes"]
            print(f"deleted {cache['key']} ({cache['size_in_bytes'] / 1e6:.0f} MB)")
    print(f"{len(caches)} caches of {sys.argv[1]}; freed {freed / 1e6:.0f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
