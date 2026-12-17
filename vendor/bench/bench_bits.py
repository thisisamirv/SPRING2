#!/usr/bin/env python3
"""Run the retained-bits standalone benchmark.

The native harness accepts --size in bytes. Bit-vector cases use size * 8
bits; compact-vector cases use size / 8 uint64_t input values. Rates are
reported as Mbits/s for zero-initialization and Mvalues/s for set/access work.
"""

from run_benchmarks import run_library_cli

if __name__ == "__main__":
    run_library_cli("bits")
