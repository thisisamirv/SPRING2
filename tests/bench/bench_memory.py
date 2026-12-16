#!/usr/bin/env python3
"""Run the SPRING2 memory-path comparison bench and store its result JSON."""

from __future__ import annotations

from bench_suite import LABEL_MEMORY, run_and_store, spring_bin


def main() -> int:
    """Compress/decompress via SPRING2 memory path and persist metrics."""

    run_and_store(
        LABEL_MEMORY,
        [str(spring_bin())],
        require_spring2=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
