#!/usr/bin/env python3
"""Run a small, stable compression performance guard for CI."""

from __future__ import annotations

import pathlib
import statistics
import subprocess
import tempfile
import time

from helpers import ROOT_DIR, default_spring_binary, env_or_default_path

INPUT_FASTQ = ROOT_DIR / "tests" / "data" / "sample.fastq"
RUN_COUNT = 3
MAX_MEDIAN_SECONDS = 60.0
RUN_TIMEOUT_SECONDS = 120.0


def spring_bin() -> pathlib.Path:
    """Return the configured SPRING2 executable path."""

    return env_or_default_path("SPRING_BIN", default_spring_binary())


def benchmark_compression(binary: pathlib.Path) -> float:
    """Compress the fixed sample three times and return the median wall time."""

    if not INPUT_FASTQ.is_file():
        raise FileNotFoundError(f"Performance fixture is missing: {INPUT_FASTQ}")

    elapsed_seconds: list[float] = []
    with tempfile.TemporaryDirectory(prefix="spring2-perf-regression-") as temp_dir:
        for run_number in range(1, RUN_COUNT + 1):
            archive = pathlib.Path(temp_dir) / f"run-{run_number}.sp"
            command = [
                str(binary),
                "-c",
                "--R1",
                str(INPUT_FASTQ),
                "-o",
                str(archive),
                "-t",
                "1",
                "-q",
                "lossless",
                "--assay",
                "dna",
            ]

            started_at = time.perf_counter()
            try:
                result = subprocess.run(
                    command,
                    check=False,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    timeout=RUN_TIMEOUT_SECONDS,
                )
            except subprocess.TimeoutExpired as exc:
                raise RuntimeError(
                    f"Performance run {run_number} exceeded "
                    f"{RUN_TIMEOUT_SECONDS:.0f} seconds."
                ) from exc
            elapsed = time.perf_counter() - started_at

            if result.returncode != 0:
                raise RuntimeError(
                    f"SPRING2 performance run {run_number} failed "
                    f"(exit code {result.returncode}):\n{result.stdout}"
                )
            if not archive.is_file() or archive.stat().st_size == 0:
                raise RuntimeError(
                    f"SPRING2 performance run {run_number} produced no archive."
                )

            elapsed_seconds.append(elapsed)
            print(f"Run {run_number}/{RUN_COUNT}: {elapsed:.2f}s", flush=True)

    return statistics.median(elapsed_seconds)


def main() -> int:
    """Run the performance guard and fail on a major slowdown."""

    binary = spring_bin()
    if not binary.is_file():
        raise FileNotFoundError(f"SPRING2 executable is missing: {binary}")

    median_seconds = benchmark_compression(binary)
    print(
        f"Median compression time: {median_seconds:.2f}s "
        f"(limit: {MAX_MEDIAN_SECONDS:.0f}s)"
    )
    if median_seconds > MAX_MEDIAN_SECONDS:
        raise SystemExit(
            "Performance regression: median compression time exceeded the limit."
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
