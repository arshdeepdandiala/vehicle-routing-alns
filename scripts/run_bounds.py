#!/usr/bin/env python3
"""Branch-and-price lower bounds on every Solomon instance, and how far the ALNS is from them.

For each instance: a 10-second ALNS plan (seed 1) as the starting plan, then two `vrp bound` runs:

  fleet     least number of trucks any feasible plan needs (--objective vehicles)
  distance  least distance with the best-known number of trucks K (--fleet K)

Then compares the committed 30-second ALNS runs (results/alns_30s.csv) with the distance bounds. Standard library only.

    cmake --preset release && cmake --build --preset release
    python3 scripts/run_bounds.py --jobs 3                 # about 50 minutes on 4 cores
    python3 scripts/run_bounds.py --summary-only           # tables from the committed CSVs
"""

import argparse
import csv
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from vrp_results import CLASSES, ROOT, load_bks, problem_class

FIELDS = ["instance", "objective", "fleet", "start_vehicles", "start_distance", "root_bound_without_cuts",
          "root_bound", "cuts", "root_seconds", "lower_bound", "upper_bound", "optimal", "nodes", "open_nodes",
          "columns", "seconds", "status"]


def run_instance(vrp: str, path: Path, bks_vehicles: int, args, workdir: Path) -> list:
    start = workdir / f"{path.stem}.sol"
    subprocess.run([vrp, "solve", str(path), "--time", str(args.alns_time), "--seed", "1", "--out", str(start)],
                   capture_output=True, text=True, check=False)
    rows = []
    for objective, extra, limit in (("vehicles", [], args.fleet_time),
                                    ("distance", ["--fleet", str(bks_vehicles)], args.distance_time)):
        cmd = [vrp, "bound", str(path), "--objective", objective, "--start", str(start), "--time", str(limit),
               "--csv", *extra]
        out = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if out.returncode != 0:
            raise RuntimeError(f"{' '.join(cmd)} failed:\n{out.stderr}")
        rows.append(out.stdout.strip())
        print(rows[-1], flush=True)
    return rows


def read_rows(path: Path) -> list:
    with path.open() as f:
        return list(csv.DictReader(f))


def pct(x: float) -> str:
    return f"{x:.2f}%"


def summary(bounds: list, alns: list, bks: dict) -> str:
    fleet = {r["instance"].upper(): r for r in bounds if r["objective"] == "vehicles"}
    dist = {r["instance"].upper(): r for r in bounds if r["objective"] == "distance"}
    out = []

    out.append("### Fleet: can any plan use fewer trucks than the best-known?\n")
    out.append("| Class | Instances | Best-known trucks | Fleet lower bound | Best-known fleet proven minimal |")
    out.append("|---|---|---|---|---|")
    for cls in CLASSES + ["All"]:
        names = [n for n in fleet if cls == "All" or problem_class(n) == cls]
        if not names:
            continue
        bv = sum(bks[n][0] for n in names)
        lb = sum(float(fleet[n]["lower_bound"]) for n in names)
        proven = sum(1 for n in names if float(fleet[n]["lower_bound"]) >= bks[n][0])
        out.append(f"| {cls} | {len(names)} | {bv} | {lb:.0f} | {proven}/{len(names)} |")

    out.append("\n### Distance with the best-known number of trucks\n")
    out.append("Root finished: column generation and the cut rounds ended inside the time limit. Root gaps are "
               "(best plan - root bound) / best plan over those instances, before and after the subset-row cuts. "
               "Gap left: between the best plan known (ours or SINTEF's) and the final bound, over instances with a "
               "bound. ALNS gap: mean over the 30-second runs that use the best-known fleet, to the bound.\n")
    out.append("| Class | Instances | Root finished | Proven optimal | Root gap, no cuts | Root gap, cuts | "
               "Gap left | ALNS 30 s gap | Best-known gap |")
    out.append("|---|---|---|---|---|---|---|---|---|")
    alns_by = {}
    for r in alns:
        alns_by.setdefault(r["instance"].upper(), []).append(r)

    def mean(xs):
        return pct(sum(xs) / len(xs)) if xs else "n/a"

    for cls in CLASSES + ["All"]:
        names = [n for n in dist if cls == "All" or problem_class(n) == cls]
        if not names:
            continue
        finished = [n for n in names if dist[n]["status"] != "root time limit"
                    and float(dist[n]["upper_bound"]) < float("inf")]
        bounded = [n for n in names if float(dist[n]["lower_bound"]) > 0]
        optimal = sum(int(dist[n]["optimal"]) for n in names)

        def root_gap(n, key):
            ub = float(dist[n]["upper_bound"])
            return 100 * (ub - float(dist[n][key])) / ub

        def best_plan(n):
            return min(float(dist[n]["upper_bound"]), bks[n][1])

        root0 = mean([root_gap(n, "root_bound_without_cuts") for n in finished])
        root1 = mean([root_gap(n, "root_bound") for n in finished])
        left = mean([100 * (best_plan(n) - float(dist[n]["lower_bound"])) / best_plan(n) for n in bounded])
        alns_gaps, bks_gaps = [], []
        for n in bounded:
            lb = float(dist[n]["lower_bound"])
            alns_gaps += [100 * (float(r["distance"]) / lb - 1) for r in alns_by.get(n, [])
                          if int(r["vehicles"]) == bks[n][0]]
            bks_gaps.append(100 * (bks[n][1] / lb - 1))
        out.append(f"| {cls} | {len(names)} | {len(finished)} | {optimal} | {root0} | {root1} | {left} | "
                   f"{mean(alns_gaps)} | {mean(bks_gaps)} |")

    out.append("\n### The ALNS against proven optima\n")
    out.append("Instances where the branch-and-price proved the optimal distance at the best-known fleet. ALNS: the "
               "30-second runs with that fleet (5 seeds per instance).\n")
    out.append("| Class | Proven optimal | ALNS runs at the fleet | Runs at the optimum (within 0.01) | "
               "Mean ALNS gap | Worst ALNS gap |")
    out.append("|---|---|---|---|---|---|")
    for cls in CLASSES + ["All"]:
        names = [n for n in dist if (cls == "All" or problem_class(n) == cls) and int(dist[n]["optimal"]) == 1]
        if not names:
            continue
        gaps, hits = [], 0
        for n in names:
            opt = float(dist[n]["upper_bound"])
            for r in alns_by.get(n, []):
                if int(r["vehicles"]) != bks[n][0]:
                    continue
                gaps.append(100 * (float(r["distance"]) / opt - 1))
                hits += int(float(r["distance"]) <= opt + 0.01)
        worst = pct(max(gaps)) if gaps else "n/a"
        out.append(f"| {cls} | {len(names)} | {len(gaps)} | {hits} | {mean(gaps)} | {worst} |")

    out.append("\n### Per instance (distance bound)\n")
    out.append("| Instance | Trucks | Root bound | Lower bound | Best plan | SINTEF | Status | Seconds |")
    out.append("|---|---|---|---|---|---|---|---|")
    for n in sorted(dist, key=lambda x: (CLASSES.index(problem_class(x)), x)):
        r = dist[n]
        lb = float(r["lower_bound"])
        ub = float(r["upper_bound"])
        lb_s = f"{lb:.2f}" if lb > 0 else "none"
        rb = float(r["root_bound"])
        rb_s = f"{rb:.2f}" if rb > 0 and r["status"] != "root time limit" else "-"
        ub_s = f"{ub:.2f}" if ub < float("inf") else "-"
        out.append(f"| {n} | {r['fleet']} | {rb_s} | {lb_s} | {ub_s} | {bks[n][1]:.2f} | {r['status']} | "
                   f"{float(r['seconds']):.0f} |")
    return "\n".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vrp", default=str(ROOT / "build" / "release" / "vrp"))
    parser.add_argument("--alns-time", type=float, default=10.0, help="seconds of ALNS for the starting plan")
    parser.add_argument("--fleet-time", type=float, default=60.0, help="seconds for the fleet bound")
    parser.add_argument("--distance-time", type=float, default=120.0, help="seconds for the distance bound")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    parser.add_argument("--instances", default="", help="comma-separated names (default: all 56)")
    parser.add_argument("--out", default=str(ROOT / "results" / "bounds.csv"))
    parser.add_argument("--alns", default=str(ROOT / "results" / "alns_30s.csv"))
    parser.add_argument("--summary-only", action="store_true")
    args = parser.parse_args()
    bks = load_bks()

    if not args.summary_only:
        paths = sorted((ROOT / "data" / "solomon" / "instances").glob("*.txt"))
        if args.instances:
            wanted = {name.strip().lower() for name in args.instances.split(",")}
            paths = [p for p in paths if p.stem.lower() in wanted]
        if not paths:
            print("No instances found: run data/get_solomon.sh first.", file=sys.stderr)
            return 1
        with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures = [pool.submit(run_instance, args.vrp, p, bks[p.stem.upper()][0], args, Path(tmp)) for p in paths]
            lines = [line for f in futures for line in f.result()]
        with open(args.out, "w", newline="") as f:
            f.write(",".join(FIELDS) + "\n")
            f.write("\n".join(lines) + "\n")

    print(summary(read_rows(Path(args.out)), read_rows(Path(args.alns)), bks))
    return 0


if __name__ == "__main__":
    sys.exit(main())
