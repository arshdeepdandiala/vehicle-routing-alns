# v1.0.0

First complete release: a VRPTW solver in C++20 with an adaptive large neighbourhood search, tested on all 56
Solomon instances against Google OR-Tools and the best-known published solutions.

## Results (30 seconds per instance)

- ALNS: 409.8 trucks on average over 5 seeds, against 405 best-known; 0.9% above best-known distance where the
  fleet matches. Best of 5 seeds: 406 trucks, the best-known fleet on 55 of 56 instances.
- OR-Tools 9.15 at the same time limit: 436 trucks. On the 5-seed mean the ALNS is at least as good on every instance (279 of 280 single runs).
- Against Solomon I1 plus local search: 0.82 fewer trucks and 55 fewer km a day, about $83,000 a year at stated,
  generic costs.
- Ablation: regret repair is worth 7 trucks and the fleet phase 4 on the hardest classes.

## What's in it

- `vrp` command: `info`, `evaluate` (checks every constraint; SINTEF or CVRPLIB distance convention) and `solve`
  (savings, Solomon I1, local search, ALNS; seeds, time or iteration budgets, convergence history, parts switched
  off for ablation).
- Constant-time move checks with cached route segments, 6 to 14 times faster than simulating the route.
- 65 GoogleTest tests under ASan and UBSan with GCC and Clang, clang-format and Google Benchmark in CI.
- Scripts for the experiments, the OR-Tools baseline and the charts; results CSVs and write-up in `results/`.

## Milestones

PR #1 plan · PR #2 reader, checker and CLI · PR #3 construction and local search · PR #4 ALNS · PR #5 experiments ·
this PR: README and release notes.
