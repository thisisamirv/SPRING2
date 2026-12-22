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
    lane: str = ""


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
        "ENCSR284QGB",
        "https://www.encodeproject.org/experiments/ENCSR284QGB/",
        "Human bulk total RNA sequencing",
        (
            InputFile(
                "https://encode-public.s3.amazonaws.com/2025/12/09/ffe80f93-2457-4594-9afc-14d946e4c5c9/ENCFF312AWH.fastq.gz",
                1371462218,
                "ec2d7dcfa91923680b84083275afd3fc",
            ),
            InputFile(
                "https://encode-public.s3.amazonaws.com/2025/12/09/de2c8df3-a64f-43d5-bffe-26c54052f94c/ENCFF109WOK.fastq.gz",
                1376628059,
                "889bd23ea7aff99284f43115d2485e57",
            ),
        ),
    ),
    Dataset(
        "sc-rna",
        "ENCSR497FRI",
        "https://www.encodeproject.org/experiments/ENCSR497FRI/",
        "Human single-nucleus RNA sequencing, lane 2",
        (
            InputFile(
                "https://encode-public.s3.amazonaws.com/2023/06/14/eccf13b0-5126-46cd-9ff7-21d8e2ff8b23/ENCFF672ONG.fastq.gz",
                816145653,
                "9a1f32603e2ab53a017e4f737010a64c",
            ),
            InputFile(
                "https://encode-public.s3.amazonaws.com/2023/06/14/b94e36de-1f95-440b-bbc9-b28c9ddb2b8d/ENCFF951LHO.fastq.gz",
                1923405478,
                "e7b76a91c78deb69c096a7e2aad175c1",
            ),
        ),
    ),
    Dataset(
        "atac",
        "ENCSR868FGK",
        "https://www.encodeproject.org/experiments/ENCSR868FGK/",
        "Human K562 bulk ATAC sequencing",
        (
            InputFile(
                "https://encode-public.s3.amazonaws.com/2019/08/01/09d1eda1-3fe4-4996-af40-89647d8f53aa/ENCFF774CPY.fastq.gz",
                1482077570,
                "fa8370b8540c63544fa9f9b7952b4c3b",
            ),
            InputFile(
                "https://encode-public.s3.amazonaws.com/2019/08/01/81c255b5-790d-4f2f-ba82-978f99251be1/ENCFF160WRX.fastq.gz",
                1564922391,
                "d7e0e217b3ec19a47810ee6db49f2616",
            ),
        ),
    ),
    Dataset(
        "sc-atac",
        "ENCSR715JSZ",
        "https://www.encodeproject.org/experiments/ENCSR715JSZ/",
        "Human single-nucleus ATAC sequencing, lane 1",
        (
            InputFile(
                "https://encode-public.s3.amazonaws.com/2023/06/14/1ab8e509-f935-4b88-b2a6-5eafbd254c42/ENCFF900YGG.fastq.gz",
                856977230,
                "6945ec13630ea6d9b386f59cfc058276",
            ),
            InputFile(
                "https://encode-public.s3.amazonaws.com/2023/06/14/1b7292d4-0ba3-42e9-b04e-42d975ab8ac0/ENCFF341YZK.fastq.gz",
                887509600,
                "c8038f041763002177ccd1113e877f44",
            ),
            InputFile(
                "https://encode-public.s3.amazonaws.com/2023/06/14/d4c8e899-718d-48b8-b3ab-ddd7904cf86b/ENCFF688YDP.fastq.gz",
                479402177,
                "454beed4dd44e8ec6974798b708f6256",
                "I1",
            ),
        ),
    ),
    Dataset(
        "bisulfite",
        "ENCSR000DFE",
        "https://www.encodeproject.org/experiments/ENCSR000DFE/",
        "Human bulk reduced-representation bisulfite sequencing",
        (
            InputFile(
                "https://encode-public.s3.amazonaws.com/2011/08/31/ffecf39c-b4ad-4d0a-8917-ae184ba43869/ENCFF000MNC.fastq.gz",
                2294020474,
                "3569af460e75708464d0269e9589d5b4",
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
    if len(inputs) != len(dataset.files):
        raise ValueError(f"{dataset.assay}: unexpected number of input files")
    expected_digests = [normalized_fastq_digest([path]) for path in inputs]
    lane_names = [
        source.lane or f"R{index}" for index, source in enumerate(dataset.files, 1)
    ]
    lanes = [
        argument
        for lane, path in zip(lane_names, inputs)
        for argument in (f"--{lane}", str(path))
    ]
    results: dict[str, dict[str, Any]] = {}
    with tempfile.TemporaryDirectory(prefix=f"{dataset.assay}-", dir=work) as temporary:
        directory = pathlib.Path(temporary)
        for mode in ("auto", "dna"):
            archive = directory / f"{mode}.sp"
            restored = [directory / f"{mode}.{lane}.fastq.gz" for lane in lane_names]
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
                "-v",
                "info",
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
                    "-v",
                    "info",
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
