#!/usr/bin/env python3
"""Compare SPRING2, legacy Spring, and gzip on the same FASTQ inputs."""

from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import time
from collections.abc import Callable
from typing import TypeVar

_T = TypeVar("_T")

from bench_common import (
    BIG_BENCH_MD5_R1,
    BIG_BENCH_MD5_R2,
    BIG_BENCH_PATH_R1,
    BIG_BENCH_PATH_R2,
    BIG_BENCH_URL_R1,
    BIG_BENCH_URL_R2,
    ROOT_DIR,
    decompress_gzip_to_file,
    default_spring_binary,
    detect_max_read_length,
    download_file,
    ensure_directory,
    ensure_spring_binary,
    env_or_default_path,
    normalized_fastq_match,
    parse_step_timings,
    print_flushed,
    read_decompressed_bytes,
    run_logged_process,
    runner_help_contains,
    sum_decompressed_sizes,
    sum_sizes,
    write_gzip_from_bytes,
)

TMP_DIR = ROOT_DIR / "out" / "tests" / "bench" / "comparison"
TMP_INPUT_DIR = BIG_BENCH_PATH_R1.parent
TMP_LOG_DIR = TMP_DIR / "logs"
TMP_OUTPUT_DIR = TMP_DIR / "runs"
URL_R1 = BIG_BENCH_URL_R1
URL_R2 = BIG_BENCH_URL_R2
MD5_R1 = BIG_BENCH_MD5_R1
MD5_R2 = BIG_BENCH_MD5_R2
DEFAULT_PATH_R1 = BIG_BENCH_PATH_R1
DEFAULT_PATH_R2 = BIG_BENCH_PATH_R2
SPRING_V1_ENV_NAME = "spring_v1"
MAX_SHORT_READ_LENGTH = 511
DISK_PATH_SELECTION_MESSAGE = (
    "Disk-backed compression path selected based on estimated peak working "
    "memory and available memory."
)


class BenchmarkResult(dict):
    """Dictionary-backed result record for one benchmark configuration."""


def spring_bin() -> pathlib.Path:
    """Return the SPRING2 executable path for this benchmark run."""

    return env_or_default_path("SPRING_BIN", default_spring_binary())


def thread_count() -> str:
    """Return the configured worker-thread count."""

    return os.environ.get("THREADS", "8")


def input_fastq_1() -> pathlib.Path:
    """Return the primary benchmark FASTQ path."""

    return pathlib.Path(os.environ.get("INPUT_FASTQ_1", str(DEFAULT_PATH_R1)))


def input_fastq_2() -> pathlib.Path | None:
    """Return the optional mate FASTQ path when configured."""

    raw = os.environ.get("INPUT_FASTQ_2", str(DEFAULT_PATH_R2))
    path = pathlib.Path(raw)
    return path if path.exists() or raw == str(DEFAULT_PATH_R2) else None


def ensure_inputs() -> tuple[pathlib.Path, pathlib.Path | None]:
    """Download default inputs when needed and validate custom paths."""

    ensure_directory(TMP_INPUT_DIR)
    ensure_directory(TMP_LOG_DIR)
    ensure_directory(TMP_OUTPUT_DIR)
    path_1 = input_fastq_1()
    path_2 = input_fastq_2()
    if path_1 == DEFAULT_PATH_R1:
        download_file(URL_R1, DEFAULT_PATH_R1, MD5_R1)
    if path_2 == DEFAULT_PATH_R2:
        download_file(URL_R2, DEFAULT_PATH_R2, MD5_R2)
    if not path_1.exists():
        raise FileNotFoundError(f"Primary INPUT_FASTQ_1 does not exist: {path_1}")
    return path_1, path_2 if path_2 and path_2.exists() else None


def ensure_spring_v1_prefix() -> list[str]:
    """Return the command prefix that runs legacy Spring from mamba."""

    mamba = shutil.which("mamba")
    if not mamba:
        raise RuntimeError(
            f"Install mamba and create the {SPRING_V1_ENV_NAME} environment."
        )
    env_list = subprocess.run(
        [mamba, "env", "list"], capture_output=True, text=True, check=True
    )
    if SPRING_V1_ENV_NAME not in env_list.stdout:
        raise RuntimeError(
            f"Required mamba environment not found: {SPRING_V1_ENV_NAME}."
        )
    subprocess.run(
        [mamba, "run", "-n", SPRING_V1_ENV_NAME, "spring", "--help"],
        cwd=ROOT_DIR,
        capture_output=True,
        text=True,
        check=True,
    )
    return [mamba, "run", "-n", SPRING_V1_ENV_NAME, "spring"]


def benchmark_display_name(label: str) -> str:
    """Map an internal benchmark label to a human-readable display name."""

    return {
        "current_memory": "SPRING2 (memory)",
        "current_disk": "SPRING2 (disk)",
        "spring_v1": "Spring v1",
        "gzip": "gzip",
    }[label]


def _timed_metrics(action: Callable[[], _T]) -> tuple[_T, BenchmarkResult]:
    """Run a callable and return its result plus wall-clock timing metrics."""

    started = time.perf_counter()
    value = action()
    elapsed = time.perf_counter() - started
    return value, BenchmarkResult(
        elapsed_seconds=elapsed,
        user_seconds=None,
        system_seconds=None,
        cpu_percent=None,
        max_rss_kb=None,
    )


def run_benchmark(
    label: str,
    runner_prefix: list[str],
    input_paths: list[pathlib.Path],
    max_read_length: int,
) -> BenchmarkResult:
    """Run one compression/decompression benchmark variant and summarize it."""

    output_prefix = TMP_OUTPUT_DIR / f"{input_paths[0].stem}.{label}"
    compress_log = TMP_LOG_DIR / f"{label}_compress.log"
    decompress_log = TMP_LOG_DIR / f"{label}_decompress.log"
    if label == "gzip":
        compressed_paths = [
            TMP_OUTPUT_DIR / f"{output_prefix.name}.{index + 1}.fastq.gz"
            for index in range(len(input_paths))
        ]
        decompressed_paths = [
            TMP_OUTPUT_DIR / f"{output_prefix.name}.roundtrip.{index + 1}.fastq"
            for index in range(len(input_paths))
        ]
    else:
        compressed_paths = [TMP_OUTPUT_DIR / f"{output_prefix.name}.sp"]
        roundtrip_prefix = TMP_OUTPUT_DIR / f"{output_prefix.name}.roundtrip.fastq"
        if len(input_paths) == 1:
            decompressed_paths = [roundtrip_prefix]
        elif label == "spring_v1":
            # Legacy Spring PE single-prefix restores use .1/.2 (not .R1/.R2).
            decompressed_paths = [
                pathlib.Path(f"{roundtrip_prefix}.1"),
                pathlib.Path(f"{roundtrip_prefix}.2"),
            ]
        else:
            decompressed_paths = [
                pathlib.Path(f"{roundtrip_prefix}.R1"),
                pathlib.Path(f"{roundtrip_prefix}.R2"),
            ]

    for stale in compressed_paths + decompressed_paths:
        stale.unlink(missing_ok=True)

    memory_budget: str | None
    if label == "current_memory":
        memory_budget = os.environ.get("SPRING_MEMORY_PATH_MEMORY_GB", "1024")
    elif label == "current_disk":
        memory_budget = os.environ.get("SPRING_DISK_PATH_MEMORY_GB", "0.00001")
    else:
        memory_budget = None

    print_flushed(f"\n=== {benchmark_display_name(label)} ===")
    print_flushed(f"Compressing ({', '.join(path.name for path in input_paths)})")

    if label == "gzip":

        def _gzip_compress() -> None:
            for input_path, output_path in zip(input_paths, compressed_paths):
                write_gzip_from_bytes(read_decompressed_bytes(input_path), output_path)

        _, compress_metrics = _timed_metrics(_gzip_compress)
        print_flushed(
            f"  gzip compress wall time: {compress_metrics['elapsed_seconds']:.3f}s"
        )
        compress_output = ""
    else:
        # -v enables SPRING2 step timers (progress bars are quiet-mode only).
        spring_args = ["-c"] if label == "spring_v1" else ["-v", "-c"]
        if label == "spring_v1":
            spring_args.extend(["-i", str(input_paths[0])])
            if len(input_paths) == 2:
                spring_args.append(str(input_paths[1]))
            spring_args.extend(
                ["-o", str(compressed_paths[0]), "-t", thread_count(), "-q", "lossless"]
            )
            if max_read_length > MAX_SHORT_READ_LENGTH:
                spring_args.append("-l")
        else:
            spring_args.extend(["--R1", str(input_paths[0])])
            if len(input_paths) == 2:
                spring_args.extend(["--R2", str(input_paths[1])])
            spring_args.extend(
                ["-o", str(compressed_paths[0]), "-t", thread_count(), "-q", "lossless"]
            )
            if memory_budget is not None:
                spring_args.extend(["-m", memory_budget])
        if input_paths[0].suffix == ".gz" and runner_help_contains(
            runner_prefix, "gzipped-fastq"
        ):
            spring_args = ["-g", *spring_args]
        compress_metrics = run_logged_process(
            [*runner_prefix, *spring_args],
            log_path=compress_log,
        )
        compress_output = compress_metrics.output
        if (
            label == "current_disk"
            and DISK_PATH_SELECTION_MESSAGE not in compress_output
        ):
            raise RuntimeError(
                "SPRING2 disk_path benchmark did not report disk-backed path selection."
            )
        if label == "current_memory" and DISK_PATH_SELECTION_MESSAGE in compress_output:
            raise RuntimeError(
                "SPRING2 memory_path benchmark unexpectedly reported "
                "disk-backed path selection."
            )

    print_flushed(f"Decompressing {benchmark_display_name(label)}")
    if label == "gzip":

        def _gzip_decompress() -> None:
            for archive, restored in zip(compressed_paths, decompressed_paths):
                decompress_gzip_to_file(archive, restored)

        _, decompress_metrics = _timed_metrics(_gzip_decompress)
        print_flushed(
            f"  gzip decompress wall time: {decompress_metrics['elapsed_seconds']:.3f}s"
        )
        decompress_output = ""
    else:
        roundtrip_prefix = TMP_OUTPUT_DIR / f"{output_prefix.name}.roundtrip.fastq"
        if label == "spring_v1":
            # Legacy Spring has no --unzip; PE takes two explicit -o paths.
            decompress_args = ["-d", "-i", str(compressed_paths[0]), "-o"]
            decompress_args.extend(str(path) for path in decompressed_paths)
        else:
            # SPRING2 --unzip: PE single-prefix writes name.R1/.R2; without -u,
            # gzipped originals become name.R1.gz/.R2.gz and break path checks.
            # -v enables step timers (progress bars are quiet-mode only).
            decompress_args = [
                "-v",
                "-d",
                "-u",
                "-i",
                str(compressed_paths[0]),
                "-o",
                str(roundtrip_prefix),
            ]
        if compressed_paths[0].suffix == ".gz" and runner_help_contains(
            runner_prefix, "gzipped-fastq"
        ):
            decompress_args = ["-g", *decompress_args]
        decompress_metrics = run_logged_process(
            [*runner_prefix, *decompress_args],
            log_path=decompress_log,
        )
        decompress_output = decompress_metrics.output

    input_size = sum_decompressed_sizes(input_paths)
    output_size = sum_sizes(compressed_paths)
    roundtrip_ok = normalized_fastq_match(input_paths, decompressed_paths)
    reduction = ((input_size - output_size) * 100.0 / input_size) if input_size else 0.0
    ratio = (input_size / output_size) if output_size else 0.0
    compress_elapsed = (
        compress_metrics.get("elapsed_seconds", 0.0)
        if isinstance(compress_metrics, dict)
        else compress_metrics.elapsed_seconds
    )
    decompress_elapsed = (
        decompress_metrics.get("elapsed_seconds", 0.0)
        if isinstance(decompress_metrics, dict)
        else decompress_metrics.elapsed_seconds
    )
    if label == "gzip":
        compress_steps = [("gzip rewrite", float(compress_elapsed))]
        decompress_steps = [("gzip expand", float(decompress_elapsed))]
    else:
        compress_steps = parse_step_timings(compress_output)
        if not any(name == "TOTAL compression" for name, _ in compress_steps):
            compress_steps.append(("TOTAL compression (wall)", float(compress_elapsed)))
        decompress_steps = parse_step_timings(decompress_output)
        if not any(name == "TOTAL decompression" for name, _ in decompress_steps):
            decompress_steps.append(
                ("TOTAL decompression (wall)", float(decompress_elapsed))
            )

    return BenchmarkResult(
        label=benchmark_display_name(label),
        output_size=output_size,
        input_size=input_size,
        reduction_percent=reduction,
        compression_ratio=ratio,
        compress_elapsed_seconds=compress_elapsed,
        decompress_elapsed_seconds=decompress_elapsed,
        compress_max_rss_kb=(
            compress_metrics.get("max_rss_kb")
            if isinstance(compress_metrics, dict)
            else compress_metrics.max_rss_kb
        ),
        decompress_max_rss_kb=(
            decompress_metrics.get("max_rss_kb")
            if isinstance(decompress_metrics, dict)
            else decompress_metrics.max_rss_kb
        ),
        roundtrip_status="pass" if roundtrip_ok else "FAIL",
        compress_steps=compress_steps,
        decompress_steps=decompress_steps,
    )


def _format_bytes(num_bytes: int) -> str:
    """Format a byte count with thousands separators."""

    return f"{num_bytes:,}"


def _format_seconds(seconds: float) -> str:
    """Format an elapsed-time value for the summary table."""

    return f"{seconds:.1f}"


def print_comparison_table(results: list[BenchmarkResult]) -> None:
    """Print one aligned summary table for all benchmark tools."""

    headers = (
        "Tool",
        "Compressed",
        "Ratio",
        "Reduce",
        "Comp (s)",
        "Decomp (s)",
        "Round-trip",
    )
    rows: list[tuple[str, ...]] = []
    for result in results:
        rows.append(
            (
                str(result["label"]),
                _format_bytes(int(result["output_size"])),
                f"{result['compression_ratio']:.3f}x",
                f"{result['reduction_percent']:.2f}%",
                _format_seconds(float(result["compress_elapsed_seconds"])),
                _format_seconds(float(result["decompress_elapsed_seconds"])),
                str(result["roundtrip_status"]),
            )
        )

    widths = [len(header) for header in headers]
    for row in rows:
        for index, cell in enumerate(row):
            widths[index] = max(widths[index], len(cell))

    def format_row(cells: tuple[str, ...]) -> str:
        return "  ".join(
            cell.ljust(widths[index]) if index == 0 else cell.rjust(widths[index])
            for index, cell in enumerate(cells)
        )

    input_size = int(results[0]["input_size"]) if results else 0
    print_flushed("\nComparison results")
    print_flushed(f"  input (uncompressed): {_format_bytes(input_size)} bytes")
    print_flushed(format_row(headers))
    print_flushed(format_row(tuple("-" * width for width in widths)))
    for row in rows:
        print_flushed(format_row(row))

    size_winner = min(results, key=lambda item: item["output_size"])
    speed_winner = min(results, key=lambda item: item["compress_elapsed_seconds"])
    print_flushed(f"  size winner:  {size_winner['label']}")
    print_flushed(f"  speed winner: {speed_winner['label']}")


def _print_aligned_table(
    title: str, headers: tuple[str, ...], rows: list[tuple[str, ...]]
) -> None:
    """Print a flushed left/right-aligned text table."""

    widths = [len(header) for header in headers]
    for row in rows:
        for index, cell in enumerate(row):
            widths[index] = max(widths[index], len(cell))

    def format_row(cells: tuple[str, ...]) -> str:
        return "  ".join(
            cell.ljust(widths[index]) if index == 0 else cell.rjust(widths[index])
            for index, cell in enumerate(cells)
        )

    print_flushed(f"\n{title}")
    print_flushed(format_row(headers))
    print_flushed(format_row(tuple("-" * width for width in widths)))
    for row in rows:
        print_flushed(format_row(row))


def print_stage_timing_tables(results: list[BenchmarkResult]) -> None:
    """Print Spring/SPRING2 per-stage compression and decompression timings."""

    spring_results = [result for result in results if result["label"] != "gzip"]
    if not spring_results:
        return

    def collect_stage_order(key: str) -> list[str]:
        order: list[str] = []
        seen: set[str] = set()
        for result in spring_results:
            for name, _seconds in result[key]:
                if name in seen:
                    continue
                seen.add(name)
                order.append(name)
        return order

    memory_label = "SPRING2 (memory)"
    v1_label = "Spring v1"

    def build_rows(key: str) -> list[tuple[str, ...]]:
        stage_names = collect_stage_order(key)
        rows: list[tuple[str, ...]] = []
        for stage in stage_names:
            cells = [stage]
            by_label: dict[str, float] = {}
            for result in spring_results:
                lookup = {name: seconds for name, seconds in result[key]}
                value = lookup.get(stage)
                if value is not None:
                    by_label[str(result["label"])] = value
                cells.append("-" if value is None else f"{value:.0f}")
            memory_seconds = by_label.get(memory_label)
            v1_seconds = by_label.get(v1_label)
            if (
                memory_seconds is not None
                and v1_seconds is not None
                and not stage.startswith("TOTAL")
            ):
                cells.append(f"{memory_seconds - v1_seconds:+.0f}")
            else:
                cells.append("-")
            rows.append(tuple(cells))
        return rows

    tool_headers = tuple(str(result["label"]) for result in spring_results)
    headers = ("Stage", *tool_headers, "Δ mem-v1")
    _print_aligned_table(
        "Compression stage timings (seconds; SPRING2 -v / Spring v1 defaults)",
        headers,
        build_rows("compress_steps"),
    )
    _print_aligned_table(
        "Decompression stage timings (seconds; SPRING2 -v / Spring v1 defaults)",
        headers,
        build_rows("decompress_steps"),
    )
    print_flushed(
        "  Note: SPRING2 step clocks are whole seconds; quiet progress bars are"
    )
    print_flushed("  replaced by -v step logs here so stage costs are visible in CI.")


def main() -> int:
    """Run all comparison benchmark variants and print a final summary."""

    input_1, input_2 = ensure_inputs()
    ensure_spring_binary(spring_bin())
    spring_v1_prefix = ensure_spring_v1_prefix()
    input_paths = [input_1] + ([input_2] if input_2 is not None else [])
    max_read_length = detect_max_read_length(input_1)
    print_flushed(
        f"Comparison inputs: {', '.join(path.name for path in input_paths)} "
        f"(max read length {max_read_length})"
    )

    current_memory = run_benchmark(
        "current_memory", [str(spring_bin())], input_paths, max_read_length
    )
    current_disk = run_benchmark(
        "current_disk", [str(spring_bin())], input_paths, max_read_length
    )
    spring_v1 = run_benchmark(
        "spring_v1", spring_v1_prefix, input_paths, max_read_length
    )
    gzip_result = run_benchmark("gzip", ["gzip"], input_paths, max_read_length)

    all_results = [current_memory, current_disk, spring_v1, gzip_result]
    print_comparison_table(all_results)
    print_stage_timing_tables(all_results)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
