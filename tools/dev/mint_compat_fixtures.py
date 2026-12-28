#!/usr/bin/env python3
"""Mint frozen SPRING2 archives for backward-compat decompression tests.

Writes tests/data/compat/<VERSION>/*.sp using the provided spring2 binary at
-t 1, then upserts the corresponding rows in tests/data/compat/manifest.tsv.

Historical compat/<old_version>/ trees are never deleted or overwritten for a
different VERSION. Re-running for the same VERSION replaces that version's
archives and manifest rows only.

Pass --wsl when spring2 is a Linux AppImage and this script is running on
Windows; arguments are converted to /mnt/<drive>/... paths and executed via
`wsl` with APPIMAGE_EXTRACT_AND_RUN=1.
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import TypedDict

REPO_ROOT = Path(__file__).resolve().parents[2]
DATA_DIR = REPO_ROOT / "tests" / "data"
COMPAT_DIR = DATA_DIR / "compat"
MANIFEST_PATH = COMPAT_DIR / "manifest.tsv"

MANIFEST_HEADER = (
    "id\tkind\tarchive\texpected_version\tref_r1\tref_r2\tref_r3\tref_i1\t"
    "ref_i2\trefs_gzipped\tchecks\texpected_assay\n"
)

# Creator version directory names only: no path separators or '..'.
VERSION_DIR_RE = re.compile(r"^[0-9A-Za-z][0-9A-Za-z._+-]*$")


class Spring2Case(TypedDict):
    suffix: str
    assay: str
    lanes: dict[str, str]
    gzip: bool
    checks: str


# Assay-oriented goldens. Explicit -y keeps the stored assay label stable.
SPRING2_CASES: tuple[Spring2Case, ...] = (
    {
        "suffix": "dna_se_fastq",
        "assay": "dna",
        "lanes": {"R1": "fixture_4.fastq"},
        "gzip": False,
        "checks": "decompress,preview,audit,reader",
    },
    {
        "suffix": "dna_pe_fastq",
        "assay": "dna",
        "lanes": {"R1": "fixture_4.fastq", "R2": "fixture_8.fastq"},
        "gzip": False,
        "checks": "decompress,preview,audit",
    },
    {
        "suffix": "dna_se_fasta",
        "assay": "dna",
        "lanes": {"R1": "fixture_2.fasta"},
        "gzip": False,
        "checks": "decompress,preview,audit",
    },
    {
        "suffix": "bisulfite_pe_fastq",
        "assay": "bisulfite",
        "lanes": {"R1": "fixture_10_R1.fastq.gz", "R2": "fixture_10_R2.fastq.gz"},
        "gzip": True,
        "checks": "decompress,preview,audit,reader",
    },
    {
        "suffix": "sc_atac",
        "assay": "sc-atac",
        "lanes": {
            "R1": "fixture_11_R1.fastq.gz",
            "R2": "fixture_11_R2.fastq.gz",
            "R3": "fixture_11_R3.fastq.gz",
            "I1": "fixture_11_I1.fastq.gz",
        },
        "gzip": True,
        "checks": "decompress,preview,audit",
    },
    {
        "suffix": "sc_rna",
        "assay": "sc-rna",
        "lanes": {
            "R1": "fixture_12_R1.fastq.gz",
            "R2": "fixture_12_R2.fastq.gz",
            "I1": "fixture_12_I1.fastq.gz",
            "I2": "fixture_12_I2.fastq.gz",
        },
        "gzip": True,
        "checks": "decompress,preview,audit",
    },
    {
        "suffix": "sc_bisulfite_pe_fastq",
        "assay": "sc-bisulfite",
        "lanes": {"R1": "fixture_13_R1.fastq.gz", "R2": "fixture_13_R2.fastq.gz"},
        "gzip": True,
        "checks": "decompress,preview,audit",
    },
)

# Parenthesize each multi-line TSV row so adjacent literals concatenate
# intentionally (ISC004). Commas between fragments would truncate rows.
LEGACY_ROWS = (
    (
        "legacy_spring_se_fastq\tlegacy_spring\tcompat/legacy/se_fastq.spring\t"
        "legacy spring\tfixture_4.fastq\t\t\t\t\t0\tdecompress,preview,reader\t\n"
    ),
    (
        "legacy_spring_se_fasta\tlegacy_spring\tcompat/legacy/se_fasta.spring\t"
        "legacy spring\tfixture_2.fasta\t\t\t\t\t0\tdecompress,preview\t\n"
    ),
    (
        "legacy_spring_pe_fastq\tlegacy_spring\tcompat/legacy/pe_fastq.spring\t"
        "legacy spring\tfixture_10_R1.fastq.gz\tfixture_10_R2.fastq.gz\t\t\t\t1\t"
        "decompress,reader\t\n"
    ),
)


def windows_to_wsl(path: Path) -> str:
    """Map a Windows path to a WSL /mnt/<drive>/... path.

    Drive-letter paths become /mnt/<letter>/.... UNC paths (\\\\server\\share)
    become /mnt/wsl/UNC/server/share when that layout is available; otherwise
    the unresolved path is returned with forward slashes so failures are
    obvious rather than silently wrong.
    """
    resolved = path.resolve()
    text = str(resolved).replace("\\", "/")
    if len(text) >= 2 and text[1] == ":":
        return f"/mnt/{text[0].lower()}{text[2:]}"
    if text.startswith("//"):
        # \\server\share\path → /mnt/wsl/UNC/server/share/path
        unc = text.lstrip("/")
        return f"/mnt/wsl/UNC/{unc}"
    return text


def validate_version_dirname(version: str) -> str:
    """Reject version strings that could escape tests/data/compat/."""
    if (
        not version
        or not VERSION_DIR_RE.fullmatch(version)
        or ".." in version
        or "/" in version
        or "\\" in version
    ):
        raise ValueError(
            f"Invalid version directory name {version!r}; expected a semver-like "
            "token without path separators (e.g. 1.4.0 or 1.4.0-rc.1)."
        )
    return version


def run(cmd: list[str]) -> str:
    completed = subprocess.run(
        cmd,
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return (completed.stdout or "") + (completed.stderr or "")


def spring2_command(spring2: Path, args: list[str], *, use_wsl: bool) -> list[str]:
    if not use_wsl:
        return [str(spring2), *args]
    return [
        "wsl",
        "-e",
        "env",
        "APPIMAGE_EXTRACT_AND_RUN=1",
        windows_to_wsl(spring2),
        *args,
    ]


def detect_version(spring2: Path, *, use_wsl: bool = False) -> str:
    output = run(spring2_command(spring2, ["-V"], use_wsl=use_wsl))
    match = re.search(r"(\d+\.\d+\.\d+(?:-[0-9A-Za-z.]+)?)", output)
    if not match:
        raise RuntimeError(f"Could not parse version from: {output!r}")
    return match.group(1)


def load_manifest_rows() -> list[str]:
    if not MANIFEST_PATH.exists():
        return []
    lines = MANIFEST_PATH.read_text(encoding="utf-8").splitlines()
    if not lines:
        return []
    if lines[0].startswith("id\t"):
        lines = lines[1:]
    return [line + "\n" for line in lines if line.strip() and not line.startswith("#")]


def write_manifest(rows: list[str]) -> None:
    COMPAT_DIR.mkdir(parents=True, exist_ok=True)
    legacy = [r for r in rows if "\tlegacy_spring\t" in r]
    spring2 = [r for r in rows if "\tspring2\t" in r]
    other = [r for r in rows if r not in legacy and r not in spring2]
    legacy.sort()
    spring2.sort()
    other.sort()
    MANIFEST_PATH.write_text(
        MANIFEST_HEADER + "".join(legacy + spring2 + other), encoding="utf-8"
    )


def upsert_rows(existing: list[str], new_rows: list[str], version: str) -> list[str]:
    kept = [row for row in existing if f"\tcompat/{version}/" not in row]
    return kept + new_rows


def ensure_legacy_rows(rows: list[str]) -> list[str]:
    by_id = {row.split("\t", 1)[0]: row for row in rows}
    for legacy in LEGACY_ROWS:
        by_id[legacy.split("\t", 1)[0]] = legacy
    return list(by_id.values())


def lane_args(lanes: dict[str, str], *, use_wsl: bool) -> list[str]:
    args: list[str] = []
    for role in ("R1", "R2", "R3", "I1", "I2"):
        if role not in lanes:
            continue
        path = DATA_DIR / lanes[role]
        args.extend([f"--{role}", windows_to_wsl(path) if use_wsl else str(path)])
    return args


def manifest_lane(lanes: dict[str, str], role: str) -> str:
    return lanes.get(role, "")


def mint(
    spring2: Path,
    version: str,
    *,
    use_wsl: bool = False,
    expected_version: str | None = None,
) -> None:
    """Mint goldens under compat/<version>/.

    expected_version is written to manifest.tsv for preview checks. Defaults to
    version; pass a different value when a release binary embeds a mismatched
    creator string (e.g. tag v1.0.2 reporting 1.0.1).
    """
    version = validate_version_dirname(version)
    embedded = validate_version_dirname(expected_version or version)
    out_dir = COMPAT_DIR / version
    out_dir.mkdir(parents=True, exist_ok=True)
    new_rows: list[str] = []
    produced: list[Path] = []

    # Mint all archives first; only remove stale *.sp after success so a
    # mid-run failure does not wipe existing goldens.
    for case in SPRING2_CASES:
        lanes = case["lanes"]
        for rel in lanes.values():
            if not (DATA_DIR / rel).exists():
                raise FileNotFoundError(f"Missing mint input: {DATA_DIR / rel}")

        archive_rel = f"compat/{version}/{case['suffix']}.sp"
        archive_path = DATA_DIR / archive_rel
        out_arg = windows_to_wsl(archive_path) if use_wsl else str(archive_path)

        cmd = spring2_command(
            spring2,
            [
                "-c",
                *lane_args(lanes, use_wsl=use_wsl),
                "-y",
                str(case["assay"]),
                "-o",
                out_arg,
                "-t",
                "1",
            ],
            use_wsl=use_wsl,
        )
        print("mint:", " ".join(cmd))
        run(cmd)
        if not archive_path.exists() or archive_path.stat().st_size == 0:
            raise RuntimeError(f"Mint failed to produce {archive_path}")
        produced.append(archive_path.resolve())

        fixture_id = (
            f"spring2_{version.replace('.', '_').replace('-', '_')}_{case['suffix']}"
        )
        gzip_flag = "1" if case["gzip"] else "0"
        new_rows.append(
            f"{fixture_id}\tspring2\t{archive_rel}\t{embedded}\t"
            f"{manifest_lane(lanes, 'R1')}\t{manifest_lane(lanes, 'R2')}\t"
            f"{manifest_lane(lanes, 'R3')}\t{manifest_lane(lanes, 'I1')}\t"
            f"{manifest_lane(lanes, 'I2')}\t{gzip_flag}\t{case['checks']}\t"
            f"{case['assay']}\n"
        )

    produced_set = {path.resolve() for path in produced}
    for old in out_dir.glob("*.sp"):
        if old.resolve() not in produced_set:
            old.unlink()

    rows = ensure_legacy_rows(load_manifest_rows())
    rows = upsert_rows(rows, new_rows, version)
    write_manifest(rows)
    print(f"Updated {MANIFEST_PATH} with {len(new_rows)} spring2 rows for {version}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--spring2",
        type=Path,
        required=True,
        help="Path to the spring2 binary that will mint the goldens",
    )
    parser.add_argument(
        "--version",
        default=None,
        help="Override creator version directory name (default: spring2 -V)",
    )
    parser.add_argument(
        "--wsl",
        action="store_true",
        help="Run a Linux AppImage through WSL (Windows host)",
    )
    parser.add_argument(
        "--expected-version",
        default=None,
        help=(
            "Version string written to manifest expected_version "
            "(default: --version / spring2 -V). Use when a release binary "
            "embeds a mismatched creator string."
        ),
    )
    args = parser.parse_args()
    spring2 = args.spring2.resolve()
    if not spring2.exists():
        print(f"spring2 not found: {spring2}", file=sys.stderr)
        return 1
    if args.wsl and shutil.which("wsl") is None:
        print("--wsl requires the Windows 'wsl' command on PATH", file=sys.stderr)
        return 1
    try:
        version = validate_version_dirname(
            args.version or detect_version(spring2, use_wsl=args.wsl)
        )
        expected = (
            validate_version_dirname(args.expected_version)
            if args.expected_version
            else None
        )
    except ValueError as exc:
        print(exc, file=sys.stderr)
        return 1
    mint(
        spring2,
        version,
        use_wsl=args.wsl,
        expected_version=expected,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
