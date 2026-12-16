#!/usr/bin/env python3
"""Run the Legacy SPRING comparison bench and store its result JSON."""

from __future__ import annotations

from bench_suite import LABEL_LEGACY, run_and_store


def main() -> int:
    """Compress/decompress via Legacy SPRING and persist metrics."""

    run_and_store(
        LABEL_LEGACY,
        [],
        require_legacy=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
