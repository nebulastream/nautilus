#!/usr/bin/env python3
"""Tests of gpu-validate.py without a GPU: the targets, the verdict and the report. The numbers are made up."""

import argparse
import importlib.util
import json
import pathlib
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location("gpu_validate", pathlib.Path(__file__).with_name("gpu-validate.py"))
gv = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gv)


def times(median):
    return {"median": median, "min": median, "max": median}


def benchmark(generated=1.0, launch=10.0, correct=True):
    return {"dryRun": False, "device": {"kind": "cuda", "name": "a made-up device", "toolchain": "none"},
            "elements": 1000, "rounds": 1,
            "benchmarks": [{"name": "k", "generatedCorrect": correct, "handWrittenCorrect": True, "bytes": 12000,
                            "compileMs": 1.0, "generatedMs": times(generated), "handWrittenMs": times(1.0),
                            "kernels": [{"name": "k", "sharedBytes": 0, "registers": 8}]}],
            "launch": {"correct": True, "nautilusUs": times(launch), "directUs": times(10.0)}}


def machine(**changes):
    return {"virtualized": False, "cleanTree": True, "commit": "abc", "buildType": "Release", **changes}


def report(device="cuda", measured=None, steps=None, dry_run=False, **changes):
    args = argparse.Namespace(device=device, dry_run=dry_run)
    results = {step: {"status": "passed", "detail": "", "stdout": ""} for step in gv.STEPS}
    results["benchmark"]["stdout"] = json.dumps(measured or benchmark())
    results.update(steps or {})
    return gv.make_report(args, results, machine(**changes), "2000-01-01")


class Verdict(unittest.TestCase):
    def test_a_clean_run_passes(self):
        result = report()
        self.assertEqual(result["problems"], [])
        self.assertIn("Verdict: PASSED", gv.markdown(result))
        self.assertIn("registers 8", gv.markdown(result))

    def test_targets(self):
        self.assertEqual(report(measured=benchmark(generated=1.1))["problems"], [])  # 91% of the throughput
        self.assertTrue(report(measured=benchmark(generated=1.2))["problems"])
        self.assertEqual(report(measured=benchmark(launch=10.9))["problems"], [])
        self.assertTrue(report(measured=benchmark(launch=11.2))["problems"])
        self.assertTrue(report(measured=benchmark(correct=False))["problems"])

    def test_every_step_has_to_run(self):
        for step in gv.STEPS:
            result = report(steps={step: gv.not_run("a reason")})
            self.assertTrue(any(p.startswith(step) for p in result["problems"]), step)
            self.assertIn("NOT PASSED", gv.markdown(result))
        # the sanitizers exist for CUDA only
        metal = report(device="metal", steps={step: gv.not_run("CUDA only") for step in gv.SANITIZERS})
        self.assertEqual(metal["problems"], [])

    def test_the_machine_has_to_fit(self):
        for change in ({"virtualized": True}, {"virtualized": None}, {"cleanTree": False}, {"buildType": "Debug"},
                       {"commit": None}):
            self.assertTrue(report(**change)["problems"], change)


class DryRun(unittest.TestCase):
    def dry(self):
        measured = benchmark()
        measured["dryRun"] = True
        for key in ("generatedMs", "handWrittenMs", "compileMs", "bytes"):
            del measured["benchmarks"][0][key]
        measured["launch"] = {"correct": True}
        return measured

    def test_it_has_no_verdict_and_no_times(self):
        result = report(measured=self.dry(), dry_run=True)
        self.assertNotIn("problems", result)
        text = gv.markdown(result)
        self.assertIn("This is not a validation", text)
        self.assertNotIn("Verdict", text)
        self.assertNotIn("(ms)", text)

    def test_the_modes_cannot_be_mixed(self):
        with self.assertRaises(SystemExit):
            report(measured=self.dry(), dry_run=False)
        with self.assertRaises(SystemExit):
            report(measured=benchmark(), dry_run=True)

    def test_it_never_writes_a_validation(self):
        for output in (None, gv.VALIDATION, gv.VALIDATION / "sub"):
            with self.assertRaises(SystemExit):
                gv.output_directory(argparse.Namespace(dry_run=True, output=output))
        with tempfile.TemporaryDirectory() as directory:
            gv.output_directory(argparse.Namespace(dry_run=True, output=pathlib.Path(directory)))


if __name__ == "__main__":
    unittest.main()
