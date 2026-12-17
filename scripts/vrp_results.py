"""Shared helpers for the experiment scripts: the best-known table and the summary by problem class."""

import csv
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CLASSES = ["C1", "C2", "R1", "R2", "RC1", "RC2"]


def problem_class(name: str) -> str:
    stem = name.upper()
    letters = stem.rstrip("0123456789")
    return f"{letters}{stem[len(letters)]}"


def load_bks(path: Path = ROOT / "data" / "bks.csv") -> dict:
    with path.open() as f:
        return {row["instance"].upper(): (int(row["vehicles"]), float(row["distance"])) for row in csv.DictReader(f)}


def summary_table(rows: list, methods: list) -> str:
    """Markdown table by class and method.

    Each row needs instance, class, method, vehicles, distance, seconds, feasible, bks_vehicles and bks_distance.
    Per class, vehicles and distance are means per run; for "All" they are totals per run (divided by the number
    of runs per instance, so several seeds still add up to one pass over the instances). The distance gap is only
    taken on runs that match the best-known fleet, since a gap on a larger fleet means little.
    """
    out = ["| Class | Method | Vehicles (BKS) | Distance | Fleet = BKS | Gap where fleet = BKS | Infeasible | Time (s) |",
           "|---|---|---|---|---|---|---|---|"]
    for cls in CLASSES + ["All"]:
        for method in methods:
            sel = [r for r in rows if r["method"] == method and (cls == "All" or r["class"] == cls)]
            if not sel:
                continue
            n = len(sel)
            runs_per_instance = n / len({r["instance"] for r in sel})
            v = sum(r["vehicles"] for r in sel)
            bv = sum(r["bks_vehicles"] for r in sel)
            d = sum(r["distance"] for r in sel)
            gaps = [100 * (r["distance"] / r["bks_distance"] - 1) for r in sel if r["vehicles"] == r["bks_vehicles"]]
            inf = sum(1 - r["feasible"] for r in sel)
            secs = sum(r["seconds"] for r in sel) / runs_per_instance
            if cls == "All":
                vehicles = f"{v / runs_per_instance:.0f} ({bv / runs_per_instance:.0f})"
                distance = f"{d / runs_per_instance:.0f}"
            else:
                vehicles = f"{v / n:.2f} ({bv / n:.2f})"
                distance = f"{d / n:.1f}"
            gap = f"{sum(gaps) / len(gaps):.1f}%" if gaps else "n/a"
            out.append(f"| {cls} | {method} | {vehicles} | {distance} | {len(gaps)}/{n} | {gap} | {inf} | {secs:.2f} |")
    return "\n".join(out)


def combine_histories(history_dir: Path, out: Path) -> int:
    """Joins the per-run convergence files (<instance>_s<seed>.csv) into one CSV. Returns the number of runs."""
    files = sorted(Path(history_dir).glob("*_s*.csv"))
    with out.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["instance", "seed", "iteration", "seconds", "vehicles", "distance"])
        for path in files:
            name, seed = path.stem.rsplit("_s", 1)
            with path.open() as h:
                for row in csv.DictReader(h):
                    writer.writerow([name.upper(), seed, row["iteration"], row["seconds"], row["vehicles"],
                                     row["distance"]])
    return len(files)
