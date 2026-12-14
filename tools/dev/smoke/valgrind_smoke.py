#!/usr/bin/env python3

"""Run the SPRING2 smoke test suite under valgrind."""

from __future__ import annotations

import argparse
import os
import pathlib
import shlex
import shutil
import subprocess
import sys

ROOT_DIR = pathlib.Path(__file__).resolve().parents[3]
DEFAULT_BUILD_DIR = ROOT_DIR / "out" / "build"
VALGRIND_SUPPRESSIONS = pathlib.Path(__file__).resolve().with_name("valgrind.supp")


def print_error(message: str) -> None:
    """Write an error message to stderr."""

    print(message, file=sys.stderr)


def require_command(command_name: str) -> None:
    """Ensure a required executable is present on PATH."""

    if shutil.which(command_name):
        return
    print_error(f"Missing required command: {command_name}")
    raise SystemExit(1)


def require_build_dir(build_dir: pathlib.Path) -> None:
    """Ensure the configured build directory exists."""

    if build_dir.is_dir():
        return
    print_error(
        f"Expected build directory at {build_dir}\n"
        f"Configure SPRING2 first, for example: cmake -S {ROOT_DIR} -B {build_dir}"
    )
    raise SystemExit(1)


def build_smoke_tests(build_dir: pathlib.Path) -> None:
    """Build the smoke-tests target before execution."""

    build_result = subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "smoke-tests", "--parallel"],
        cwd=ROOT_DIR,
        check=False,
    )
    if build_result.returncode != 0:
        raise SystemExit(build_result.returncode)


def require_smoke_test_binary(build_dir: pathlib.Path) -> pathlib.Path:
    """Return the smoke-test executable path after validating its presence."""

    candidates = [
        build_dir / "smoke-tests",
        build_dir / "smoke-tests.exe",
        # Multi-config generators (Visual Studio / Xcode).
        build_dir / "Release" / "smoke-tests",
        build_dir / "Release" / "smoke-tests.exe",
        build_dir / "Debug" / "smoke-tests",
        build_dir / "Debug" / "smoke-tests.exe",
        build_dir / "RelWithDebInfo" / "smoke-tests",
        build_dir / "RelWithDebInfo" / "smoke-tests.exe",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    print_error(f"Expected smoke test binary under {build_dir}")
    raise SystemExit(1)


def run_smoke_tests(smoke_test_bin: pathlib.Path, build_dir: pathlib.Path) -> int:
    """Run the smoke-test binary with the valgrind wrapper environment."""

    if not VALGRIND_SUPPRESSIONS.is_file():
        print_error(f"Missing valgrind suppressions file: {VALGRIND_SUPPRESSIONS}")
        raise SystemExit(1)

    # Quote the suppressions path so spaces in the repo path survive std::system.
    suppressions = shlex.quote(str(VALGRIND_SUPPRESSIONS))
    env = os.environ.copy()
    env["SPRING_BIN_WRAPPER"] = (
        "valgrind --leak-check=full --show-leak-kinds=definite,indirect,possible "
        "--errors-for-leak-kinds=definite,indirect "
        f"--suppressions={suppressions} --error-exitcode=1 --quiet"
    )
    env["RUNNING_ON_VALGRIND"] = "1"
    env["BUILD_DIR"] = str(build_dir)

    smoke_result = subprocess.run(
        [str(smoke_test_bin)], cwd=ROOT_DIR, env=env, check=False
    )
    return smoke_result.returncode


def parse_args() -> argparse.Namespace:
    """Parse command-line arguments."""

    parser = argparse.ArgumentParser(
        description="Run the SPRING2 smoke test suite under valgrind."
    )
    parser.add_argument(
        "--build-dir",
        "-b",
        type=pathlib.Path,
        default=DEFAULT_BUILD_DIR,
        help=f"Build directory containing smoke-tests (default: {DEFAULT_BUILD_DIR})",
    )
    return parser.parse_args()


def main() -> int:
    """Build and run the Linux smoke test target under valgrind."""

    args = parse_args()
    build_dir = args.build_dir.resolve()
    require_command("valgrind")
    require_build_dir(build_dir)
    build_smoke_tests(build_dir)
    smoke_test_bin = require_smoke_test_binary(build_dir)
    return run_smoke_tests(smoke_test_bin, build_dir)


if __name__ == "__main__":
    raise SystemExit(main())
