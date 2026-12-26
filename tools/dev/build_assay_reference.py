#!/usr/bin/env python3
"""Rebuild the checked-in hg38/GENCODE v49 assay reference.

The inputs must be the original compressed UCSC genome and GENCODE annotation.
See docs/dev/ASSAY_REFERENCE.md for the reference design.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import os
import re
import sys
from collections import defaultdict, deque
from collections.abc import Iterator
from concurrent.futures import Future, ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

GENOME_SHA256 = "c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4"
ANNOTATION_SHA256 = "d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4"
REFERENCE_SHA256 = "ce308bc51384fe00b4ab2055e9a1a7a84cff6e087df2936765fbf8a7c1ba89da"

TRANSCRIPTS = (
    "ENST00000229239.10",
    "ENST00000298556.8",
    "ENST00000309268.11",
    "ENST00000318607.10",
    "ENST00000376263.8",
    "ENST00000391857.9",
    "ENST00000392514.9",
    "ENST00000439602.7",
    "ENST00000646664.1",
    "ENST00000648006.3",
    "ENST00000850956.1",
)

# These are the original BED intervals and output names, in reference order.
REGION_NAMES = (
    "ATAC_PROMOTER_RPS18::chr6:33271075-33273075(+)",
    "ATAC_PROMOTER_EEF1A1::chr6:73520575-73522575(-)",
    "ATAC_PROMOTER_ACTB::chr7:5529601-5531601(-)",
    "ATAC_PROMOTER_CFL1::chr11:65823103-65825103(-)",
    "ATAC_PROMOTER_GAPDH::chr12:6533012-6535012(+)",
    "ATAC_PROMOTER_TUBA1B::chr12:49130395-49132395(-)",
    "ATAC_PROMOTER_HNRNPA1::chr12:54279193-54281193(+)",
    "ATAC_PROMOTER_RPLP0::chr12:120196375-120198375(-)",
    "ATAC_PROMOTER_HSP90AA1::chr14:102086774-102088774(-)",
    "ATAC_PROMOTER_B2M::chr15:44710253-44712253(+)",
    "ATAC_PROMOTER_RPL13A::chr19:49486510-49488510(+)",
    "DNA_INTRON_CTRL_chr1_A::chr1:28000000-28200000",
    "DNA_INTRON_CTRL_chr1_B::chr1:91000000-91200000",
    "DNA_INTRON_CTRL_chr3_A::chr3:34000000-34200000",
    "DNA_INTRON_CTRL_chr3_B::chr3:122000000-122200000",
    "DNA_INTRON_CTRL_chr5_A::chr5:18000000-18200000",
    "DNA_INTRON_CTRL_chr5_B::chr5:98000000-98200000",
    "DNA_INTRON_CTRL_chr7_A::chr7:70000000-70200000",
    "DNA_INTRON_CTRL_chr7_B::chr7:140000000-140200000",
    "DNA_INTRON_CTRL_chr12_A::chr12:32000000-32200000",
    "DNA_INTRON_CTRL_chr12_B::chr12:50000000-50200000",
    "DNA_INTRON_CTRL_chr17_A::chr17:10000000-10200000",
    "DNA_INTRON_CTRL_chr17_B::chr17:40000000-40200000",
    "DNA_INTRON_CTRL_chr19_A::chr19:30000000-30200000",
    "DNA_INTRON_CTRL_chr19_B::chr19:45000000-45200000",
    "GENOME_BACKBONE_chr1::chr1:10000000-10400000",
    "GENOME_BACKBONE_chr3::chr3:80000000-80400000",
    "GENOME_BACKBONE_chr5::chr5:60000000-60400000",
    "GENOME_BACKBONE_chr7::chr7:50000000-50400000",
    "GENOME_BACKBONE_chr12::chr12:15000000-15400000",
    "GENOME_BACKBONE_chr17::chr17:30000000-30400000",
    "GENOME_BACKBONE_chr19::chr19:42000000-42400000",
)

COMPLEMENT = bytes.maketrans(
    b"ACGTRYSWKMBDHVNacgtryswkmbdhvn",
    b"TGCAYRSWMKVHDBNtgcayrswmkvhdbn",
)
BASES = frozenset(b"ACGT")
KMER_LENGTH = 31
PREFIX_LENGTH = 16
VECTOR_PREFIX_LENGTH = 12
CHUNK_SIZE = 4 * 1024 * 1024
DEFAULT_THREADS = max(1, (getattr(os, "process_cpu_count", os.cpu_count)() or 1) - 1)


@dataclass(frozen=True)
class Interval:
    chrom: str
    start: int
    end: int
    reverse: bool = False


def reverse_complement(sequence: bytes) -> bytes:
    return sequence.translate(COMPLEMENT)[::-1]


def verify_sha256(path: Path, expected: str) -> None:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(CHUNK_SIZE), b""):
            digest.update(chunk)
    if digest.hexdigest() != expected:
        raise ValueError(f"SHA-256 mismatch for {path}: {digest.hexdigest()}")


def read_exons(
    annotation: Path, transcripts: tuple[str, ...]
) -> dict[str, list[Interval]]:
    wanted = {name.encode("ascii"): name for name in transcripts}
    exons: dict[str, list[Interval]] = defaultdict(list)
    with gzip.open(annotation, "rb") as stream:
        for line in stream:
            if b"\texon\t" not in line:
                continue
            match = re.search(rb'transcript_id "([^"]+)"', line)
            if match is None or match.group(1) not in wanted:
                continue
            fields = line.rstrip(b"\r\n").split(b"\t", 8)
            if len(fields) != 9 or fields[6] not in (b"+", b"-"):
                raise ValueError("Invalid exon in GENCODE annotation")
            exons[wanted[match.group(1)]].append(
                Interval(
                    fields[0].decode("ascii"),
                    int(fields[3]) - 1,
                    int(fields[4]),
                    fields[6] == b"-",
                )
            )
    for transcript in transcripts:
        entries = exons[transcript]
        if not entries:
            raise ValueError(f"Missing exons for {transcript}")
        if len({(entry.chrom, entry.reverse) for entry in entries}) != 1:
            raise ValueError(f"Inconsistent exon location for {transcript}")
        entries.sort(key=lambda entry: entry.start, reverse=entries[0].reverse)
    return dict(exons)


def region_interval(name: str) -> Interval:
    match = re.search(r"::([^:]+):(\d+)-(\d+)(?:\(([+-])\))?$", name)
    if match is None:
        raise ValueError(f"Invalid reference region: {name}")
    return Interval(match[1], int(match[2]), int(match[3]), match[4] == "-")


def genome_chunks(
    path: Path, chunk_size: int = CHUNK_SIZE
) -> Iterator[tuple[str, int, bytes]]:
    """Yield contiguous sequence chunks, never joining different contigs."""
    chrom = ""
    position = 0
    buffer = bytearray()
    with gzip.open(path, "rb") as stream:
        for line in stream:
            if line.startswith(b">"):
                if buffer:
                    yield chrom, position, bytes(buffer)
                    buffer.clear()
                chrom = line[1:].split(None, 1)[0].decode("ascii")
                position = 0
                continue
            if not chrom:
                raise ValueError("Genome sequence precedes its FASTA header")
            buffer.extend(line.rstrip(b"\r\n"))
            if len(buffer) >= chunk_size:
                yield chrom, position, bytes(buffer)
                position += len(buffer)
                buffer.clear()
    if buffer:
        yield chrom, position, bytes(buffer)


def extract_intervals(genome: Path, intervals: dict[str, Interval]) -> dict[str, bytes]:
    by_chrom: dict[str, list[tuple[str, Interval]]] = defaultdict(list)
    for key, interval in intervals.items():
        by_chrom[interval.chrom].append((key, interval))
    extracted = {key: bytearray() for key in intervals}
    for chrom, position, chunk in genome_chunks(genome):
        for key, interval in by_chrom.get(chrom, ()):
            start = max(position, interval.start)
            end = min(position + len(chunk), interval.end)
            if start < end:
                extracted[key].extend(chunk[start - position : end - position])
    results = {}
    for key, interval in intervals.items():
        sequence = bytes(extracted[key])
        if len(sequence) != interval.end - interval.start:
            raise ValueError(f"Genome is missing or truncated at {key}")
        results[key] = reverse_complement(sequence) if interval.reverse else sequence
    return results


def junction_candidates(
    transcripts: tuple[str, ...],
    exons: dict[str, list[Interval]],
    sequences: dict[str, bytes],
) -> dict[bytes, int]:
    owners: dict[bytes, set[int]] = defaultdict(set)
    for index, transcript in enumerate(transcripts):
        sequence = sequences[transcript].upper()
        boundary = 0
        for exon in exons[transcript][:-1]:
            boundary += exon.end - exon.start
            for left in range(1, KMER_LENGTH):
                start = boundary - left
                if start < 0 or start + KMER_LENGTH > len(sequence):
                    continue
                kmer = sequence[start : start + KMER_LENGTH]
                if not set(kmer) <= BASES:
                    continue
                owners[min(kmer, reverse_complement(kmer))].add(index)
    return {
        kmer: next(iter(indices))
        for kmer, indices in owners.items()
        if len(indices) == 1
    }


def prefix_pattern(prefixes: set[bytes], depth: int = 0) -> bytes:
    if depth == PREFIX_LENGTH:
        return b""
    groups: dict[int, set[bytes]] = defaultdict(set)
    for prefix in prefixes:
        groups[prefix[depth]].add(prefix)
    return (
        b"(?:"
        + b"|".join(
            bytes([base]) + prefix_pattern(group, depth + 1)
            for base, group in sorted(groups.items())
        )
        + b")"
    )


def overlapping_genome_chunks(genome: Path) -> Iterator[bytes]:
    previous_chrom = ""
    tail = b""
    for chrom, _, chunk in genome_chunks(genome):
        if chrom != previous_chrom:
            tail = b""
            previous_chrom = chrom
        sequence = tail + chunk.upper()
        yield sequence
        tail = sequence[-(KMER_LENGTH - 1) :]


def screen_genome_fallback(genome: Path, oriented: dict[bytes, bytes]) -> set[bytes]:
    matcher = re.compile(
        b"(?="
        + prefix_pattern({sequence[:PREFIX_LENGTH] for sequence in oriented})
        + b")"
    )
    found: set[bytes] = set()
    for sequence in overlapping_genome_chunks(genome):
        for match in matcher.finditer(sequence):
            canonical = oriented.get(
                sequence[match.start() : match.start() + KMER_LENGTH]
            )
            if canonical is not None:
                found.add(canonical)
    return found


def screen_genome(
    genome: Path, candidates: dict[bytes, int], threads: int = DEFAULT_THREADS
) -> set[bytes]:
    oriented = {
        sequence: canonical
        for canonical in candidates
        for sequence in (canonical, reverse_complement(canonical))
    }
    if not oriented:
        return set()
    try:
        import numpy as np
    except ModuleNotFoundError as error:
        if error.name != "numpy":
            raise
        print(
            "NumPy is not installed; using slower single-threaded screening.",
            file=sys.stderr,
        )
        return screen_genome_fallback(genome, oriented)

    print(f"Using NumPy genome screening with {threads} thread(s).", file=sys.stderr)
    # Non-ACGT bytes may pass the prefix filter; the full k-mer check rejects them.
    codes_for_byte = np.zeros(256, dtype=np.uint8)
    for code, base in enumerate(b"ACGT"):
        codes_for_byte[base] = code
    prefix_lookup = np.zeros(1 << (2 * VECTOR_PREFIX_LENGTH), dtype=np.bool_)
    for sequence in oriented:
        prefix = 0
        for base in sequence[:VECTOR_PREFIX_LENGTH]:
            prefix = (prefix << 2) | int(codes_for_byte[base])
        prefix_lookup[prefix] = True

    def screen_chunk(sequence: bytes) -> set[bytes]:
        found: set[bytes] = set()
        if len(sequence) < VECTOR_PREFIX_LENGTH:
            return found
        encoded = codes_for_byte[np.frombuffer(sequence, dtype=np.uint8)]
        count = len(sequence) - VECTOR_PREFIX_LENGTH + 1
        prefixes = np.zeros(count, dtype=np.uint32)
        for offset in range(VECTOR_PREFIX_LENGTH):
            prefixes <<= 2
            prefixes |= encoded[offset : offset + count]
        for index in np.flatnonzero(prefix_lookup[prefixes]):
            start = int(index)
            canonical = oriented.get(sequence[start : start + KMER_LENGTH])
            if canonical is not None:
                found.add(canonical)
        return found

    found: set[bytes] = set()
    if threads == 1:
        for sequence in overlapping_genome_chunks(genome):
            found.update(screen_chunk(sequence))
        return found

    with ThreadPoolExecutor(max_workers=threads) as executor:
        pending: deque[Future[set[bytes]]] = deque()
        for sequence in overlapping_genome_chunks(genome):
            pending.append(executor.submit(screen_chunk, sequence))
            if len(pending) >= threads:
                found.update(pending.popleft().result())
        while pending:
            found.update(pending.popleft().result())
    return found


def build_reference(
    genome: Path, annotation: Path, threads: int = DEFAULT_THREADS
) -> bytes:
    exons = read_exons(annotation, TRANSCRIPTS)
    intervals = {name: region_interval(name) for name in REGION_NAMES}
    for transcript, entries in exons.items():
        for index, exon in enumerate(entries):
            intervals[f"{transcript}:{index}"] = exon
    print("Extracting reference regions from the genome...", file=sys.stderr)
    extracted = extract_intervals(genome, intervals)
    transcripts = {}
    for transcript in TRANSCRIPTS:
        indices = range(len(exons[transcript]))
        if exons[transcript][0].reverse:
            indices = range(len(exons[transcript]) - 1, -1, -1)
        # The original exon block concatenated negative-strand exons in
        # genomic order, after reverse-complementing each exon individually.
        transcripts[transcript] = b"".join(
            extracted[f"{transcript}:{index}"] for index in indices
        )
    candidates = junction_candidates(TRANSCRIPTS, exons, transcripts)
    print(
        f"Screening {len(candidates)} junction candidates against the genome...",
        file=sys.stderr,
    )
    genomic = screen_genome(genome, candidates, threads)
    junctions = sorted(candidates.keys() - genomic)
    records = [(f"RNA_EXON_{name}", transcripts[name]) for name in TRANSCRIPTS]
    records.extend((name, extracted[name]) for name in REGION_NAMES)
    records.extend(
        (f"RNA_JUNCTION_{candidates[kmer]}_{index:04d}", kmer)
        for index, kmer in enumerate(junctions)
    )
    return b"".join(
        b">" + name.encode("ascii") + b"\n" + sequence + b"\n"
        for name, sequence in records
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--genome", type=Path, required=True, help="UCSC hg38.fa.gz")
    parser.add_argument(
        "--annotation",
        type=Path,
        required=True,
        help="GENCODE gencode.v49.annotation.gtf.gz",
    )
    parser.add_argument(
        "--output",
        type=Path,
        required=True,
        help="new output FASTA; must not already exist",
    )
    parser.add_argument(
        "--threads",
        type=int,
        default=DEFAULT_THREADS,
        help=f"NumPy screening threads (default: {DEFAULT_THREADS})",
    )
    args = parser.parse_args()
    if args.threads < 1:
        parser.error("--threads must be at least 1")
    try:
        if args.output.exists():
            raise FileExistsError(f"Output already exists: {args.output}")
        print("Verifying input checksums...", file=sys.stderr)
        verify_sha256(args.genome, GENOME_SHA256)
        verify_sha256(args.annotation, ANNOTATION_SHA256)
        result = build_reference(args.genome, args.annotation, args.threads)
        digest = hashlib.sha256(result).hexdigest()
        if digest != REFERENCE_SHA256:
            raise ValueError(f"Generated reference SHA-256 mismatch: {digest}")
        with args.output.open("xb") as stream:
            stream.write(result)
    except (OSError, ValueError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    print(f"Created {args.output} (SHA-256 {digest})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
