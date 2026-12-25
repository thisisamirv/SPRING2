#!/usr/bin/env python3
"""Independent reader for the SPRING2 archive format.

Implements docs/spec/ARCHIVE_FORMAT.md without sharing any code with the C++
implementation: tar container, ``integrity.meta`` (SHA-256 member digests and
root), ``bundle.meta`` and the ``cp.bin`` parameter block (format v0/v1/v2).

Usage:
    check_archive_spec.py ARCHIVE_OR_DIR [...] [--spring2 PATH] [--json]

Directories are searched recursively for ``.sp`` and ``.spring`` files.

With ``--spring2`` the parsed ``cp.bin`` values are cross-checked against
``spring2 --preview --json`` for each archive. Post-1.4 assay-specific
archives must instead be rejected explicitly. The exit status is non-zero if
any archive violates the specification or disagrees with the implementation.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

BLOCK = 512
CP_MAGIC = 0x32505343  # bytes "CSP2" on disk
CURRENT_FORMAT_VERSION = 3  # Version 3 retains the version 2 metadata layout
MAX_STRING = 16 * 1024 * 1024
LEGACY_CP_SIZE = 64  # original SPRING (pre-SPRING2) fixed-size parameter block
INTEGRITY_VERSION = "SPRING2_INTEGRITY_V1"
BUNDLE_VERSION = "SPRING2_BUNDLE_V1"


class SpecError(Exception):
    """The archive violates the specification."""


# --------------------------------------------------------------------------
# Container (tar)
# --------------------------------------------------------------------------


def _octal(field_bytes: bytes) -> int:
    text = field_bytes.split(b"\0", 1)[0].decode("ascii").strip()
    return int(text, 8) if text else 0


def _pax_records(payload: bytes) -> dict[str, str]:
    records: dict[str, str] = {}
    pos = 0
    while pos < len(payload):
        space = payload.index(b" ", pos)
        length = int(payload[pos:space])
        record = payload[space + 1 : pos + length]
        if not record.endswith(b"\n"):
            raise SpecError("malformed pax record")
        key, _, value = record[:-1].partition(b"=")
        records[key.decode()] = value.decode("utf-8")
        pos += length
    return records


def read_tar(data: bytes) -> list[tuple[str, bytes]]:
    """Return ``(name, payload)`` members in archive order."""
    members: list[tuple[str, bytes]] = []
    pos = 0
    pax: dict[str, str] = {}
    while pos + BLOCK <= len(data):
        header = data[pos : pos + BLOCK]
        if header == b"\0" * BLOCK:
            return members
        stored = _octal(header[148:156])
        computed = sum(header[:148]) + 8 * 0x20 + sum(header[156:])
        if stored != computed:
            raise SpecError(f"tar header checksum mismatch at offset {pos}")
        name = header[:100].split(b"\0", 1)[0].decode("utf-8")
        size = _octal(header[124:136])
        typeflag = header[156:157]
        pos += BLOCK
        if typeflag in (b"x", b"g"):
            payload = data[pos : pos + size]
            if typeflag == b"x":
                pax = _pax_records(payload)
            pos += -(-size // BLOCK) * BLOCK
            continue
        if "size" in pax:
            size = int(pax["size"])
        if "path" in pax:
            name = pax["path"]
        pax = {}
        while name.startswith("./"):
            name = name[2:]
        if typeflag == b"5":
            continue
        if typeflag not in (b"0", b"\0"):
            raise SpecError(f"unsupported tar typeflag {typeflag!r} for {name}")
        if pos + size > len(data):
            raise SpecError(f"truncated tar member {name}")
        members.append((name, data[pos : pos + size]))
        pos += -(-size // BLOCK) * BLOCK
    raise SpecError("missing tar end-of-archive marker")


# --------------------------------------------------------------------------
# Sidecars
# --------------------------------------------------------------------------


def parse_key_values(text: str) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in text.splitlines():
        if "=" in line:
            key, _, value = line.partition("=")
            values[key.strip()] = value.strip()
    return values


def check_integrity(members: dict[str, bytes]) -> str:
    """Validate ``integrity.meta``; returns the root digest."""
    meta = members["integrity.meta"].decode("ascii")
    lines = meta.splitlines()
    if not lines or lines[0] != f"version={INTEGRITY_VERSION}":
        raise SpecError("integrity.meta has an unknown version line")
    if len(lines) < 2 or not lines[1].startswith("root="):
        raise SpecError("integrity.meta lacks a root line")
    root = lines[1][len("root=") :]
    declared: dict[str, str] = {}
    for line in lines[2:]:
        if not line.startswith("member="):
            raise SpecError(f"unexpected integrity.meta line: {line!r}")
        path, _, digest = line[len("member=") :].partition("\t")
        if path in declared:
            raise SpecError(f"duplicate integrity entry: {path}")
        declared[path] = digest
    if list(declared) != sorted(declared):
        raise SpecError("integrity.meta members are not sorted")
    expected = {name for name in members if name != "integrity.meta"}
    if set(declared) != expected:
        raise SpecError(
            "integrity.meta member set differs from archive: "
            f"{sorted(set(declared) ^ expected)}"
        )
    for path, digest in declared.items():
        if hashlib.sha256(members[path]).hexdigest() != digest:
            raise SpecError(f"SHA-256 mismatch for {path}")
    combined = "".join(f"{path}\n{declared[path]}\n" for path in sorted(declared))
    if hashlib.sha256(combined.encode("ascii")).hexdigest() != root:
        raise SpecError("integrity root digest mismatch")
    return root


def check_bundle(members: dict[str, bytes]) -> dict[str, str]:
    bundle = parse_key_values(members["bundle.meta"].decode("utf-8"))
    if bundle.get("version") != BUNDLE_VERSION:
        raise SpecError("bundle.meta has an unknown version")
    for key in ("read_archive", "r1_name"):
        if not bundle.get(key):
            raise SpecError(f"bundle.meta lacks {key}")

    def flag(key: str) -> bool:
        return bundle.get(key) == "1"

    def has(key: str) -> bool:
        return bool(bundle.get(key))

    alias = bundle.get("read3_alias_source", "")
    crcs = [
        bundle.get(f"read3_alias_{kind}_crc", "")
        for kind in ("sequence", "quality", "id")
    ]
    if alias not in ("", "R1", "R2"):
        raise SpecError("bundle.meta read3_alias_source must be R1 or R2")
    if any(crcs) or flag("read3_alias_digests"):
        if not all(crcs):
            raise SpecError("bundle.meta alias digests need all three CRCs")
        if not all(c.isdigit() and int(c) < 2**32 for c in crcs):
            raise SpecError("bundle.meta alias CRCs must be uint32 decimals")
        if not alias:
            raise SpecError("bundle.meta alias digests need an alias source")
    if flag("has_r3"):
        if not has("r3_name"):
            raise SpecError("bundle.meta has_r3 without r3_name")
        if has("read3_archive") == bool(alias):
            raise SpecError("bundle.meta R3 needs exactly one of archive or alias")
    if flag("has_i2") and not flag("has_index"):
        raise SpecError("bundle.meta has_i2 without has_index")
    if flag("has_index") and not (has("index_archive") and has("i1_name")):
        raise SpecError("bundle.meta has_index without index_archive or i1_name")
    if flag("has_i2") and not has("i2_name"):
        raise SpecError("bundle.meta has_i2 without i2_name")

    referenced = [bundle["read_archive"]]
    if flag("has_r3") and has("read3_archive"):
        referenced.append(bundle["read3_archive"])
    if flag("has_index"):
        referenced.append(bundle["index_archive"])
    for name in referenced:
        if name not in members:
            raise SpecError(f"bundle.meta references missing member {name}")
    return bundle


# --------------------------------------------------------------------------
# cp.bin
# --------------------------------------------------------------------------


class Cursor:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.pos = 0

    def remaining(self) -> int:
        return len(self.data) - self.pos

    def take(self, count: int) -> bytes:
        if count > self.remaining():
            raise SpecError("cp.bin is truncated")
        chunk = self.data[self.pos : self.pos + count]
        self.pos += count
        return chunk

    def unpack(self, fmt: str) -> int:
        return int(struct.unpack("<" + fmt, self.take(struct.calcsize("<" + fmt)))[0])

    def boolean(self) -> bool:
        return self.take(1) != b"\0"

    def string(self) -> str:
        length = self.unpack("I")
        if length > MAX_STRING:
            raise SpecError("string length exceeds 16 MiB")
        return self.take(length).decode("utf-8", errors="replace")


@dataclass
class Params:
    format_version: int = 0
    paired_end: bool = False
    preserve_order: bool = False
    preserve_quality: bool = False
    preserve_id: bool = False
    long_flag: bool = False
    ill_bin: bool = False
    bin_thr: bool = False
    num_reads: int = 0
    num_reads_clean: tuple[int, int] = (0, 0)
    max_readlen: int = 0
    num_reads_per_block: int = 0
    compression_level: int = 0
    input_names: tuple[str, str] = ("", "")
    note: str = ""
    fasta_mode: bool = False
    gzip_names: tuple[str, str] = ("", "")
    digests_present: bool = False
    crcs: tuple[int, ...] = ()
    assay: str = "auto"
    assay_confidence: str = "N/A"
    compressor_version: str = "1.0.0-rc.1"
    digest_length_framed: bool = False
    trailing_bytes: int = 0
    extras: dict[str, object] = field(default_factory=dict)


def _read_core(cur: Cursor, params: Params) -> None:
    params.paired_end = cur.boolean()
    params.preserve_order = cur.boolean()
    params.preserve_quality = cur.boolean()
    params.preserve_id = cur.boolean()
    params.long_flag = cur.boolean()
    cur.boolean()  # reserved
    params.ill_bin = cur.boolean()
    params.bin_thr = cur.boolean()
    cur.take(8)  # reserved double
    cur.take(12)  # bin_thr_thr, bin_thr_high, bin_thr_low
    params.num_reads = cur.unpack("I")
    params.num_reads_clean = (cur.unpack("I"), cur.unpack("I"))
    params.max_readlen = cur.unpack("I")
    cur.take(2)  # paired_id_code, paired_id_match
    params.num_reads_per_block = cur.unpack("i")
    cur.take(4)  # num_reads_per_block_long
    cur.take(4)  # num_thr
    params.compression_level = cur.unpack("i")
    cur.take(8 * 1024)  # file_len_seq_thr
    cur.take(8 * 1024)  # file_len_id_thr
    cur.boolean()  # use_crlf
    name1, name2 = cur.string(), cur.string()
    params.input_names = (name1, name2)
    params.note = cur.string()
    params.fasta_mode = cur.boolean()
    cur.take(2)  # was_gzipped x2
    cur.take(2)  # flg x2
    cur.take(8)  # mtime x2
    cur.take(2)  # xfl x2
    cur.take(2)  # os x2
    params.gzip_names = (cur.string(), cur.string())
    cur.take(2)  # is_bgzf x2
    cur.take(4)  # bgzf_block_size x2
    cur.take(16)  # uncompressed_size x2
    cur.take(16)  # compressed_size x2
    cur.take(8)  # member_count x2


def _read_digests(cur: Cursor, params: Params) -> None:
    params.crcs = tuple(cur.unpack("I") for _ in range(6))
    params.digests_present = True


def _read_v2_trailer(cur: Cursor, params: Params) -> None:
    length = cur.unpack("I")
    if length > MAX_STRING:
        raise SpecError("extension trailer exceeds 16 MiB")
    trailer = Cursor(cur.take(length))
    if cur.remaining():
        raise SpecError("bytes follow the v2 extension trailer")
    if trailer.boolean():
        _read_digests(trailer, params)
    params.assay = trailer.string()
    params.assay_confidence = trailer.string()
    params.compressor_version = trailer.string()
    trailer.boolean()  # barcode_sort
    trailer.take(4)  # cb_len
    trailer.boolean()  # bisulfite_ternary
    trailer.take(1)  # depleted_base[0]
    trailer.boolean()  # poly_at_stripped
    trailer.boolean()  # cb_prefix_stripped
    trailer.take(4)  # cb_prefix_len
    trailer.boolean()  # quality_header_has_id
    trailer.boolean()  # atac_adapter_stripped
    trailer.boolean()  # index_id_suffix_reconstructed
    trailer.take(2)  # use_crlf_by_stream
    trailer.take(2)  # quality_header_has_id_by_stream
    params.digest_length_framed = trailer.boolean()
    if trailer.remaining():
        trailer.take(1)  # depleted_base[1]
    if trailer.remaining():
        escape = trailer.take(1)
        if escape not in (b"C", b"G"):
            raise SpecError("invalid bisulfite ternary escape base")
    if trailer.remaining():
        raise SpecError("extension trailer has trailing junk")


def _read_v0_v1_trailer(cur: Cursor, params: Params) -> None:
    """Optional fields: each group is present only if bytes remain."""
    if not cur.remaining():
        return
    _read_digests(cur, params)
    # Each entry is (reader) applied while bytes remain.
    steps = [
        lambda: setattr(params, "assay", cur.string()),
        lambda: setattr(params, "assay_confidence", cur.string()),
        lambda: setattr(params, "compressor_version", cur.string()),
        lambda: cur.take(1 + 4),  # barcode_sort, cb_len
        lambda: cur.take(1),  # bisulfite_ternary
        lambda: cur.take(1),  # depleted_base
        lambda: cur.take(1),  # poly_at_stripped
        lambda: cur.take(1 + 4),  # cb_prefix_stripped, cb_prefix_len
        lambda: cur.take(1),  # quality_header_has_id
        lambda: cur.take(1),  # atac_adapter_stripped
        lambda: cur.take(1),  # index_id_suffix_reconstructed
        lambda: cur.take(4),  # per-stream crlf + quality-header flags
        lambda: setattr(params, "digest_length_framed", cur.boolean()),
    ]
    for step in steps:
        if not cur.remaining():
            return
        step()
    params.trailing_bytes = cur.remaining()


def parse_cp(data: bytes) -> Params:
    params = Params()
    cur = Cursor(data)
    if len(data) >= 4 and struct.unpack("<I", data[:4])[0] == CP_MAGIC:
        cur.take(4)
        params.format_version = cur.unpack("I")
    if params.format_version > CURRENT_FORMAT_VERSION:
        raise SpecError(f"unsupported cp.bin format version {params.format_version}")
    _read_core(cur, params)
    if params.format_version >= 2:
        _read_v2_trailer(cur, params)
    else:
        _read_v0_v1_trailer(cur, params)
    return params


# --------------------------------------------------------------------------
# Driver
# --------------------------------------------------------------------------


def check_archive(path: Path) -> list[tuple[str, Params | None]]:
    """Check one archive (recursing into grouped bundles)."""
    return _check_members(read_tar(path.read_bytes()), path.name)


def _check_members(
    members_list: list[tuple[str, bytes]], label: str
) -> list[tuple[str, Params | None]]:
    names = [name for name, _ in members_list]
    if len(set(names)) != len(names):
        raise SpecError(f"{label}: duplicate member names")
    members = dict(members_list)
    results: list[tuple[str, Params | None]] = []
    if "bundle.meta" in members:
        bundle = check_bundle(members)
        if "integrity.meta" in members:
            check_integrity(members)
        for key in ("read_archive", "read3_archive", "index_archive"):
            inner_name = bundle.get(key)
            if inner_name and inner_name in members:
                inner_label = f"{label}/{inner_name}"
                results.extend(
                    _check_members(read_tar(members[inner_name]), inner_label)
                )
        return results
    if "cp.bin" not in members:
        raise SpecError(f"{label}: no cp.bin member")
    if "integrity.meta" in members:
        check_integrity(members)
    if len(members["cp.bin"]) == LEGACY_CP_SIZE:
        # Original SPRING archive: fixed-size cp.bin, outside this specification.
        results.append((label, None))
        return results
    try:
        params = parse_cp(members["cp.bin"])
    except SpecError:
        raise
    except (struct.error, UnicodeDecodeError) as error:
        raise SpecError(f"{label}: malformed cp.bin: {error}") from error
    results.append((label, params))
    return results


def cross_check(spring2: str, path: Path, params: Params) -> list[str]:
    completed = subprocess.run(
        [spring2, "-p", "--json", str(path)],
        capture_output=True,
        text=True,
        check=False,
    )
    if completed.returncode != 0:
        version = params.compressor_version.split("-", 1)[0].split(".")
        if (
            len(version) >= 2
            and all(part.isdigit() for part in version)
            and tuple(int(part) for part in (version + ["0"])[:3]) > (1, 4, 0)
            and params.assay not in ("", "auto", "dna")
        ):
            try:
                error = json.loads(completed.stdout)
            except json.JSONDecodeError:
                pass
            else:
                if (
                    isinstance(error, dict)
                    and error.get("status") == "error"
                    and isinstance(error.get("error"), str)
                    and "Unsupported assay-specific archive" in error["error"]
                ):
                    return []
        return [f"spring2 preview failed: {completed.stdout.strip()}"]
    doc = json.loads(completed.stdout)
    expected = {
        "format.archive_format_version": (
            params.format_version,
            doc["format"]["archive_format_version"],
        ),
        "mode.paired_end": (params.paired_end, doc["mode"]["paired_end"]),
        "preserve.order": (params.preserve_order, doc["preserve"]["order"]),
        "preserve.ids": (params.preserve_id, doc["preserve"]["ids"]),
        "preserve.quality": (params.preserve_quality, doc["preserve"]["quality"]),
        "compression_level": (params.compression_level, doc["compression_level"]),
        "format.digests_present": (
            params.digests_present,
            doc["format"]["digests_present"],
        ),
        "format.digest_length_framed": (
            params.digest_length_framed,
            doc["format"]["digest_length_framed"],
        ),
        "mode.fasta": (params.fasta_mode, doc["mode"]["fasta"]),
        "mode.encoder": (
            "long" if params.long_flag else "short",
            doc["mode"]["encoder"],
        ),
    }
    if not doc["mode"]["grouped"]:
        expected["format.compressor_version"] = (
            params.compressor_version,
            doc["format"]["compressor_version"],
        )
        expected["note"] = (params.note or None, doc["note"])
    return [
        f"{key}: spec reader={mine!r} spring2={theirs!r}"
        for key, (mine, theirs) in expected.items()
        if mine != theirs
    ]


def expand_inputs(inputs: list[Path]) -> list[Path]:
    paths: list[Path] = []
    for item in inputs:
        if item.is_dir():
            paths.extend(
                sorted(p for p in item.rglob("*") if p.suffix in (".sp", ".spring"))
            )
        else:
            paths.append(item)
    return paths


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").split("\n\n")[0])
    parser.add_argument("archives", nargs="+", type=Path)
    parser.add_argument("--spring2", help="spring2 binary for cross-checking")
    parser.add_argument("--json", action="store_true", help="emit a JSON report")
    args = parser.parse_args(argv)

    inputs = expand_inputs(args.archives)
    if not inputs:
        parser.error("no archives found")

    failures = 0
    report = []
    for path in inputs:
        entry: dict[str, object] = {"archive": str(path)}
        status = "ok"
        detail = ""
        try:
            results = check_archive(path)
            entry["cp"] = [
                {"label": label, "format_version": p.format_version}
                for label, p in results
                if p is not None
            ]
            if args.spring2 and len(results) == 1 and results[0][1] is not None:
                diffs = cross_check(args.spring2, path, results[0][1])
                if diffs:
                    status = "mismatch"
                    detail = "; ".join(diffs)
                    entry["differences"] = diffs
        except (SpecError, OSError, ValueError) as error:
            status = "violation"
            detail = str(error)
            entry["error"] = detail
        entry["status"] = status
        if status != "ok":
            failures += 1
        report.append(entry)
        if not args.json:
            print(f"{status:9} {path}" + (f"  {detail}" if detail else ""))
    if args.json:
        json.dump(report, sys.stdout, indent=2)
        sys.stdout.write("\n")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
