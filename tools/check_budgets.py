#!/usr/bin/env python3
"""Check the measured firmware figures against budgets.toml."""

import json
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "results/emulated_target.json"
    result = json.loads(path.read_text())
    budget = tomllib.loads((ROOT / "budgets.toml").read_text())
    timing = result["loop_timing_emulated_us"]
    period_error = max(timing["period_max"] - 1000, 1000 - timing["period_min"])
    checks = [
        ("flash bytes", result["size_bytes"]["flash"], "<=", budget["size"]["max_flash_bytes"]),
        ("RAM bytes", result["size_bytes"]["ram"], "<=", budget["size"]["max_ram_bytes"]),
        ("unused stack bytes", min(result["stack_bytes_never_used"].values()), ">=",
         budget["stack"]["min_unused_bytes"]),
        ("emulated period error, us", round(period_error, 2), "<=",
         budget["emulated_timing"]["max_period_error_us"]),
        ("emulated busy time, us", timing["busy_max"], "<=", budget["emulated_timing"]["max_busy_us"]),
    ]
    failed = False
    for name, value, op, limit in checks:
        ok = value <= limit if op == "<=" else value >= limit
        failed |= not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: {value} (limit {op} {limit})")
    return failed


if __name__ == "__main__":
    sys.exit(main())
