#!/usr/bin/env python3
"""Generate a CycloneDX 1.5 SBOM for a SPRING2 release.

SPRING2 vendors its third-party code as amalgamated sources compiled straight
into the executable, so package-manager scanners find nothing. This script
emits the SBOM from the component table below instead, and optionally lists
the release artifacts with their SHA-256 digests.

Keep VENDORED_COMPONENTS in sync with vendor/scripts/ and vendor/cmake/ when a
library is added, removed or updated.

Usage:
    generate_sbom.py --output sbom.cdx.json [--tag v2.0.0] [--commit SHA]
                     [--artifacts release/]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import uuid
from dataclasses import dataclass, field
from datetime import UTC, datetime
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
VERSION_HEADER = REPO_ROOT / "src" / "common" / "version.h"
DEFAULT_REPOSITORY = "thisisamirv/SPRING2"
ARTIFACT_GLOB = "spring2-*"
REFERENCE_FASTA = "data/assay-reference/ref_hg38_gencode49.fa"
PROJECT_LICENSE_NAME = (
    "SPRING2 non-commercial research use (see LICENSE and REDISTRIBUTION_PERMISSION.md)"
)


@dataclass(frozen=True)
class Component:
    name: str
    license_id: str
    upstream: str
    files: tuple[str, ...]
    description: str
    version: str = ""
    extra: dict[str, str] = field(default_factory=dict)


# Versions are listed only where the vendored sources state one; the other
# components are pruned amalgamations whose upstream release is not recorded.
VENDORED_COMPONENTS: tuple[Component, ...] = (
    Component(
        name="libbsc",
        license_id="Apache-2.0",
        upstream="https://github.com/IlyaGrebnov/libbsc",
        files=("vendor/scripts/libbsc.cpp", "vendor/scripts/libbsc.h"),
        description="Block-sorting compression library (BWT/entropy coding)",
    ),
    Component(
        name="libsais",
        license_id="Apache-2.0",
        upstream="https://github.com/IlyaGrebnov/libsais",
        files=("vendor/scripts/libsais.c", "vendor/scripts/libsais.h"),
        description="Suffix array construction",
    ),
    Component(
        name="libdeflate",
        license_id="MIT",
        upstream="https://github.com/ebiggers/libdeflate",
        files=("vendor/scripts/libdeflate.c", "vendor/scripts/libdeflate.h"),
        description="DEFLATE/gzip/CRC-32 implementation",
        version="1.25",
    ),
    Component(
        name="Cloudflare zlib",
        license_id="Zlib",
        upstream="https://github.com/cloudflare/zlib",
        files=("vendor/scripts/zlib.c", "vendor/scripts/zlib.h"),
        description="zlib with Cloudflare performance patches (gzip I/O)",
        version="1.2.8",
    ),
    Component(
        name="xxHash",
        license_id="BSD-2-Clause",
        upstream="https://github.com/Cyan4973/xxHash",
        files=("vendor/scripts/xxhash.h",),
        description="Non-cryptographic hash functions",
    ),
    Component(
        name="PTHash",
        license_id="MIT",
        upstream="https://github.com/jermp/pthash",
        files=("vendor/scripts/pthash.hpp",),
        description="Minimal perfect hash function library",
    ),
)


def read_project_version() -> str:
    text = VERSION_HEADER.read_text(encoding="utf-8")
    match = re.search(r'VERSION\s*=\s*"([^"]+)"', text)
    if not match:
        raise SystemExit(f"cannot find VERSION in {VERSION_HEADER}")
    return match.group(1)


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def vendored_entry(component: Component) -> dict[str, object]:
    slug = re.sub(r"[^a-z0-9]+", "-", component.name.lower()).strip("-")
    purl = f"pkg:generic/{slug}"
    if component.version:
        purl += f"@{component.version}"
    entry: dict[str, object] = {
        "type": "library",
        "bom-ref": purl,
        "name": component.name,
        "description": component.description,
        "scope": "required",
        "licenses": [{"license": {"id": component.license_id}}],
        "purl": purl,
        "externalReferences": [{"type": "vcs", "url": component.upstream}],
        "properties": [
            {"name": "spring2:vendored", "value": "true"},
            {"name": "spring2:modified", "value": "pruned/amalgamated"},
            {"name": "spring2:files", "value": ", ".join(component.files)},
        ],
    }
    if component.version:
        entry["version"] = component.version
    return entry


def reference_data_entry() -> dict[str, object]:
    reference_path = REPO_ROOT / REFERENCE_FASTA
    return {
        "type": "file",
        "bom-ref": f"file:{REFERENCE_FASTA}",
        "name": "SPRING2 assay reference (hg38 / GENCODE v49)",
        "version": "GRCh38.p14-GENCODE-v49",
        "description": (
            "Curated genomic reference data embedded for assay detection; "
            "see docs/dev/ASSAY_REFERENCE.md"
        ),
        "scope": "required",
        "hashes": [{"alg": "SHA-256", "content": sha256_of(reference_path)}],
        "externalReferences": [
            {
                "type": "distribution",
                "url": "https://www.gencodegenes.org/human/release_49.html",
            },
            {
                "type": "distribution",
                "url": (
                    "https://ftp.ebi.ac.uk/pub/databases/gencode/"
                    "Gencode_human/release_49/gencode.v49.annotation.gtf.gz"
                ),
                "comment": "Pinned annotation used to reproduce the assay reference.",
                "hashes": [
                    {
                        "alg": "SHA-256",
                        "content": "d6e6fe0515c95b2a8cd36a853c1989cee9115c736c60237c56ae92b9daaaf7c4",
                    }
                ],
            },
            {
                "type": "distribution",
                "url": "https://hgdownload.soe.ucsc.edu/goldenPath/hg38/bigZips/hg38.fa.gz",
                "comment": "Pinned genome used to reproduce the assay reference.",
                "hashes": [
                    {
                        "alg": "SHA-256",
                        "content": "c1dd87068c254eb53d944f71e51d1311964fce8de24d6fc0effc9c61c01527d4",
                    }
                ],
            },
            {
                "type": "documentation",
                "url": (
                    "https://ftp.ncbi.nlm.nih.gov/genomes/all/GCA/000/001/405/"
                    "GCA_000001405.29_GRCh38.p14/"
                    "GCA_000001405.29_GRCh38.p14_assembly_report.txt"
                ),
            },
            {
                "type": "website",
                "url": "https://www.gencodegenes.org/pages/data_access.html",
            },
            {
                "type": "website",
                "url": "https://www.ebi.ac.uk/about/terms-of-use/",
            },
            {
                "type": "website",
                "url": "https://www.ensembl.org/info/about/legal/disclaimer.html",
            },
            {
                "type": "website",
                "url": "https://www.ncbi.nlm.nih.gov/home/about/policies/",
            },
            {
                "type": "website",
                "url": "https://genome.ucsc.edu/license/",
            },
        ],
        "properties": [
            {"name": "spring2:files", "value": REFERENCE_FASTA},
            {
                "name": "spring2:license-status",
                "value": (
                    "No named SPDX license identified; upstream describes "
                    "project data as open/unrestricted, but third-party "
                    "restrictions may apply; no license asserted"
                ),
            },
            {
                "name": "spring2:provenance",
                "value": (
                    "The reference can be reproduced byte-for-byte from "
                    "the pinned UCSC hg38 genome and GENCODE v49 annotation; "
                    "see docs/dev/ASSAY_REFERENCE.md"
                ),
            },
        ],
    }


def artifact_entries(directory: Path) -> list[dict[str, object]]:
    entries = []
    for path in sorted(directory.glob(ARTIFACT_GLOB)):
        if path.is_file():
            entries.append(
                {
                    "type": "file",
                    "bom-ref": f"file:{path.name}",
                    "name": path.name,
                    "hashes": [{"alg": "SHA-256", "content": sha256_of(path)}],
                }
            )
    return entries


def build_sbom(
    version: str,
    tag: str,
    commit: str,
    repository: str,
    artifacts: list[dict[str, object]],
    timestamp: str,
) -> dict[str, object]:
    app_ref = f"pkg:generic/spring2@{version}"
    vendored = [vendored_entry(c) for c in VENDORED_COMPONENTS]
    repo_url = f"https://github.com/{repository}"
    properties = [{"name": "spring2:tag", "value": tag}] if tag else []
    if commit:
        properties.append({"name": "spring2:commit", "value": commit})
    serial = uuid.uuid5(uuid.NAMESPACE_URL, f"{repo_url}@{commit}/{tag or version}")
    reference = reference_data_entry()
    return {
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "serialNumber": f"urn:uuid:{serial}",
        "version": 1,
        "metadata": {
            "timestamp": timestamp,
            "tools": {
                "components": [
                    {
                        "type": "application",
                        "name": "tools/dev/generate_sbom.py",
                        "author": "SPRING2",
                    }
                ]
            },
            "component": {
                "type": "application",
                "bom-ref": app_ref,
                "name": "SPRING2",
                "version": version,
                "description": "FASTQ/FASTA compressor",
                "licenses": [{"license": {"name": PROJECT_LICENSE_NAME}}],
                "purl": app_ref,
                "externalReferences": [
                    {"type": "vcs", "url": repo_url},
                    {"type": "website", "url": "https://spring2.readthedocs.io/"},
                ],
                "properties": properties,
            },
        },
        "components": vendored + [reference] + artifacts,
        "dependencies": [
            {
                "ref": app_ref,
                "dependsOn": [
                    *(str(entry["bom-ref"]) for entry in vendored),
                    str(reference["bom-ref"]),
                ],
            }
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").split("\n\n")[0])
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--version", default="", help="default: src/common/version.h")
    parser.add_argument("--tag", default="", help="release tag, e.g. v2.0.0")
    parser.add_argument("--commit", default="", help="source commit SHA")
    parser.add_argument("--repository", default=DEFAULT_REPOSITORY)
    parser.add_argument(
        "--artifacts",
        type=Path,
        help=f"directory whose {ARTIFACT_GLOB} files are listed with SHA-256",
    )
    parser.add_argument(
        "--timestamp",
        default="",
        help="ISO-8601 UTC time (default: SOURCE_DATE_EPOCH or now)",
    )
    args = parser.parse_args(argv)

    timestamp = args.timestamp
    if not timestamp:
        epoch = os.environ.get("SOURCE_DATE_EPOCH")
        moment = (
            datetime.fromtimestamp(int(epoch), tz=UTC)
            if epoch
            else datetime.now(tz=UTC)
        )
        timestamp = moment.strftime("%Y-%m-%dT%H:%M:%SZ")

    for component in VENDORED_COMPONENTS:
        for relative in component.files:
            if not (REPO_ROOT / relative).is_file():
                raise SystemExit(f"vendored file listed in SBOM is missing: {relative}")
    if not (REPO_ROOT / REFERENCE_FASTA).is_file():
        raise SystemExit(
            f"assay reference listed in SBOM is missing: {REFERENCE_FASTA}"
        )

    artifacts = artifact_entries(args.artifacts) if args.artifacts else []
    if args.artifacts and not artifacts:
        raise SystemExit(f"no {ARTIFACT_GLOB} artifacts found in {args.artifacts}")

    sbom = build_sbom(
        args.version or read_project_version(),
        args.tag,
        args.commit,
        args.repository,
        artifacts,
        timestamp,
    )
    args.output.write_text(json.dumps(sbom, indent=2) + "\n", encoding="utf-8")
    print(
        f"wrote {args.output} ({len(VENDORED_COMPONENTS)} vendored components, "
        f"{len(artifacts)} artifacts)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
