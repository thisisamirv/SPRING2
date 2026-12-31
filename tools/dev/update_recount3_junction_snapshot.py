#!/usr/bin/env python3
"""Refresh the owner-annotated junction snapshot from Snaptron's srav3h API."""

import argparse
import csv
import gzip
import hashlib
import urllib.parse
import urllib.request
from pathlib import Path

TRANSCRIPT_IDS = (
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
SNAPTRON_URL = "https://snaptron.cs.jhu.edu/srav3h/snaptron"
ANNOTATION_SHA256 = "d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4"
SAMPLES_SHA256 = "2382b10460b858093eae55e119b8c7fdcc335ffdd1d4d5d53168bbc17af0003c"
OUTPUT_FIELDS = (
    "DataSource:Type",
    "snaptron_id",
    "chromosome",
    "start",
    "end",
    "strand",
    "samples",
    "samples_count",
    "owner_transcript_id",
)
EXCLUDED_RUNS = {
    "SRR554369",
    "SRR16559779",
    "SRR2876096",
    "ENCFF000MNC",
    "ENCFF312AWH",
    "ENCFF672ONG",
    "ENCFF951LHO",
    "ENCFF774CPY",
    "ENCFF160WRX",
}
EXCLUDED_STUDIES = {"PRJNA774147", "PRJNA283282"}


def verify_sha256(path, expected):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    actual = digest.hexdigest()
    if actual != expected:
        raise ValueError(f"SHA-256 mismatch for {path}: {actual}")


def gtf_attributes(text):
    attributes = {}
    for item in text.split(";"):
        item = item.strip()
        if " " in item:
            key, value = item.split(" ", 1)
            attributes[key] = value.strip('"')
    return attributes


def read_gene_regions(annotation):
    selected_genes = {}
    gene_regions = {}
    with gzip.open(annotation, "rt", encoding="utf-8") as source:
        for line in source:
            if line.startswith("#"):
                continue
            fields = line.rstrip("\n").split("\t")
            if len(fields) != 9:
                raise ValueError("Malformed GTF row")
            if fields[2] not in {"gene", "transcript"}:
                continue
            attributes = gtf_attributes(fields[8])
            if fields[2] == "transcript":
                transcript_id = attributes.get("transcript_id")
                if transcript_id in TRANSCRIPT_IDS:
                    selected_genes[attributes["gene_id"]] = transcript_id
            else:
                gene_regions[attributes["gene_id"]] = (
                    fields[0],
                    int(fields[3]),
                    int(fields[4]),
                    fields[6],
                )

    missing = sorted(set(selected_genes) - set(gene_regions))
    if missing:
        raise ValueError(f"Missing GTF gene rows for selected transcripts: {missing}")
    if len(selected_genes) != len(TRANSCRIPT_IDS):
        raise ValueError("Selected transcript IDs do not map one-to-one to genes")
    return [
        (selected_genes[gene_id], *gene_regions[gene_id]) for gene_id in selected_genes
    ]


def read_samples(path):
    samples = {}
    with path.open(newline="", encoding="utf-8") as source:
        lines = (line for line in source if not line.startswith("#"))
        for row in csv.DictReader(lines, delimiter="\t"):
            rail_id = int(row["rail_id"])
            run_accession = row["run_accession"]
            study_accession = row["study_accession"]
            if row["library_strategy"] != "RNA-Seq":
                raise ValueError(f"Non-RNA-seq sample in cohort: {run_accession}")
            if run_accession in EXCLUDED_RUNS or study_accession in EXCLUDED_STUDIES:
                raise ValueError(f"Benchmark sample in cohort: {run_accession}")
            if rail_id in samples:
                raise ValueError(f"Duplicate recount3 rail ID: {rail_id}")
            samples[rail_id] = (run_accession, study_accession)
    if not samples:
        raise ValueError("The pinned sample cohort is empty")
    return samples


def download_snapshot(regions, samples):
    params = {
        "regions": ",".join(
            f"{chrom}:{start}-{end}" for _, chrom, start, end, _ in regions
        ),
        "contains": "1",
        "fields": "snaptron_id,chromosome,start,end,strand,samples,samples_count",
        "sids": ",".join(map(str, samples)),
    }
    request = urllib.request.Request(
        f"{SNAPTRON_URL}?{urllib.parse.urlencode(params)}",
        headers={"User-Agent": "SPRING2-assay-reference/1"},
    )
    with urllib.request.urlopen(request, timeout=120) as response:
        return response.read().decode("utf-8")


def annotate_rows(raw, regions):
    reader = csv.DictReader(raw.splitlines(), delimiter="\t")
    if reader.fieldnames != list(OUTPUT_FIELDS[:-1]):
        raise ValueError(f"Unexpected Snaptron fields: {reader.fieldnames}")

    annotated = []
    skipped = 0
    for row in reader:
        if row["DataSource:Type"] != "srav3h:I":
            raise ValueError(f"Unexpected Snaptron source: {row['DataSource:Type']}")
        start = int(row["start"])
        end = int(row["end"])
        owners = [
            transcript_id
            for transcript_id, chrom, gene_start, gene_end, strand in regions
            if chrom == row["chromosome"]
            and strand == row["strand"]
            and gene_start <= start <= end <= gene_end
        ]
        if len(owners) != 1:
            skipped += 1
            continue
        annotated.append([row[field] for field in OUTPUT_FIELDS[:-1]] + [owners[0]])

    return annotated, skipped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--annotation", type=Path, required=True)
    parser.add_argument("--samples", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()

    if args.output.exists() and not args.force:
        raise FileExistsError(f"Output exists; pass --force to replace: {args.output}")

    verify_sha256(args.annotation, ANNOTATION_SHA256)
    verify_sha256(args.samples, SAMPLES_SHA256)
    regions = read_gene_regions(args.annotation)
    samples = read_samples(args.samples)
    raw = download_snapshot(regions, samples)
    rows, skipped = annotate_rows(raw, regions)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as output:
        output.write(
            "# Snaptron srav3h junction snapshot (recount3-derived human SRA v3)\n"
        )
        output.write(
            "# owner_transcript_id: unique GENCODE v49 selected-gene span and strand match\n"
        )
        writer = csv.writer(output, delimiter="\t", lineterminator="\n")
        writer.writerow(OUTPUT_FIELDS)
        writer.writerows(rows)

    print(
        f"Wrote {len(rows)} owner-mapped junction rows; skipped {skipped} ambiguous rows"
    )


if __name__ == "__main__":
    main()
