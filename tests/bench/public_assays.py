#!/usr/bin/env python3
"""Compare automatic assay detection with DNA mode on public FASTQ datasets."""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess
import tempfile
from dataclasses import asdict, dataclass
from typing import Any

from helpers import (
    BIG_BENCH_MD5_R1,
    BIG_BENCH_MD5_R2,
    BIG_BENCH_URL_R1,
    BIG_BENCH_URL_R2,
    ROOT_DIR,
    default_spring_binary,
    download_file,
    ensure_directory,
    ensure_spring_binary,
    env_or_default_path,
    normalized_fastq_digest,
    parse_preview_assay,
    run_logged_process,
)

DEFAULT_OUTPUT = ROOT_DIR / "out" / "tests" / "bench" / "public-assays"
ENA = "https://ftp.sra.ebi.ac.uk/vol1/fastq"


@dataclass(frozen=True)
class InputFile:
    """Published FASTQ location, compressed size and checksum."""

    url: str
    size: int
    md5: str


@dataclass(frozen=True)
class Dataset:
    """One public sequencing run and its expected biological assay."""

    assay: str
    accession: str
    study_url: str
    description: str
    files: tuple[InputFile, ...]


DATASETS = (
    Dataset(
        "dna",
        "HG001",
        "https://registry.opendata.aws/genomics-benchmark-datasets/",
        "Human HG001 whole-exome sequencing",
        (
            InputFile(BIG_BENCH_URL_R1, 1315993355, BIG_BENCH_MD5_R1),
            InputFile(BIG_BENCH_URL_R2, 1357487918, BIG_BENCH_MD5_R2),
        ),
    ),
    Dataset(
        "rna",
        "DRR029118",
        "https://www.ebi.ac.uk/ena/browser/view/PRJDB3454",
        "Human bulk RNA sequencing",
        (
            InputFile(
                f"{ENA}/DRR029/DRR029118/DRR029118_1.fastq.gz",
                1032772235,
                "aa9f0eb8433ef536c02764607e7d7587",
            ),
            InputFile(
                f"{ENA}/DRR029/DRR029118/DRR029118_2.fastq.gz",
                1051370455,
                "8613ab5893b247f93f98a8ea9ba32c8b",
            ),
        ),
    ),
    Dataset(
        "sc-rna",
        "DRR435704",
        "https://www.ebi.ac.uk/ena/browser/view/PRJDB15100",
        "Human single-cell RNA sequencing",
        (
            InputFile(
                f"{ENA}/DRR435/DRR435704/DRR435704_1.fastq.gz",
                713144621,
                "ec557a437c7e550717953b4dc12713ed",
            ),
            InputFile(
                f"{ENA}/DRR435/DRR435704/DRR435704_2.fastq.gz",
                1593869774,
                "d370acb129e85a6984b78ba963987304",
            ),
        ),
    ),
    Dataset(
        "atac",
        "DRR136335",
        "https://www.ebi.ac.uk/ena/browser/view/PRJDB6952",
        "Human bulk ATAC sequencing",
        (
            InputFile(
                f"{ENA}/DRR136/DRR136335/DRR136335.fastq.gz",
                2114171115,
                "c44f1f55f675a0ba2d941a6a8d8a59d3",
            ),
        ),
    ),
    Dataset(
        "sc-atac",
        "ERR4472643",
        "https://www.ebi.ac.uk/ena/browser/view/PRJEB39979",
        "Mouse single-cell ATAC sequencing",
        (
            InputFile(
                f"{ENA}/ERR447/003/ERR4472643/ERR4472643_1.fastq.gz",
                1109905088,
                "07456b639456fff3385eddcf4c0e47c2",
            ),
            InputFile(
                f"{ENA}/ERR447/003/ERR4472643/ERR4472643_2.fastq.gz",
                1205328387,
                "9e4ffabe2950ead0c52b8d16cb393d34",
            ),
        ),
    ),
    Dataset(
        "bisulfite",
        "DRR147467",
        "https://www.ebi.ac.uk/ena/browser/view/PRJDB7280",
        "Human bulk bisulfite sequencing",
        (
            InputFile(
                f"{ENA}/DRR147/DRR147467/DRR147467.fastq.gz",
                2038917140,
                "6d6b0d90f3dd1112b022550e36a96a77",
            ),
        ),
    ),
    Dataset(
        "sc-bisulfite",
        "SRR2876096",
        "https://www.ebi.ac.uk/ena/browser/view/PRJNA283282",
        "Mouse single-cell bisulfite sequencing",
        (
            InputFile(
                f"{ENA}/SRR287/006/SRR2876096/SRR2876096_1.fastq.gz",
                1011047033,
                "0b18015b3ce68a42a18a0cce72cf3559",
            ),
            InputFile(
                f"{ENA}/SRR287/006/SRR2876096/SRR2876096_2.fastq.gz",
                1015904191,
                "23b8063c59325c372f8ace0e7a965b50",
            ),
        ),
    ),
)


def verify_input(path: pathlib.Path, source: InputFile) -> None:
    """Reject incomplete or changed cached inputs rather than benchmarking them."""

    if path.stat().st_size != source.size:
        raise ValueError(f"Incorrect size for cached input {path}; remove it and retry")
    digest = hashlib.md5(usedforsecurity=False)
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    if digest.hexdigest() != source.md5:
        raise ValueError(
            f"Checksum mismatch for cached input {path}; remove it and retry"
        )


def prepare_inputs(
    dataset: Dataset, root: pathlib.Path, *, download_missing: bool = True
) -> list[pathlib.Path]:
    """Verify the published FASTQ files, optionally downloading missing inputs."""

    directory = root / dataset.accession
    ensure_directory(directory)
    paths: list[pathlib.Path] = []
    for source in dataset.files:
        path = directory / source.url.rsplit("/", 1)[-1]
        if path.exists():
            verify_input(path, source)
        else:
            if not download_missing:
                raise FileNotFoundError(f"Missing benchmark input: {path}")
            download_file(source.url, path, source.md5)
            if path.stat().st_size != source.size:
                raise ValueError(f"Incorrect downloaded size for {path}")
        paths.append(path.resolve())
    return paths


def archive_assay(binary: pathlib.Path, archive: pathlib.Path) -> str:
    """Read the actual stored assay, treating missing or failed preview as errors."""

    result = subprocess.run(
        [str(binary), "-p", str(archive)],
        capture_output=True,
        text=True,
        check=True,
    )
    assay = parse_preview_assay(result.stdout)
    if not assay or assay.startswith("unavailable"):
        raise RuntimeError(f"No assay found in preview of {archive}")
    return assay


def run_dataset(
    dataset: Dataset,
    inputs: list[pathlib.Path],
    binary: pathlib.Path,
    threads: int,
    output: pathlib.Path,
) -> dict[str, Any]:
    """Compare both modes on the same files and validate each restored lane."""

    logs = output / "logs"
    work = output / "work"
    ensure_directory(logs)
    ensure_directory(work)
    expected_digests = [normalized_fastq_digest([path]) for path in inputs]
    lanes = [
        argument
        for index, path in enumerate(inputs, 1)
        for argument in (f"--R{index}", str(path))
    ]
    results: dict[str, dict[str, Any]] = {}
    with tempfile.TemporaryDirectory(prefix=f"{dataset.assay}-", dir=work) as temporary:
        directory = pathlib.Path(temporary)
        for mode in ("auto", "dna"):
            archive = directory / f"{mode}.sp"
            restored = [
                directory / f"{mode}.R{index}.fastq.gz"
                for index in range(1, len(inputs) + 1)
            ]
            command = [
                str(binary),
                "-c",
                *lanes,
                "-o",
                str(archive),
                "-t",
                str(threads),
                "-q",
                "lossless",
            ]
            if mode == "dna":
                command.extend(["--assay", "dna"])
            print(f"\n{dataset.assay}: compressing with {mode}", flush=True)
            compress = run_logged_process(
                command, log_path=logs / f"{dataset.assay}.{mode}.compress.log"
            )
            size = archive.stat().st_size
            stored_assay = archive_assay(binary, archive)
            decompress = run_logged_process(
                [
                    str(binary),
                    "-d",
                    "-i",
                    str(archive),
                    "-o",
                    *(str(path) for path in restored),
                    "-t",
                    str(threads),
                ],
                log_path=logs / f"{dataset.assay}.{mode}.decompress.log",
            )
            actual_digests = [normalized_fastq_digest([path]) for path in restored]
            if actual_digests != expected_digests:
                raise RuntimeError(f"{dataset.assay} {mode}: FASTQ round trip mismatch")
            results[mode] = {
                "stored_assay": stored_assay,
                "archive_bytes": size,
                "compression_seconds": compress.elapsed_seconds,
                "decompression_seconds": decompress.elapsed_seconds,
                "compression_peak_rss_kb": compress.max_rss_kb,
                "decompression_peak_rss_kb": decompress.max_rss_kb,
                "normalized_fastq_roundtrip": True,
            }
            archive.unlink()
            for path in restored:
                path.unlink()

    dna_bytes = results["dna"]["archive_bytes"]
    return {
        "dataset": asdict(dataset),
        "threads": threads,
        "modes": results,
        "auto_size_saving_percent": (
            (dna_bytes - results["auto"]["archive_bytes"]) * 100.0 / dna_bytes
        ),
    }


def write_report(
    results: list[dict[str, Any]],
    output: pathlib.Path,
    missing: list[str] | None = None,
) -> pathlib.Path:
    """Write a Markdown comparison of complete dataset results."""

    lines = [
        "# Public assay benchmark",
        "",
        (
            "Auto uses the default assay setting; DNA uses `--assay dna`. "
            "Saving is `(DNA bytes - auto bytes) / DNA bytes`. "
            "Times are single runs, not statistically controlled measurements."
        ),
        "",
    ]
    for result in results:
        dataset = result["dataset"]
        auto, dna = result["modes"]["auto"], result["modes"]["dna"]
        lines.extend(
            [
                f"- **[{dataset['assay']} ({dataset['accession']})]({dataset['study_url']})**",
                f"  - Stored assay: auto {auto['stored_assay']}; DNA {dna['stored_assay']}",
                f"  - Archive size: auto {auto['archive_bytes']:,} bytes; DNA {dna['archive_bytes']:,} bytes",
                f"  - Auto size saving: {result['auto_size_saving_percent']:.2f}%",
                f"  - Compression: auto {auto['compression_seconds']:.2f}s; DNA {dna['compression_seconds']:.2f}s",
                f"  - Decompression: auto {auto['decompression_seconds']:.2f}s; DNA {dna['decompression_seconds']:.2f}s",
                "  - Normalized FASTQ round trips: auto PASS; DNA PASS",
            ]
        )
    if missing:
        lines.extend(["", "- Missing results: " + ", ".join(missing)])
    ensure_directory(output)
    report = output / "summary.md"
    report.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(report.read_text(encoding="utf-8"), flush=True)
    return report


def validate_result(
    dataset: Dataset, result: dict[str, Any], path: pathlib.Path
) -> None:
    """Reject stale or unsuccessful results when aggregating reports."""

    if (
        result["dataset"]["accession"] != dataset.accession
        or result["dataset"]["assay"] != dataset.assay
    ):
        raise ValueError(f"Unexpected dataset in {path}")
    for mode in ("auto", "dna"):
        if result["modes"][mode]["normalized_fastq_roundtrip"] is not True:
            raise ValueError(f"Unsuccessful {mode} round trip in {path}")


def main() -> int:
    """Run selected public datasets or aggregate previously saved results."""

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--dataset", choices=["all", *(d.assay for d in DATASETS)], default="all"
    )
    parser.add_argument("--threads", type=int, default=1)
    parser.add_argument("--output-dir", type=pathlib.Path, default=DEFAULT_OUTPUT)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--download-only", action="store_true")
    modes.add_argument("--run-only", action="store_true")
    modes.add_argument("--report-only", action="store_true")
    parser.add_argument(
        "--allow-missing",
        action="store_true",
        help="report completed results even when some datasets failed",
    )
    args = parser.parse_args()
    if args.threads < 1:
        parser.error("--threads must be positive")
    if args.allow_missing and not args.report_only:
        parser.error("--allow-missing requires --report-only")
    selected = [d for d in DATASETS if args.dataset in ("all", d.assay)]
    output = args.output_dir.resolve()
    results_dir = output / "results"
    ensure_directory(results_dir)
    results: list[dict[str, Any]] = []
    missing: list[str] = []
    binary = env_or_default_path("SPRING_BIN", default_spring_binary()).resolve()
    version = ""
    if not args.report_only and not args.download_only:
        ensure_spring_binary(binary)
        if not binary.is_file():
            raise FileNotFoundError(f"SPRING2 executable not found: {binary}")
        version = subprocess.run(
            [str(binary), "--version"], capture_output=True, text=True, check=True
        ).stdout.strip()
        if not version:
            raise RuntimeError(f"No version output from {binary}")
    for dataset in selected:
        result_path = results_dir / f"{dataset.assay}.json"
        if args.download_only:
            prepare_inputs(dataset, output / "inputs")
            continue
        if args.report_only:
            if not result_path.exists() and args.allow_missing:
                missing.append(dataset.assay)
                continue
            result = json.loads(result_path.read_text(encoding="utf-8"))
            validate_result(dataset, result, result_path)
        else:
            result_path.unlink(missing_ok=True)
            inputs = prepare_inputs(
                dataset, output / "inputs", download_missing=not args.run_only
            )
            result = run_dataset(dataset, inputs, binary, args.threads, output)
            result["spring_version"] = version
            result_path.write_text(
                json.dumps(result, indent=2) + "\n", encoding="utf-8"
            )
        results.append(result)
    if not args.download_only and not args.run_only:
        write_report(results, output, missing)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
