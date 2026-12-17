"""Run retained serial pthash build and lookup benchmarks.

Keys are deterministic, but each build chooses its own library seed, so
construction and lookup measurements are not identical-seed workloads.
External construction includes its required disk I/O.
"""

from run_benchmarks import run_library_cli

if __name__ == "__main__":
    run_library_cli("pthash")
