#!/usr/bin/env python3

"""Cross-platform clang-tidy driver for the SPRING2 repository."""

from __future__ import annotations

import argparse
import concurrent.futures
import ctypes
import hashlib
import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
from collections.abc import Iterable
from dataclasses import dataclass

ROOT_DIR = pathlib.Path(__file__).resolve().parents[3]
DEFAULT_BUILD_DIR = ROOT_DIR / "out" / "build"
BUILD_DIR = DEFAULT_BUILD_DIR  # Will be updated by parse_args
BUILD_COMPILE_COMMANDS = BUILD_DIR / "compile_commands.json"  # Will be updated
WORKSPACE_COMPILE_COMMANDS = ROOT_DIR / "out" / "clangd" / "compile_commands.json"
DEFAULT_CPP_ROOTS = (ROOT_DIR / "src", ROOT_DIR / "vendor")
CACHE_FORMAT_VERSION = "1"
STANDALONE_C_HEADERS = frozenset(
    (
        ROOT_DIR / "include" / "spring2" / "spring2.h",
        ROOT_DIR / "vendor" / "scripts" / "libbsc.h",
        ROOT_DIR / "vendor" / "scripts" / "xxhash.h",
    )
)
SUMMARY_LINE_PATTERN = re.compile(
    r"^[0-9]+ warnings? generated\.$|^[0-9]+ warnings? and [0-9]+ errors? generated\.$"
)
PROCESSING_LINE_PATTERN = re.compile(r"^\[\d+/\d+\] \(\d+/\d+\) Processing file .+\.")

MSYSTEM = os.environ.get("MSYSTEM", "")
OS_UNAME = getattr(os, "uname", None)
UNAME = OS_UNAME().sysname if OS_UNAME is not None else ""
IS_MSYS_WINDOWS = bool(MSYSTEM) or UNAME.startswith(("MSYS_", "MINGW", "CYGWIN"))
IS_MACOS = sys.platform == "darwin"
IS_WINDOWS = os.name == "nt" or IS_MSYS_WINDOWS

EXTRA_INCLUDES = (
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
    ROOT_DIR / "include",
    ROOT_DIR / "vendor" / "scripts",
)
TIDY_CHECKS = (
    # Enable all checks except ecosystem-specific families and local policy exclusions.
    "*,-fuchsia-*,-zircon-*,-llvmlibc-*,-altera-*,-abseil-*"
    # Keep the existing anonymous-namespace policy enforced by misc-use-anonymous-namespace.
    ",-llvm-prefer-static-over-anonymous-namespace"
    # LLVM derives these names from absolute checkout paths, including Windows drive letters.
    ",-llvm-header-guard"
    # MSVC STL _BITMASK_OPS macro OR-combines enum flags; known false positive
    # in <filesystem> / <xfilesystem_abi.h>.
    ",-clang-analyzer-optin.core.EnumCastOutOfRange"
)
VENDOR_TIDY_CHECKS: tuple[str, ...] = ()
VENDOR_FILE_TIDY_EXCLUSIONS = {
    # Annex K _s replacements are optional and unavailable on supported Unix C libraries.
    "vendor/scripts/libdeflate.c": (
        "clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling",
    ),
    # libsais uses standard C memory routines; Annex K replacements are unavailable on supported Unix C libraries.
    "vendor/scripts/libsais.c": (
        "clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling",
    ),
    # zcfree must retain its allocator callback signature.
    # _POSIX_C_SOURCE is required before zlib's system-header includes.
    "vendor/scripts/zlib.c": (
        "bugprone-easily-swappable-parameters",
        "bugprone-reserved-identifier",
        "cert-dcl37-c",
        "cert-dcl51-cpp",
    ),
    # These public libbsc functions retain their established parameter types.
    "vendor/scripts/libbsc.cpp": ("bugprone-easily-swappable-parameters",),
    # XXH64_uint64 keeps its established (value, seed) C API with same-typed parameters.
    "vendor/scripts/xxhash.h": ("bugprone-easily-swappable-parameters",),
}
FILE_TIDY_EXCLUSIONS = {
    # Replacement allocation operators are compared against MSVC declarations.
    "src/resource/memory_budget_operators.cpp": (
        "readability-inconsistent-declaration-parameter-name",
    ),
    # Preserve the bundled framework's API, compatibility idioms, and
    # intentionally comment-free source outside its license header.
    "tests/support/doctest.h": (
        "bugprone-empty-catch",
        "bugprone-invalid-enum-default-initialization",
        "bugprone-macro-parentheses",
        "bugprone-signed-bitwise",
        "cppcoreguidelines-avoid-c-arrays",
        "cppcoreguidelines-avoid-non-const-global-variables",
        "cppcoreguidelines-explicit-constructor",
        "cppcoreguidelines-macro-usage",
        "cppcoreguidelines-missing-std-forward",
        "cppcoreguidelines-non-private-member-variables-in-classes",
        "cppcoreguidelines-owning-memory",
        "cppcoreguidelines-pro-type-const-cast",
        "cppcoreguidelines-pro-type-reinterpret-cast",
        "cppcoreguidelines-pro-type-union-access",
        "cppcoreguidelines-rvalue-reference-param-not-moved",
        "cppcoreguidelines-use-enum-class",
        "google-build-using-namespace",
        "google-explicit-constructor",
        "google-readability-namespace-comments",
        "google-runtime-float",
        "google-runtime-int",
        "llvm-namespace-comment",
        "misc-explicit-constructor",
        "misc-non-private-member-variables-in-classes",
        "misc-static-initialization-cycle",
        "modernize-avoid-c-arrays",
        "modernize-type-traits",
        "modernize-use-constraints",
        "modernize-use-trailing-return-type",
        "performance-enum-size",
        "readability-identifier-length",
        "readability-named-parameter",
        "readability-redundant-typename",
    ),
}


@dataclass
class CommandResult:
    """Captures a subprocess label, exit status, and filtered output."""

    label: str
    exit_code: int
    output: list[str]
    cached: bool = False


@dataclass
class LintJob:
    """One lint command; cacheable jobs are clang-tidy runs with a stable key."""

    label: str
    command: list[str]
    cacheable: bool = False
    cache_salt: str = ""
    clang_cl: bool = False


def print_error(message: str) -> None:
    """Write an error message to stderr."""

    print(message, file=sys.stderr)


def require_path(path: pathlib.Path, explanation: str) -> None:
    """Fail fast when an expected file or directory is missing."""

    if not path.exists():
        print_error(explanation)
        raise SystemExit(1)


def resolve_parallel_job_count() -> int:
    """Determine the number of concurrent lint jobs to use."""

    requested_jobs = os.environ.get("SPRING_LINT_JOBS", "")
    if requested_jobs:
        if requested_jobs.isdigit() and int(requested_jobs) > 0:
            return int(requested_jobs)
        print_error("SPRING_LINT_JOBS must be a positive integer")
        raise SystemExit(1)

    cpu_count = os.cpu_count() or 1
    if cpu_count > 1:
        return cpu_count - 1
    return 1


def find_required_command(candidates: Iterable[str], description: str) -> str:
    """Return the resolved path of the first available executable."""

    for candidate in candidates:
        resolved = shutil.which(candidate)
        if resolved:
            return resolved
    print_error(f"Missing required command: {description}")
    raise SystemExit(1)


def normalize_compile_db_path(path: pathlib.Path | str) -> str:
    """Normalize a path for compile database membership checks."""

    normalized = pathlib.Path(path).resolve().as_posix()
    if IS_WINDOWS:
        return normalized.lower()
    return normalized


def clang_tidy_args_for_file(
    common_args: list[str], file_path: pathlib.Path, vendor_exclusions: str
) -> list[str]:
    """Add exclusions for policy checks that are not maintained in vendor code."""

    # This check recommends reinterpret_cast, which is not available in C.
    language_exclusions = (
        ",-bugprone-casting-through-void" if file_path.suffix.lower() == ".c" else ""
    )
    relative_path = file_path.relative_to(ROOT_DIR).as_posix()
    try:
        file_path.relative_to(ROOT_DIR / "vendor")
        is_vendor = True
    except ValueError:
        is_vendor = False
    file_exclusions = "".join(
        f",-{check}"
        for check in (
            VENDOR_FILE_TIDY_EXCLUSIONS.get(relative_path, ())
            if is_vendor
            else FILE_TIDY_EXCLUSIONS.get(relative_path, ())
        )
    )
    exclusions = f"{vendor_exclusions if is_vendor else ''}{file_exclusions}"
    return [
        (
            f"-checks={TIDY_CHECKS}{exclusions}{language_exclusions}"
            if argument.startswith("-checks=")
            else argument
        )
        for argument in common_args
    ]


def discover_vendor_tidy_exclusions(clang_tidy_bin: str) -> str:
    """Return vendor exclusions supported by the selected clang-tidy version."""

    process = subprocess.run(
        [clang_tidy_bin, "--list-checks", "-checks=*"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if process.returncode != 0:
        raise RuntimeError(
            f"Failed to query checks from {clang_tidy_bin}: {process.stderr.strip()}"
        )
    available_checks = {line.strip() for line in process.stdout.splitlines()}
    return "".join(
        f",-{check}" for check in VENDOR_TIDY_CHECKS if check in available_checks
    )


def is_cpp_source(path: pathlib.Path) -> bool:
    """Return whether an explicit path is a native source or header file."""

    return path.suffix.lower() in {
        ".c",
        ".cc",
        ".cpp",
        ".cxx",
        ".h",
        ".hh",
        ".hpp",
        ".hxx",
    }


def is_python_source(path: pathlib.Path) -> bool:
    """Return whether a path is a Python source file."""

    return path.suffix.lower() == ".py"


def standalone_driver_args(
    file_path: pathlib.Path, header_language: str | None = None
) -> list[str]:
    """Choose a standalone input's language without modernizing C headers as C++."""

    suffix = file_path.suffix.lower()
    language = "c" if suffix == ".c" else "c++"
    if suffix in {".h", ".hh", ".hpp", ".hxx"}:
        if header_language is not None:
            language = header_language
        elif file_path.resolve() in STANDALONE_C_HEADERS or (
            suffix == ".h" and file_path.with_suffix(".c").is_file()
        ):
            language = "c"
    if language == "c":
        return ["--driver-mode=gcc", "-std=gnu11", "-x", "c"]
    return ["--driver-mode=g++", "-std=c++20", "-x", "c++"]


def resolve_repo_path(raw_path: str) -> pathlib.Path:
    """Resolve a user-supplied path relative to the repository root."""

    path = pathlib.Path(raw_path)
    if path.is_absolute():
        return path.resolve()
    return (ROOT_DIR / path).resolve()


def collect_cpp_sources(targets: list[str]) -> list[pathlib.Path]:
    """Collect C/C++ inputs, excluding CMake-generated files in directory scans."""

    search_paths = (
        [resolve_repo_path(target) for target in targets]
        if targets
        else list(DEFAULT_CPP_ROOTS)
    )
    results: list[pathlib.Path] = []
    for path in search_paths:
        if path.is_dir():
            for extension in ("*.c", "*.cc", "*.cpp", "*.cxx"):
                results.extend(
                    sorted(
                        source
                        for source in path.rglob(extension)
                        if "CMakeFiles" not in source.parts
                    )
                )
            continue
        if path.is_file() and is_cpp_source(path):
            results.append(path)
    return sorted(dict.fromkeys(result.resolve() for result in results))


def collect_python_sources(targets: list[str]) -> list[pathlib.Path]:
    """Collect Python source files from the requested lint targets."""

    if not targets:
        return []
    results: list[pathlib.Path] = []
    for raw_target in targets:
        path = resolve_repo_path(raw_target)
        if path.is_dir():
            results.extend(sorted(path.rglob("*.py")))
            continue
        if path.is_file() and is_python_source(path):
            results.append(path)
    return sorted(dict.fromkeys(result.resolve() for result in results))


def split_command(command: str) -> list[str]:
    """Split a compile command using host-appropriate shell rules."""

    # MSYS/Cygwin Python reports os.name == "posix" but still sees MSVC-style
    # compile_commands.json; prefer CommandLineToArgvW whenever available.
    if os.name == "nt" or IS_MSYS_WINDOWS:
        try:
            command_line_to_argv = ctypes.windll.shell32.CommandLineToArgvW
            command_line_to_argv.restype = ctypes.POINTER(ctypes.c_wchar_p)
            command_line_to_argv.argtypes = [
                ctypes.c_wchar_p,
                ctypes.POINTER(ctypes.c_int),
            ]
            argc = ctypes.c_int(0)
            argv_ptr = command_line_to_argv(command, ctypes.byref(argc))
            if argv_ptr:
                try:
                    return [argv_ptr[index] for index in range(argc.value)]
                finally:
                    ctypes.windll.kernel32.LocalFree(argv_ptr)
        except (AttributeError, OSError, ValueError):
            pass

    return shlex.split(command)


def is_pch_path(argument: str) -> bool:
    """Return whether an argument references a generated precompiled header."""

    lower = argument.lower()
    return "cmake_pch.h" in lower or "cmake_pch.hxx" in lower


def sanitize_arguments(arguments: list[str]) -> list[str]:
    """Strip PCH inputs and GCC-only arguments clang does not understand."""

    sanitized: list[str] = []
    index = 0
    while index < len(arguments):
        argument = arguments[index]

        if argument in (
            "-fmodules-ts",
            "-fno-keep-inline-dllexport",
        ) or argument.startswith(("-fmodule-mapper=", "-fdeps-format=")):
            index += 1
            continue

        if (
            argument in ("-include", "-include-pch")
            and index + 1 < len(arguments)
            and is_pch_path(arguments[index + 1])
        ):
            index += 2
            continue

        if argument == "-Xclang" and index + 1 < len(arguments):
            next_argument = arguments[index + 1]
            if next_argument in ("-include", "-include-pch"):
                if (
                    index + 3 < len(arguments)
                    and arguments[index + 2] == "-Xclang"
                    and is_pch_path(arguments[index + 3])
                ):
                    index += 4
                    continue
                index += 2
                continue
            if is_pch_path(next_argument):
                index += 2
                continue

        if argument.startswith("-include-pch") and is_pch_path(argument):
            index += 1
            continue

        if argument.startswith("-include") and is_pch_path(argument):
            index += 1
            continue

        if is_pch_path(argument):
            index += 1
            continue

        sanitized.append(argument)
        index += 1

    return sanitized


def ensure_compile_commands() -> pathlib.Path:
    """Locate or generate the compilation database used by clang-tidy."""

    require_path(
        BUILD_DIR,
        (
            f"Expected build directory at {BUILD_DIR}\n"
            f"Configure SPRING2 first, for example: cmake -S {ROOT_DIR} -B {BUILD_DIR}"
        ),
    )
    if not BUILD_COMPILE_COMMANDS.exists() and not WORKSPACE_COMPILE_COMMANDS.exists():
        cache_file = BUILD_DIR / "CMakeCache.txt"
        if not cache_file.exists():
            print_error(
                "compile_commands.json not found and build dir has no CMakeCache.txt.\n"
                f"Configure SPRING2 first (with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON), "
                f"for example: cmake -S {ROOT_DIR} -B {BUILD_DIR}"
            )
            raise SystemExit(1)
        print(
            "compile_commands.json not found; re-running CMake configure in-place "
            "with export enabled (preserving the existing generator)...",
            file=sys.stderr,
        )
        # Do not pass -G: forcing Ninja would clobber Visual Studio / multi-config trees.
        configure_result = subprocess.run(
            [
                "cmake",
                "-S",
                str(ROOT_DIR),
                "-B",
                str(BUILD_DIR),
                "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
            ],
            cwd=ROOT_DIR,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=False,
        )
        if configure_result.returncode != 0:
            raise SystemExit(configure_result.returncode)
    if BUILD_COMPILE_COMMANDS.exists():
        return BUILD_COMPILE_COMMANDS
    require_path(
        WORKSPACE_COMPILE_COMMANDS,
        f"Expected compilation database at {WORKSPACE_COMPILE_COMMANDS}",
    )
    return WORKSPACE_COMPILE_COMMANDS


def sanitize_compile_commands(
    source_db: pathlib.Path, target_db: pathlib.Path
) -> pathlib.Path:
    """Write a clang-tidy-friendly copy of compile_commands.json."""

    entries = json.loads(source_db.read_text(encoding="utf-8"))
    for entry in entries:
        if isinstance(entry.get("arguments"), list):
            entry["arguments"] = sanitize_arguments(entry["arguments"])
            continue

        command = entry.get("command")
        if isinstance(command, str) and command.strip():
            try:
                sanitized_arguments = sanitize_arguments(split_command(command))
                entry.pop("command", None)
                entry["arguments"] = sanitized_arguments
            except ValueError as exc:
                print_error(
                    f"Warning: leaving unsanitized compile command for "
                    f"{entry.get('file', '<unknown>')}: {exc}"
                )

    target_db.parent.mkdir(parents=True, exist_ok=True)
    target_db.write_text(json.dumps(entries, indent=2), encoding="utf-8")
    return target_db


def load_compile_commands_entries(compile_db_path: pathlib.Path) -> dict[str, str]:
    """Map each normalized compilation-database file to its entries' fingerprint."""

    entries = json.loads(compile_db_path.read_text(encoding="utf-8"))
    fingerprints: dict[str, list[str]] = {}
    for entry in entries:
        entry_file = entry.get("file", "")
        if not entry_file:
            continue
        entry_dir = entry.get("directory", "")
        candidate_path = pathlib.Path(entry_file)
        if not candidate_path.is_absolute() and entry_dir:
            candidate_path = pathlib.Path(entry_dir) / candidate_path
        fingerprints.setdefault(normalize_compile_db_path(candidate_path), []).append(
            json.dumps(entry, sort_keys=True)
        )
    return {path: "\n".join(values) for path, values in fingerprints.items()}


def _is_compiler_resource_include(include_dir: str) -> bool:
    """Skip compiler-private headers that confuse clang-tidy's preprocessor."""

    normalized = include_dir.replace("\\", "/").lower()
    if "/lib/clang/" in normalized and normalized.endswith("/include"):
        return True
    return bool(re.search(r"/lib/gcc/.*/include$", normalized))


def discover_system_include_dirs() -> list[str]:
    """Query the host C++ compiler for system include directories."""

    compilers: list[str] = []
    for name in ("clang++", "g++", "c++"):
        resolved = shutil.which(name)
        if resolved:
            compilers.append(resolved)

    for compiler in compilers:
        process = subprocess.run(
            [compiler, "-E", "-x", "c++", "-", "-v"],
            input="",
            text=True,
            encoding="utf-8",
            errors="replace",
            capture_output=True,
            check=False,
        )
        includes: list[str] = []
        capture = False
        for line in (process.stderr or "").splitlines():
            if "#include <...> search starts here:" in line:
                capture = True
                continue
            if "End of search list." in line:
                break
            if capture:
                include_dir = line.strip()
                if include_dir.startswith("("):
                    continue
                if not include_dir or not pathlib.Path(include_dir).is_dir():
                    continue
                if _is_compiler_resource_include(include_dir):
                    continue
                includes.append(include_dir)
        if includes:
            return includes

    include_env = os.environ.get("INCLUDE", "")
    env_includes: list[str] = []
    for entry in include_env.split(os.pathsep):
        entry = entry.strip()
        if entry and pathlib.Path(entry).is_dir():
            env_includes.append(entry)
    return env_includes


def discover_linux_system_include_dirs() -> list[str]:
    """Query GCC for Linux system include directories used by clang-tidy."""

    return discover_system_include_dirs()


def _is_clangcl_compile_db() -> bool:
    """Return True if the current build's compile_commands.json uses clang-cl."""

    if not BUILD_COMPILE_COMMANDS.exists():
        return False
    try:
        entries = json.loads(BUILD_COMPILE_COMMANDS.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise RuntimeError(
            f"Cannot read compile database {BUILD_COMPILE_COMMANDS}"
        ) from exc
    if not isinstance(entries, list):
        raise TypeError(f"Compile database {BUILD_COMPILE_COMMANDS} is not a list")
    if not entries:
        return False
    first = entries[0]
    if not isinstance(first, dict):
        raise TypeError(f"Invalid compile database entry in {BUILD_COMPILE_COMMANDS}")
    arguments = first.get("arguments")
    if arguments is not None and arguments != []:
        if (
            not isinstance(arguments, list)
            or not arguments
            or not isinstance(arguments[0], str)
        ):
            raise ValueError(f"Invalid compiler arguments in {BUILD_COMPILE_COMMANDS}")
        return "clang-cl" in pathlib.Path(arguments[0]).name.lower()
    command = first.get("command")
    if not isinstance(command, str) or not command.strip():
        raise ValueError(f"Missing compiler command in {BUILD_COMPILE_COMMANDS}")
    tokens = split_command(command)
    if not tokens:
        raise ValueError(f"Missing compiler command in {BUILD_COMPILE_COMMANDS}")
    return "clang-cl" in pathlib.Path(tokens[0]).name.lower()


def _host_cpu_arch() -> str:
    """Return a clang-tidy CPU arch token for the current host."""

    machine = os.environ.get("PROCESSOR_ARCHITECTURE", "")
    if not machine:
        machine = OS_UNAME().machine if OS_UNAME is not None else ""
    if not machine:
        import platform

        machine = platform.machine()
    normalized = machine.lower()
    if normalized in {"amd64", "x86_64", "x64"}:
        return "x86_64"
    if normalized in {"arm64", "aarch64"}:
        return "aarch64"
    if normalized in {"x86", "i386", "i686"}:
        return "i686"
    return "x86_64"


def build_clang_tidy_common_args() -> list[str]:
    """Build the host-specific clang-tidy argument prefix."""

    clang_tidy_config = ROOT_DIR / ".clang-tidy"
    args = [
        "-quiet",
        f"-checks={TIDY_CHECKS}",
        "-warnings-as-errors=*",
        "-header-filter=^$",
        "--system-headers=false",
    ]
    if clang_tidy_config.is_file():
        args.append(f"--config-file={clang_tidy_config}")
    host_arch = _host_cpu_arch()

    if IS_WINDOWS:
        system_includes = discover_system_include_dirs()
        has_msvc_stl = any(
            "msvc" in include_dir.replace("\\", "/").lower()
            for include_dir in system_includes
        )
        if _is_clangcl_compile_db() or has_msvc_stl:
            # ClangCL / MSVC STL: use the MSVC triple so /std:c++20 and
            # MSVC headers are interpreted correctly.
            target = f"{host_arch}-pc-windows-msvc"
        else:
            target = f"{host_arch}-w64-windows-gnu"
        args.extend(
            [
                f"--extra-arg-before=--target={target}",
                "--extra-arg=-w",
                "--extra-arg=-fconstexpr-steps=4194304",
            ]
        )
        if "windows-msvc" in target:
            # Windows SDK headers require a target architecture macro.
            arch_defines: tuple[str, ...]
            if host_arch == "aarch64":
                arch_defines = ("_WIN64", "_ARM64_", "WIN32")
            else:
                arch_defines = ("_WIN64", "_M_X64", "_AMD64_", "WIN32")
            for define in arch_defines:
                args.append(f"--extra-arg=-D{define}")
        for include_dir in system_includes:
            if "windows-msvc" in target:
                # Pass directly to cc1: both clang and clang-cl consume this,
                # without interpreting a spaced SDK path as another input file.
                args.extend(
                    [
                        "--extra-arg=-Xclang",
                        "--extra-arg=-internal-isystem",
                        "--extra-arg=-Xclang",
                        f"--extra-arg={include_dir}",
                    ]
                )
            else:
                args.extend(
                    [
                        "--extra-arg=-isystem",
                        f"--extra-arg={include_dir}",
                    ]
                )
        # MSYS2 CLANG64 uses libc++ whose headers live under clang64/include/c++/v1/.
        clangxx_path = shutil.which("clang++") or shutil.which("clang")
        if clangxx_path:
            clangxx_resolved = pathlib.Path(clangxx_path).resolve()
            if "clang64" in clangxx_resolved.as_posix().lower():
                libcxx_dir = clangxx_resolved.parent.parent / "include" / "c++" / "v1"
                if libcxx_dir.is_dir():
                    args.extend(
                        [
                            "--extra-arg-before=-isystem",
                            f"--extra-arg-before={libcxx_dir}",
                        ]
                    )
        return args

    if IS_MACOS:
        sdk_root = os.environ.get("SDKROOT", "")
        xcrun = shutil.which("xcrun")
        if xcrun and not sdk_root:
            sdk_process = subprocess.run(
                [xcrun, "--sdk", "macosx", "--show-sdk-path"],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                check=False,
            )
            sdk_root = sdk_process.stdout.strip()
        apple_cxx_include_dir = ""
        if xcrun:
            clangxx_process = subprocess.run(
                [xcrun, "--sdk", "macosx", "--find", "clang++"],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                check=False,
            )
            apple_clangxx_path = clangxx_process.stdout.strip()
            if apple_clangxx_path:
                apple_toolchain_usr_dir = (
                    pathlib.Path(apple_clangxx_path).resolve().parent.parent
                )
                apple_cxx_include_dir = str(
                    apple_toolchain_usr_dir / "include" / "c++" / "v1"
                )

        args.extend(["--extra-arg=-w", "--extra-arg=-fconstexpr-steps=4194304"])
        if sdk_root:
            args.extend(
                [
                    "--extra-arg-before=-isysroot",
                    f"--extra-arg-before={sdk_root}",
                    "--extra-arg-before=-stdlib=libc++",
                ]
            )
        if apple_cxx_include_dir and pathlib.Path(apple_cxx_include_dir).is_dir():
            args.extend(
                [
                    "--extra-arg-before=-isystem",
                    f"--extra-arg-before={apple_cxx_include_dir}",
                ]
            )
        return args

    linux_gxx = shutil.which("g++")
    linux_gcc_toolchain_dir = ""
    if linux_gxx:
        libgcc_process = subprocess.run(
            [linux_gxx, "-print-libgcc-file-name"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=False,
        )
        libgcc_path = libgcc_process.stdout.strip()
        if libgcc_path:
            linux_gcc_toolchain_dir = str(
                pathlib.Path(libgcc_path).resolve().parent.parent
            )

    clangxx_bin = ""
    for candidate in ("clang++", "clang++-18", "clang++-17", "clang++-16"):
        if shutil.which(candidate):
            clangxx_bin = candidate
            break
    linux_clang_resource_include_dir = ""
    if clangxx_bin:
        resource_process = subprocess.run(
            [clangxx_bin, "-print-resource-dir"],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=False,
        )
        resource_dir = resource_process.stdout.strip()
        if resource_dir:
            linux_clang_resource_include_dir = str(
                pathlib.Path(resource_dir) / "include"
            )

    args.extend(
        [
            f"--extra-arg-before=--target={host_arch}-linux-gnu",
            "--extra-arg=-isystem",
            f"--extra-arg={ROOT_DIR / 'tests' / 'support'}",
            "--extra-arg=-w",
            "--extra-arg=-fconstexpr-steps=4194304",
            "--extra-arg=-D__malloc__(...)=__malloc__",
        ]
    )

    if linux_gcc_toolchain_dir:
        args.insert(1, f"--extra-arg-before=--gcc-toolchain={linux_gcc_toolchain_dir}")

    if linux_clang_resource_include_dir:
        args.extend(
            [
                "--extra-arg-before=-isystem",
                f"--extra-arg-before={linux_clang_resource_include_dir}",
            ]
        )
    for include_dir in discover_linux_system_include_dirs():
        args.extend(["--extra-arg=-isystem", f"--extra-arg={include_dir}"])
    return args


def run_command(command: list[str], label: str) -> CommandResult:
    """Execute one lint command and capture filtered output."""

    process = subprocess.run(
        command,
        cwd=ROOT_DIR,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    combined_output = []
    if process.stdout:
        combined_output.extend(process.stdout.splitlines())
    if process.stderr:
        combined_output.extend(process.stderr.splitlines())
    filtered_output = [
        line
        for line in combined_output
        if line
        and not SUMMARY_LINE_PATTERN.match(line)
        and not PROCESSING_LINE_PATTERN.match(line)
    ]
    return CommandResult(
        label=label, exit_code=process.returncode, output=filtered_output
    )


def parse_dependency_file(text: str) -> list[pathlib.Path]:
    """Parse the Makefile-style dependency list emitted by the preprocessor."""

    tokens: list[str] = []
    token: list[str] = []
    index = 0
    while index < len(text):
        char = text[index]
        following = text[index + 1] if index + 1 < len(text) else ""
        if char == "\\" and following == " ":
            token.append(" ")
            index += 2
        elif char == "\\" and following in ("\n", "\r"):
            # Line continuation: ends the current token like whitespace.
            if token:
                tokens.append("".join(token))
                token = []
            index += 3 if text.startswith("\r\n", index + 1) else 2
        elif char == "$" and following == "$":
            token.append("$")
            index += 2
        elif char.isspace():
            if token:
                tokens.append("".join(token))
                token = []
            index += 1
        else:
            token.append(char)
            index += 1
    if token:
        tokens.append("".join(token))
    # The first token is the make target; everything after it is a dependency.
    return [pathlib.Path(dependency) for dependency in tokens[1:]]


def hash_file(path: pathlib.Path) -> str:
    """Return the SHA-256 digest of a file."""

    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


class LintCache:
    """Skip clang-tidy jobs whose command and every file they read are unchanged.

    Only clean runs are stored, so any diagnostic is always reproduced.
    """

    def __init__(self, directory: pathlib.Path, fingerprint: str) -> None:
        self.directory = directory
        self.fingerprint = fingerprint
        directory.mkdir(parents=True, exist_ok=True)

    def key_for(self, job: LintJob) -> str:
        """Derive the cache key from the tool fingerprint, compile entry, and command."""

        digest = hashlib.sha256()
        for part in (
            CACHE_FORMAT_VERSION,
            self.fingerprint,
            job.cache_salt,
            *job.command,
        ):
            digest.update(part.encode("utf-8", errors="surrogateescape"))
            digest.update(b"\0")
        return digest.hexdigest()

    def dependency_path(self, key: str) -> pathlib.Path:
        """Return the scratch path where the preprocessor reports a job's inputs."""

        return self.directory / f"{key}.d"

    def _entry_path(self, key: str) -> pathlib.Path:
        return self.directory / f"{key}.json"

    def _write_entry(self, key: str, entry: dict) -> None:
        temporary = self.directory / f"{key}.{os.getpid()}.tmp"
        temporary.write_text(json.dumps(entry), encoding="utf-8")
        temporary.replace(self._entry_path(key))

    def is_fresh(self, key: str) -> bool:
        """Return whether a stored clean result still matches every input file."""

        try:
            entry = json.loads(self._entry_path(key).read_text(encoding="utf-8"))
            records = entry["dependencies"]
            if not records:
                return False
            refreshed = False
            for record in records:
                stat = pathlib.Path(record["path"]).stat()
                if (
                    stat.st_size == record["size"]
                    and stat.st_mtime_ns == record["mtime_ns"]
                ):
                    continue
                if hash_file(pathlib.Path(record["path"])) != record["sha256"]:
                    return False
                record["size"] = stat.st_size
                record["mtime_ns"] = stat.st_mtime_ns
                refreshed = True
            if refreshed:
                self._write_entry(key, entry)
            return True
        except (OSError, KeyError, TypeError, ValueError):
            return False

    def record(self, key: str) -> None:
        """Store a clean result using the dependency file written by the job."""

        try:
            dependencies = parse_dependency_file(
                self.dependency_path(key).read_text(encoding="utf-8", errors="replace")
            )
            records = []
            for dependency in dependencies:
                stat = dependency.stat()
                records.append(
                    {
                        "path": str(dependency),
                        "size": stat.st_size,
                        "mtime_ns": stat.st_mtime_ns,
                        "sha256": hash_file(dependency),
                    }
                )
            if records:
                self._write_entry(key, {"dependencies": records})
        except OSError:
            # An unreadable dependency list simply leaves the job uncached.
            pass


def dependency_tracking_args(
    dependency_file: pathlib.Path, clang_cl: bool = False
) -> list[str]:
    """Ask clang-tidy's frontend to list every file read, including system headers."""

    if clang_cl:
        # clang-cl does not understand -Wp,-MD, so pass the frontend options
        # directly: a target name, system-header dependencies, and the output.
        return [
            "--extra-arg=-Xclang",
            "--extra-arg=-MT",
            "--extra-arg=-Xclang",
            "--extra-arg=spring-tidy",
            "--extra-arg=-Xclang",
            "--extra-arg=-sys-header-deps",
            "--extra-arg=-Xclang",
            "--extra-arg=-dependency-file",
            "--extra-arg=-Xclang",
            f"--extra-arg={dependency_file}",
        ]
    # -Wp,-MD supplies the dependency target name that -dependency-file requires
    # and includes system headers; the explicit frontend path then overrides its
    # default output location.
    return [
        "--extra-arg=-Wp,-MD,spring-tidy.d",
        "--extra-arg=-Xclang",
        "--extra-arg=-dependency-file",
        "--extra-arg=-Xclang",
        f"--extra-arg={dependency_file}",
    ]


DEPENDENCY_FLAG_ERROR_PATTERN = re.compile(
    r"dependency-file|-MT\b|-MD\b|-sys-header-deps|unknown argument"
)


def run_job(job: LintJob, cache: LintCache | None) -> CommandResult:
    """Run one lint job, reusing a clean cached result when inputs are unchanged."""

    if cache is None or not job.cacheable:
        return run_command(job.command, job.label)

    key = cache.key_for(job)
    if cache.is_fresh(key):
        return CommandResult(label=job.label, exit_code=0, output=[], cached=True)

    dependency_file = cache.dependency_path(key)
    command = [
        job.command[0],
        *dependency_tracking_args(dependency_file, job.clang_cl),
        *job.command[1:],
    ]
    try:
        result = run_command(command, job.label)
        if result.exit_code != 0 and any(
            DEPENDENCY_FLAG_ERROR_PATTERN.search(line) for line in result.output
        ):
            # A toolchain that rejects the tracking flags must never fail the
            # lint; rerun without them and simply skip caching this job.
            return run_command(job.command, job.label)
        if result.exit_code == 0 and not result.output:
            cache.record(key)
    finally:
        dependency_file.unlink(missing_ok=True)
    return result


def format_progress(processed_count: int, total_count: int) -> str:
    """Return a compact cppcheck-style progress line."""

    percent_done = 100 if total_count == 0 else (processed_count * 100) // total_count
    return f"{processed_count}/{total_count} files checked {percent_done}% done"


def run_parallel_jobs(
    jobs: list[LintJob], job_count: int, cache: LintCache | None = None
) -> int:
    """Run all lint jobs through one worker pool and report compact progress."""

    if not jobs:
        return 0

    total_count = len(jobs)
    processed_count = 0
    cached_count = 0
    overall_status = 0

    def report(result: CommandResult) -> None:
        nonlocal processed_count, cached_count, overall_status
        processed_count += 1
        cached_count += result.cached
        print(format_progress(processed_count, total_count))
        if result.output:
            print(f"Diagnostics for {result.label}:")
            for line in result.output:
                print(line)
        if result.exit_code != 0:
            overall_status = 1

    if job_count < 2 or total_count < 2:
        for job in jobs:
            report(run_job(job, cache))
    else:
        # A single pool keeps every worker busy until the queue drains, so one
        # slow file never idles the others.
        with concurrent.futures.ThreadPoolExecutor(
            max_workers=min(job_count, total_count)
        ) as executor:
            futures = [executor.submit(run_job, job, cache) for job in jobs]
            for future in concurrent.futures.as_completed(futures):
                report(future.result())

    if cache is not None:
        print(f"Reused unchanged clean results for {cached_count}/{total_count} files.")
    return overall_status


def tool_fingerprint(clang_tidy_bin: str) -> str:
    """Identify the clang-tidy build and project options that affect results."""

    version = subprocess.run(
        [clang_tidy_bin, "--version"],
        capture_output=True,
        text=True,
        check=False,
    ).stdout
    config = ROOT_DIR / ".clang-tidy"
    config_text = config.read_text(encoding="utf-8") if config.is_file() else ""
    return f"{version}\0{config_text}"


def parse_args() -> argparse.Namespace:
    """Parse command-line arguments."""
    parser = argparse.ArgumentParser(
        description="Cross-platform clang-tidy driver for the SPRING2 repository."
    )
    parser.add_argument(
        "--build-dir",
        "-b",
        type=pathlib.Path,
        default=DEFAULT_BUILD_DIR,
        help=f"Build directory containing compile_commands.json (default: {DEFAULT_BUILD_DIR})",
    )
    parser.add_argument(
        "--header-language",
        choices=("c", "c++"),
        help="Override the language for standalone headers (otherwise infer paired C sources).",
    )
    parser.add_argument(
        "--no-cache",
        action="store_true",
        help="Run every clang-tidy job instead of reusing unchanged clean results.",
    )
    parser.add_argument(
        "targets",
        nargs="*",
        default=[str(ROOT_DIR / "src"), str(ROOT_DIR / "vendor")],
        help="Directories or files to lint (default: src and vendor)",
    )
    return parser.parse_args()


def main() -> int:
    """Run clang-tidy and Python syntax checks for the requested paths."""
    global BUILD_DIR, BUILD_COMPILE_COMMANDS

    args = parse_args()
    BUILD_DIR = args.build_dir.resolve()
    BUILD_COMPILE_COMMANDS = BUILD_DIR / "compile_commands.json"

    clang_tidy_bin = find_required_command(
        ("clang-tidy", "clang-tidy-18", "clang-tidy-17", "clang-tidy-16"),
        "clang-tidy",
    )
    python_bin = sys.executable or find_required_command(
        ("python3", "python"), "python"
    )
    lint_jobs = resolve_parallel_job_count()

    lint_targets = args.targets
    cpp_files = collect_cpp_sources(lint_targets)
    python_files = collect_python_sources(lint_targets)

    if not cpp_files and not python_files:
        print("No C/C++ or Python source files found to lint.")
        return 0

    clang_tidy_common_args = build_clang_tidy_common_args()
    vendor_tidy_exclusions = discover_vendor_tidy_exclusions(clang_tidy_bin)

    compile_db_files: list[pathlib.Path] = []
    standalone_files: list[pathlib.Path] = []
    compile_db_fingerprints: dict[str, str] = {}
    compile_db_uses_clang_cl = False
    tidy_db_dir = BUILD_DIR

    if cpp_files:
        compile_commands_path = ensure_compile_commands()
        compile_db_uses_clang_cl = _is_clangcl_compile_db()
        tidy_db_dir = BUILD_DIR / "tidy_db"
        tidy_compile_commands = sanitize_compile_commands(
            compile_commands_path, tidy_db_dir / "compile_commands.json"
        )
        compile_db_fingerprints = load_compile_commands_entries(tidy_compile_commands)

        for file_path in cpp_files:
            if normalize_compile_db_path(file_path) in compile_db_fingerprints:
                compile_db_files.append(file_path)
            else:
                standalone_files.append(file_path)

        if not compile_db_files and standalone_files:
            print(
                (
                    "No files matched compile_commands.json; using standalone "
                    "clang-tidy driver flags for unmatched sources."
                ),
                file=sys.stderr,
            )

    # Translation units go first because they are the most expensive; headers and
    # Python syntax checks then fill any idle workers from the same queue.
    jobs: list[LintJob] = []
    for file_path in compile_db_files:
        file_clang_tidy_args = clang_tidy_args_for_file(
            clang_tidy_common_args, file_path, vendor_tidy_exclusions
        )
        include_args = [
            f"--extra-arg=-I{include_dir}" for include_dir in EXTRA_INCLUDES
        ]
        jobs.append(
            LintJob(
                label=f"Running clang-tidy on compile-db file {file_path}.",
                command=[
                    clang_tidy_bin,
                    *file_clang_tidy_args,
                    *include_args,
                    "-p",
                    str(tidy_db_dir),
                    str(file_path),
                ],
                cacheable=True,
                cache_salt=compile_db_fingerprints[
                    normalize_compile_db_path(file_path)
                ],
                clang_cl=compile_db_uses_clang_cl,
            )
        )

    for file_path in standalone_files:
        file_clang_tidy_args = clang_tidy_args_for_file(
            clang_tidy_common_args, file_path, vendor_tidy_exclusions
        )
        include_args = [f"-I{include_dir}" for include_dir in EXTRA_INCLUDES]
        driver_args = standalone_driver_args(file_path, args.header_language)
        jobs.append(
            LintJob(
                label=f"Running clang-tidy on standalone file {file_path}.",
                command=[
                    clang_tidy_bin,
                    *file_clang_tidy_args,
                    str(file_path),
                    "--",
                    *driver_args,
                    *include_args,
                    f"-I{file_path.parent}",
                ],
                cacheable=True,
            )
        )

    jobs.extend(
        LintJob(
            label=f"Checking Python syntax in {file_path}.",
            command=[python_bin, "-m", "py_compile", str(file_path)],
        )
        for file_path in python_files
    )

    cache = None
    if not args.no_cache:
        cache = LintCache(BUILD_DIR / "tidy_cache", tool_fingerprint(clang_tidy_bin))
    return run_parallel_jobs(jobs, lint_jobs, cache)


if __name__ == "__main__":
    raise SystemExit(main())
