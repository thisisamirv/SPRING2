#!/usr/bin/env python3
"""Run stable CI performance checks and collect representative measurements."""

from __future__ import annotations

import datetime
import filecmp
import hashlib
import json
import os
import pathlib
import platform
import statistics
import subprocess
import tempfile
from typing import Any

from helpers import (
    DISK_PATH_SELECTION_MESSAGE,
    ROOT_DIR,
    CommandMetrics,
    default_spring_binary,
    env_or_default_path,
    run_logged_process,
)

INPUT_FASTQ = ROOT_DIR / "tests" / "data" / "fixture_1.fastq"
RUN_COUNT = 3
MAX_MEDIAN_SECONDS = 60.0
RUN_TIMEOUT_SECONDS = 120.0
DEFAULT_REPORT_PATH = (
    ROOT_DIR / "out" / "tests" / "performance" / "performance_regression.json"
)


def spring_bin() -> pathlib.Path:
    """Return the configured SPRING2 executable path."""

    return env_or_default_path("SPRING_BIN", default_spring_binary())


def report_path() -> pathlib.Path:
    """Return the configured JSON report destination."""

    configured = os.environ.get("SPRING_PERFORMANCE_REPORT")
    return pathlib.Path(configured) if configured else DEFAULT_REPORT_PATH


def _sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _command_first_line(command: list[str]) -> str | None:
    try:
        result = subprocess.run(
            command,
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=10,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode != 0:
        return None
    return result.stdout.splitlines()[0] if result.stdout else None


def _git_value(*args: str) -> str | None:
    try:
        result = subprocess.run(
            ["git", *args],
            cwd=ROOT_DIR,
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            timeout=5,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    value = result.stdout.strip()
    return value if result.returncode == 0 and value else None


def _capture_context(binary: pathlib.Path) -> dict[str, Any]:
    binary_info: dict[str, Any] = {"path": str(binary.resolve())}
    if binary.is_file():
        stat = binary.stat()
        binary_info.update(
            {
                "size_bytes": stat.st_size,
                "modified_utc": datetime.datetime.fromtimestamp(
                    stat.st_mtime, datetime.UTC
                ).isoformat(),
                "sha256": _sha256(binary),
                "version": _command_first_line([str(binary), "--version"]),
            }
        )
    cc = os.environ.get("SPRING_PERF_CC") or os.environ.get("CC")
    cxx = os.environ.get("SPRING_PERF_CXX") or os.environ.get("CXX")
    return {
        "captured_utc": datetime.datetime.now(datetime.UTC).isoformat(),
        "source": {
            "commit": os.environ.get("GITHUB_SHA") or _git_value("rev-parse", "HEAD"),
            "ref": os.environ.get("GITHUB_REF_NAME")
            or _git_value("branch", "--show-current"),
        },
        "build": {
            "type": os.environ.get("SPRING_PERF_BUILD_TYPE")
            or os.environ.get("CMAKE_BUILD_TYPE"),
            "cc": cc,
            "cc_version": _command_first_line([cc, "--version"]) if cc else None,
            "cxx": cxx,
            "cxx_version": _command_first_line([cxx, "--version"]) if cxx else None,
            "cmake": _command_first_line(["cmake", "--version"]),
        },
        "runner": {
            "os": os.environ.get("RUNNER_OS") or platform.system(),
            "arch": os.environ.get("RUNNER_ARCH") or platform.machine(),
            "name": os.environ.get("RUNNER_NAME"),
            "image_os": os.environ.get("ImageOS"),
            "image_version": os.environ.get("ImageVersion"),
            "platform_release": platform.release(),
            "processor": platform.processor() or None,
            "cpu_count": os.cpu_count(),
            "github_workflow": os.environ.get("GITHUB_WORKFLOW"),
            "github_run_id": os.environ.get("GITHUB_RUN_ID"),
            "github_run_attempt": os.environ.get("GITHUB_RUN_ATTEMPT"),
        },
        "binary": binary_info,
    }


def _metrics_record(metrics: CommandMetrics) -> dict[str, Any]:
    def rounded(value: float | None) -> float | None:
        return round(value, 4) if value is not None else None

    return {
        "wall_seconds": round(metrics.elapsed_seconds, 4),
        "user_cpu_seconds": rounded(metrics.user_seconds),
        "system_cpu_seconds": rounded(metrics.system_seconds),
        "cpu_percent": metrics.cpu_percent,
        "max_observed_rss_kb": metrics.max_rss_kb,
    }


def _run(command: list[str], label: str) -> CommandMetrics:
    try:
        metrics = run_logged_process(
            command,
            echo=False,
            check=False,
            timeout_seconds=RUN_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        output = exc.output or ""
        if isinstance(output, bytes):
            output = output.decode(errors="replace")
        raise RuntimeError(
            f"{label} exceeded {RUN_TIMEOUT_SECONDS:.0f} seconds.\n{output}"
        ) from exc
    if metrics.return_code != 0:
        raise RuntimeError(
            f"{label} failed (exit code {metrics.return_code}):\n{metrics.output}"
        )
    return metrics


def benchmark_compression(
    binary: pathlib.Path, temp_dir: pathlib.Path
) -> dict[str, Any]:
    """Run the existing three-sample single-thread guard."""

    samples: list[dict[str, Any]] = []
    elapsed_seconds: list[float] = []
    for run_number in range(1, RUN_COUNT + 1):
        archive = temp_dir / f"guard-run-{run_number}.sp"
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
        metrics = _run(command, f"Performance run {run_number}")
        if not archive.is_file() or archive.stat().st_size == 0:
            raise RuntimeError(
                f"SPRING2 performance run {run_number} produced no archive."
            )
        sample = _metrics_record(metrics)
        sample.update(
            {
                "run": run_number,
                "archive_bytes": archive.stat().st_size,
            }
        )
        samples.append(sample)
        elapsed_seconds.append(metrics.elapsed_seconds)
        print(
            f"Guard run {run_number}/{RUN_COUNT}: {metrics.elapsed_seconds:.2f}s",
            flush=True,
        )

    median_seconds = statistics.median(elapsed_seconds)
    return {
        "name": "single_thread_compression_guard",
        "operation": "compression",
        "threads": 1,
        "runs": samples,
        "median_wall_seconds": round(median_seconds, 4),
        "limit_seconds": MAX_MEDIAN_SECONDS,
        "passed": median_seconds <= MAX_MEDIAN_SECONDS,
    }


def _compression_scenario(
    binary: pathlib.Path,
    temp_dir: pathlib.Path,
    *,
    name: str,
    threads: int,
    memory_budget_gb: str | None,
    expected_route: str | None,
) -> tuple[dict[str, Any], pathlib.Path]:
    archive = temp_dir / f"{name}.sp"
    command = [
        str(binary),
        "-c",
        "--R1",
        str(INPUT_FASTQ),
        "-o",
        str(archive),
        "-t",
        str(threads),
        "-q",
        "lossless",
        "--assay",
        "dna",
    ]
    if memory_budget_gb is not None:
        command.extend(["-m", memory_budget_gb])
    metrics = _run(command, name)
    if not archive.is_file() or archive.stat().st_size == 0:
        raise RuntimeError(f"{name} produced no archive.")

    disk_path_selected = DISK_PATH_SELECTION_MESSAGE in metrics.output
    if expected_route == "disk" and not disk_path_selected:
        raise RuntimeError(f"{name} did not select the disk-backed path.")
    if expected_route == "memory" and disk_path_selected:
        raise RuntimeError(f"{name} unexpectedly selected the disk-backed path.")

    result = {
        "name": name,
        "operation": "compression",
        "threads": threads,
        "memory_budget_gb": memory_budget_gb,
        "selected_route": (
            "disk" if disk_path_selected else expected_route or "automatic_or_memory"
        ),
        "input_bytes": INPUT_FASTQ.stat().st_size,
        "archive_bytes": archive.stat().st_size,
        **_metrics_record(metrics),
    }
    return result, archive


def _decompression_scenario(
    binary: pathlib.Path,
    temp_dir: pathlib.Path,
    *,
    name: str,
    archive: pathlib.Path,
    threads: int,
) -> dict[str, Any]:
    output_fastq = temp_dir / f"{name}.fastq"
    command = [
        str(binary),
        "-d",
        "-u",
        "-i",
        str(archive),
        "-o",
        str(output_fastq),
        "-t",
        str(threads),
    ]
    metrics = _run(command, name)
    if not output_fastq.is_file() or not filecmp.cmp(
        INPUT_FASTQ, output_fastq, shallow=False
    ):
        raise RuntimeError(f"{name} did not reproduce the input FASTQ exactly.")
    return {
        "name": name,
        "operation": "decompression",
        "threads": threads,
        "archive_bytes": archive.stat().st_size,
        "output_bytes": output_fastq.stat().st_size,
        "roundtrip_verified": True,
        **_metrics_record(metrics),
    }


def _write_report(path: pathlib.Path, report: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(report, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    print(f"Performance report: {path}", flush=True)


def main() -> int:
    """Run the quick guard and the broader, non-gating measurement set."""

    binary = spring_bin()
    destination = report_path()
    report: dict[str, Any] = {
        "schema_version": 1,
        "status": "running",
        "context": _capture_context(binary),
        "fixture": {
            "path": str(INPUT_FASTQ.relative_to(ROOT_DIR)),
            "size_bytes": INPUT_FASTQ.stat().st_size if INPUT_FASTQ.is_file() else None,
            "sha256": _sha256(INPUT_FASTQ) if INPUT_FASTQ.is_file() else None,
        },
        "resource_measurement": {
            "rss_field": "max_observed_rss_kb",
            "rss_method": (
                "Windows peak working set; Unix maximum of 100 ms RSS samples"
            ),
            "cpu_source": (
                "child-process user/system time when supported; null otherwise"
            ),
        },
        "scenarios": [],
    }

    try:
        if not INPUT_FASTQ.is_file():
            raise FileNotFoundError(f"Performance fixture is missing: {INPUT_FASTQ}")
        if not binary.is_file():
            raise FileNotFoundError(f"SPRING2 executable is missing: {binary}")

        with tempfile.TemporaryDirectory(prefix="spring2-perf-regression-") as raw_dir:
            temp_dir = pathlib.Path(raw_dir)
            guard = benchmark_compression(binary, temp_dir)
            report["scenarios"].append(guard)
            print(
                f"Median compression time: {guard['median_wall_seconds']:.2f}s "
                f"(limit: {MAX_MEDIAN_SECONDS:.0f}s)"
            )
            if not guard["passed"]:
                raise RuntimeError(
                    "Performance regression: median compression time exceeded the limit."
                )

            memory_result, memory_archive = _compression_scenario(
                binary,
                temp_dir,
                name="single_thread_memory_route",
                threads=1,
                memory_budget_gb="1024",
                expected_route="memory",
            )
            report["scenarios"].append(memory_result)

            disk_result, _ = _compression_scenario(
                binary,
                temp_dir,
                name="single_thread_disk_route",
                threads=1,
                # This still selects the automatic disk route for the fixture,
                # while leaving enough budget for the thread-stack estimate.
                memory_budget_gb="0.2",
                expected_route="disk",
            )
            report["scenarios"].append(disk_result)

            multithread_result, _ = _compression_scenario(
                binary,
                temp_dir,
                name="four_thread_memory_route",
                threads=4,
                memory_budget_gb="1024",
                expected_route="memory",
            )
            report["scenarios"].append(multithread_result)

            for thread_count in (1, 4):
                report["scenarios"].append(
                    _decompression_scenario(
                        binary,
                        temp_dir,
                        name=f"{thread_count}_thread_decompression",
                        archive=memory_archive,
                        threads=thread_count,
                    )
                )
    except Exception as exc:
        report["status"] = "failed"
        report["failure"] = f"{type(exc).__name__}: {exc}"
        _write_report(destination, report)
        raise

    report["status"] = "passed"
    _write_report(destination, report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
