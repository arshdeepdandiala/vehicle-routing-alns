#!/usr/bin/env python3
"""Run the M2 heuristics on every Solomon instance and summarise them against the best-known solutions.

Writes results/construction.csv (one row per instance and method) and prints a table by problem class.
Standard library only.

    cmake --preset release && cmake --build --preset release
    python3 scripts/run_construction.py [--vrp build/release/vrp] [--seed 1]
"""

import argparse
import csv
import subprocess
import sys
from pathlib import Path

from vrp_results import ROOT, load_bks, problem_class, summary_table

METHODS = ["savings", "i1", "savings-ls", "i1-ls"]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vrp", default=str(ROOT / "build" / "release" / "vrp"), help="path to the vrp binary")
    parser.add_argument("--seed", type=int, default=1, help="seed for the local search scan order")
    parser.add_argument("--out", default=str(ROOT / "results" / "construction.csv"))
    args = parser.parse_args()

    instances = sorted((ROOT / "data" / "solomon" / "instances").glob("*.txt"))
    if not instances:
        print("No instances found: run data/get_solomon.sh first.", file=sys.stderr)
        return 1
    bks = load_bks()

    rows = []
    for path in instances:
        for method in METHODS:
            out = subprocess.run(
                [args.vrp, "solve", str(path), "--method", method, "--seed", str(args.seed), "--csv"],
                capture_output=True, text=True, check=False)
            if out.returncode not in (0, 1):
                print(out.stderr, file=sys.stderr)
                return 1
            name, meth, seed, vehicles, distance, seconds, feasible = out.stdout.strip().split(",")
            bks_v, bks_d = bks[name.upper()]
            rows.append({
                "instance": name, "class": problem_class(name), "method": meth, "seed": int(seed),
                "vehicles": int(vehicles), "distance": float(distance), "seconds": float(seconds),
                "feasible": int(feasible), "bks_vehicles": bks_v, "bks_distance": bks_d,
            })

    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)

    print(summary_table(rows, METHODS))
    print(f"\nWrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
