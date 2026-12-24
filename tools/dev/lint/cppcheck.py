#!/usr/bin/env python3

"""Cross-platform cppcheck driver for the SPRING2 repository."""

from __future__ import annotations

import os
import pathlib
import platform
import shutil
import subprocess
import sys

ROOT_DIR = pathlib.Path(__file__).resolve().parents[3]
DEFAULT_TARGETS = (ROOT_DIR / "src", ROOT_DIR / "vendor", ROOT_DIR / "tests")
CHECKING_LINE_PREFIX = "Checking "

# Match clang-tidy / MSVC project include layout (flat "params.h" style includes).
# Stubs satisfy missingIncludeSystem without feeding real MSVC/Clang system
# headers (those use preprocessor features cppcheck cannot evaluate).
SYSTEM_STUB_INCLUDE_DIR = ROOT_DIR / "tools" / "dev" / "lint" / "system-stubs"

INCLUDE_DIRS = (
    ROOT_DIR / "include",
    ROOT_DIR / "src",
    ROOT_DIR / "src" / "app",
    ROOT_DIR / "src" / "assays",
    ROOT_DIR / "src" / "archive",
    ROOT_DIR / "src" / "archive" / "inspection",
    ROOT_DIR / "src" / "common",
    ROOT_DIR / "src" / "compression",
    ROOT_DIR / "src" / "compression" / "workflow",
    ROOT_DIR / "src" / "compression" / "workflow" / "storage",
    ROOT_DIR / "src" / "compression" / "workflow" / "grouped_lanes",
    ROOT_DIR / "src" / "concurrency",
    ROOT_DIR / "src" / "decompression",
    ROOT_DIR / "src" / "decompression" / "workflow",
    ROOT_DIR / "src" / "encode",
    ROOT_DIR / "src" / "preprocess",
    ROOT_DIR / "src" / "reorder",
    ROOT_DIR / "src" / "resource",
    ROOT_DIR / "tests" / "support",
    ROOT_DIR / "vendor" / "scripts",
    SYSTEM_STUB_INCLUDE_DIR,
)

# Match vendored build flags from cmake (see vendor/cmake/libbsc.cmake).
DEFINES = ("LIBBSC_NO_UNALIGNED_ACCESS",)

SUPPRESSIONS = (
    # Cppcheck's informational system-header notices still trigger --error-exitcode.
    "missingIncludeSystem",
    "normalCheckLevelMaxBranches",
    "toomanyconfigs",
)

IS_WINDOWS = os.name == "nt" or sys.platform.startswith(("win", "cygwin", "msys"))


def print_error(message: str) -> None:
    """Write an error message to stderr."""

    print(message, file=sys.stderr)


def require_cppcheck() -> str:
    """Return the cppcheck executable path or fail if it is unavailable."""

    # Allow the caller to pin an exact binary via env var, bypassing PATH
    # discovery entirely.  This is used in CI to avoid broken pre-installed
    # WinLibs cppcheck binaries that may appear earlier in PATH than the
    # MSYS2-managed one.
    env_bin = os.environ.get("CPPCHECK")
    if env_bin:
        env_path = pathlib.Path(env_bin)
        if env_path.is_file() or shutil.which(env_bin):
            return env_bin
        print_error(f"CPPCHECK does not point to an executable: {env_bin}")
        raise SystemExit(1)
    resolved = shutil.which("cppcheck")
    if resolved:
        return resolved
    print_error("Missing required command: cppcheck")
    raise SystemExit(1)


def resolve_repo_path(raw_path: str) -> pathlib.Path:
    """Resolve a user-supplied path relative to the repository root."""

    path = pathlib.Path(raw_path)
    if path.is_absolute():
        return path.resolve()
    return (ROOT_DIR / path).resolve()


def resolve_targets(arguments: list[str]) -> list[pathlib.Path]:
    """Resolve the cppcheck target list from CLI arguments or defaults."""

    if arguments:
        return [resolve_repo_path(argument) for argument in arguments]
    return list(DEFAULT_TARGETS)


def host_platform_defines() -> list[str]:
    """Force host OS macros so platform #ifdefs resolve like a real build."""

    if IS_WINDOWS:
        return ["_WIN32", "WIN32", "NOMINMAX", "WIN32_LEAN_AND_MEAN"]
    system = platform.system().lower()
    if system == "darwin":
        return ["__APPLE__"]
    return ["__linux__"]


def build_cppcheck_command(cppcheck_bin: str, targets: list[pathlib.Path]) -> list[str]:
    """Build the full cppcheck command line for the selected targets."""

    command = [
        cppcheck_bin,
        "--error-exitcode=1",
        "--inline-suppr",
        "--enable=warning,performance,portability,missingInclude",
        # cppcheck ships std/posix/windows models; do not feed real MSVC/Clang
        # system headers (their preprocessor constructs are not supported).
        "--library=std,posix,windows",
        # Assume little-endian like all supported SPRING2 CI/release hosts.
        # Big-endian analysis would need a separate configure; do not pretend
        # to be portable across endianness with forced macros alone.
        "-D__BYTE_ORDER__=__ORDER_LITTLE_ENDIAN__",
        "-D__ORDER_LITTLE_ENDIAN__=1234",
        "-D__ORDER_BIG_ENDIAN__=4321",
    ]
    command.extend(f"-D{define}" for define in DEFINES)
    command.extend(f"-D{define}" for define in host_platform_defines())
    command.extend(f"--suppress={suppression}" for suppression in SUPPRESSIONS)
    for include_dir in INCLUDE_DIRS:
        command.extend(["-I", str(include_dir)])
    for target in targets:
        if target.is_dir():
            command.extend(
                f"-i{directory}"
                for directory in sorted(target.rglob("CMakeFiles"))
                if directory.is_dir()
            )
    command.extend(str(target) for target in targets)
    return command


def run_cppcheck(command: list[str]) -> int:
    """Run cppcheck and hide its per-file checking chatter."""

    process = subprocess.Popen(
        command,
        cwd=ROOT_DIR,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )

    assert process.stdout is not None
    for line in process.stdout:
        stripped = line.lstrip()
        if stripped.startswith(CHECKING_LINE_PREFIX):
            continue
        print(line, end="")

    return process.wait()


def main() -> int:
    """Run cppcheck across the requested repository targets."""

    cppcheck_bin = require_cppcheck()
    targets = resolve_targets(sys.argv[1:])
    if not targets:
        print_error("No targets selected for cppcheck.")
        return 1

    print(f"Running cppcheck on {len(targets)} targets...")
    cppcheck_command = build_cppcheck_command(cppcheck_bin, targets)
    return run_cppcheck(cppcheck_command)


if __name__ == "__main__":
    raise SystemExit(main())
