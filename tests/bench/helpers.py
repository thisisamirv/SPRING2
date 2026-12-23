#!/usr/bin/env python3
"""Shared helpers for the Python runners in tests/bench."""

from __future__ import annotations

import codecs
import ctypes
import gzip
import hashlib
import http.client
import os
import pathlib
import re
import shutil
import subprocess
import threading
import time
import urllib.error
import urllib.request
from collections.abc import Iterable, Sequence
from dataclasses import dataclass

_STEP_TIME_RE = re.compile(
    r"^(?:Time for this step|Total time for compression|"
    r"Total time for decompression|Staging done\. Time):\s*"
    r"(?P<seconds>\d+(?:\.\d+)?)\s*s\s*$",
    re.IGNORECASE,
)
_SUBSTAGE_TIME_RE = re.compile(
    r"^(?P<label>Reorder dictionary stage time|Dictionary stage time|"
    r"Reorder pass time|Reorder write time|MPHF build time|Hash pass time):\s*"
    r"(?P<seconds>\d+(?:\.\d+)?)\s*s\s*$",
    re.IGNORECASE,
)
_STEP_DONE_RE = re.compile(r"^(?P<name>.+?) done!$")

try:
    import resource
except ImportError:
    resource = None


ROOT_DIR = pathlib.Path(__file__).resolve().parents[2]
BUILD_DIR = ROOT_DIR / "out" / "build"

# Large paired-end benchmark inputs: Google Brain NovaSeq WES IDT 50x HG001
# (CC0) hosted on the public AWS Open Data bucket (fast from GitHub Actions).
BIG_BENCH_INPUT_DIR = ROOT_DIR / "out" / "tests" / "fixtures" / "input"
BIG_BENCH_URL_R1 = (
    "https://s3.amazonaws.com/genomics-benchmark-datasets/google-brain/fastq/"
    "novaseq/wes_idt/50x/HG001.novaseq.wes_idt.50x.R1.fastq.gz"
)
BIG_BENCH_URL_R2 = (
    "https://s3.amazonaws.com/genomics-benchmark-datasets/google-brain/fastq/"
    "novaseq/wes_idt/50x/HG001.novaseq.wes_idt.50x.R2.fastq.gz"
)
BIG_BENCH_MD5_R1 = "aa116578f2c69bd360027e5e43daeda0"
BIG_BENCH_MD5_R2 = "ba2d3480345391cf14f42fc9928bc101"
BIG_BENCH_PATH_R1 = BIG_BENCH_INPUT_DIR / "HG001.novaseq.wes_idt.50x.R1.fastq.gz"
BIG_BENCH_PATH_R2 = BIG_BENCH_INPUT_DIR / "HG001.novaseq.wes_idt.50x.R2.fastq.gz"
BIG_BENCH_LABEL = "HG001 NovaSeq WES IDT 50x"
DISK_PATH_SELECTION_MESSAGE = (
    "Disk-backed compression path selected based on estimated peak working "
    "memory and available memory."
)


@dataclass
class CommandMetrics:
    """Captured runtime and resource-usage information for a subprocess."""

    return_code: int
    elapsed_seconds: float
    user_seconds: float | None
    system_seconds: float | None
    cpu_percent: str | None
    max_rss_kb: int | None
    output: str


def is_windows() -> bool:
    """Return whether the current platform is Windows."""

    return os.name == "nt"


def default_spring_binary() -> pathlib.Path:
    """Return the default path to the SPRING2 executable in the build tree."""

    name = "spring2.exe" if is_windows() else "spring2"
    flat = BUILD_DIR / name
    if flat.exists():
        return flat
    # MSVC multi-config generators place binaries in a config subdirectory.
    for config in ("Debug", "Release", "RelWithDebInfo", "MinSizeRel"):
        candidate = BUILD_DIR / config / name
        if candidate.exists():
            return candidate
    return flat


def default_preview_binary() -> pathlib.Path:
    """Return the default path to the preview-capable SPRING2 executable."""

    return default_spring_binary()


def env_or_default_path(env_name: str, default: pathlib.Path) -> pathlib.Path:
    """Resolve a path from the environment, falling back to a default."""

    raw = os.environ.get(env_name, "")
    if raw:
        return pathlib.Path(raw)
    return default


def ensure_directory(path: pathlib.Path) -> None:
    """Create a directory and its parents when they do not yet exist."""

    path.mkdir(parents=True, exist_ok=True)


def find_ninja_args() -> list[str]:
    """Return CMake generator arguments for Ninja when it is available."""

    if shutil.which("ninja"):
        return ["-G", "Ninja"]
    return []


def ensure_spring_binary(
    spring_bin: pathlib.Path,
    *,
    extra_config_args: Sequence[str] = (),
    copy_runtime_dlls: bool = False,
) -> None:
    """Configure and build SPRING2 when the expected binary is missing."""

    if spring_bin.exists():
        return

    ensure_directory(BUILD_DIR)
    configure_command = ["cmake", "-S", str(ROOT_DIR), "-B", str(BUILD_DIR)]
    configure_command.extend(find_ninja_args())
    configure_command.extend(extra_config_args)
    subprocess.run(configure_command, cwd=ROOT_DIR, check=True)
    subprocess.run(
        ["cmake", "--build", str(BUILD_DIR), "--target", "spring2", "--parallel"],
        cwd=ROOT_DIR,
        check=True,
    )
    if copy_runtime_dlls and is_windows():
        subprocess.run(
            ["cmake", "--build", str(BUILD_DIR), "--target", "copy_runtime_dlls"],
            cwd=ROOT_DIR,
            check=False,
        )


def print_flushed(text: str, *, end: str = "\n") -> None:
    """Write to stdout and flush so CI logs show progress immediately."""

    print(text, end=end, flush=True)


def parse_step_timings(output: str) -> list[tuple[str, float]]:
    """Parse SPRING / SPRING2 per-step timing lines from captured tool output.

    Top-level steps are paired from ``<name> done!`` + ``Time for this step``
    (not from nested ``...`` progress lines, which previously stole names like
    ``Computing hash values in memory`` from Reordering/Encoding). Also keeps
    totals, disk staging, and finer SPRING2 substage clocks when present.
    """

    steps: list[tuple[str, float]] = []
    pending_done: str | None = None
    for raw_line in output.splitlines():
        stripped = raw_line.strip()
        if not stripped:
            continue

        done_match = _STEP_DONE_RE.match(stripped)
        if done_match and not stripped.lower().startswith("compression done"):
            # "Compression done!" is the overall banner, not a timed step.
            pending_done = done_match.group("name").strip()
            continue

        substage_match = _SUBSTAGE_TIME_RE.match(stripped)
        if substage_match:
            steps.append(
                (
                    substage_match.group("label"),
                    float(substage_match.group("seconds")),
                )
            )
            continue

        match = _STEP_TIME_RE.match(stripped)
        if not match:
            continue
        seconds = float(match.group("seconds"))
        lower = stripped.lower()
        if lower.startswith("total time for compression"):
            steps.append(("TOTAL compression", seconds))
            pending_done = None
            continue
        if lower.startswith("total time for decompression"):
            steps.append(("TOTAL decompression", seconds))
            pending_done = None
            continue
        if lower.startswith("staging done"):
            steps.append(("Staging preprocess members", seconds))
            pending_done = None
            continue
        if pending_done is None:
            continue
        steps.append((pending_done, seconds))
        pending_done = None
    return steps


def download_file(
    url: str,
    destination: pathlib.Path,
    expected_md5: str | None = None,
    max_attempts: int = 4,
) -> None:
    """Download a file once and reuse it on later benchmark runs.

    Resume checksummed downloads using HTTP byte ranges. The temporary file is
    promoted only after the complete transfer and checksum have been verified.
    ``max_attempts`` bounds consecutive failures without forward progress.
    """

    if destination.exists():
        return
    if max_attempts < 1:
        raise ValueError("max_attempts must be positive")
    ensure_directory(destination.parent)
    tmp_destination = destination.with_suffix(destination.suffix + ".part")
    if not expected_md5:
        tmp_destination.unlink(missing_ok=True)
    digest = hashlib.md5(usedforsecurity=False)
    if expected_md5 and tmp_destination.exists():
        with tmp_destination.open("rb") as partial:
            while chunk := partial.read(1024 * 1024):
                digest.update(chunk)
        if digest.hexdigest().lower() == expected_md5.lower():
            tmp_destination.replace(destination)
            print_flushed(f"Downloaded {destination.name} (verified partial file)")
            return

    retry_statuses = {403, 408, 429, 500, 502, 503, 504}
    failures = 0
    attempt = 0
    while True:
        attempt += 1
        offset = tmp_destination.stat().st_size if tmp_destination.exists() else 0
        starting_offset = offset
        headers = {
            "User-Agent": "SPRING2-benchmark/1.0 (+https://github.com/thisisamirv/SPRING2)",
            "Accept": "*/*",
            "Accept-Encoding": "identity",
        }
        if offset:
            headers["Range"] = f"bytes={offset}-"
        request = urllib.request.Request(url, headers=headers)
        try:
            bytes_written = offset
            last_report = 0.0
            label = destination.name
            print_flushed(
                f"Downloading {label} (attempt {attempt}"
                + (f", resuming at {offset} bytes" if offset else "")
                + ")"
                + f"\n  from {url}"
            )
            with urllib.request.urlopen(request, timeout=120) as response:
                length_header = response.headers.get("Content-Length")
                segment_size = int(length_header) if length_header is not None else None
                total_size = segment_size
                if response.status == 206:
                    content_range = response.headers.get("Content-Range", "")
                    match = re.fullmatch(r"bytes (\d+)-(\d+)/(\d+)", content_range)
                    if not match:
                        raise OSError(
                            f"Invalid Content-Range from {url}: {content_range}"
                        )
                    start, end, total_size = (int(value) for value in match.groups())
                    if start != offset or end < start or end >= total_size:
                        raise OSError(
                            f"Unexpected Content-Range from {url}: {content_range}"
                        )
                    range_size = end - start + 1
                    if segment_size is not None and segment_size != range_size:
                        raise OSError(f"Conflicting Content-Length from {url}")
                    segment_size = range_size
                elif response.status == 200:
                    if offset:
                        print_flushed("Server ignored Range; restarting download.")
                    offset = 0
                    bytes_written = 0
                    digest = hashlib.md5(usedforsecurity=False)
                else:
                    raise OSError(
                        f"Unexpected HTTP status {response.status} from {url}"
                    )
                with tmp_destination.open("ab" if offset else "wb") as output:
                    while True:
                        try:
                            chunk = response.read(1024 * 1024)
                        except http.client.IncompleteRead as error:
                            if error.partial:
                                output.write(error.partial)
                                digest.update(error.partial)
                            raise
                        if not chunk:
                            break
                        output.write(chunk)
                        digest.update(chunk)
                        bytes_written += len(chunk)
                        now = time.perf_counter()
                        if now - last_report < 2.0 and (
                            total_size is None or bytes_written < total_size
                        ):
                            continue
                        last_report = now
                        mb = bytes_written / (1024 * 1024)
                        if total_size:
                            total_mb = total_size / (1024 * 1024)
                            pct = 100.0 * bytes_written / total_size
                            print_flushed(
                                f"  {label}: {mb:.0f}/{total_mb:.0f} MB ({pct:.0f}%)"
                            )
                        else:
                            print_flushed(f"  {label}: {mb:.0f} MB")

            if segment_size is not None and bytes_written - offset != segment_size:
                raise OSError(
                    f"Incomplete download from {url}: received {bytes_written} "
                    f"of {total_size} bytes"
                )
            if total_size is not None and bytes_written != total_size:
                raise OSError(
                    f"Incomplete download from {url}: received {bytes_written} "
                    f"of {total_size} bytes"
                )
            if expected_md5 and digest.hexdigest().lower() != expected_md5.lower():
                actual_md5 = digest.hexdigest()
                tmp_destination.unlink(missing_ok=True)
                digest = hashlib.md5(usedforsecurity=False)
                raise OSError(
                    f"Checksum mismatch for {url}: expected {expected_md5}, "
                    f"received {actual_md5}"
                )
            tmp_destination.replace(destination)
            print_flushed(f"Downloaded {label}")
            return
        except urllib.error.HTTPError as error:
            if error.code == 416 and offset:
                tmp_destination.unlink(missing_ok=True)
                digest = hashlib.md5(usedforsecurity=False)
            elif error.code not in retry_statuses:
                raise
            failure = error
        except (OSError, urllib.error.URLError, http.client.IncompleteRead) as error:
            failure = error

        current_size = tmp_destination.stat().st_size if tmp_destination.exists() else 0
        if not expected_md5:
            tmp_destination.unlink(missing_ok=True)
            digest = hashlib.md5(usedforsecurity=False)
            current_size = 0
        failures = 0 if current_size > starting_offset else failures + 1
        print_flushed(f"Download interrupted: {failure}")
        if failures >= max_attempts:
            raise failure
        time.sleep(min(2 ** max(failures - 1, 0), 8))


def _get_windows_peak_rss_kb(pid: int) -> int | None:
    """Read peak resident memory for a process on Windows."""

    class ProcessMemoryCounters(ctypes.Structure):
        """Subset of PROCESS_MEMORY_COUNTERS used by GetProcessMemoryInfo."""

        _fields_ = [
            ("cb", ctypes.c_ulong),
            ("PageFaultCount", ctypes.c_ulong),
            ("PeakWorkingSetSize", ctypes.c_size_t),
            ("WorkingSetSize", ctypes.c_size_t),
            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
            ("PagefileUsage", ctypes.c_size_t),
            ("PeakPagefileUsage", ctypes.c_size_t),
        ]

    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    process = kernel32.OpenProcess(0x0400 | 0x0010, False, pid)
    if not process:
        return None
    try:
        counters = ProcessMemoryCounters(ctypes.sizeof(ProcessMemoryCounters))
        if not psapi.GetProcessMemoryInfo(process, ctypes.byref(counters), counters.cb):
            return None
        return int(counters.PeakWorkingSetSize // 1024)
    finally:
        kernel32.CloseHandle(process)


def _get_unix_rss_kb(pid: int) -> int | None:
    """Read resident memory for a process on Unix-like systems via ps."""

    try:
        output = subprocess.check_output(
            ["ps", "-o", "rss=", "-p", str(pid)], text=True
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        return None
    if not output:
        return None
    try:
        return int(output)
    except ValueError:
        return None


def _get_peak_rss_kb(pid: int) -> int | None:
    """Dispatch platform-specific peak RSS collection for a child process."""

    if is_windows():
        return _get_windows_peak_rss_kb(pid)
    return _get_unix_rss_kb(pid)


def _resource_usage_before() -> tuple[float, float] | None:
    """Capture child-process CPU usage before spawning a subprocess."""

    if resource is None:
        return None
    getrusage = getattr(resource, "getrusage", None)
    rusage_children = getattr(resource, "RUSAGE_CHILDREN", None)
    if getrusage is None or rusage_children is None:
        return None
    usage = getrusage(rusage_children)
    return usage.ru_utime, usage.ru_stime


def _resource_usage_after(
    before: tuple[float, float] | None,
) -> tuple[float | None, float | None]:
    """Compute child-process CPU usage deltas after a subprocess exits."""

    if resource is None or before is None:
        return None, None
    getrusage = getattr(resource, "getrusage", None)
    rusage_children = getattr(resource, "RUSAGE_CHILDREN", None)
    if getrusage is None or rusage_children is None:
        return None, None
    usage = getrusage(rusage_children)
    return usage.ru_utime - before[0], usage.ru_stime - before[1]


def _emit_captured_line(
    line: str,
    *,
    echo: bool,
    log_handle,
    output_lines: list[str],
    lock: threading.Lock,
) -> None:
    """Record one captured output line and mirror it to stdout/log immediately.

    SPRING2 progress bars rewrite the console with ``\\r`` (no ``\\n``). CI log
    capture and line-oriented readers would otherwise hold those updates until
    the process exits; treat ``\\r`` as a line boundary and emit a real newline
    so each percentage update appears live in Actions logs.
    """

    text = line if line.endswith("\n") else line + "\n"
    with lock:
        output_lines.append(text)
        if echo:
            print_flushed(text, end="")
        if log_handle is not None:
            log_handle.write(text)
            log_handle.flush()


def _drain_process_output(
    stream,
    *,
    echo: bool,
    log_handle,
    output_lines: list[str],
    lock: threading.Lock,
) -> None:
    """Copy subprocess stdout, splitting on both newline and carriage return."""

    decoder = codecs.getincrementaldecoder(stream.encoding)(errors=stream.errors)
    pending = ""
    previous_cr = False
    while True:
        raw = stream.buffer.read1(4096)
        chunk = decoder.decode(raw, final=not raw)
        if previous_cr and chunk:
            chunk = chunk.removeprefix("\n")
            previous_cr = False
        pending += chunk
        while pending:
            index_cr = pending.find("\r")
            index_lf = pending.find("\n")
            if index_cr < 0 and index_lf < 0:
                break
            if index_lf >= 0 and (index_cr < 0 or index_lf < index_cr):
                line, pending = pending[:index_lf], pending[index_lf + 1 :]
            else:
                line, pending = pending[:index_cr], pending[index_cr + 1 :]
                if pending:
                    pending = pending.removeprefix("\n")
                else:
                    previous_cr = True
            _emit_captured_line(
                line,
                echo=echo,
                log_handle=log_handle,
                output_lines=output_lines,
                lock=lock,
            )
        if not raw:
            break
    if pending:
        _emit_captured_line(
            pending,
            echo=echo,
            log_handle=log_handle,
            output_lines=output_lines,
            lock=lock,
        )


def run_logged_process(
    command: Sequence[str],
    *,
    cwd: pathlib.Path = ROOT_DIR,
    log_path: pathlib.Path | None = None,
    echo: bool = True,
    check: bool = True,
    timeout_seconds: float | None = None,
) -> CommandMetrics:
    """Run a command, mirror its output, and collect timing/resource metrics."""

    if timeout_seconds is not None and timeout_seconds <= 0:
        raise ValueError("timeout_seconds must be positive.")
    if log_path is not None:
        ensure_directory(log_path.parent)
    log_handle = log_path.open("w", encoding="utf-8") if log_path is not None else None
    start = time.perf_counter()
    before = _resource_usage_before()
    process = subprocess.Popen(
        [str(part) for part in command],
        cwd=cwd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )

    output_lines: list[str] = []
    lock = threading.Lock()

    def reader() -> None:
        assert process.stdout is not None
        _drain_process_output(
            process.stdout,
            echo=echo,
            log_handle=log_handle,
            output_lines=output_lines,
            lock=lock,
        )

    thread = threading.Thread(target=reader, daemon=True)
    thread.start()
    peak_rss_kb = 0
    timed_out = False
    try:
        while process.poll() is None:
            rss = _get_peak_rss_kb(process.pid)
            if rss is not None:
                peak_rss_kb = max(peak_rss_kb, rss)
            if (
                timeout_seconds is not None
                and time.perf_counter() - start >= timeout_seconds
            ):
                timed_out = True
                try:
                    process.kill()
                except ProcessLookupError:
                    pass
                break
            time.sleep(0.1)
    finally:
        if process.poll() is None:
            try:
                process.kill()
            except ProcessLookupError:
                pass
        process.wait()
        thread.join()
        if process.stdout is not None:
            process.stdout.close()
        if log_handle is not None:
            log_handle.close()
    elapsed = time.perf_counter() - start
    user_seconds, system_seconds = _resource_usage_after(before)
    cpu_percent = None
    if user_seconds is not None and system_seconds is not None and elapsed > 0:
        cpu_percent = f"{((user_seconds + system_seconds) / elapsed) * 100:.0f}%"
    metrics = CommandMetrics(
        return_code=process.returncode,
        elapsed_seconds=elapsed,
        user_seconds=user_seconds,
        system_seconds=system_seconds,
        cpu_percent=cpu_percent,
        max_rss_kb=peak_rss_kb or None,
        output="".join(output_lines),
    )
    if timed_out and timeout_seconds is not None:
        raise subprocess.TimeoutExpired(
            [str(part) for part in command],
            timeout_seconds,
            output=metrics.output,
        )
    if check and process.returncode != 0:
        raise subprocess.CalledProcessError(
            process.returncode, [str(part) for part in command], output=metrics.output
        )
    return metrics


def parse_preview_assay(preview_output: str) -> str:
    """Extract the assay label from preview output text."""

    for line in preview_output.splitlines():
        if line.startswith("Assay Type:"):
            return line.split(":", 1)[1].strip()
    return "unavailable (assay not found)"


def get_archive_assay_label(
    preview_bin: pathlib.Path, archive_path: pathlib.Path
) -> str:
    """Run preview on an archive and return its assay label when available."""

    if not preview_bin.exists():
        return "unavailable (preview binary missing)"
    try:
        result = subprocess.run(
            [str(preview_bin), "-p", str(archive_path)],
            cwd=ROOT_DIR,
            capture_output=True,
            text=True,
            check=True,
        )
    except subprocess.CalledProcessError:
        return "unavailable (preview failed)"
    return parse_preview_assay(result.stdout)


def open_maybe_gzip_text(path: pathlib.Path):
    """Open plain-text or gzip-compressed text input with normalized newlines."""

    if path.suffix == ".gz":
        return gzip.open(path, "rt", encoding="utf-8", newline=None)
    return path.open("r", encoding="utf-8", newline=None)


def detect_max_read_length(path: pathlib.Path) -> int:
    """Scan a FASTQ file and return the maximum observed read length."""

    max_length = 0
    with open_maybe_gzip_text(path) as handle:
        for index, line in enumerate(handle):
            if index % 4 == 1:
                max_length = max(max_length, len(line.rstrip("\r\n")))
    return max_length


def read_decompressed_bytes(path: pathlib.Path) -> bytes:
    """Read a file as raw bytes, transparently decompressing gzip inputs."""

    if path.suffix == ".gz":
        with gzip.open(path, "rb") as handle:
            return handle.read()
    return path.read_bytes()


def decompressed_size(path: pathlib.Path) -> int:
    """Return the logical uncompressed size of a plain or gzip file."""

    if path.suffix == ".gz":
        total = 0
        with gzip.open(path, "rb") as handle:
            while chunk := handle.read(1024 * 1024):
                total += len(chunk)
        return total
    return path.stat().st_size


def _iter_normalized_fastq_chunks(path: pathlib.Path) -> Iterable[bytes]:
    """Yield canonicalized FASTQ content for digest and equality checks."""

    with open_maybe_gzip_text(path) as handle:
        for index, line in enumerate(handle):
            stripped = line.rstrip("\r\n")
            if index % 4 == 2 and stripped.startswith("+"):
                yield b"+\n"
            else:
                yield stripped.encode("utf-8") + b"\n"


def normalized_fastq_digest(paths: Sequence[pathlib.Path]) -> str:
    """Hash FASTQ content after normalizing quality-separator lines."""

    digest = hashlib.sha256()
    for path in paths:
        for chunk in _iter_normalized_fastq_chunks(path):
            digest.update(chunk)
    return digest.hexdigest()


def normalized_fastq_match(
    input_paths: Sequence[pathlib.Path], output_paths: Sequence[pathlib.Path]
) -> bool:
    """Return whether two FASTQ path lists are equal after normalization."""

    if len(input_paths) != len(output_paths):
        return False
    return normalized_fastq_digest(input_paths) == normalized_fastq_digest(output_paths)


def write_gzip_from_bytes(data: bytes, output_path: pathlib.Path) -> None:
    """Write deterministic gzip output from in-memory bytes."""

    ensure_directory(output_path.parent)
    with (
        output_path.open("wb") as raw_output,
        gzip.GzipFile(filename="", mode="wb", fileobj=raw_output, mtime=0) as handle,
    ):
        handle.write(data)


def decompress_gzip_to_file(
    input_path: pathlib.Path, output_path: pathlib.Path
) -> None:
    """Expand a gzip file to a plain-text destination path."""

    ensure_directory(output_path.parent)
    with gzip.open(input_path, "rb") as source, output_path.open("wb") as destination:
        shutil.copyfileobj(source, destination)


def sum_sizes(paths: Sequence[pathlib.Path]) -> int:
    """Return the total on-disk size for all existing paths in a sequence."""

    total = 0
    for path in paths:
        if path.exists():
            total += path.stat().st_size
    return total


def sum_decompressed_sizes(paths: Sequence[pathlib.Path]) -> int:
    """Return the total logical uncompressed size across a path sequence."""

    return sum(decompressed_size(path) for path in paths)


def runner_help_contains(command_prefix: Sequence[str], needle: str) -> bool:
    """Check whether a runner's help text advertises a specific token."""

    try:
        result = subprocess.run(
            [str(part) for part in command_prefix] + ["--help"],
            cwd=ROOT_DIR,
            capture_output=True,
            text=True,
            check=True,
        )
    except subprocess.CalledProcessError:
        return False
    return needle in result.stdout or needle in result.stderr


def print_metrics_block(title: str, metrics: CommandMetrics) -> None:
    """Print a compact timing and resource summary for one subprocess."""

    print_flushed(title)
    print_flushed(f"  elapsed time:     {metrics.elapsed_seconds:.3f}s")
    if metrics.cpu_percent is not None:
        print_flushed(f"  cpu usage:        {metrics.cpu_percent}")
    if metrics.user_seconds is not None or metrics.system_seconds is not None:
        print_flushed(
            "  cpu time:         user "
            f"{(metrics.user_seconds or 0.0):.3f}s, system {(metrics.system_seconds or 0.0):.3f}s"
        )
    if metrics.max_rss_kb is not None:
        print_flushed(
            f"  peak memory:      {metrics.max_rss_kb} KB ({metrics.max_rss_kb / 1024:.2f} MB RSS)"
        )
