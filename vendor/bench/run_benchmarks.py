#!/usr/bin/env python3
"""Build and sequentially measure the retained libraries without running SPRING2."""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import math
import pathlib
import platform
import statistics
import subprocess
import sys
import time

DIRECTORY = pathlib.Path(__file__).resolve().parent
ROOT = DIRECTORY.parent.parent
LIBRARIES = ("libbsc", "libsais", "libdeflate", "zlib", "pthash", "bits", "xxhash")


def parse_arguments(
    arguments: list[str] | None, library: str | None
) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    if library is None:
        parser.add_argument("libraries", nargs="*", metavar="LIBRARY")
    parser.add_argument("--build-dir", type=pathlib.Path, default=DIRECTORY / "build")
    parser.add_argument("--output", type=pathlib.Path)
    parser.add_argument(
        "--seconds", type=float, default=0.2, help="Minimum seconds per sample."
    )
    parser.add_argument("--samples", type=int, default=5)
    parser.add_argument(
        "--size", type=int, default=1024 * 1024, help="Input size in bytes."
    )
    parser.add_argument(
        "--jobs",
        type=int,
        default=2,
        help="Parallel compilation jobs, not timed workers.",
    )
    parser.add_argument(
        "--budget",
        type=float,
        default=300,
        help="Total run deadline in seconds, excluding builds.",
    )
    parser.add_argument(
        "--no-build",
        action="store_true",
        help="Use an already configured and built Release tree.",
    )
    options = parser.parse_args(arguments)
    options.libraries = [library] if library else options.libraries or list(LIBRARIES)
    if len(set(options.libraries)) != len(options.libraries):
        parser.error("libraries must not be repeated")
    for selected in options.libraries:
        if selected not in LIBRARIES:
            parser.error(
                f"unknown library {selected!r}; choose from {', '.join(LIBRARIES)}"
            )
    if not math.isfinite(options.seconds) or not 0.001 <= options.seconds <= 10:
        parser.error("--seconds must be between 0.001 and 10")
    if not 1 <= options.samples <= 31:
        parser.error("--samples must be between 1 and 31")
    if not 1024 <= options.size <= 16 * 1024 * 1024:
        parser.error("--size must be between 1024 and 16777216 bytes")
    if options.jobs < 1:
        parser.error("--jobs must be positive")
    if not math.isfinite(options.budget) or options.budget <= 0:
        parser.error("--budget must be finite and positive")
    options.build_dir = options.build_dir.resolve()
    if options.output is None:
        stem = library or "baseline"
        options.output = DIRECTORY / "results" / f"{stem}.json"
    options.output = options.output.resolve()
    return options


def build(options: argparse.Namespace) -> None:
    subprocess.run(
        [
            "cmake",
            "-S",
            str(DIRECTORY),
            "-B",
            str(options.build_dir),
            "-DCMAKE_BUILD_TYPE=Release",
        ],
        check=True,
    )
    subprocess.run(
        [
            "cmake",
            "--build",
            str(options.build_dir),
            "--config",
            "Release",
            "--parallel",
            str(options.jobs),
            "--target",
            *(f"bench_{library}" for library in options.libraries),
        ],
        check=True,
    )


def metadata(build_dir: pathlib.Path) -> dict[str, object]:
    cache: dict[str, str] = {}
    for line in (build_dir / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith(("#", "//")) or "=" not in line or ":" not in line:
            continue
        key, value = line.split("=", 1)
        cache[key.split(":", 1)[0]] = value
    if cache.get("CMAKE_BUILD_TYPE") != "Release" and not cache.get(
        "CMAKE_CONFIGURATION_TYPES"
    ):
        raise RuntimeError("benchmarks require a Release build")
    compiler: dict[str, str] = {}
    for path in sorted((build_dir / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake")):
        for line in path.read_text(encoding="utf-8").splitlines():
            for name in ("CMAKE_CXX_COMPILER_ID", "CMAKE_CXX_COMPILER_VERSION"):
                prefix = f'set({name} "'
                if line.startswith(prefix):
                    compiler[name] = line[len(prefix) :].split('"', 1)[0]
    if not compiler:
        raise RuntimeError("could not identify the configured C++ compiler")
    paths = [
        *(ROOT / "vendor" / "scripts").glob("*"),
        *(ROOT / "vendor" / "tables").glob("*.inc"),
        *(ROOT / "vendor" / "cmake").glob("*.cmake"),
        *DIRECTORY.glob("*.cpp"),
        *DIRECTORY.glob("*.py"),
        DIRECTORY / "benchmark.hpp",
        DIRECTORY / "CMakeLists.txt",
        ROOT / "vendor" / "CMakeLists.txt",
        ROOT / "cmake" / "Compiler.cmake",
        ROOT / "cmake" / "Vendors.cmake",
        ROOT / "src" / "common" / "pthash_windefs.h",
    ]
    fingerprints = {
        path.relative_to(ROOT).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in sorted(set(paths))
        if path.is_file()
    }
    commands_path = build_dir / "compile_commands.json"
    commands: list[dict[str, str]] = []
    if commands_path.is_file():
        for entry in json.loads(commands_path.read_text(encoding="utf-8")):
            command = entry["command"]
            for original, replacement in (
                (build_dir, "<BUILD>"),
                (ROOT, "<REPO>"),
                (pathlib.Path.home(), "<HOME>"),
            ):
                command = command.replace(str(original), replacement).replace(
                    original.as_posix(), replacement
                )
            commands.append(
                {
                    "source": pathlib.Path(entry["file"])
                    .resolve()
                    .relative_to(ROOT)
                    .as_posix(),
                    "command": command,
                }
            )
    return {
        "utc": datetime.datetime.now(datetime.UTC).isoformat(),
        "os": platform.platform(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "python": platform.python_version(),
        "compiler": compiler,
        "cmake": {
            key: value
            for key, value in cache.items()
            if key
            in {
                "CMAKE_BUILD_TYPE",
                "CMAKE_GENERATOR",
                "CMAKE_C_FLAGS",
                "CMAKE_CXX_FLAGS",
                "CMAKE_C_FLAGS_RELEASE",
                "CMAKE_CXX_FLAGS_RELEASE",
                "spring_optimize_for_native",
                "spring_optimize_for_portability",
                "SPRING_ENABLE_IPO",
                "SPRING_STATIC_RUNTIMES",
            }
        },
        "compile_commands": commands,
        "sha256": fingerprints,
    }


def validate_case(
    row: dict[str, object], library: str, samples: int, minimum_seconds: float
) -> None:
    if row.get("library") != library or not isinstance(row.get("case"), str):
        raise ValueError(f"{library}: invalid case identity")
    if not isinstance(row.get("unit"), str) or not row["unit"]:
        raise ValueError(f"{library}: missing throughput unit")
    measurements = row.get("samples")
    if not isinstance(measurements, list) or len(measurements) != samples:
        raise ValueError(f"{library}: incorrect sample count")
    rates: list[float] = []
    work = row["work_per_iteration"]
    if not isinstance(work, (float, int)) or not math.isfinite(work) or work <= 0:
        raise ValueError(f"{library}: invalid work count")
    for sample in measurements:
        if (
            not isinstance(sample, dict)
            or not {"seconds", "iterations", "rate"} <= sample.keys()
        ):
            raise ValueError(f"{library}: invalid sample record")
        elapsed, iterations, rate = (
            sample["seconds"],
            sample["iterations"],
            sample["rate"],
        )
        if not isinstance(iterations, int) or iterations < 1:
            raise ValueError(f"{library}: invalid iteration count")
        if (
            not isinstance(elapsed, (int, float))
            or not isinstance(rate, (int, float))
            or not math.isfinite(elapsed)
            or elapsed < minimum_seconds
            or elapsed <= 0
            or not math.isfinite(rate)
            or rate <= 0
        ):
            raise ValueError(f"{library}: invalid measurement")
        if not math.isclose(work * iterations / elapsed, rate, rel_tol=1e-12):
            raise ValueError(f"{library}: inconsistent throughput")
        rates.append(rate)
    for key, expected in (
        ("min_rate", min(rates)),
        ("max_rate", max(rates)),
        ("median_rate", statistics.median(rates)),
    ):
        actual = row.get(key)
        if not isinstance(actual, (float, int)) or not math.isclose(
            actual, expected, rel_tol=1e-12
        ):
            raise ValueError(f"{library}: inconsistent {key}")


def write_results(path: pathlib.Path, results: dict[str, object]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(results, indent=2, allow_nan=False) + "\n", encoding="utf-8"
    )


def measure(options: argparse.Namespace) -> None:
    library_results: list[dict[str, object]] = []
    results: dict[str, object] = {
        "schema_version": 1,
        "status": "running",
        "metadata": metadata(options.build_dir),
        "parameters": {
            "libraries": options.libraries,
            "seconds": options.seconds,
            "samples": options.samples,
            "size_bytes": options.size,
            "budget_seconds": options.budget,
            "timed_workers": 1,
        },
        "libraries": library_results,
    }
    write_results(options.output, results)
    start = time.perf_counter()
    try:
        for library in options.libraries:
            executable = (
                options.build_dir
                / "bin"
                / f"bench_{library}{'.exe' if sys.platform == 'win32' else ''}"
            )
            remaining = options.budget - (time.perf_counter() - start)
            if remaining <= 0:
                raise TimeoutError("total benchmark run budget exhausted")
            command = [
                str(executable),
                "--seconds",
                str(options.seconds),
                "--samples",
                str(options.samples),
                "--size",
                str(options.size),
            ]
            print(f"Measuring {library} ...", flush=True)
            library_start = time.perf_counter()
            completed = subprocess.run(
                command,
                capture_output=True,
                text=True,
                timeout=remaining,
                check=True,
            )
            wall_seconds = time.perf_counter() - library_start
            if completed.stderr:
                print(completed.stderr, file=sys.stderr, end="")
            rows = [
                json.loads(line)
                for line in completed.stdout.splitlines()
                if line.strip()
            ]
            if not rows:
                raise ValueError(f"{library}: no measurements produced")
            for row in rows:
                validate_case(row, library, options.samples, options.seconds)
            if len({row["case"] for row in rows}) != len(rows):
                raise ValueError(f"{library}: duplicate case names")
            library_results.append(
                {
                    "library": library,
                    "wall_seconds": wall_seconds,
                    "cases": rows,
                }
            )
            write_results(options.output, results)
            for row in rows:
                print(
                    f"  {row['case']}: {row['median_rate']:.3f} {row['unit']}",
                    flush=True,
                )
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        results["status"] = "failed"
        results["error"] = str(error)
        if isinstance(error, subprocess.CalledProcessError):
            if error.stdout:
                print(error.stdout, file=sys.stderr, end="")
            if error.stderr:
                print(error.stderr, file=sys.stderr, end="")
        write_results(options.output, results)
        raise
    results["status"] = "complete"
    results["run_seconds"] = time.perf_counter() - start
    write_results(options.output, results)
    print(f"Saved {options.output}", flush=True)


def main(arguments: list[str] | None = None, library: str | None = None) -> int:
    options = parse_arguments(arguments, library)
    try:
        if not options.no_build:
            build(options)
        measure(options)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"Benchmark failed: {error}", file=sys.stderr)
        return 1
    return 0


def run_library_cli(library: str) -> None:
    """Run exactly one library through its dedicated script."""
    raise SystemExit(main(library=library))


if __name__ == "__main__":
    raise SystemExit(main())
