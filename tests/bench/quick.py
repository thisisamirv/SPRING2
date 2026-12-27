#!/usr/bin/env python3
"""Run a small lossless compression and decompression benchmark."""

from __future__ import annotations

import argparse
import os
import pathlib

from helpers import (
    ROOT_DIR,
    default_spring_binary,
    detect_max_read_length,
    ensure_directory,
    ensure_spring_binary,
    env_or_default_path,
    normalized_fastq_match,
    run_logged_process,
)

INPUT_DIR = ROOT_DIR / "tests" / "data"
OUTPUT_BASE = ROOT_DIR / "out" / "tests" / "bench" / "small"
LOG_DIR = OUTPUT_BASE / "logs"
OUTPUT_DIR = OUTPUT_BASE / "runs"


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the small SPRING2 benchmark.")
    parser.add_argument(
        "input_fastq", nargs="?", default=str(INPUT_DIR / "fixture_1.fastq")
    )
    args = parser.parse_args()
    input_path = pathlib.Path(args.input_fastq)
    binary = env_or_default_path("SPRING_BIN", default_spring_binary())
    ensure_spring_binary(binary)
    detect_max_read_length(input_path)
    ensure_directory(LOG_DIR)
    ensure_directory(OUTPUT_DIR)

    stem = pathlib.Path(input_path.name.removesuffix(".gz")).stem
    archive = OUTPUT_DIR / f"{stem}.sp"
    restored = OUTPUT_DIR / f"{stem}.roundtrip.fastq"
    threads = str(int(os.environ.get("THREADS", "8")))
    compression = run_logged_process(
        [
            str(binary),
            "-c",
            "--R1",
            str(input_path),
            "-o",
            str(archive),
            "-t",
            threads,
            "-q",
            "lossless",
        ],
        log_path=LOG_DIR / f"{stem}.compress.log",
    )
    decompression = run_logged_process(
        [str(binary), "-d", "--unzip", "-i", str(archive), "-o", str(restored)],
        log_path=LOG_DIR / f"{stem}.decompress.log",
    )
    matched = normalized_fastq_match([input_path], [restored])
    print(f"Compressed size: {archive.stat().st_size:,} bytes")
    print(f"Compression time: {compression.elapsed_seconds:.3f}s")
    print(f"Decompression time: {decompression.elapsed_seconds:.3f}s")
    print(f"FASTQ match (normalized): {'YES' if matched else 'NO'}")
    return 0 if matched else 1


if __name__ == "__main__":
    raise SystemExit(main())
