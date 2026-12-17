"""Focused tests for benchmark measurement validation and failure reporting."""

from __future__ import annotations

import argparse
import contextlib
import io
import json
import pathlib
import subprocess
import tempfile
import unittest
from unittest import mock

import run_benchmarks


def valid_case() -> dict[str, object]:
    return {
        "library": "xxhash",
        "case": "test",
        "unit": "Mkeys/s",
        "work_per_iteration": 1.0,
        "median_rate": 50.0,
        "min_rate": 50.0,
        "max_rate": 50.0,
        "checksum": 1,
        "samples": [{"seconds": 0.2, "iterations": 10, "rate": 50.0}],
    }


class BenchmarkRunnerTests(unittest.TestCase):
    def test_measurement_requires_consistent_rates_and_minimum_duration(self) -> None:
        run_benchmarks.validate_case(valid_case(), "xxhash", 1, 0.2)
        for field in ("median_rate", "min_rate", "max_rate"):
            with self.subTest(field=field):
                row = valid_case()
                row[field] = 51.0
                with self.assertRaisesRegex(ValueError, "inconsistent"):
                    run_benchmarks.validate_case(row, "xxhash", 1, 0.2)
        with self.assertRaisesRegex(ValueError, "invalid measurement"):
            run_benchmarks.validate_case(valid_case(), "xxhash", 1, 0.3)
        row = valid_case()
        row["samples"] = [{"seconds": 0.2, "iterations": 10, "rate": 49.0}]
        with self.assertRaisesRegex(ValueError, "inconsistent throughput"):
            run_benchmarks.validate_case(row, "xxhash", 1, 0.2)

    def test_failed_native_program_is_not_recorded_as_success(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            output = pathlib.Path(directory) / "failed.json"
            options = argparse.Namespace(
                libraries=["xxhash", "bits"],
                build_dir=pathlib.Path(directory),
                output=output,
                seconds=0.2,
                samples=1,
                size=1024,
                budget=10,
            )
            failure = subprocess.CalledProcessError(
                1,
                ["bench_xxhash"],
                output="partial output\n",
                stderr="preflight failed\n",
            )
            errors = io.StringIO()
            with (
                mock.patch.object(run_benchmarks, "metadata", return_value={}),
                mock.patch.object(
                    run_benchmarks.subprocess, "run", side_effect=failure
                ) as run,
                contextlib.redirect_stdout(io.StringIO()),
                contextlib.redirect_stderr(errors),
                self.assertRaises(subprocess.CalledProcessError),
            ):
                run_benchmarks.measure(options)
            result = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(result["status"], "failed")
            self.assertEqual(result["libraries"], [])
            self.assertEqual(run.call_count, 1)
            self.assertIn("preflight failed", errors.getvalue())

    def test_dedicated_script_cannot_select_another_library(self) -> None:
        with (
            contextlib.redirect_stderr(io.StringIO()),
            self.assertRaises(SystemExit) as error,
        ):
            run_benchmarks.parse_arguments(["bits"], "xxhash")
        self.assertEqual(error.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
