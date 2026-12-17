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
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
METHODS = ["savings", "i1", "savings-ls", "i1-ls"]
CLASSES = ["C1", "C2", "R1", "R2", "RC1", "RC2"]


def problem_class(name: str) -> str:
    stem = name.upper()
    letters = stem.rstrip("0123456789")
    return f"{letters}{stem[len(letters)]}"


def load_bks(path: Path) -> dict:
    with path.open() as f:
        return {row["instance"].upper(): (int(row["vehicles"]), float(row["distance"])) for row in csv.DictReader(f)}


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
    bks = load_bks(ROOT / "data" / "bks.csv")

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

    # Per class: mean vehicles, mean distance, how many instances match the best-known fleet,
    # and the mean distance gap on those that match (a gap on a larger fleet means little).
    agg = defaultdict(lambda: defaultdict(list))
    for r in rows:
        agg[(r["class"], r["method"])]["vehicles"].append(r["vehicles"])
        agg[(r["class"], r["method"])]["distance"].append(r["distance"])
        agg[(r["class"], r["method"])]["bks_vehicles"].append(r["bks_vehicles"])
        agg[(r["class"], r["method"])]["infeasible"].append(1 - r["feasible"])
        agg[(r["class"], r["method"])]["seconds"].append(r["seconds"])
        if r["vehicles"] == r["bks_vehicles"]:
            agg[(r["class"], r["method"])]["gap"].append(100 * (r["distance"] / r["bks_distance"] - 1))

    print(f"| Class | Method | Vehicles (BKS) | Distance | Fleet = BKS | Gap where fleet = BKS | Infeasible | Time (s) |")
    print("|---|---|---|---|---|---|---|---|")
    for cls in CLASSES + ["All"]:
        for method in METHODS:
            if cls == "All":
                sel = [r for r in rows if r["method"] == method]
                v = [r["vehicles"] for r in sel]
                bv = [r["bks_vehicles"] for r in sel]
                d = [r["distance"] for r in sel]
                gaps = [100 * (r["distance"] / r["bks_distance"] - 1) for r in sel if r["vehicles"] == r["bks_vehicles"]]
                inf = sum(1 - r["feasible"] for r in sel)
                secs = sum(r["seconds"] for r in sel)
                n = len(sel)
                vehicles = f"{sum(v)} ({sum(bv)})"
                distance = f"{sum(d):.0f}"
            else:
                a = agg[(cls, method)]
                n = len(a["vehicles"])
                gaps, inf, secs = a["gap"], sum(a["infeasible"]), sum(a["seconds"])
                vehicles = f"{sum(a['vehicles']) / n:.2f} ({sum(a['bks_vehicles']) / n:.2f})"
                distance = f"{sum(a['distance']) / n:.1f}"
            matched = len(gaps)
            gap = f"{sum(gaps) / matched:.1f}%" if matched else "n/a"
            print(f"| {cls} | {method} | {vehicles} | {distance} | {matched}/{n} | {gap} | {inf} | {secs:.2f} |")
    print(f"\nWrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
