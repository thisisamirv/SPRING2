#!/usr/bin/env python3
"""Smoke test: drive libspring2 from Python with ctypes only.

This is the minimal binding a downstream tool would write. It checks that the
shared library is loadable without a C++ runtime on the Python side, that the
declared signatures work, and that decoded records equal the original FASTQ.

Usage: test_ctypes.py <path to libspring2> <data/fixtures directory> <data/mint directory>
"""

from __future__ import annotations

import ctypes
import json
import sys
from pathlib import Path

SPRING2_OK = 0
SPRING2_END = 1
SPRING2_ERROR_IO = -2
SPRING2_LANE_READS = 0


class Record(ctypes.Structure):
    _fields_ = [
        ("id", ctypes.c_char_p),
        ("id_length", ctypes.c_size_t),
        ("sequence", ctypes.c_char_p),
        ("sequence_length", ctypes.c_size_t),
        ("quality", ctypes.c_char_p),
        ("quality_length", ctypes.c_size_t),
    ]


def load(path: str) -> ctypes.CDLL:
    lib = ctypes.CDLL(path)
    reader_p = ctypes.c_void_p
    lib.spring2_api_version.restype = ctypes.c_int
    lib.spring2_version.restype = ctypes.c_char_p
    lib.spring2_last_error.restype = ctypes.c_char_p
    lib.spring2_string_free.argtypes = [ctypes.c_void_p]
    lib.spring2_archive_info_json.argtypes = [
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_void_p),
    ]
    lib.spring2_reader_open.argtypes = [
        ctypes.c_char_p,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.POINTER(reader_p),
    ]
    lib.spring2_reader_close.argtypes = [reader_p]
    lib.spring2_reader_is_paired.argtypes = [reader_p]
    lib.spring2_reader_next.argtypes = [
        reader_p,
        ctypes.POINTER(Record),
        ctypes.POINTER(Record),
    ]
    lib.spring2_reader_verify.argtypes = [reader_p]
    return lib


def check(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    library, data_dir, mint_dir = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    lib = load(library)
    archive = str(mint_dir / "1.4.0" / "dna_se_fastq.sp").encode()
    source = (data_dir / "fixture_4.fastq").read_bytes().splitlines()

    check(lib.spring2_version().decode(), "empty version")

    text = ctypes.c_void_p()
    check(
        lib.spring2_archive_info_json(archive, ctypes.byref(text)) == SPRING2_OK, "info"
    )
    info = json.loads(ctypes.string_at(text).decode("utf-8"))
    lib.spring2_string_free(text)
    check(info["command"] == "preview", "preview document")
    check(info["archive"]["layout"] == "standard", "layout")

    reader = ctypes.c_void_p()
    status = lib.spring2_reader_open(
        archive, SPRING2_LANE_READS, 1, ctypes.byref(reader)
    )
    check(status == SPRING2_OK, "open")
    check(lib.spring2_reader_is_paired(reader) == 0, "single-end")

    record = Record()
    index = 0
    while lib.spring2_reader_next(reader, ctypes.byref(record), None) == SPRING2_OK:
        expected = source[index * 4 : index * 4 + 4]
        got = (
            ctypes.string_at(record.id, record.id_length),
            ctypes.string_at(record.sequence, record.sequence_length),
            ctypes.string_at(record.quality, record.quality_length),
        )
        check(got == (expected[0], expected[1], expected[3]), f"record {index} differs")
        index += 1
    check(index * 4 == len(source), "record count differs")
    check(lib.spring2_reader_verify(reader) == SPRING2_OK, "verify")
    lib.spring2_reader_close(reader)

    reader = ctypes.c_void_p(1)
    status = lib.spring2_reader_open(b"no/such/file.sp", 0, 0, ctypes.byref(reader))
    check(status == SPRING2_ERROR_IO, "missing file status")
    check(not reader.value, "reader reset on failure")
    check(lib.spring2_last_error(), "error message")

    print(
        f"test_ctypes: ok ({index} records, libspring2 {lib.spring2_version().decode()})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
