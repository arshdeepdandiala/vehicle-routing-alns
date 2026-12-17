#!/usr/bin/env python3
"""Google OR-Tools routing on the Solomon instances, as the industry-solver baseline.

Same model as `vrp`: capacity, time windows (waiting allowed), fleet-first objective. OR-Tools needs whole numbers,
so distances and times are scaled by 1000: travel times are rounded up (so a route OR-Tools accepts is never late
under the exact distances) and costs are rounded to nearest. Every solution is then written out and checked by
`vrp evaluate` with exact distances, and those are the numbers reported.

Search: PARALLEL_CHEAPEST_INSERTION first solution, then guided local search for --time seconds.

    pip install ortools
    python3 scripts/ortools_baseline.py --time 30 --jobs 4 --out results/ortools_30s.csv
"""

import argparse
import csv
import math
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from vrp_results import ROOT, load_bks, problem_class, summary_table

SCALE = 1000
VEHICLE_COST = 10_000 * SCALE  # the same 1e4 per truck as kVehicleCost in the C++ code


def read_solomon(path: Path) -> dict:
    lines = path.read_text().splitlines()
    name = lines[0].strip()
    fleet, capacity = None, None
    rows = []
    for i, line in enumerate(lines):
        if line.strip().startswith("NUMBER"):
            fleet, capacity = (int(v) for v in lines[i + 1].split())
        parts = line.split()
        if len(parts) == 7 and all(p.replace(".", "", 1).lstrip("-").isdigit() for p in parts):
            rows.append([float(p) for p in parts])
    rows.sort(key=lambda r: r[0])
    return {
        "name": name, "fleet": fleet, "capacity": capacity,
        "x": [r[1] for r in rows], "y": [r[2] for r in rows], "demand": [int(r[3]) for r in rows],
        "ready": [r[4] for r in rows], "due": [r[5] for r in rows], "service": [r[6] for r in rows],
    }


def solve(path: Path, time_limit: float) -> tuple:
    from ortools.constraint_solver import pywrapcp, routing_enums_pb2

    inst = read_solomon(path)
    n = len(inst["x"])
    dist = [[math.hypot(inst["x"][i] - inst["x"][j], inst["y"][i] - inst["y"][j]) for j in range(n)] for i in range(n)]
    cost = [[round(dist[i][j] * SCALE) for j in range(n)] for i in range(n)]
    transit = [[math.ceil(inst["service"][i] * SCALE + dist[i][j] * SCALE - 1e-6) for j in range(n)] for i in range(n)]

    manager = pywrapcp.RoutingIndexManager(n, inst["fleet"], 0)
    routing = pywrapcp.RoutingModel(manager)

    cost_cb = routing.RegisterTransitCallback(lambda a, b: cost[manager.IndexToNode(a)][manager.IndexToNode(b)])
    routing.SetArcCostEvaluatorOfAllVehicles(cost_cb)
    routing.SetFixedCostOfAllVehicles(VEHICLE_COST)

    demand_cb = routing.RegisterUnaryTransitCallback(lambda a: inst["demand"][manager.IndexToNode(a)])
    routing.AddDimensionWithVehicleCapacity(demand_cb, 0, [inst["capacity"]] * inst["fleet"], True, "load")

    horizon = int(inst["due"][0] * SCALE)
    time_cb = routing.RegisterTransitCallback(lambda a, b: transit[manager.IndexToNode(a)][manager.IndexToNode(b)])
    routing.AddDimension(time_cb, horizon, horizon, False, "time")
    time_dim = routing.GetDimensionOrDie("time")
    for node in range(1, n):
        index = manager.NodeToIndex(node)
        time_dim.CumulVar(index).SetRange(math.ceil(inst["ready"][node] * SCALE), int(inst["due"][node] * SCALE))
    for v in range(inst["fleet"]):
        time_dim.CumulVar(routing.Start(v)).SetRange(int(inst["ready"][0] * SCALE), horizon)
        time_dim.CumulVar(routing.End(v)).SetRange(int(inst["ready"][0] * SCALE), horizon)

    params = pywrapcp.DefaultRoutingSearchParameters()
    params.first_solution_strategy = routing_enums_pb2.FirstSolutionStrategy.PARALLEL_CHEAPEST_INSERTION
    params.local_search_metaheuristic = routing_enums_pb2.LocalSearchMetaheuristic.GUIDED_LOCAL_SEARCH
    params.time_limit.FromMilliseconds(int(time_limit * 1000))

    start = time.perf_counter()
    solution = routing.SolveWithParameters(params)
    seconds = time.perf_counter() - start
    routes = []
    if solution is not None:
        for v in range(inst["fleet"]):
            index = solution.Value(routing.NextVar(routing.Start(v)))
            route = []
            while not routing.IsEnd(index):
                route.append(manager.IndexToNode(index))
                index = solution.Value(routing.NextVar(index))
            if route:
                routes.append(route)
    return inst["name"], routes, seconds


def run(args_tuple) -> dict:
    vrp, path, time_limit, sol_dir = args_tuple
    name, routes, seconds = solve(path, time_limit)
    sol_path = Path(sol_dir) / f"{path.stem}.sol"
    sol_path.write_text("".join(f"Route #{k + 1}: {' '.join(map(str, r))}\n" for k, r in enumerate(routes)))
    out = subprocess.run([vrp, "evaluate", str(path), str(sol_path)], capture_output=True, text=True, check=False)
    fields = dict(line.split(None, 1) for line in out.stdout.splitlines() if len(line.split(None, 1)) == 2)
    return {
        "instance": name, "method": "ortools", "seed": 1,
        "vehicles": int(fields.get("vehicles", "0")), "distance": float(fields.get("distance", "0")),
        "seconds": seconds, "feasible": 1 if out.returncode == 0 and routes else 0,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vrp", default=str(ROOT / "build" / "release" / "vrp"), help="path to the vrp binary")
    parser.add_argument("--time", type=float, default=30.0, help="seconds per instance")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--instances", default="", help="comma-separated names (default: all 56)")
    parser.add_argument("--solutions", default="", help="keep the routes in this directory")
    parser.add_argument("--out", default=str(ROOT / "results" / "ortools.csv"))
    args = parser.parse_args()

    paths = sorted((ROOT / "data" / "solomon" / "instances").glob("*.txt"))
    if args.instances:
        wanted = {name.strip().lower() for name in args.instances.split(",")}
        paths = [p for p in paths if p.stem.lower() in wanted]
    if not paths:
        print("No instances found: run data/get_solomon.sh first.", file=sys.stderr)
        return 1
    bks = load_bks()
    sol_dir = Path(args.solutions) if args.solutions else Path(tempfile.mkdtemp())
    sol_dir.mkdir(parents=True, exist_ok=True)

    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(run, [(args.vrp, p, args.time, str(sol_dir)) for p in paths]))
    for r in rows:
        r["class"] = problem_class(r["instance"])
        r["bks_vehicles"], r["bks_distance"] = bks[r["instance"].upper()]

    fields = ["instance", "class", "method", "seed", "vehicles", "distance", "seconds", "feasible",
              "bks_vehicles", "bks_distance"]
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    print(summary_table(rows, ["ortools"]))
    print(f"\nWrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
