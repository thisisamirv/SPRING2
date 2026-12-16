#!/usr/bin/env python3
"""Compare previously stored SPRING2 / Legacy SPRING bench results."""

from __future__ import annotations

from bench_suite import (
    load_all_results,
    print_comparison_table,
    print_stage_timing_tables,
)


def main() -> int:
    """Load stored result JSON files and print the comparison tables."""

    results = load_all_results()
    print_comparison_table(results)
    print_stage_timing_tables(results)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
