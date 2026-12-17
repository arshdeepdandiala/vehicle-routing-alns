#!/usr/bin/env python3
"""Draws the two M4 charts as SVG, with the standard library only.

  results/convergence.svg      total trucks over all 56 instances against time, mean of the seeds
  results/trucks_by_class.svg  trucks above best-known per instance, by class and method

    python3 scripts/plots.py --alns results/alns_30s.csv --history results/alns_30s_history.csv \
        --start results/construction.csv --ortools results/ortools_30s.csv
"""

import argparse
import csv
from collections import defaultdict
from pathlib import Path

from vrp_results import CLASSES, ROOT

# Reference palette (light surface); text never takes a series colour.
SURFACE, TEXT, TEXT_2, GRID = "#ffffff", "#191919", "#666666", "#e3e3e3"
SERIES = ["#257de0", "#f47230", "#00b894"]
FONT = "font-family:system-ui,-apple-system,Segoe UI,Helvetica,Arial,sans-serif"


def text(x, y, s, size=12, color=TEXT, anchor="start", weight="normal"):
    return (f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" fill="{color}" text-anchor="{anchor}" '
            f'font-weight="{weight}" style="{FONT}">{s}</text>')


def nice_ticks(lo, hi, count=5):
    span = hi - lo
    raw = span / count
    mag = 10 ** len(str(int(raw))) / 10 if raw >= 1 else 1
    step = min((m * mag for m in (1, 2, 2.5, 5, 10) if m * mag >= raw), default=raw)
    start = int(lo // step) * step
    ticks = []
    t = start
    while t <= hi + 1e-9:
        if t >= lo - 1e-9:
            ticks.append(t)
        t += step
    return ticks


def svg(width, height, body, title):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" '
            f'role="img" aria-label="{title}">\n<rect width="100%" height="100%" fill="{SURFACE}"/>\n'
            + "\n".join(body) + "\n</svg>\n")


def convergence(history_csv: Path, bks_total: int, out: Path, time_limit: float) -> None:
    runs = defaultdict(list)  # (instance, seed) -> [(seconds, vehicles)]
    with history_csv.open() as f:
        for row in csv.DictReader(f):
            runs[(row["instance"], row["seed"])].append((float(row["seconds"]), int(row["vehicles"])))
    seeds = sorted({s for _, s in runs})
    grid = [time_limit * i / 300 for i in range(301)]
    totals = []
    for t in grid:
        per_seed = []
        for seed in seeds:
            total = 0
            for (inst, s), points in runs.items():
                if s != seed:
                    continue
                v = points[0][1]
                for sec, veh in points:
                    if sec <= t:
                        v = veh
                total += v
            per_seed.append(total)
        totals.append(sum(per_seed) / len(per_seed))

    w, h, left, right, top, bottom = 720, 380, 64, 150, 48, 48
    pw, ph = w - left - right, h - top - bottom
    lo = min(bks_total, min(totals)) - 5
    hi = max(totals) + 5
    xs = lambda t: left + pw * t / time_limit
    ys = lambda v: top + ph * (1 - (v - lo) / (hi - lo))
    seed_text = f"Mean of {len(seeds)} seeds" if len(seeds) > 1 else "One seed"
    body = [text(left, 24, "Trucks used over all 56 instances, as the search runs", 15, weight="600"),
            text(left, 40, f"{seed_text}; the search starts from Solomon I1 + local search", 12, TEXT_2)]
    for v in nice_ticks(lo, hi):
        body.append(f'<line x1="{left}" x2="{left + pw}" y1="{ys(v):.1f}" y2="{ys(v):.1f}" stroke="{GRID}" stroke-width="1"/>')
        body.append(text(left - 8, ys(v) + 4, f"{v:g}", 11, TEXT_2, "end"))
    for t in nice_ticks(0, time_limit, 6):
        body.append(text(xs(t), top + ph + 18, f"{t:g}", 11, TEXT_2, "middle"))
    body.append(text(left + pw / 2, h - 8, "Seconds", 11, TEXT_2, "middle"))
    body.append(f'<line x1="{left}" x2="{left + pw}" y1="{top + ph}" y2="{top + ph}" stroke="{TEXT_2}" stroke-width="1"/>')
    # Best-known reference.
    body.append(f'<line x1="{left}" x2="{left + pw}" y1="{ys(bks_total):.1f}" y2="{ys(bks_total):.1f}" '
                f'stroke="{TEXT_2}" stroke-width="1.5" stroke-dasharray="5 4"/>')
    body.append(text(left + pw + 8, ys(bks_total) + 4, f"Best-known: {bks_total}", 12, TEXT_2))
    points = " ".join(f"{xs(t):.1f},{ys(v):.1f}" for t, v in zip(grid, totals))
    body.append(f'<polyline points="{points}" fill="none" stroke="{SERIES[0]}" stroke-width="2" stroke-linejoin="round"/>')
    body.append(f'<circle cx="{xs(grid[-1]):.1f}" cy="{ys(totals[-1]):.1f}" r="4" fill="{SERIES[0]}" stroke="{SURFACE}" stroke-width="2"/>')
    body.append(text(left + pw + 8, ys(totals[-1]) - 4, f"ALNS: {totals[-1]:.1f}", 12, TEXT, weight="600"))
    body.append(text(left + 4, ys(totals[0]) - 8, f"Start: {totals[0]:.0f}", 12, TEXT))
    out.write_text(svg(w, h, body, "Trucks used over all 56 instances against time"))


def mean_excess(path: Path, method: str) -> dict:
    """Mean trucks above best-known per instance, by class (rows of one method; all seeds)."""
    acc = defaultdict(list)
    with path.open() as f:
        for row in csv.DictReader(f):
            if row["method"] == method:
                acc[row["class"]].append(int(row["vehicles"]) - int(row["bks_vehicles"]))
    return {c: sum(v) / len(v) for c, v in acc.items()}


def trucks_by_class(series: list, out: Path) -> None:
    """series: [(label, {class: value})]"""
    w, h, left, right, top, bottom = 720, 380, 56, 24, 84, 48
    pw, ph = w - left - right, h - top - bottom
    hi = max(max(v.values()) for _, v in series)
    hi = max(0.5, hi * 1.15)
    ys = lambda v: top + ph * (1 - v / hi)
    group = pw / len(CLASSES)
    bar = min(28.0, (group * 0.7 - 2 * (len(series) - 1)) / len(series))
    body = [text(left, 24, "Extra trucks per instance compared with the best-known solutions", 15, weight="600"),
            text(left, 40, "Mean by problem class; lower is better, 0 matches best-known", 12, TEXT_2)]
    lx = left
    for i, (label, _) in enumerate(series):
        body.append(f'<rect x="{lx}" y="54" width="12" height="12" rx="2" fill="{SERIES[i]}"/>')
        body.append(text(lx + 18, 64, label, 12))
        lx += 30 + 7.5 * len(label)
    for v in nice_ticks(0, hi, 4):
        body.append(f'<line x1="{left}" x2="{left + pw}" y1="{ys(v):.1f}" y2="{ys(v):.1f}" stroke="{GRID}" stroke-width="1"/>')
        body.append(text(left - 8, ys(v) + 4, f"{v:g}", 11, TEXT_2, "end"))
    for g, cls in enumerate(CLASSES):
        gx = left + group * g + (group - (bar * len(series) + 2 * (len(series) - 1))) / 2
        for i, (_, values) in enumerate(series):
            v = values.get(cls, 0.0)
            x = gx + i * (bar + 2)
            y = ys(v)
            hgt = max(top + ph - y, 0.0)
            if hgt > 0:
                r = min(4.0, hgt, bar / 2)
                body.append(f'<path d="M{x:.1f},{top + ph:.1f} V{y + r:.1f} Q{x:.1f},{y:.1f} {x + r:.1f},{y:.1f} '
                            f'H{x + bar - r:.1f} Q{x + bar:.1f},{y:.1f} {x + bar:.1f},{y + r:.1f} V{top + ph:.1f} Z" '
                            f'fill="{SERIES[i]}"/>')
            body.append(text(x + bar / 2, y - 5, f"{v:.2f}" if v else "0", 10, TEXT, "middle"))
        body.append(text(left + group * g + group / 2, top + ph + 18, cls, 12, TEXT_2, "middle"))
    body.append(f'<line x1="{left}" x2="{left + pw}" y1="{top + ph}" y2="{top + ph}" stroke="{TEXT_2}" stroke-width="1"/>')
    out.write_text(svg(w, h, body, "Extra trucks per instance compared with best-known, by class and method"))


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--alns", default=str(ROOT / "results" / "alns_30s.csv"))
    p.add_argument("--history", default=str(ROOT / "results" / "alns_30s_history.csv"))
    p.add_argument("--start", default=str(ROOT / "results" / "construction.csv"), help="for the I1 + local search bars")
    p.add_argument("--ortools", default="", help="OR-Tools results, if run")
    p.add_argument("--time", type=float, default=30.0)
    p.add_argument("--outdir", default=str(ROOT / "results"))
    a = p.parse_args()
    outdir = Path(a.outdir)

    bks_total = 0
    with Path(a.alns).open() as f:
        seen = {}
        for row in csv.DictReader(f):
            seen[row["instance"]] = int(row["bks_vehicles"])
        bks_total = sum(seen.values())
    convergence(Path(a.history), bks_total, outdir / "convergence.svg", a.time)

    series = [("I1 + local search", mean_excess(Path(a.start), "i1-ls")),
              (f"ALNS {a.time:g} s", mean_excess(Path(a.alns), "alns"))]
    if a.ortools:
        series.append((f"OR-Tools {a.time:g} s", mean_excess(Path(a.ortools), "ortools")))
    trucks_by_class(series, outdir / "trucks_by_class.svg")
    print(f"Wrote {outdir / 'convergence.svg'} and {outdir / 'trucks_by_class.svg'}")


if __name__ == "__main__":
    main()
