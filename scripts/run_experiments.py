#!/usr/bin/env python3
"""Run `vrp solve` on every Solomon instance for several methods and seeds, in parallel.

Writes one CSV row per run (and, with --history, each ALNS run's convergence curve) and prints the summary table
by problem class. Standard library only.

    cmake --preset release && cmake --build --preset release
    python3 scripts/run_experiments.py --methods alns --seeds 1 --time 10 --jobs 4 --out results/alns_10s.csv
"""

import argparse
import csv
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from vrp_results import ROOT, load_bks, problem_class, summary_table


def run_one(vrp: str, path: Path, method: str, seed: int, time_limit: float, history_dir: Path | None) -> str:
    cmd = [vrp, "solve", str(path), "--method", method, "--seed", str(seed), "--csv"]
    if method == "alns":
        cmd += ["--time", str(time_limit)]
        if history_dir is not None:
            cmd += ["--history", str(history_dir / f"{path.stem}_s{seed}.csv")]
    out = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if out.returncode not in (0, 1):
        raise RuntimeError(f"{' '.join(cmd)} failed:\n{out.stderr}")
    return out.stdout.strip()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vrp", default=str(ROOT / "build" / "release" / "vrp"), help="path to the vrp binary")
    parser.add_argument("--methods", default="alns", help="comma-separated vrp solve methods")
    parser.add_argument("--seeds", type=int, default=1, help="run seeds 1..N")
    parser.add_argument("--time", type=float, default=10.0, help="ALNS seconds per run")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="runs in parallel")
    parser.add_argument("--instances", default="", help="comma-separated names (default: all 56)")
    parser.add_argument("--history", default="", help="directory for ALNS convergence CSVs")
    parser.add_argument("--out", default=str(ROOT / "results" / "experiments.csv"))
    args = parser.parse_args()

    paths = sorted((ROOT / "data" / "solomon" / "instances").glob("*.txt"))
    if args.instances:
        wanted = {name.strip().lower() for name in args.instances.split(",")}
        paths = [p for p in paths if p.stem.lower() in wanted]
    if not paths:
        print("No instances found: run data/get_solomon.sh first.", file=sys.stderr)
        return 1
    methods = [m.strip() for m in args.methods.split(",")]
    history_dir = Path(args.history) if args.history else None
    if history_dir is not None:
        history_dir.mkdir(parents=True, exist_ok=True)
    bks = load_bks()

    jobs = [(p, m, s) for p in paths for m in methods for s in range(1, args.seeds + 1)]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        lines = list(pool.map(lambda j: run_one(args.vrp, j[0], j[1], j[2], args.time, history_dir), jobs))

    rows = []
    for line in lines:
        name, method, seed, vehicles, distance, seconds, feasible = line.split(",")
        bks_v, bks_d = bks[name.upper()]
        rows.append({
            "instance": name, "class": problem_class(name), "method": method, "seed": int(seed),
            "vehicles": int(vehicles), "distance": float(distance), "seconds": float(seconds),
            "feasible": int(feasible), "bks_vehicles": bks_v, "bks_distance": bks_d,
        })

    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        writer.writeheader()
        writer.writerows(rows)
    print(summary_table(rows, methods))
    print(f"\nWrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
